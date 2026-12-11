---
name: performance-engineering
description: >-
  Use this skill whenever adding, modifying, or reviewing C++ code in Juggernyaut
  to ensure changes do not degrade runtime performance, memory locality, or
  scalability across compilation stages, incremental rebuilds, and LSP sessions.
---

# Performance & Scalability Engineering

Juggernyaut prioritizes zero-hidden-overhead: allocations, copies, cache misses,
and synchronization costs must be deliberate and minimal. Apply this checklist
before finalizing any new or modified code.

## 1. Memory Layout & Allocation Discipline

- **Prefer contiguous storage**: Use flat arrays, `std::vector`, `Common::Stack`,
  or arena-backed storage over pointer-heavy node containers (`std::list`,
  `std::map`, `std::unordered_map` of heap-allocated nodes) on hot paths.
- **Pre-reserve when size is known or bounded**: Call `.reserve(...)` before
  filling vectors or stacks to avoid repeated reallocations and element moves.
- **Reuse warm buffers across passes**: For scratch containers used repeatedly
  across files, compilation stages, or LSP edits, keep the buffer and reset it
  with `Common::Utility::resetBuffer(...)` or
  `Common::Utility::resetHashTable(...)` instead of reallocating each pass.
  Always bound retained capacity (`trimExcess` + `maxRetainedCap`) so long-lived
  LSP sessions do not leak memory after a single huge file.
- **Avoid accidental copies**:
  - Pass read-only views as `std::string_view`, `std::span<const T>`, or
    `const T&`.
  - Use `const auto&` (or `auto&`) in range-based `for` loops unless elements
    are cheap trivially copyable scalars/handles.
  - Move owning values (`std::move`) into sinks and use `emplace_back` /
    `emplace` to construct in place.
  - Note: `.clang-tidy` treats `performance-unnecessary-copy-initialization`,
    `performance-unnecessary-value-param`, `performance-inefficient-vector-operation`,
    and `performance-for-range-copy` as errors.

## 2. Algorithmic Complexity & Scalability

- **Watch for hidden quadratic behavior**: Avoid repeated linear scans inside
  loops (`O(N^2)`), repeated string concatenation without reservation, or
  re-sorting/re-hashing unchanged data on every incremental update.
- **Design for large workspaces and incremental runs**:
  - Scale with the size of the *changed* unit (single file, edit delta, or
    affected dependency subgraph), not the entire repository.
  - Prefer indexed handles/IDs over owning strings or deep copies when linking
    AST, symbol, or diagnostic records.
- **Minimize synchronization contention**:
  - Keep critical sections short; avoid holding mutexes across I/O, parsing, or
    heap-heavy work.
  - Prefer per-thread / per-unit scratch buffers, immutable shared snapshots, or
    lock-free atomics (see `Common::Progress::ProgressTracker` for reference).

## 3. Zero-Cost Abstractions & Compiler Hygiene

- Mark small, pure helpers `constexpr` and `noexcept` where valid so the
  compiler can inline and optimize aggressively across Release LTO/IPO builds.
- Avoid `std::function` or virtual dispatch inside tight per-token / per-node
  inner loops; prefer templates, function pointers, or flat dispatch tables
  (such as `LoweringTable`).
- Guard debug-only invariants with `assert(...)` (stripped by `NDEBUG` in
  Release builds) rather than branching on hot paths for impossible states.

## 4. Verification

1. Build cleanly with warnings-as-errors enabled (`cmake --build .build`),
   ensuring no new conversion, shadowing, or unused-code warnings.
2. Check modified files against `.clang-tidy` performance checks when available.
3. Run the relevant test suite (`ctest` in `.build` when `JUG_BUILD_TESTS=ON`)
   and verify hot-path changes on realistic or large inputs (e.g., `test.jug` /
   `test5.jug`) when touching parser, VFS, or driver paths.
