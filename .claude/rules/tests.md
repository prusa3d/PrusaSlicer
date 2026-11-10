---
paths:
  - "src/*/test/**"
  - "tests/**"
---

# Tests

- Framework: Catch2 v3 (`#include <catch2/catch_test_macros.hpp>`); one test executable per
  library (`<lib>-tests`), sources listed explicitly in the library's `CMakeLists.txt`. New test
  files must be added there or they silently do not run.
- Location mirrors the code: `<lib>/test/Slic3r/<Layer>/<Subsystem>/<Subject>Tests.cpp`.
  Test data goes under `<lib>/test/data/<subsystem>/`.
- Tag every `TEST_CASE` with the subsystem in lower-case (`"[preset]"`, `"[preset_updater]"`,
  `"[arrange]"`), add `[timeout]` for slow tests (excluded by default in Debug builds).
- Use the existing scopes instead of hand-rolled setup: `JobManagerScope`,
  `ScopedThreadDispatcher`, `AppInstanceMessageHandlerScope`, `TestTempDir`, `TestData`
  (in `slic3r-shared/test/Slic3r/TestUtils/`) and `slic3r-test-utils`.
- Interactor tests construct the real interactor with test implementations of its provider
  interfaces (see `PresetInteractorTests.cpp`). Do not mock the domain model.
- Never weaken an assertion, delete a failing test or add `[.]`/skip tags to make a build green.
  Report the failure instead.
- `tests/` (top-level) holds the slicing backend suites (`fff_print`, `sla_print`, `libslic3r`);
  backend changes are tested there, `slic3r-*` library code is tested in the library's `test/`.
- Run with `ctest --test-dir cmake-build-claude -R <lib> --output-on-failure` or the test
  binary directly with a tag filter. Paste the actual summary line in your report.
