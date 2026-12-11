---
name: maintainability-and-deduplication
description: >-
  Use this skill whenever writing, refactoring, or reviewing code in Juggernyaut
  to keep changes maintainable, modular, scalable in architecture, and free of
  unnecessary code duplication.
---

# Maintainability, Architecture & Deduplication

Keep Juggernyaut easy to reason about and extend across `core`, `compiler`,
`server`, `package-manager`, and `utility`.

## 1. Eliminate Code Duplication First

- **Search before writing**: Before adding a helper, algorithm, or data
  structure, check:
  1. `utility/libraries/common/include/common/` for general-purpose primitives
     and utilities (see the `common-library` skill).
  2. `core/data/` for shared compiler domain types (`VFS`, `FileBuffer`,
     `Diagnostic`, `AST`, `Environment`).
  3. Existing helpers within the target subproject.
- **Extract shared logic instead of copy-pasting**:
  - If the same non-trivial logic is needed in two or more places within a
    module, factor it into a single cohesive helper or template.
  - If logic or a data structure is useful across multiple subprojects (e.g.,
    shared between `core`, `compiler`, and `server`), promote it to
    `utility/libraries/common` (general-purpose) or `core/data`
    (compiler-domain) rather than duplicating it.
- **Do not over-abstract**: Only extract abstractions that have a clear,
  coherent responsibility and reduce duplication without obscuring control flow
  or adding runtime overhead.

## 2. Clean Boundaries & Scalable Architecture

- **Respect layer responsibilities**:
  - `utility/libraries/common`: Platform-agnostic, domain-agnostic data
    structures and general utilities (`namespace Common`).
  - `utility/libraries/cat-console`: Terminal formatting and reporting only.
  - `core`: Compiler front-end logic.
  - `compiler`, `server`, `package-manager`: Thin CLI/LSP/tool front-ends that
    compose `core` and `utility` without duplicating core logic.
- **Keep functions focused and shallow**: Prefer small, well-named helpers with
  early returns over deeply nested conditionals.
- **Make ownership and concurrency explicit**: Avoid hidden global mutable
  state. Use explicit ownership (`std::unique_ptr`, value types, arenas) and
  design components so multiple `Session` instances or LSP requests can run
  concurrently without interfering.

## 3. Codebase Conventions & Documentation

- **Strict C++23 warning hygiene**: Internal targets enforce
  `CMAKE_COMPILE_WARNING_AS_ERROR` with strict shadowing (`/we4456-4459`,
  `-Wshadow`), conversion (`-Wconversion`, `-Wsign-conversion`), and member
  initializer order (`-Wreorder`, `/we5038`) checks. Write warning-free code on
  the first pass.
- **API documentation (`CODE_DOCUMENTATION.md`)**:
  - Place Doxygen `///` blocks (with explicit `@brief`) **only in `.hpp` header
    files** for public/internal APIs.
  - Never put Doxygen blocks in `.cpp` files; use regular `//` comments there
    only for non-obvious implementation details.
- **Const-correctness & return hygiene**: Mark read-only methods `const`, mark
  value-returning accessors/queries `[[nodiscard]]`, and avoid redundant `const`
  on by-value return types.

## 4. Verification

1. Review your diff for duplicated blocks, copy-pasted boilerplate, or logic
   that belongs in `utility/libraries/common` or `core/data`.
2. Verify all modified `.hpp` headers follow `CODE_DOCUMENTATION.md` conventions.
3. Build the affected targets (`cmake --build .build`) and run tests (`ctest`)
   to confirm clean compilation and passing checks.
