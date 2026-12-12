# Juggernyaut

![Platforms](https://img.shields.io/badge/platform-Windows%20%7C%20Linux%20%7C%20macOS-blue)
![C++23](https://img.shields.io/badge/C%2B%2B-23-00599C?logo=cplusplus&logoColor=white)
[![Release](https://img.shields.io/github/v/release/Ender-ing/Juggernyaut?include_prereleases)](https://github.com/Ender-ing/Juggernyaut/releases/latest)
[![Build](https://github.com/Ender-ing/Juggernyaut/actions/workflows/binaries.yml/badge.svg)](https://github.com/Ender-ing/Juggernyaut/actions/workflows/binaries.yml)

[![Get it from Microsoft](https://get.microsoft.com/images/en-us%20dark.svg)](https://apps.microsoft.com/detail/9MV0ZHXCJHM2?mode=direct&cid=github)

Juggernyaut is an experimental, statically managed, general-purpose systems language prioritizing zero-hidden-overhead.
Every allocation, ownership transfer, caching penalty, and memory cost must be syntactically visible.
*Writing efficient code should be easy, and writing inefficient code should be tedious.*

> [!NOTE]
> On Windows, Developer Mode must be enabled to allow symbolic linking (`jug-cmp`, `jug-lsp`, `jug-pck`) during installation without elevated user privileges!

## Overview

- `wrapper.cpp` (`jug`):
  Unified CLI entry point (`jug cmp`, `jug lsp`, `jug pck`) that dispatches to the toolchain binaries.
- `/.cmake`:
  Shared CMake modules for C++23 compiler/linker configuration, external dependency fetching (`.deps/`), diagnostic code generation, multi-platform CPack installers, and API documentation extraction.
- `/compiler` (`JuggernyautCompiler` / `jug-cmp`):
  The CLI compiler driver, VFS source store, pipeline progress tracker, and bridge between the front-end (`JugDriver`) and the back-end.
- `/core`:
  Core front-end shared libraries (`JuggernyautDataLibrary`, `JuggernyautParserLibrary`, `JuggernyautSessionLibrary`, `JuggernyautDriverLibrary`):
  - `data`:
    Shared data structures across compilation stages:
    - `host`: Thread-safe Virtual File System (`VFS`), chunked `FileBuffer`, and incremental UTF-8/UTF-16 `TextEdit` & delta tracking.
    - `diagnostics`: Core `Diagnostic` primitives, generated `DiagCodes.hpp` bindings, and `DiagnosticsManager` (`Default`, `Eager`, and `Funnelled` flushing modes).
    - `parser`: Cache-aligned 32-byte `ASTNode`, flat `AST` arena with interned lexemes & S-expression dumping, and `SharedCSTCache` for incremental Tree-sitter tree reuse.
    - `driver`: `Environment` & `jug.toml` configuration models (`[package]`, `[build]`, `[dependencies]`, `[debug]`).
  - `parser` (__*current focus!*__):
    Generates incremental Concrete Syntax Trees (CST) via **Tree-sitter**, emits syntax recovery diagnostics (`CSTVisitor`), and lowers CSTs into compact flat ASTs (`LoweringTable` & `ASTBuilder`) while extracting module `ImportRequest`s.
  - `session`:
    Manages the front-end compilation workflow (`Parser` -> `Transformer` -> `Semantic` -> `IaRC`) and incremental dependency graph within an isolated project unit.
  - `driver`:
    `JugDriver` — parses and watches `jug.toml` environments via `toml++` (*replacing the former `/configs` module*), coordinates VFS safe-mode snapshots, and runs concurrent `Session` units across projects.
- `/extensions`:
  Grammar tooling and editor integrations:
  - `tree-sitter-jug`: Authoritative Tree-sitter grammar for Juggernyaut (`grammar.js`); generates both the C parser linked into `JuggernyautParserLibrary` and syntax highlighting definitions for editors.
  - `VSCode`: Visual Studio Code extension (desktop & web targets) with generated TextMate grammar, snippets, and LSP client integration (`vscode-languageclient`).
  - `prism.juggernyaut.js`: Auto-generated Prism.js syntax highlighting definition.
- `/package-manager` (`JuggernyautPackageManager` / `jug-pck`): (*stub*)
  Toolchain target and `libgit2` build scaffolding for the Juggernyaut package manager.
- `/server` (`JuggernyautServer` / `jug-lsp`):
  Language Server Protocol (LSP) implementation supporting `stdio` and TCP socket (`--port=<port>`) transports, UTF-8/UTF-16 position encoding negotiation, incremental document sync, `jug.toml` watching, debounced `JugDriver` runs, and live `Eager` diagnostics.
- `/tests`:
  Test suites (enabled via `-DJUG_BUILD_TESTS=ON`) organized under `core`, `compiler`, `server`, and `package-manager`.
- `/utility`:
  - `diag_codes` (`JugDiagnosticsCode`):
    Build-time generator that compiles `<zone>.diag` files into `DiagCodes.hpp`.
  - `libraries`:
    Cross-project shared libraries:
    - `common` (`JuggernyautCommonLibrary`): Common headers, string/vector utilities, multicast events, `ProgressTracker`, and crash breadcrumb handlers.
    - `cat-console` (`JuggernyautCatConsoleLibrary`): Formatted terminal output, progress reporting, and VFS-backed source snippet diagnostics (powered by `{fmt}`).

## Building & CMake

### Prerequisites

- **CMake** `>= 4.2`
- **C++23 compiler**: MSVC, Clang, or GCC `>= 13.0`
- **Python 3**
- **Node.js & npm**: Required at configure/build time to generate the Tree-sitter parser (`extensions/tree-sitter-jug/src/parser.c`)
- **Git `patch`** (and **PowerShell** + Windows SDK `rc.exe` on Windows)
- **Doxygen** & **`npx`** *(optional)*: Required to build API documentation via `jug-api-docs`

### Build Commands & Options

```bash
# Configure (add -DJUG_BUILD_TESTS=ON to build test suites)
cmake -B .build -DCMAKE_BUILD_TYPE=Release

# Build toolchain binaries into .out/<Debug|Release>/<arch>/
cmake --build .build

# Install into .dist/<Debug|Release>/<arch>/ (add -DJUG_MATCH_INSTALL_ARCH=ON to audit binary architectures)
cmake --install .build

# Generate Docusaurus API reference Markdown into .out/docs/api/
cmake --build .build --target jug-api-docs
```

All subprojects (`core`, `compiler`, `server`, `package-manager`, `tests`) can also be configured standalone or together from the root `CMakeLists.txt`. Non-Debug builds automatically link `mimalloc` and enable IPO/LTO alongside split debug symbols (`.pdb` / `.dSYM` / `.dwo`).

> [!IMPORTANT]
> You may use the `SYSTEM` keyword only when linking external dependencies.
>
> All warnings caused by dependencies made within this repository must be resolved within the source code itself (`CMAKE_COMPILE_WARNING_AS_ERROR` is enforced on internal targets)!

## Memory debugging

### Linux (Valgrind)

```bash
valgrind --leak-check=full --show-leak-kinds=all --track-origins=yes ./NAME
```

### Windows (WinDBG)

```batch
: Loading debug symbols
.sympath+ F:\PATH\TO\.dist\Debug\ARCH\symbols\bin
.reload

:: Inspecting live RAM data
~*k
~[ThreadNumber]s
.frame [Number]
: Displaying Local variables
dv /t /v
: interactive browsing
dx [VariableName]
```

## Pull Requests

As long as a pull request follows both [style guide](https://ender.ing/docs/category/style-guides)
and the [Code Documentation Guide](./CODE_DOCUMENTATION.md), it'd be gladly accepted!

> [!WARNING]
> If a contribution requires the addition of a new dependency or resource, it won't be accepted
> unless ` -SEC` is appended to the name of the pull request - *which is a trigger for security scans*!

## Diagnostic codes

Diagnostic definitions live in `<zone>.diag` files and are compiled at build time into `DiagCodes.hpp` by `JugDiagnosticsCode`:

- Temporary placeholder: `1`
- Lexer: `1xxxxx`
- Parser: `2xxxxx`
- Transformer: `3xxxxx`
- Semantic: `4xxxxx`
- Integrity & Reachability Checker (`IaRC`): `5xxxxx`
- Session: `6xxxxx`
- Front-End Driver: `7xxxxx`

## Plans

- [ ] Core (Front-End)
  > Goal: To provide a pruned and valid source tree.
  - [ ] Grammar & Parser (`tree-sitter-jug` + `/core/parser`)
    > Diagnostics: syntax recovery diagnostics, CST-to-AST lowering diagnostics.
    >
    > Goal: To maintain incremental CSTs and attach a lowered flat AST to all sources.
    - [x] Tree-sitter grammar (`extensions/tree-sitter-jug`), incremental CST caching (`SharedCSTCache`), syntax error reporting (`CSTVisitor`), and O(1) `LoweringTable` / `ASTBuilder` infrastructure
    - [ ] Literals *(grammar complete; AST lowering in progress)*
      - [ ] Boolean literals (`true`, `false`)
      - [ ] Numerical literals
        - [ ] Decimal & floating-point literals
        - [ ] Base literals
          - [ ] *base 1–36* literals (`XXd` - general format)
          - [ ] *Binary* literals (`0b` - base-2 alternative format)
          - [ ] *Octal* literals (`0o` - base-8 alternative format)
          - [ ] *Hexadecimal* literals (`0x` - base-16 alternative format)
      - [ ] Text & compound literals
        - [ ] *Character* literals
        - [x] *String* literals (with escape sequence & line-continuation decoding)
        - [ ] *String template* literals
        - [ ] *Array* literals
    - [ ] Value stores & types *(grammar complete; AST lowering pending)*
      - [ ] Variables & references (`let`, `ref`)
      - [ ] Constants (`const`)
      - [ ] Type & abstract aliases (`type`, `abstract`) and generic/array `type_spec`
      - [ ] Constant expressions (for compile-time use)
    - [ ] Functions & FFI *(grammar complete; AST lowering pending)*
      - [ ] Basic functions (`func`)
      - [ ] External bindings (`bind`)
      - [ ] Compile-time functions
    - [ ] Control flow & expressions *(grammar complete; AST lowering pending)*
      - [ ] Unary, binary, member, index, call, and assignment expressions
      - [ ] `if`/`else`, `while`, `do`–`while`, `for`, `for`–`in`, `switch`/`case`, `return`, `end`, `skip`, `fall`
    - [ ] `@` (*compile-time*) directives & modifiers (`export`) *(grammar complete; AST lowering pending)*
    - [ ] `import` statement
      - [x] Discrete (`import { ... } from ...;`) & encapsulated (`import ... as ...;`) AST lowering and symbol/alias extraction
      - [ ] Source inclusion
        - [x] Local `.jug` source inclusion (via `Session` & `VFS`)
        - [ ] External library source inclusion
      - [ ] Symbol referencing
    - [ ] `export` statement *(grammar complete; AST lowering pending)*
  - [ ] CST-to-AST Lowering Rules (`/core/parser/rules` + `ASTNode.hpp`)
    - [x] Scopes & base terminals: `prog` (`Program`), `generic_block` (`Block`), `identifier` (`Identifier`), `lit_string` (`StringLiteral`)
    - [x] Module imports & test statements: `stat_import` / `import_discrete` / `import_encapsulate` / `import_library` (`ImportStmt`, `ImportLibrary`), `stat_silly` (`SillyStmt`)
    - [ ] **Phase 1** *(minimum set to start working on Transformer & Semantic stages)*
      - [ ] Core literals: `lit_boolean` (`BoolLiteral`); `lit_number` (`PassThrough`) + `lit_int`, `lit_float`, `lit_num_rep` (`NumberLiteral`)
      - [ ] Base type specs: `type_spec` base type identifier (`TypeSpec`)
      - [ ] Modifiers & exports: `modifiers` / `mod_export` (`Exported` flag) and `stat_export` / `export_discrete` (`ExportStmt`)
      - [ ] Data declarations: `decl_data` + `data_storage` (`let`, `const`, `ref` -> `DataDecl`); `data_item` + `data_details` (`PassThrough` -> `DataItem`)
      - [ ] Function declarations: `decl_function` + `function_details` (`PassThrough` -> `FuncDecl`); `function_argument` + `argument_state` (`FuncParam`)
      - [ ] Core expressions: `expr_grouped` & `expr_list` (`PassThrough`); `expr_prefix` / `expr_postfix` + `op_prefix` / `op_postfix` (`UnaryExpr`); `expr_priority_high`, `expr_multiplicative`, `expr_additive`, `expr_priority_low`, `expr_comparison`, `expr_logical`, `expr_assign` + `op_*` (`BinaryExpr`); `expr_call` (`CallExpr`); `expr_member` (`MemberExpr`)
      - [ ] Core statements: `stat_expr` (`ExprStmt`), `stat_return` (`ReturnStmt`), `stat_if` (`IfStmt`)
    - [ ] **Phase 2** *(Full Grammar Coverage)*
      - [ ] Compile-time `@` directives: `directive` via `bindPrefixNode` (`Directive`)
      - [ ] Remaining literals & indexing: `lit_char` (`CharLiteral`), `lit_array` (`ArrayLiteral`), `expr_index` (`IndexExpr`)
      - [ ] Parameterized & array types: `type_spec` generic arguments (`internalTypes`, `internalConsts`) and array `dims`
      - [ ] Type & abstract aliases: `decl_type` + `type_alias`, `abstract_alias` (`TypeDecl`)
      - [ ] External FFI bindings: `stat_bind`, `bind_block`, `bind_item` (`BindBlock` / `BindItem`)
      - [ ] Loops, `switch` & jumps: `stat_iteration` (`while`, `do`–`while`, `for`, `for`–`in`), `stat_switch` / `switch_arm`, and `stat_end` (`end`), `stat_skip` (`skip`), `stat_fall` (`fall`)
  - [ ] Transformer
    > Diagnostics: Lowering diagnostics (`3xxxxx`).
    >
    > Goal: To normalize valid AST subtrees and prepare them for semantic analysis.
    - ...
  - [ ] Semantic Analyser
    > Diagnostics: Cross-Source type-checking (`4xxxxx`).
    >
    > Goal: To attach a valid symbol table to all sources and validate the AST (including speculative checks for inactive code).
    - ...
  - [ ] Integrity & Reachability Checker (`IaRC`)
    > Diagnostics: Entry function diagnostics, unreachable code, and build-predictive diagnostics (`5xxxxx`).
    >
    > Goal: To designate one entry source as the exclusive entry point,
    > and attach a pruned AST and a pruned symbols table to each source.
    - ...
- [ ] Driver & Configs (`/core/driver`)
  > Diagnostics: Project discovery & `jug.toml` misconfigurations (`7xxxxx`).
  >
  > Goal: To manage `jug.toml` environments, VFS state, and concurrent `Session` execution uniformly across front-end callers.
  - [x] `jug.toml` parsing & live reload via `toml++` (`[package]`, `[build]`, `[dependencies]`, `[debug]`)
  - [x] Thread-safe `VFS` with safe-mode snapshots, piece/delta edits, and `DiagnosticsManager` (`Default`, `Eager`, `Funnelled`)
  - [x] Multi-threaded `Session` wave runner
  - [ ] Topological wave scheduling across dependent packages & stray-file project binding
- [ ] Package Manager (`/package-manager`)
  > Diagnostics: -
  >
  > Goal: Manage local and remote Juggernyaut packages (`jug-pck`).
  - ...
- [ ] Compiler (`/compiler` — Includes Back-End)
  > Goal: To generate a valid binary.
  - [x] CLI argument/action handling (`-i`/`--input`, `-sf`/`--strict-flags`, `-hd`/`--hot-diagnostics`, `-v`/`--version`, `-l`/`--license`, `-h`/`--help`), VFS source-snippet reporting, and pipeline progress tracking
  - [ ] LLVM IR Generator
    > Diagnostics: -
    >
    > Goal: To attach valid LLVM IR to each source.
    - ...
  - [ ] LLVM workflow
    > Diagnostics: -
    >
    > Goal: To verify, optimise, and generate an object file from each source.
    - ...
  - [ ] LLD workflow
    > Diagnostics: -
    >
    > Goal: To generate a binary from object files.
    - ...
- [ ] Server (`/server`)
  > Goal: To provide front-end diagnostics and intellisense over LSP.
  - [x] `stdio` and `--port=<port>` socket transports, UTF-8/UTF-16 position encoding negotiation, incremental sync, `jug.toml` watching, debounced `JugDriver` runs, and live diagnostics publishing
  - [ ] Hover, go-to-definition, completions, and formatting providers
- [ ] Extensions (`/extensions`)
  > Goal: Enable easy use of the server and compiler in IDEs.
  - [x] `tree-sitter-jug` grammar with automated TextMate (`VSCode`) and Prism.js syntax generators
  - [x] VS Code extension (`desktop` & `web`) with LSP client and server lifecycle commands
  - [ ] Additional editor integrations & debugger support

## Releases

Releases can be triggered by creating a tag that starts with a `v`, and follows the versioning style:
`{major}.{minor}.{patch}-{release_name}.{release_patch}`
(where `{release_name}` is e.g. `alpha`, `beta`, `nightly`, `candidate`, `release`, or `hotfix`, and `{release_patch}` is a 3-digit number such as `000`).

### Packaging

> [!NOTE]
> You need to [install the Qt Installer Framework](https://download.qt.io/official_releases/qt-installer-framework/)
> on your machine to build cross-platform IFW installers!

Packaging is driven through `cpack` (supporting **Qt IFW**, **NSIS** and **MSIX** on Windows, and **DEB** on Linux), bundling modular components for the compiler (`jug-cmp`), language server (`jug-lsp`), package manager (`jug-pck`), unified CLI (`jug`), runtime libraries, and debug symbols.
