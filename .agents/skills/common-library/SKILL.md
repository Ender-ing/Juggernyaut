---
name: common-library
description: >-
  Use this skill whenever you need a general-purpose data structure or utility,
  or before introducing a new reusable container or helper anywhere in
  Juggernyaut. Instructs how to check, reuse, and add components to
  `utility/libraries/common` (`JuggernyautCommonLibrary`).
---

# Common Library (`utility/libraries/common`)

`JuggernyautCommonLibrary` (`utility/libraries/common`) is the shared foundation
linked across `core`, `compiler`, `server`, `package-manager`, and `cat-console`.
Common data structures may already exist here, and new general-purpose data
structures should be added here rather than implemented locally inside a single
subproject.

## 1. Always Check What Already Exists First

Before writing a new container, buffer helper, event mechanism, or utility,
inspect `utility/libraries/common/include/common/`. Existing headers include:

- `Stack.hpp` — `Common::Stack<T>`: Zero-overhead contiguous LIFO stack with
  O(1) ancestor `peek()`, `sliceFrom()`, `truncate()`, bulk `pushRange()` /
  `pushRangeReverse()`, `findTop()`, and warm-capacity `reset()`.
- `utility.hpp` — `Common::Utility`: `resetBuffer()`, `resetHashTable()`,
  `fastVectorRemove()`, `isInVector()`, `isType()`, `isNumber()`.
- `multicast.hpp` — `Common::Multicast<std::function<void(Args...)>>`:
  Multi-listener event wrapper (`<<` subscribe, `>>` unsubscribe).
- `progressTracker.hpp` — `Common::Progress::ProgressTracker`: Lock-free
  monotonic progress tracker across pipeline phases.
- `crashBreadcrumb.hpp` — `Common::Debug::TaskScope` & `ActiveTask`:
  Zero-allocation per-thread crash breadcrumb RAII guard.
- `strings.hpp` — `Common::Strings`: String case helpers.
- `headers.hpp`, `os.hpp`, `systemHeaders.hpp` — Shared standard and
  platform-guarded includes.

Always check the directory directly in case newer headers have been added since
this list was written.

## 2. Decide Where a New Data Structure Belongs

- **Put in `utility/libraries/common`** when the data structure or utility is
  **general-purpose and domain-agnostic** (e.g., ring buffers, queues, small
  vectors, bitsets, arenas, interners, flat hash maps/sets, span/string helpers,
  RAII guards, concurrency primitives) and can be reused across modules.
- **Put in `core/data`** when the type is **Juggernyaut compiler-domain
  specific** (e.g., `AST`, `ASTNode`, `VFS`, `Diagnostic`, `Environment`).
- **Keep local to a module** only when the type is tightly coupled to a single
  internal implementation detail and has no general reuse value.

## 3. Rules for Adding to `utility/libraries/common`

1. **File layout**:
   - Public header: `utility/libraries/common/include/common/<Name>.hpp`
   - Implementation (only if non-template / non-inline):
     `utility/libraries/common/<name>.cpp`
   - `utility/libraries/.cmake/libraries.cmake` automatically discovers
     `utility/libraries/common/*.cpp` via `target_sources_search`, so new `.cpp`
     files in that directory are compiled into `JuggernyautCommonLibrary`
     without manual CMake edits (re-run CMake configure when adding a `.cpp`).
2. **Namespace**:
   - Place all symbols inside `namespace Common` (or an appropriate
     sub-namespace such as `Common::Utility`, `Common::Strings`,
     `Common::Debug`).
3. **Platform-agnostic requirement**:
   - All exported APIs and behavior must be **platform-agnostic** (per
     `utility/libraries/README.md`). Platform-specific includes or branches must
     be macro-guarded internally.
4. **DLL / shared-library visibility**:
   - Visibility is hidden by default (`CMAKE_CXX_VISIBILITY_PRESET hidden`,
     `CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS OFF`).
   - Header-only templates and `inline` / `constexpr` functions work directly
     without export macros.
   - Any non-inline function or class defined in a `.cpp` file MUST include
     `../../dynamic.hpp` and be annotated with `JUG_COMMON_API`.
5. **Performance & API design bar** (match `Stack.hpp`):
   - Prefer contiguous, cache-friendly layouts and zero-copy views
     (`std::span`, `std::string_view`).
   - Use `constexpr`, `noexcept` (including conditional `noexcept(...)`), and
     `[[nodiscard]]` appropriately.
   - Provide warm-reuse `reset(bool trimExcess, size_t maxRetainedCap)` helpers
     (using `Common::Utility::resetBuffer` / `resetHashTable`) on reusable
     containers so callers can avoid repeated allocations.
   - Avoid compiler warnings under strict C++23 flags (`/W4`, `-Wall -Wextra`,
     `-Wshadow`, `-Wconversion`, `CMAKE_COMPILE_WARNING_AS_ERROR`).
6. **Documentation**:
   - Document public APIs in `.hpp` using Doxygen `///` blocks with explicit
     `@brief` per `CODE_DOCUMENTATION.md`. Do not add Doxygen comments in `.cpp`.

## 4. Verification

1. Build `JuggernyautCommonLibrary` and dependent targets (`cmake --build .build`)
   to confirm clean compilation and symbol export across shared library
   boundaries.
2. Add or update unit tests (under `tests/`) covering edge cases (empty state,
   capacity growth, move semantics, warm `reset()`, and boundary conditions) and
   run `ctest`.
