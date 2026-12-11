/**
 * @brief
 * Stateful per-parse CSTConsumer that assembles flat ASTs using a LoweringTable
**/

#include "ASTBuilder.hpp"

// C++ headers
#include <algorithm>

// CST range helpers
#include "../internal/cstDiagnostics.hpp"

namespace Parser::Lowering {
    namespace Helper {
        constexpr size_t MAX_RETAINED_STACK_CAPACITY = 512u;
        constexpr size_t MAX_RETAINED_PENDING_CAPACITY = 4096u;
        constexpr size_t MAX_RETAINED_LEXEME_BUCKETS = 4096u;
        constexpr size_t MAX_INITIAL_AST_RESERVE = 65536u; // ~2 MB cap on initial reserve
        constexpr uint32_t MAX_LOWERING_DIAGNOSTICS = 500u;
    }

    void ASTBuilder::clearScratch(bool trimExcessCapacity) noexcept {
        this->cstStack.reset(trimExcessCapacity, Helper::MAX_RETAINED_STACK_CAPACITY);
        this->astStack.reset(trimExcessCapacity, Helper::MAX_RETAINED_STACK_CAPACITY);
        this->astPendingChildren.reset(trimExcessCapacity, Helper::MAX_RETAINED_PENDING_CAPACITY);
        this->astPendingFields.reset(trimExcessCapacity, Helper::MAX_RETAINED_PENDING_CAPACITY);
        this->forwardedFieldStack.reset(trimExcessCapacity, Helper::MAX_RETAINED_STACK_CAPACITY);
        Common::Utility::resetHashTable(this->lexemeScratchIndex, trimExcessCapacity, Helper::MAX_RETAINED_LEXEME_BUCKETS);
    }
    Data::Parser::LexemeId ASTBuilder::internSourceLexeme(std::string_view sourceSlice) {
        if (const auto it = this->lexemeScratchIndex.find(sourceSlice); it != this->lexemeScratchIndex.end()) {
            return it->second;
        }
        const Data::Parser::LexemeId id = this->ast->pushLexeme(sourceSlice);
        this->lexemeScratchIndex.emplace(sourceSlice, id);
        return id;
    }
    void ASTBuilder::finalizeFrame(ts::Node node, const SymbolRule &rule) {
        if (this->ast == nullptr) {
            return;
        }

        ASTFrame frame{};
        if (!this->astStack.popIf(frame, [id = node.getID()](const ASTFrame &f) noexcept {
                return f.nodeId == id;
            })) {
            return;
        }
        const size_t start = frame.pendingStart;
        std::span<ASTNode> children = this->astPendingChildren.sliceFrom(start);

        if (!children.empty()) {
            const size_t count = children.size();

            if (this->table != nullptr && rule.resolveChildRoles) {
                const std::span<const ts::FieldId> fields = this->astPendingFields.sliceFrom(start);
                const ASTKind roleOwner = (frame.astNode.kind != ASTKind::Dirty) ? frame.astNode.kind : rule.astKind;
                for (size_t i = 0; i < count; ++i) {
                    if (fields[i] != ts::FieldId::None) {
                        children[i].role = this->table->lookupRole(roleOwner, fields[i]);
                    }
                }
            }

            frame.astNode.firstChild = static_cast<uint32_t>(this->ast->nodes.size());
            frame.astNode.childCount = static_cast<uint32_t>(count);
            this->ast->nodes.insert(this->ast->nodes.end(), children.begin(), children.end());

            this->astPendingChildren.truncate(start);
            this->astPendingFields.truncate(start);
        }

        if (rule.onLeave != nullptr && (!frame.astNode.hasError() || rule.runHooksOnError)) {
            rule.onLeave(*this, node, frame.astNode);
        }

        if (ASTFrame *parent = this->astStack.tryTop()) {
            const uint32_t stagedIdx = static_cast<uint32_t>(this->astPendingChildren.size());
            this->astPendingChildren.push(frame.astNode);
            this->astPendingFields.push(frame.cstFieldId);
            if (rule.attachToNext && parent->prefixStart == ASTFrame::NO_SLOT) {
                parent->prefixStart = stagedIdx;
            }
        } else if (frame.reservedSlot != ASTFrame::NO_SLOT) {
            this->ast->nodes[frame.reservedSlot] = frame.astNode;
        }
    }

    ASTBuilder::ASTBuilder(const LoweringTable *loweringTable) noexcept
        : table(loweringTable) {}

    void ASTBuilder::setTable(const LoweringTable *loweringTable) noexcept {
        this->table = loweringTable;
    }
    const LoweringTable* ASTBuilder::getTable() const noexcept {
        return this->table;
    }

    void ASTBuilder::reset(const File *targetFile, std::vector<ImportRequest> *importSink,
        const ModifiableEvent *diagnosticCallback, const LoweringTable *overrideTable,
        void *perParseUserContext) {
        this->clearScratch(false);
        if (overrideTable != nullptr) {
            this->table = overrideTable;
        }
        this->file = targetFile;
        this->imports = importSink;
        this->onDiagnostic = (diagnosticCallback != nullptr && *diagnosticCallback != nullptr)
            ? diagnosticCallback
            : nullptr;
        this->userContext = perParseUserContext;
        this->ast = std::make_unique<AST>();
        this->emittedDiagnostics = 0u;
        this->loweringErrors = false;

        // ~1 AST node per 8 source bytes avoids repeated multi-megabyte vector reallocations
        if (targetFile != nullptr) {
            const size_t estimatedNodes = std::min<size_t>(
                targetFile->content.byteLength() / 32u, // (You may try to optimise the value in the future!)
                Helper::MAX_INITIAL_AST_RESERVE
            );
            if (estimatedNodes > 0u) {
                this->ast->nodes.reserve(estimatedNodes);
            }
        }
    }

    bool ASTBuilder::onValidEnter(ts::Node node, ts::FieldId fieldId) {
        if (this->table == nullptr) {
            return false;
        }

        const ts::Symbol sym = node.getSymbol();
        const ActiveCSTEntry *cstTop = this->cstStack.tryTop();
        const ts::Symbol cstParent = (cstTop != nullptr)
            ? cstTop->symbol
            : LoweringTable::ANY_CST_SYMBOL;
        const ASTFrame *astTop = this->astStack.tryTop();
        const ASTKind astParent = (astTop != nullptr)
            ? astTop->astNode.kind
            : ASTKind::None;

        const SymbolRule &rule = this->table->lookupSymbol(sym, cstParent, astParent);
        switch (rule.op) {
            case LoweringOp::Unhandled:
                return false;

            case LoweringOp::Ignore: {
                this->cstStack.push(ActiveCSTEntry{.symbol = sym, .rule = &rule});
                if (rule.onEnter != nullptr) {
                    ASTNode dummy{};
                    rule.onEnter(*this, node, dummy);
                }
                return true;
            }

            case LoweringOp::MutateParent: {
                this->cstStack.push(ActiveCSTEntry{.symbol = sym, .rule = &rule});
                if (ASTFrame *parent = this->astStack.tryTop()) {
                    if (rule.targetParent == ASTKind::None || parent->astNode.kind == rule.targetParent) {
                        if (rule.astKind != ASTKind::None && parent->astNode.kind != ASTKind::Dirty) {
                            parent->astNode.kind = rule.astKind;
                        }
                        if (rule.subKind != 0u && (rule.clobberSubKind || parent->astNode.subKind == 0u)) {
                            parent->astNode.subKind = rule.subKind;
                        }
                        parent->astNode.flags = static_cast<uint16_t>(parent->astNode.flags | rule.flags);
                        if (rule.onEnter != nullptr) {
                            rule.onEnter(*this, node, parent->astNode);
                        }
                    }
                }
                return true;
            }

            case LoweringOp::MutateNext: {
                this->cstStack.push(ActiveCSTEntry{.symbol = sym, .rule = &rule});
                if (ASTFrame *scope = this->astStack.tryTop()) {
                    if (rule.targetParent == ASTKind::None || scope->astNode.kind == rule.targetParent) {
                        if (rule.subKind != 0u && (rule.clobberSubKind || scope->pendingNextSubKind == 0u)) {
                            scope->pendingNextSubKind = rule.subKind;
                        }
                        scope->pendingNextFlags = static_cast<uint16_t>(scope->pendingNextFlags | rule.flags);
                        if (rule.onEnter != nullptr) {
                            ASTNode dummy{};
                            rule.onEnter(*this, node, dummy);
                        }
                    }
                }
                return true;
            }

            case LoweringOp::PassThrough: {
                this->cstStack.push(ActiveCSTEntry{.symbol = sym, .rule = &rule});
                if (ASTFrame *parent = this->astStack.tryTop()) {
                    const ts::FieldId prev = parent->activeForwardedField;
                    const ts::FieldId next = rule.forwardField
                        ? ((fieldId != ts::FieldId::None) ? fieldId : prev)
                        : ts::FieldId::None;
                    if (next != prev) {
                        this->forwardedFieldStack.push(ForwardedFieldFrame{
                            .nodeId = node.getID(),
                            .prevField = prev,
                        });
                        parent->activeForwardedField = next;
                    }
                }
                if (rule.onEnter != nullptr) {
                    ASTNode dummy{};
                    rule.onEnter(*this, node, dummy);
                }
                return true;
            }

            case LoweringOp::EmitNode: {
                this->cstStack.push(ActiveCSTEntry{.symbol = sym, .rule = &rule});
                if (this->ast == nullptr) {
                    this->ast = std::make_unique<AST>();
                }

                ts::FieldId effectiveField = fieldId;
                uint32_t startOffset = static_cast<uint32_t>(this->astPendingChildren.size());
                uint16_t initialSubKind = rule.subKind;
                uint16_t initialFlags = rule.flags;

                if (ASTFrame *parent = this->astStack.tryTop()) {
                    if (effectiveField == ts::FieldId::None) {
                        effectiveField = parent->activeForwardedField;
                    }
                    // Claim staged sibling-prefix modifiers & prefix nodes (e.g. `@directive`, `export`)
                    if (!rule.attachToNext) {
                        if (parent->pendingNextSubKind != 0u && initialSubKind == 0u) {
                            initialSubKind = parent->pendingNextSubKind;
                        }
                        initialFlags = static_cast<uint16_t>(initialFlags | parent->pendingNextFlags);
                        parent->pendingNextSubKind = 0u;
                        parent->pendingNextFlags = 0u;

                        if (parent->prefixStart != ASTFrame::NO_SLOT) {
                            startOffset = parent->prefixStart;
                            parent->prefixStart = ASTFrame::NO_SLOT;
                        }
                    }
                }

                // Resolve raw string data address
                const ts::Extent<uint32_t> bytes = node.getByteRange();
                Data::Parser::LexemeId lexId = Data::Parser::INVALID_LEXEME_ID;
                if (rule.internText && this->file != nullptr) {
                    lexId = this->internSourceLexeme(this->sourceText(node));
                }

                ASTFrame frame{
                    .nodeId = node.getID(),
                    .astNode = ASTNode{
                        .kind = rule.astKind,
                        .subKind = initialSubKind,
                        .flags = initialFlags,
                        .span = Data::Parser::ByteSpan{.start = bytes.start, .end = bytes.end},
                        .lexemeId = lexId,
                    },
                    .pendingStart = startOffset,
                    .cstFieldId = effectiveField,
                };

                if (this->astStack.empty()) {
                    frame.reservedSlot = static_cast<uint32_t>(this->ast->nodes.size());
                    this->ast->nodes.emplace_back();
                }
                if (rule.onEnter != nullptr) {
                    rule.onEnter(*this, node, frame.astNode);
                }
                this->astStack.push(frame);
                return true;
            }

            default:
                return false;
        }
    }
    void ASTBuilder::onValidLeave(ts::Node node) {
        ActiveCSTEntry active{};
        if (this->table == nullptr || !this->cstStack.tryPop(active) || active.rule == nullptr) {
            return;
        }

        const SymbolRule &rule = *active.rule;
        if (rule.op == LoweringOp::PassThrough) {
            if (ForwardedFieldFrame fwd{};
                this->forwardedFieldStack.popIf(fwd,
                    [id = node.getID()](const ForwardedFieldFrame &f) noexcept {
                        return f.nodeId == id;
                    }
                )) {
                if (ASTFrame *parent = this->astStack.tryTop()) {
                    parent->activeForwardedField = fwd.prevField;
                }
            }
        }

        if (rule.op == LoweringOp::EmitNode) {
            this->finalizeFrame(node, rule);
        } else if (rule.onLeave != nullptr && (!node.hasError() || rule.runHooksOnError)) {
            if (rule.op == LoweringOp::MutateParent) {
                if (ASTFrame *parent = this->astStack.tryTop()) {
                    if (rule.targetParent == ASTKind::None || parent->astNode.kind == rule.targetParent) {
                        rule.onLeave(*this, node, parent->astNode);
                    }
                }
            } else {
                ASTNode dummy{};
                rule.onLeave(*this, node, dummy);
            }
        }
    }
    void ASTBuilder::onSyntaxError(ts::Node errorNode) {
        ASTFrame *top = this->astStack.tryTop();
        if (top == nullptr) {
            return;
        }

        // Preserve `top->astNode.kind` so valid sibling/body subtrees stay analyzable in IDE/semantic passes
        top->astNode.flags = static_cast<uint16_t>(top->astNode.flags | Data::Parser::ASTFlags::HasError);
        top->prefixStart = ASTFrame::NO_SLOT;
        top->pendingNextSubKind = 0u;
        top->pendingNextFlags = 0u;

        const ts::Extent<uint32_t> bytes = errorNode.getByteRange();
        this->astPendingChildren.push(ASTNode{
            .kind = ASTKind::Dirty,
            .flags = Data::Parser::ASTFlags::HasError,
            .span = Data::Parser::ByteSpan{.start = bytes.start, .end = bytes.end},
        });
        this->astPendingFields.push(top->activeForwardedField);
    }

    // Context helpers exposed to `SymbolRule::Hook`
    const File* ASTBuilder::currentFile() const noexcept {
        return this->file;
    }
    AST* ASTBuilder::currentAST() noexcept {
        return this->ast.get();
    }
    std::string_view ASTBuilder::sourceText(ts::Node node) const noexcept {
        if (this->file == nullptr || node.isNull()) {
            return {};
        }

        const std::string_view src = this->file->content.view();
        const ts::Extent<uint32_t> bytes = node.getByteRange();
        if (bytes.start >= src.size() || bytes.end <= bytes.start) {
            return {};
        }

        const size_t length = std::min<size_t>(bytes.end - bytes.start, src.size() - bytes.start);
        return src.substr(bytes.start, length);
    }
    std::span<const ASTNode> ASTBuilder::childrenOf(const ASTNode &parent) const noexcept {
        if (this->ast == nullptr || parent.childCount == 0u ||
            (static_cast<size_t>(parent.firstChild) + parent.childCount) > this->ast->nodes.size()) {
            return {};
        }
        return std::span<const ASTNode>(this->ast->nodes.data() + parent.firstChild, parent.childCount);
    }
    ASTNode* ASTBuilder::mutableChildAt(const ASTNode &parent, uint32_t index) noexcept {
        if (this->ast == nullptr || index >= parent.childCount) {
            return nullptr;
        }
        const size_t absIndex = static_cast<size_t>(parent.firstChild) + index;
        return absIndex < this->ast->nodes.size() ? &this->ast->nodes[absIndex] : nullptr;
    }
    void ASTBuilder::pushImport(ImportRequest &&request) {
        if (this->imports != nullptr) {
            this->imports->push_back(std::move(request));
        }
    }

    // Output extraction
    std::unique_ptr<AST> ASTBuilder::takeAST() noexcept {
        this->clearScratch(true);
        this->file = nullptr;
        this->imports = nullptr;
        this->onDiagnostic = nullptr;
        this->userContext = nullptr;

        // Shrink the AST
        if (this->ast != nullptr) {
            if (this->ast->nodes.capacity() > std::max<size_t>(this->ast->nodes.size() * 2u, 64u)) {
                this->ast->nodes.shrink_to_fit();
            }
            if (this->ast->lexemes.capacity() > std::max<size_t>(this->ast->lexemes.size() * 2u, 16u)) {
                this->ast->lexemes.shrink_to_fit();
            }
        }

        return std::move(this->ast);
    }

    // Diagnostics
    bool ASTBuilder::canEmitDiagnostics() const noexcept {
        return this->onDiagnostic != nullptr &&
               *this->onDiagnostic != nullptr &&
               this->emittedDiagnostics < Helper::MAX_LOWERING_DIAGNOSTICS;
    }
    void ASTBuilder::emitDiagnostic(Diagnostic &diag) {
        if (diag.severity == Data::Diagnostics::Severity::Error) {
            this->loweringErrors = true;
        }
        if (!this->canEmitDiagnostics()) {
            return;
        }
        ++(this->emittedDiagnostics);
        diag.file = this->file;
        (*this->onDiagnostic)(diag);
        // Check for later modifications
        if (diag.severity == Data::Diagnostics::Severity::Error) {
            this->loweringErrors = true;
        }
    }
    void ASTBuilder::emitDiagnostic(ts::Node node, Diagnostic &diag) {
        if (diag.severity == Data::Diagnostics::Severity::Error) {
            this->loweringErrors = true;
        }
        if (!this->canEmitDiagnostics()) {
            return;
        }
        if (!node.isNull()) {
            diag.range = Internal::CSTDiagnostics::toRange(node);
        }
        this->emitDiagnostic(diag);
    }
    void ASTBuilder::emitDiagnostic(ts::Node first, ts::Node last, Diagnostic &diag) {
        if (diag.severity == Data::Diagnostics::Severity::Error) {
            this->loweringErrors = true;
        }
        if (!this->canEmitDiagnostics()) {
            return;
        }
        if (!first.isNull() && !last.isNull()) {
            diag.range = Internal::CSTDiagnostics::toRange(first, last);
        }
        this->emitDiagnostic(diag);
    }
    void ASTBuilder::emitDiagnostic(const ASTNode &target, Diagnostic &diag) {
        if (diag.severity == Data::Diagnostics::Severity::Error) {
            this->loweringErrors = true;
        }
        if (!this->canEmitDiagnostics()) {
            return;
        }
        if (this->ast != nullptr && this->file != nullptr) {
            diag.range = this->ast->rangeOf(target, *this->file);
        }
        this->emitDiagnostic(diag);
    }
    void ASTBuilder::emitDiagnostic(const ASTNode &first, const ASTNode &last, Diagnostic &diag) {
        if (diag.severity == Data::Diagnostics::Severity::Error) {
            this->loweringErrors = true;
        }
        if (!this->canEmitDiagnostics()) {
            return;
        }
        if (this->ast != nullptr && this->file != nullptr) {
            diag.range = this->ast->rangeOf(first, last, *this->file);
        }
        this->emitDiagnostic(diag);
    }
    bool ASTBuilder::hasLoweringErrors() const noexcept {
        return this->loweringErrors;
    }
}
