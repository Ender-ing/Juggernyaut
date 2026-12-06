/**
 * @brief 
 * Front-End Session
**/

#include "Session.hpp"

// Common headers
#include "common/utility.hpp"
#include "common/crashBreadcrumb.hpp"

namespace Session {
    // (Internal) flat-vector lookup helpers
    static CompilationUnitState* findUnit(std::vector<CompilationUnitState> &units, SourceId id) noexcept {
        for (CompilationUnitState &unit : units) {
            if (unit.file != nullptr && unit.file->id == id) {
                return &unit;
            }
        }
        return nullptr;
    }
    static CompilationUnitState& getOrCreateUnit(std::vector<CompilationUnitState> &units, const File *file) {
        if (CompilationUnitState *existing = findUnit(units, file->id)) {
            return *existing;
        }
        units.push_back(CompilationUnitState{.file = file});
        return units.back();
    }

    // Internal stage & dependency helpers
    void Session::refreshEntryPoints() {
        // Reset entry points
        this->entryPoints.clear();
        for (CompilationUnitState &unit : this->units) {
            unit.isVisited = false;
            if (!unit.isManual) {
                unit.isEntryPoint = false;
                unit.isReachable = false;
            } else if (unit.file != nullptr) {
                this->entryPoints.push_back(unit.file->id);
            }
        }

        if (this->configs.inheritEnvironmentBuildInputs && this->env != nullptr && this->vfs != nullptr) {
            for (const std::string &uri : this->env->build.inputPaths) {
                const File *file = this->vfs->readFile(uri);
                this->addEntryPoint(file);
            }
        }
    }
    void Session::invalidateCompilationUnits() {
        for (CompilationUnitState &unit : this->units) {
            unit.completedStage = Stage::Unprocessed;
        }
    }

    // Parser Stage Helpers
    Parser::Parser Session::createConfiguredParser() {
        Parser::Configs parserConfigs{};

        Parser::Hooks parserHooks{
            .onContextSkip = this->hooks.onContextSkip,
            .onContextStart = this->hooks.onContextStart,
            .onParserContextEnd = this->hooks.onParserContextEnd,
            .onContextEnd = this->hooks.onContextEnd,
            .onDiagnostic = [this](Diagnostic &diag) {
                this->emitDiagnostic(diag);
            }
        };

        return Parser::Parser(std::move(parserConfigs), std::move(parserHooks), this->env, this->cstCache.get());
    }
    void Session::resolveUnitImports(const File *sourceFile, CompilationUnitState &unitState,
        const std::vector<Parser::ImportRequest> &imports, std::vector<SourceId> &worklist) {
        if (sourceFile == nullptr) {
            return;
        }
        Common::Debug::TaskScope taskScope("Session::Imports", sourceFile->canonical.c_str());

        // Clear old outgoing dependency edges
        for (SourceId oldDepId : unitState.dependencies) {
            if (CompilationUnitState *depUnit = findUnit(this->units, oldDepId)) {
                Common::Utility::fastVectorRemove(depUnit->dependents, sourceFile->id);
            }
        }
        unitState.dependencies.clear();

        // URIs are relative to the directory of the source file!
        const std::string parentDir = this->vfs->getParentDirectory(sourceFile->canonical);

        for (const Parser::ImportRequest &imp : imports) {
            if (imp.isExternal) {
                const bool hasExternalDeps = this->env != nullptr &&
                    (!(this->env->localDeps.empty()) || !(this->env->onlineDeps.empty()));

                Diagnostic diag;
                diag.file = sourceFile;
                diag.range = imp.range;
                if (this->env != nullptr && this->env->build.flags.disableExternalModules) {
                    USE_CODE(diag, Error, 600001);
                } else {
                    (void)hasExternalDeps;

                    // TMP
                    diag.code = 1;
                    diag.message = "external resource inclusion is not supported yet.";
                    diag.severity = Data::Diagnostics::Severity::Error;
                }
                this->emitDiagnostic(diag);

                continue;
            }

            // Local file import resolution via VFS
            const std::string resolvedUri = this->vfs->join(parentDir, imp.target);
            if (!this->vfs->exists(resolvedUri)) {
                Diagnostic diag = {.file = sourceFile};
                diag.range = imp.range;

                USE_CODE(diag, Error, 600002, resolvedUri, "file does not exist");
                this->emitDiagnostic(diag);
                continue;
            }

            if (!this->vfs->endsWith(resolvedUri, ".jug")) {
                Diagnostic diag = {.file = sourceFile};
                diag.range = imp.range;

                USE_CODE(diag, Error, 600002, resolvedUri, "target is not a '.jug' source file");
                this->emitDiagnostic(diag);

                continue;
            }

            const File *depFile = this->vfs->readFile(resolvedUri);
            if (depFile == nullptr || !(depFile->isValid)) {
                Diagnostic diag = {.file = sourceFile};
                diag.range = imp.range;

                USE_CODE(diag, Error, 600002, imp.target, "unable to read file content");
                this->emitDiagnostic(diag);

                continue;
            }

            // Register dependency unit (capacity was pre-reserved in runParserStage)
            CompilationUnitState &depUnit = getOrCreateUnit(this->units, depFile);

            // Keep relations up-to-date!
            if (!Common::Utility::isInVector(unitState.dependencies, depFile->id)) {
                unitState.dependencies.push_back(depFile->id);
            }
            if (!Common::Utility::isInVector(depUnit.dependents, sourceFile->id)) {
                depUnit.dependents.push_back(sourceFile->id);
            }

            worklist.push_back(depFile->id);

            // Trigger relevant events
            if (this->hooks.onContextQueued != nullptr) {
                this->hooks.onContextQueued(depUnit.file);
            }
        }
    }
    bool Session::runParserStage() {
        if (this->vfs == nullptr) {
            return false;
        }

        Parser::Parser parser = this->createConfiguredParser();

        std::vector<SourceId> worklist = this->entryPoints; // Copy entry points!
        if (this->hooks.onContextQueued != nullptr) {
            for (SourceId entryId : worklist) {
                if (const File *entryFile = this->vfs->readFile(entryId)) {
                    this->hooks.onContextQueued(entryFile);
                }
            }
        }

        while (!worklist.empty()) {
            const SourceId currentId = worklist.back();
            worklist.pop_back();

            // Get the current file
            const File *file = this->vfs->readFile(currentId);
            if (file == nullptr) {
                continue; // Maybe a warning should be issued?
            }

            // Create or retrieve the unit
            CompilationUnitState &unit = getOrCreateUnit(this->units, file);

            // Check if the source has been processed already in this run!
            if (unit.isVisited) {
                continue;
            }
            unit.isVisited = true;
            unit.isReachable = true;

            // Skip parsing if the file revision and stage are already up-to-date
            const bool isUpToDate = (unit.contentRevision == file->version) &&
                                    (unit.completedStage >= Stage::Parser);
            if (isUpToDate) {
                // Trigger relevant events 
                if (this->hooks.onContextSkip != nullptr) {
                    this->hooks.onContextSkip(file);
                }

                // Add dependencies to the work list!
                for (SourceId depId : unit.dependencies) {
                    worklist.push_back(depId);

                    if (this->hooks.onContextQueued != nullptr) {
                        if (const CompilationUnitState *depUnit = findUnit(this->units, depId);
                            depUnit != nullptr && !depUnit->isVisited && depUnit->file != nullptr) {
                            this->hooks.onContextQueued(depUnit->file);
                        }
                    }
                }

                continue;
            }

            // Fresh parse for this compilation unit
            unit.hasSyntaxErrors = false;
            unit.contentRevision = file->version;

            Parser::ParseResult result = parser.parse(file);
            unit.hasSyntaxErrors = unit.hasSyntaxErrors || result.hasSyntaxErrors;
            unit.completedStage = Stage::Parser;

            // Reserve capacity BEFORE taking `currentUnit` reference so `this->units` cannot reallocate inside `resolveUnitImports`
            this->units.reserve(this->units.size() + result.imports.size());
            CompilationUnitState &currentUnit = getOrCreateUnit(this->units, file);
            currentUnit.astTable = std::move(result.ast);
            this->resolveUnitImports(file, currentUnit, result.imports, worklist);

            // Trigger relevant events (a special case!)
            if (parser.hooks.onContextEnd != nullptr) {
                parser.hooks.onContextEnd(file);
            }
        }

        return !this->hasErrors;
    }

    // (Internal) Management
    void Session::emitDiagnostic(Diagnostic &diag) {
        if (this->env != nullptr) {
            // Upgrade warnings to errors!
            if (this->env->build.flags.treatWarningsAsErrors &&
                diag.severity == Data::Diagnostics::Severity::Warning) {
                diag.severity = Data::Diagnostics::Severity::Error;
            }
            // Ignore warnings
            if (this->env->build.flags.ignoreWarnings &&
                diag.severity == Data::Diagnostics::Severity::Warning) {
                return;
            }
        }

        // Update internal stats
        if (diag.severity == Data::Diagnostics::Severity::Error) {
            this->hasErrors = true;

            if (diag.file != nullptr) {
                if (CompilationUnitState *unit = findUnit(this->units, diag.file->id)) {
                    // Check the type of the error
                    const int phaseCode = std::abs(diag.code) / 100'000;
                    switch (phaseCode) {
                    case 1: // Lexer
                    case 2: // Parser
                    case 3: // Transformer
                        unit->hasSyntaxErrors = true;
                        break;
                    case 4: // Semantic
                        unit->hasSemanticErrors = true;
                        break;
                    default:
                        break;
                    }
                }
            }
        }

        // Trigger relevant events
        if (this->hooks.onDiagnostic != nullptr) {
            this->hooks.onDiagnostic(diag);
        }
    }

    // Source & Dependency Registration (Called by JugDriver)
    void Session::addEntryPoint(const File *file) {
        if (file == nullptr) {
            return;
        }

        // Only add to entryPoints if not already present
        if (std::ranges::find(this->entryPoints, file->id) == this->entryPoints.end()) {
            this->entryPoints.push_back(file->id);
        }

        // Update entry status
        CompilationUnitState &unit = getOrCreateUnit(this->units, file);
        unit.file = file;
        unit.isEntryPoint = true;
    }

    // Pipeline
    void Session::run() {
        if (this->isRunning || this->env == nullptr || this->configs.terminateAfter == Stage::Unprocessed) {
            return;
        }
        this->isRunning = true;
        this->hasErrors = false;

        struct RunCleanup {
            Session *self;
            ~RunCleanup() {
                self->isRunning = false;

                // Trigger relevant events
                /*if (self->hooks.onRunFinished != nullptr) {
                    self->hooks.onRunFinished(self);
                }*/

                self->rejuvenate();
            }
        } cleanup{this};

        // Check environment for changes
        if (this->envRevision != this->env->version) {
            this->envRevision = this->env->version;
            this->invalidateCompilationUnits();
        }

        // Refresh entry points
        this->refreshEntryPoints();

        // [STAGE 1 & 2] CST & AST generation
        // Description: Generates a CST, then convers it into an internal AST
        this->runParserStage();
        if (this->configs.terminateAfter == Stage::Parser) {
            return;
        }

        // [STAGE 3] Transformer
        // Description: Lowers the AST and readies it for semantic analysis
        // Note: Syntax errors are to be ignored during semantic analysis.
        //      In order to catch as many errors as possible, clean sub-trees
        //      need to be processed. 
        //      As such, the transformer needs to lower valid subtrees
        if (this->configs.terminateAfter == Stage::Transformer) {
            return;
        }

        // NOTICE: Starting from here, analysis will be target dependent!
        // GOAL: To offer helpful diagnostics about unused code in the language server
        // ISSUE: Exploring each logical branch is too costly
        // #1: Limiting these special checks to main entry jug.toml projects
        // #2: Marking non-branching logical AST components beforehand
        // #3: Never throw away symbols/data from inactive code!
        //     Instead, all data strucutres must include a dead/ghost flag.
        // #4: Implement an speculative mode for all stages for inactive code
        //     (which uses normal & dead/ghost data)
        // #5: Tag semnatic checks that aren't affected by ambiguity and allow them
        //     to run in speculative mode.

        // Planned semnatic speculative mode special checks:
        // - unambiguous type matching
        // - alive & ghost symbol-probing (for functions, variables, and types)

        // [STAGE 4] Semantic
        // NOTE: only valid subtrees are processed!
        if (this->configs.terminateAfter == Stage::Semantic) {
            return;
        }

        // Planned IaRC speculative mode special checks:
        // - Checking expected type-stripped variable/function signatures

        // [STAGE 5] IaRC
        // Description: Flagging unreachable code, checking for expected functions in a certain target, etc.
        // (Basiclly pruning the AST for final code generation,
        // and doing simple checks that the back-end is expecting from the projects)
        // ...
    }

    void Session::rejuvenate() {
        if (this->isRunning) {
            return;
        }

        // Prune unreachable compilation units and their data!
        std::erase_if(this->units, [this](CompilationUnitState &state) {
            if (!state.isReachable && !state.isEntryPoint) {
                // Trigger relevant events
                if (this->hooks.onContextDetached != nullptr && state.detachedGenerations == 0) {
                    this->hooks.onContextDetached(state.file);
                }

                if (++(state.detachedGenerations) >= this->MAX_DETACHED_GRACE) {

                    // TO-DO: Handling entry deletion
                    // return true;
                }
            } else {
                state.detachedGenerations = 0;
            }

            return false;
        });

        // Parser::Parser::cleanup(); // Dangerous to run here!
    }
}
