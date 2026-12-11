---
name: cst-to-ast-lowering
description: >-
  Use this skill whenever adding, modifying, or debugging CST-to-AST lowering
  rules, ASTNode kinds/roles/sub-kinds/flags, LoweringTable bindings, or
  ASTBuilder hooks in Juggernyaut's parser (`core/parser` and `core/data/parser`).
---

# CST-to-AST Lowering Builder API

Juggernyaut lowers Tree-sitter Concrete Syntax Trees (CST) into flat,
cache-aligned 32-byte `ASTNode` arenas in a single iterative traversal using:

- **`core/data/parser/ASTNode.hpp`** — `ASTNode` (32B), `ASTKind`, `ASTRole`,
  `*SubKind`, `*Flags`, and debug-name lookups (`astKindName`, `astRoleName`,
  `astSubKindName`, `astFlagName`).
- **`core/data/parser/AST.hpp`** — Flat `AST` arena (`nodes`, `lexemes`,
  `children()`, `childByRole()`, `toSExpr()`).
- **`core/parser/lowering/LoweringTable.hpp`** — Immutable O(1) symbol &
  scoped field-role lookup table built once and shared read-only across threads.
- **`core/parser/lowering/ASTBuilder.hpp`** — Stateful per-parse `CSTConsumer`
  with warm `Common::Stack` scratch buffers.
- **`core/parser/rules/JugASTMapper.cpp`** (and modular rule files under
  `core/parser/rules/`) — Registers all Jug lowering rules into the singleton
  `LoweringTable`.

---

## 1. Step-by-Step: Adding a New Construct

1. **Define AST metadata in `core/data/parser/ASTNode.hpp`**:
   - Add any new `ASTKind`, `ASTRole`, `*SubKind` (`uint16_t`), or `*Flags`
     bit-flag (`uint16_t`; bit 15 is reserved for `ASTFlags::HasError`).
   - **Always update** the adjacent debug-name functions (`astKindName`,
     `astRoleName`, `astSubKindName`, `astFlagName`) so `AST::toSExpr()` stays
     in sync.
   - Preserve `static_assert(sizeof(ASTNode) == 32)`.
2. **Add a rule module under `core/parser/rules/<category>/`**:
   - Implement `void register<Feature>(Lowering::LoweringTable &table)` and wire
     it into its umbrella (e.g., `statements.cpp`) and `JugASTMapper.cpp`.
3. **Choose the right `LoweringTable::bind*` helper**:

| Helper | `LoweringOp` | When to use |
| :--- | :--- | :--- |
| `bindNode(rule, kind, resolveChildRoles, onEnter, onLeave)` | `EmitNode` | Standard 1-to-1 named CST rule → `ASTNode`. Overload accepts a full `SymbolRule` (for initial `subKind`, `flags`, `runHooksOnError`, etc.). |
| `bindLeaf(rule, kind, internText = true, onLeave)` | `EmitNode` | Terminal/literal rule (`identifier`, `lit_string`, etc.). Interns `sourceText(node)` into `ASTNode::lexemeId` for O(1) equality. |
| `bindPrefixNode(rule, kind, ...)` | `EmitNode` (`attachToNext = true`) | Sibling prefix node (e.g., `@directive`) that attaches as a leading child of the next non-prefix sibling `EmitNode`. |
| `bindPassThrough(rule, forwardField = false, ...)` | `PassThrough` | Transparent CST wrapper that flattens children into the enclosing `ASTFrame`. Set `forwardField = true` **only** for single-value or homogeneous list wrappers (e.g., `import_source`, `import_list`); keep `false` for multi-child structural wrappers so outer fields do not leak. |
| `bindParentModifier(token, subKind, flags, targetParent, overrideKind, isNamed, clobberSubKind)` | `MutateParent` | Child token/rule that stamps `subKind`, ORs `flags`, or overrides `astKind` on the enclosing `ASTFrame` without emitting a child. Pass `targetParent` to scope by enclosing `ASTKind`. |
| `bindCSTParentModifier(cstParent, token, ...)` | `MutateParent` | Like `bindParentModifier`, but scoped to immediate named CST parent (disambiguates identical tokens inside different `PassThrough` wrappers, e.g., `++` in `op_prefix` vs `op_postfix`, or keywords in `stat_silly`). |
| `bindPrefixModifier(token, subKind, flags, cstParent, isNamed, clobberSubKind)` | `MutateNext` | Prefix token (e.g., `export`) that stages `subKind`/`flags` on the enclosing scope for the next non-prefix sibling `EmitNode`. |
| `bindIgnore(symbol, isNamed = true)` | `Ignore` | Valid CST rule with no AST representation so debug `reportUnusedCSTNodes` does not flag it. (Unnamed delimiters like `;`, `{`, `}` inside handled parents do not need this.) |
| `bindScopedSymbol` / `bindSymbolInCSTParent` / `bindSymbolForParentKind` | Any | Low-level context-sensitive overrides when specialized helpers don't cover a combination. |

4. **Bind Tree-sitter `field(...)` roles**:
   - Use `bindDefaultRole(fieldName, role)` when a field name has one consistent
     meaning language-wide (e.g., `"name"`, `"body"`).
   - Use `bindScopedRole(parentKind, fieldName, role)` when different AST
     parents reuse the same field name for distinct roles.
   - **Important:** Set `resolveChildRoles = true` on the parent's `EmitNode`
     rule; otherwise `ASTBuilder::finalizeFrame` skips role resolution for that
     node's children.

---

## 2. Lookup Precedence & Disambiguation

- `LoweringTable::lookupSymbol(sym, cstParent, astParent)` resolves overrides
  in strict specificity order:
  1. `(cstParent + astParent)`
  2. `cstParent`-only
  3. `astParent`-only
  4. Unscoped `bindSymbol` fallback (`symbolRules[sym]`)
- Set `clobberSubKind = false` on `MutateParent` / `MutateNext` when an earlier
  token in the same rule must keep priority (e.g., `do { ... } while (cond);`).
- Always verify `!table.hasRegistrationIssues()` at startup (already asserted in
  `getJugLoweringTable`). It catches missing grammar symbols/fields and
  duplicate `(symbol, cstParent, astParent)` or `(parentKind, fieldName)`
  bindings immediately.

---

## 3. Writing `SymbolRule::Hook` Callbacks

Use hooks only for side-effects or validation that declarative bindings cannot
express (e.g., `emitImportRequest` in `core/parser/rules/statements/import.cpp`):

```cpp
void myHook(Lowering::ASTBuilder &builder, ts::Node cstNode, Data::Parser::ASTNode &astNode);
```

- Hooks are plain function pointers (`void(*)(ASTBuilder&, ts::Node, ASTNode&)`)
  — no capturing lambdas or `std::function` allocations.
- **Builder helpers available inside hooks**:
  - `builder.currentAST()`, `builder.currentFile()`, `builder.sourceText(cstNode)`
  - `builder.childrenOf(astNode)` — read-only `std::span<const ASTNode>` of
    committed children (**do not** append to `AST::nodes` while holding this
    span).
  - `builder.mutableChildAt(astNode, idx)` — bounds-checked mutable child access.
  - `builder.pushImport(std::move(req))` — record discovered `ImportRequest`s.
  - `builder.contextAs<T>()` — access caller-supplied `perParseUserContext`
    passed to `reset(...)`.
  - `builder.emitDiagnostic(...)` — emit lowering diagnostics anchored to a
    `ts::Node` or `ASTNode` span (respects `MAX_LOWERING_DIAGNOSTICS`).
- **Error-recovery contract**:
  - On syntax errors, `ASTBuilder::onSyntaxError` sets `ASTFlags::HasError` on
    the enclosing frame (preserving its `ASTKind`), clears unconsumed prefix
    staging, and appends an isolated `ASTKind::Dirty` child.
  - `onLeave` hooks are **skipped** when `astNode.hasError()` unless the rule
    explicitly sets `runHooksOnError = true`.

---

## 4. Verification

1. Build `JuggernyautParserLibrary` and tests (`cmake --build .build`).
2. Add or update unit tests under `tests/core/parser/` verifying:
   - `!getJugLoweringTable(lang).hasRegistrationIssues()`
   - Expected flat AST structure and child roles via `ast->toSExpr(...)`
   - Syntax-error recovery (broken input produces `HasError` / `Dirty` without
     crashing or mis-attaching prefixes)
3. Run `ctest` in `.build`.
