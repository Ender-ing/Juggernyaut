# Agent Guide

Juggernyaut is a C++23 systems language toolchain prioritizing zero-hidden-overhead.
Internal targets enforce `CMAKE_COMPILE_WARNING_AS_ERROR` and strict `.clang-tidy`
performance checks.

## Workspace Skills

Before starting non-trivial work, read and follow the relevant skill(s) under `.agents/skills/`:

| Skill | When to use |
| :--- | :--- |
| [performance-engineering](.agents/skills/performance-engineering/SKILL.md) | Adding, modifying, or reviewing C++ code (allocations, locality, scalability, `.clang-tidy`). |
| [maintainability-and-deduplication](.agents/skills/maintainability-and-deduplication/SKILL.md) | Designing, refactoring, or reviewing code to keep module boundaries clean and avoid duplication. |
| [common-library](.agents/skills/common-library/SKILL.md) | Whenever you need or plan to add a reusable, general-purpose data structure or utility (`utility/libraries/common`). |

## Always-On Rules

- **Check `utility/libraries/common` first** before writing any general-purpose container or utility, and add new reusable primitives there (`namespace Common`, platform-agnostic, `JUG_COMMON_API` for `.cpp` exports).
- **Keep domain types in `core/data`** (`VFS`, `AST`, `Diagnostic`, `Environment`) and general-purpose primitives in `utility/libraries/common`.
- **Doxygen belongs only in `.hpp` headers** with explicit `@brief` (see `CODE_DOCUMENTATION.md`); never add Doxygen blocks to `.cpp` files.
- **No `SYSTEM` on internal targets** — fix all warnings in source code.
