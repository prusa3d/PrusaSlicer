---
paths:
  - "**/CMakeLists.txt"
  - "cmake/**"
  - "deps/**"
---

# CMake and dependencies

- A new `target_link_libraries` edge between slic3r libraries must follow the graph in
  `doc/Architecture.md` §3: lower never links higher, no cycles. Any new edge needs approval.
- `PRIVATE` by default; `PUBLIC` only when the dependency is visible in the library's public
  headers.
- New third-party dependencies (in `deps/` or `bundled_deps/`) are an architectural decision:
  propose, do not add.
- Source lists are explicit. When you add a `.cpp`/`.hpp`/test file, add it to the matching
  list in the library's `CMakeLists.txt` (sources and `<lib>-tests`).
- A new library requires: `README.md` (purpose + expected dependencies), `include/src/test`
  layout, `<lib>-tests` target, `add_target_to_doxygen(<lib>)`, and an entry in
  `doc/Architecture.md` §1 and §3.
- Do not change `CMAKE_BUILD_TYPE`, generator or ASAN options in shared presets; use your own
  build directory (`cmake-build-claude`).
