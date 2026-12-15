# PrusaSlicer (private) — guide for AI agents and new contributors

This file is the entry point. It is intentionally short; the details live in `doc/`.
Path-scoped rules for specific parts of the tree are in `.claude/rules/` and are loaded
automatically when you touch matching files.

## Read first

| Document | When |
|---|---|
| `doc/Architecture.md` | **Before any change under `src/slic3r-*` or `src/libslic3r`.** Layers (Domain → Biz → App), the slicing backend, cross-platform runtime, dependency inversion and rules, subsystems and naming. |
| `doc/CoreInteractors.md` | Before touching `ProjectInteractor`, `PresetInteractor`, `SceneInteractor`, `App::Scene::Scene` or anything that depends on them. |
| `doc/CodeStyle.md` | Always. C++20 subset, naming, directory layout, Doxygen. |
| `doc/Build.md` | Building deps and the app. |
| `src/<lib>/README.md` | Per-library purpose and expected dependencies (base, shared, platform, platform-wx, render). |

## Non-negotiable rules

1. **Layer direction is `App → Biz → Domain`** (and anything → `slic3r-base`). Never the other
   way. If a lower layer needs something from a higher one, invert the dependency: declare a
   listener/provider interface in the lower layer and implement it in the higher one.
2. **No new cycles** between libraries, namespaces or subsystems. If the obvious implementation
   needs one, stop and propose an alternative.
3. **`Slic3r::Domain` is the domain data model**, not a bag of shared types. It holds the
   entities that are loaded from and saved to 3MF, edited by the Biz layer, and handed to the
   slicing backend. Data, invariants, simple queries, serialization support only: no new file
   I/O, no threads, no platform, no UI, no `libslic3r/` includes. A helper struct that merely
   travels between Biz and App belongs to the Biz subsystem that produces it.
4. **Toolkit and OS code stays at the edge.** wxWidgets, GTK, Win32, Cocoa only in
   `slic3r-platform-wx`, `slic3r-shared-wx`, `slic3r-app-desktop`, `slic3r-app-launcher`.
   `slic3r-shared` and everything below it is platform-agnostic.
5. **Core classes are extended by composition, not by growth.** `ProjectInteractor`,
   `PresetInteractor`, `SceneInteractor` and `Scene` get no new members or public methods
   without explicit approval. New code depends on them; they never depend on new code.
6. **Do not soften fail-fast behaviour.** `ASSERT`/`ASSERT_VAL`/`PANIC` fire in release on
   purpose. Never downgrade them to `DEBUG_ASSERT`, a log line or a silent return as a side
   effect of another task.
7. **No drive-by refactors.** No file moves, renames, style-only edits, include reshuffles or
   "while I was here" cleanups unless that *is* the task.
8. **`src/libslic3r` is the slicing backend, handle it with extra care.** It turns the
   `Slic3r::Domain` model into G-code, is actively developed, and has the longest history in the
   tree. Changes there must be local, and must not alter output
   for existing projects unless that is the task. It depends on Domain and Biz algorithms,
   never on `slic3r-shared` or App. `src/slic3r` (old GUI tree) is not compiled and must not be
   touched.
9. **Comments describe the contract, not the consumer.** Low-level code (`slic3r-base`,
   `slic3r-domain`, `slic3r-shared`) must never mention which tool, app or feature uses it.

## How work is done here (change control)

This repository is developed under tight review. For anything beyond a one-line fix:

1. **Locate.** Identify the owning subsystem (namespace + library). Read its public headers,
   its existing tests and the `README.md` of the library before proposing anything.
2. **Plan, then wait.** Write a short plan before editing: files touched, the layer each change
   lives in, new or changed public interfaces, new listener interfaces, tests to add.
   Wait for approval whenever the plan contains any of:
   - a new library, namespace or subsystem directory,
   - a new public method, member or listener on a core class (see `doc/CoreInteractors.md`),
   - a new `target_link_libraries` edge or a new third-party dependency,
   - a changed signature of an existing listener interface,
   - a `Slic3r::Domain` change that affects persisted data (3MF, presets, app config, undo),
   - any rule above that you think must be bent.
3. **Implement minimally.** Prefer a new small class in the right subsystem over growing an
   existing one. Public headers get a Doxygen `@brief`. Match the surrounding code; do not
   reformat it.
4. **Verify.** Build the affected libraries and run their `<lib>-tests` targets, then run
   `python3 tools/check_layers.py`. Report actual output. Never state that tests pass without
   having run them; if you could not run them, say so.
5. **Report.** What changed per layer, what was deliberately left out and why, and every place
   a rule was bent (with the reason).

### What review checks

For any PR touching `src/slic3r-*` or `src/libslic3r`:

- every new file is in the right layer and subsystem directory (`doc/Architecture.md` §3, §7);
- no new upward include, no new library cycle (`tools/check_layers.py` passes);
- dependencies are inverted through providers or listeners, not back-references (§5);
- new public API has a Doxygen `@brief`;
- tests sit next to the subsystem and were run, with the summary line in the PR;
- core classes are untouched, or the change was approved (`doc/CoreInteractors.md`);
- `// TRN` comments sit directly above every new translated format string.

## Build and test

Dependencies are prebuilt in `deps/build/destdir/usr/local` (see `doc/Build.md` if not).
The agent build directory is `cmake-build-claude` (Ninja, Debug). Configure it with tests on:

```bash
cmake -S . -B cmake-build-claude -G Ninja -DCMAKE_BUILD_TYPE=Debug \
      -DSLIC3R_BUILD_TESTS=ON \
      -DCMAKE_PREFIX_PATH="$PWD/deps/build/destdir/usr/local"

# Build one library and its tests (fast) instead of the whole app.
cmake --build cmake-build-claude --target slic3r-shared-tests

# Run one test binary, optionally filtered by Catch2 tag or name.
ctest --test-dir cmake-build-claude -R slic3r-shared --output-on-failure
cmake-build-claude/src/slic3r-shared/slic3r-shared-tests "[preset]"

# Layer/dependency rules (fails on violations not in tools/check_layers_baseline.txt).
python3 tools/check_layers.py
```

Tests are Catch2 v3. Every library has `test/` mirroring `include/`; test files are named
`<Subject>Tests.cpp` and tagged with the subsystem (`"[preset]"`, `"[arrange]"`, ...).
Debug builds exclude `[timeout]`-tagged tests by default.

## Where does new code go?

| You are adding | Namespace | Library |
|---|---|---|
| An entity of the domain data model: stored in 3MF, edited by interactors, or consumed by the slicing backend | `Slic3r::Domain` | `slic3r-domain` |
| A helper data type exchanged between Biz and App (results, progress, view state) that is not part of 3MF or slicing input | `Slic3r::Biz::<Subsystem>` next to its interactor | `slic3r-shared` |
| A pure algorithm on domain data (no state, no listeners) | `Slic3r::Biz::Algorithms` | `slic3r-biz-algorithms` (or `-cgal-`) |
| A use case: stateful operation, orchestration, listeners | `Slic3r::Biz::<Subsystem>` | `slic3r-shared` |
| Slicing, toolpath generation, G-code export | `Slic3r` (backend) | `libslic3r` |
| An abstraction of something the OS/runtime provides | `Slic3r::Biz::Platform` / `Slic3r::App::Platform` | `slic3r-platform` |
| Presentation logic, scene nodes, dialogs (toolkit-free) | `Slic3r::App::<Subsystem>` | `slic3r-shared` |
| A reusable imgui widget | `Slic3r::App::Yoga` | `slic3r-app-yoga` |
| wxWidgets windows, native dialogs, OS integration | `Slic3r::App::WX` / `Slic3r::App::Desktop` | `slic3r-shared-wx` / `slic3r-app-desktop` |
| CLI commands | `Slic3r::App::CLI` | `slic3r-app-cli` |
| Logging, assertions, time, paths, tiny utilities with no deps | `Slic3r` (top level) | `slic3r-base` |

The file path mirrors the namespace: `Slic3r::Biz::Preset::Foo` lives in
`include/Slic3r/Biz/Preset/Foo.hpp`, `src/Slic3r/Biz/Preset/Foo.cpp`,
`test/Slic3r/Biz/Preset/FooTests.cpp`.

## Commits

- Commit only when asked, and only changes that were built and tested. Never fold unrelated
  work into the same commit.
- Message style: `PD-<ticket>: Imperative summary` when a ticket exists, otherwise a short
  imperative sentence. Explain *why* in the body when it is not obvious.
- No AI attribution trailers (`Co-Authored-By` or similar).
