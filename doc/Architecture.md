# Architecture

This document describes how the `src/slic3r-*` code base is organised: libraries, layers,
namespaces, the patterns used to connect them, and the rules that keep the dependency graph
acyclic. It complements `CodeStyle.md` (how code looks) and the per-library `README.md`
files (what one library is for). Agents and reviewers treat the **Rules** in each section
as hard requirements.

Contents

1. [Source tree](#1-source-tree)
2. [Layers: Domain, Biz, App](#2-layers-domain-biz-app)
3. [Library dependency graph](#3-library-dependency-graph)
4. [Namespaces and subsystems](#4-namespaces-and-subsystems)
5. [Patterns](#5-patterns)
6. [Threading model](#6-threading-model)
7. [The slicing backend: libslic3r](#7-the-slicing-backend-libslic3r)
8. [Known debt (do not add to it)](#8-known-debt-do-not-add-to-it)
9. [Decision guide](#9-decision-guide)
10. [Enforcement](#10-enforcement)

---

## 1. Source tree

Every `slic3r-*` library follows the layout required by `CodeStyle.md`:
`include/` (public headers), `src/` (sources and private headers), `test/` (Catch2 tests and
data), with the directory tree below each mirroring the namespace (`include/Slic3r/Biz/Preset/…`
↔ `Slic3r::Biz::Preset`).

| Library | Purpose | Layers it contains |
|---|---|---|
| `slic3r-base` | Foundation shared by everything: `Assert`, `Log`, `Time`, `Directories`, `Semver`, `Uuid`, `InvokeLaterBag`, `expected`. System-level deps only. | top-level `Slic3r::` |
| `slic3r-domain` | The domain data model: what is stored in 3MF, edited by interactors and consumed by the slicing backend. `Workbench`, `Project`, `Model*`, `Bed*`, `Config*`, `Preset`, `ElementRef`, `SelectionId`, the geometry types those entities are made of. | `Domain` |
| `slic3r-biz-algorithms` | Stateless geometry/mesh/config algorithms on domain data. | `Biz::Algorithms` |
| `slic3r-biz-cgal-algorithms` | Same, but CGAL-backed (isolated because of CGAL's compile cost and flags). | `Biz::Algorithms` |
| `slic3r-biz-parser` | Parsers (placeholder/config). | `Biz::Parser` |
| `slic3r-biz-crypto` | Hashing, signatures. | `Biz` |
| `slic3r-biz-lua` | Lua runtime binding for plugins. | `Biz::Lua` |
| `slic3r-biz-arrange` | Arrangement (libnest2d wrapper). | `Biz::Arrange` |
| `slic3r-gcode-reader`, `libpgcode` | G-code parsing and processing. | `Biz` |
| `slic3r-jthread` | `std::jthread` polyfill. | — |
| `slic3r-render` | Render hardware interface (RHI) and its OpenGL implementation. | `App::Render` |
| `slic3r-platform` | Cross-platform runtime contracts: main-thread dispatcher, job manager, listener utilities, render canvas/module abstractions, commands, key/mouse events. | `Biz::Platform`, `App::Platform` |
| `slic3r-shared` | The application proper, platform-agnostic: all interactors, presenters, imgui UI (`App::Yoga`), scene graph, plater, preview, dialogs. Largest library. | `Biz::*`, `App::*` |
| `libvgcode` | G-code preview viewer. | `App::libvgcode` |
| `slic3r-platform-wx` | wx implementation of the render canvas. | `App::Platform` |
| `slic3r-shared-wx` | wx-specific windows, dialogs, OS integration shared by apps. | `App::WX`, `Biz::WX` |
| `slic3r-app-desktop` | The desktop application: `DesktopApp`, `MainFrame`, composition root, OS-specific backends (3D mouse, secret store, single instance). | `App::Desktop` |
| `slic3r-app-cli` | Command-line application. | `App::CLI` |
| `slic3r-app-launcher` | Executable that starts CLI or desktop app. | — |
| `slic3r-test-utils` | Helpers shared by test executables. | `TestUtils` |
| `libslic3r` | **The slicing backend.** Takes the `Slic3r::Domain` model and produces G-code: `Print`, `PrintObject`, `Layer`, `Fill`, `Arachne`, `GCode`, `SLA`, 3MF/STEP format readers. Actively developed, long-lived, changed with extra care. See §7. | `Slic3r` (backend) |
| `src/slic3r` | **Dead.** Old GUI/utils tree, not referenced by any `CMakeLists.txt`. Do not touch. | — |

Directories without a `CMakeLists.txt` target (`slic3r-arrange`, `slic3r-arrange-wrapper`,
`libseqarrange`, `sandboxes`) are leftovers; do not add code to them.

---

## 2. Layers: Domain, Biz, App

The code follows a three-layer clean architecture. The layer of a file is given by its
namespace and path: `Slic3r::Domain::*`, `Slic3r::Biz::*`, `Slic3r::App::*`. Files directly in
`Slic3r::` (from `slic3r-base`) are below all layers.

```mermaid
graph RL
    App --> Biz --> Domain --> base[slic3r-base]
    App --> Domain
    Biz --> base
    App --> base
```

### Domain — the domain data model

What it is: the entities of the *domain data model*, meaning the data that flows through the
application's main pipeline:

```
3MF / presets  ──load──▶  Slic3r::Domain  ◀──edit──  Biz interactors
                                 │
                                 └──input──▶  slicing backend (libslic3r)  ──▶  G-code
```

`Workbench` (the root: open projects, presets, hardware configs), `Project`,
`Model`/`ModelObject`/`ModelVolume`/`ModelInstance`, beds, config boxes and packs, presets, the
ids that identify them (`SelectionId`, `ObjectID`, `ElementRef`) and the geometry types those
entities are built from.

What it is **not**: a home for every shared struct. A type that only carries information between
Biz and App (a job result, a progress report, a selection summary, a UI-oriented view of
presets) is a *helper data entity*. It is not loaded from 3MF and not consumed by the backend,
so it lives in the Biz subsystem that produces it (`Biz::PresetUpdater::PresetUpdaterProgress`,
`Biz::Scene::SelectionExtents`), or in App if only App uses it. Ask: *would this type have to
survive a save/load round trip or be understood by the slicer?* If not, it is not Domain.

Rules
- Data, invariants, simple queries, cheap derived values, (de)serialization support.
- No threads, no timers, no OS or toolkit types. Logging through `Slic3r/Log.hpp`
  (`SPDLOG_*`) is fine. No *new* file I/O: the existing exceptions (`ProjectDirectoryStorage`,
  the file existence checks in `Bed`) are tolerated, new I/O belongs to the Biz subsystem that
  owns the use case.
- Never includes `Slic3r/Biz/**`, `Slic3r/App/**` or `libslic3r/**`.
- Never holds pointers to interactors, listeners or presenters. If domain code must notify,
  it returns a change description that the Biz layer turns into listener calls.
- Changes to persisted shapes (3MF, preset JSON, app config, undo snapshots) need a migration
  plan and explicit approval.

### Biz — use cases (business logic)

What it is: everything the application *does* with the model, independent of how it is shown.
Interactors, their listener interfaces, jobs, import/export, networking, slicing orchestration,
preset evaluation. Cross-platform by construction; the CLI links the same code as the desktop
app.

Rules
- May depend on `Domain`, `Biz`, `slic3r-base`, `Biz::Platform` contracts.
- Never includes `Slic3r/App/**` — no rendering, scene, imgui, dialog or toolkit types.
  If a use case needs user interaction (confirm dialog, file picker), declare an interface in
  Biz (`IPresetDialogManager`, `IMessageDialogProvider`, …) and let App implement it.
- Threads, main-thread dispatch and OS secrets go through a `Biz::Platform` abstraction
  (`IMainThreadDispatcher`, `JobManager`, `ISecretStore`, …) so they can be replaced in tests.
  Cross-platform third-party APIs (boost filesystem, curl, fmt, TBB) are used directly: we
  target desktop OSes and treat them as the platform interface. If a target without them
  appears, they get a `Biz::Platform` interface then, not pre-emptively.
- Biz is the only layer that drives the slicing backend (`Biz::Slicing::SlicingInteractor`,
  `BackgroundProcess`). Other Biz subsystems that need backend types (`SLAResult`,
  `TriangleMeshSlicer`, …) include them directly; keep such includes in `.cpp` files or in the
  subsystem that owns the use, so that App never needs `libslic3r/` (see §7).

### App — application and presentation

What it is: presenters, scene graph, imgui widgets (`App::Yoga`), gizmos, dialogs, navigation,
app config, notifications, and the platform contracts for rendering/input (`App::Platform`).
Still platform-agnostic inside `slic3r-shared`; the toolkit-specific part lives in the
`*-wx` and `*-desktop` libraries.

Rules
- May depend on everything below.
- Presentation code observes interactors through listeners and calls them to perform actions;
  it never mutates domain objects directly when an interactor method exists.
- wxWidgets/GTK/Win32/Cocoa code only in `slic3r-platform-wx`, `slic3r-shared-wx`,
  `slic3r-app-desktop`, `slic3r-app-launcher`. Inside `slic3r-shared`, OS features are reached
  through `App::Platform` / `Biz::Platform` interfaces implemented in those libraries.
- Composition (constructing interactors, presenters, wiring listeners) happens at the
  application root (`DesktopApp`, CLI entry), not inside library classes.

### Cross-cutting: `slic3r-base` and `slic3r-platform`

`slic3r-base` is below the layers and must stay tiny: no `Domain`, `Biz` or `App` includes,
system-level dependencies only. `slic3r-platform` spans two layers deliberately: its
`Biz::Platform` part is the contract Biz code programs against, its `App::Platform` part the
contract for rendering hosts. Implementations live in `slic3r-platform-wx`/`-sdl` and the apps.

### Dependency inversion in practice

When a lower layer appears to need a higher one, pick one of these, in order of preference:

1. **Return data, don't call.** Make the lower-layer function return a result/change set that
   the caller acts on.
2. **Listener interface.** Declare `IXxxListener` next to the publisher (lower layer), publish
   with `WithListeners`, implement it in the higher layer. Used everywhere; 33+ listener
   interfaces exist.
3. **Provider/handler interface.** Declare `IXxxProvider`/`IXxxHandler` in the lower layer,
   inject the implementation through the constructor (`IPresetNameProvider`,
   `IThumbnailImageGenerator`, `IFileExplorerHandler`).
4. **Move the code down.** If the thing you need is really domain or biz level, it is in the
   wrong place; propose moving it (separate task).

Never: `#include` upward, forward-declare an upper-layer class and store a pointer to it, or
use a global/singleton to reach the upper layer.

---

## 3. Library dependency graph

Derived from `target_link_libraries` (PUBLIC/PRIVATE, slic3r targets only). Arrows point at
the dependency. This is the allowed direction; adding an edge that is not implied by this graph
needs approval and must not create a cycle.

```mermaid
graph RL
    base[slic3r-base]
    domain[slic3r-domain] --> base
    bizalg[slic3r-biz-algorithms] --> domain
    bizcgal[slic3r-biz-cgal-algorithms] --> bizalg
    bizparser[slic3r-biz-parser] --> domain
    bizcrypto[slic3r-biz-crypto] --> bizalg
    gcreader[slic3r-gcode-reader] --> domain
    pgcode[libpgcode] --> gcreader
    jthread[slic3r-jthread]
    libslic3r --> bizcgal
    libslic3r --> bizparser
    libslic3r --> pgcode
    libslic3r --> jthread
    bizarr[slic3r-biz-arrange] --> libslic3r
    render[slic3r-render] --> bizalg
    platform[slic3r-platform] --> render
    platform --> jthread
    shared[slic3r-shared] --> platform
    shared --> libslic3r
    shared --> bizarr
    shared --> bizcrypto
    shared --> bizlua[slic3r-biz-lua]
    shared -. cycle, see §8 .-> vgcode[libvgcode]
    vgcode --> shared
    platformwx[slic3r-platform-wx] --> shared
    sharedwx[slic3r-shared-wx] --> platformwx
    appcli[slic3r-app-cli] --> shared
    appdesktop[slic3r-app-desktop] --> sharedwx
    launcher[slic3r-app-launcher] --> appcli
    launcher --> appdesktop
    style shared fill:#f93,stroke:#862
    style libslic3r fill:#9cf,stroke:#368
```

Rules
- Lower libraries never link higher ones. `slic3r-domain` links only `slic3r-base` and
  third-party geometry libs; `slic3r-shared` never links `*-wx` or `*-desktop`.
- `PRIVATE` by default for new third-party deps; `PUBLIC` only when the dependency appears in
  the library's public headers.
- A new library needs: a reason it cannot live in an existing one, a `README.md` with purpose
  and expected dependencies, the standard `include/src/test` layout, a `<lib>-tests` target.

---

## 4. Namespaces and subsystems

### Convention

```
Slic3r::<Layer>::<Subsystem>          ↔   include/Slic3r/<Layer>/<Subsystem>/
                                          src/Slic3r/<Layer>/<Subsystem>/
                                          test/Slic3r/<Layer>/<Subsystem>/
```

A **subsystem** is a small, cohesive system with a name that appears in all layers it spans.
Example `PresetUpdater`:

| Layer | Directory | Contents |
|---|---|---|
| Biz | `Biz/PresetUpdater/` | `PresetUpdaterInteractor`, `PresetUpdaterJob`, `IPresetUpdaterResultListener`, value types (`…Progress`, `…Reason`, `…Warning`) |
| App | `App/PresetUpdater/` | `PresetUpdaterController`, `PresetUpdaterDialog`, notifications, rows |
| tests | `test/Slic3r/Biz/PresetUpdater/`, `test/Slic3r/App/PresetUpdater/` | `…Tests.cpp` |

Other subsystems to use as templates: `UserAccount`, `Slicing`, `Scene` (Biz + App),
`ResultExport`, `PhysicalPrinter`, `FileDownloader`, `MatDb`.

Files directly in `Biz/` or `App/` (no subsystem directory) are either project-wide
(`ProjectInteractor`, `AppServices`) or historical. New code goes into a subsystem directory;
create one when you add the second related file.

### Naming inside a subsystem

| Suffix | Meaning | Layer |
|---|---|---|
| `…Interactor` | Stateful use-case object; owns per-project state; publishes listeners | Biz (`AppConfigInteractor` is the App-level exception) |
| `I…Listener` | Pure interface of `on_…` callbacks, all with default no-op bodies unless mandatory | declared next to its publisher |
| `I…Provider`, `I…Handler`, `I…Generator` | Inverted dependency: something the layer needs but cannot implement | lower layer declares, higher implements |
| `…ProjectContext`, `…ConfigContainerContext` | Plain struct of per-project / per-config-container state owned by one interactor or presenter | same as owner |
| `…Presenter` | Maps interactor state into a scene/UI representation; listens to interactors | App |
| `…Controller` | Drives a UI flow or device (dialog sequencing, 3D mouse) | App |
| `…Job` | Unit of background work for `JobManager` | Biz |
| `…Manager`, `…Registry`, `…Store`, `…Cache` | Owns a collection of resources; avoid for new code unless it really is a container | any |
| `…Helper`, `…Utils` | Free functions; keep them in a namespace, not a class | any |
| `…Scope` | RAII guard (`ListenerScope`, test scopes) | any |

Rules
- One public class per header, named after the file.
- Subsystem dependencies form a DAG. Two subsystems that need each other's events talk through
  listener interfaces, never through mutual includes of concrete classes.
- A type used by several Biz subsystems goes to `Domain` only if it is part of the domain data
  model (§2). Otherwise it stays with the subsystem that produces it, and the others include it
  from there; a cycle between subsystems is a sign the type belongs to a third, lower subsystem.
- Nested namespaces are written `namespace Slic3r::Biz::Preset {`. `Details`/`Impl` namespaces
  hold private helpers only in `.cpp` files or private headers under `src/`.

---

## 5. Patterns

### Interactor

A Biz class that owns the state of one use case, exposes operations, and notifies listeners.
It receives its collaborators by reference in the constructor and never looks them up globally.

```c++
class ArrangeInteractor : public WithListeners<IArrangeEventsListener>
{
public:
    ArrangeInteractor(Scene::SceneInteractor& scene, Domain::Workbench& workbench);
    void arrange(Domain::SelectionId project_id, const ArrangeSettings& settings);
    // ...
};
```

Rules
- Constructor takes the *narrowest* dependency that works: prefer `SceneInteractor&` over
  `ProjectInteractor&`, and a provider interface over a concrete class when only one capability
  is needed.
- State is keyed by `Domain::SelectionId` (project, config container) in a `…Context` struct.
- Mutations go through the interactor; it updates the domain, then invokes listeners once the
  state is consistent. Use `InvokeLaterBag` to batch notifications across a compound operation,
  but only if needed, e.g. the domain state is not consistent yet, so the app layer needs to be
  notified once the change to domain is complete.
- Interactors are not copyable; the composition root owns them (`DesktopApp` owns
  `ProjectInteractor`, which owns the per-project interactors).

### Listener

Publishers derive from `WithListeners<IA, IB, …>` (many listeners per interface) or
`WithListener<IA, …>` (exactly one). Subscribers register with `add_listener<IA>(this)` and
must unregister before destruction; prefer the RAII `ListenerScope` member:

```c++
class MyPresenter : public Biz::Preset::IPresetChangedListener
{
    Biz::ListenerScope<Biz::Preset::IPresetChangedListener, Biz::Preset::PresetInteractor, MyPresenter>
        m_preset_listener{m_preset_interactor, *this};
};
```

Rules
- Declare the interface in the publisher's layer and directory
  (`Biz/Preset/IPresetChangedListener.hpp`).
- Methods are `virtual void on_<event>(…)`, carry ids (`SelectionId`) and *descriptions* of
  the change, never UI types. Give non-mandatory methods empty default bodies so that adding an
  event does not break implementers.
- Listeners are invoked on the main thread, after the publisher's state is consistent, and must
  not re-enter the publisher's mutating API from inside the callback.
- Changing an existing listener method's signature touches every implementer: it needs approval.
  Adding a new method with a default body does not break anyone and is the preferred evolution.

### Presenter

An App class that owns the visual representation of interactor state. `PlaterScenePresenter`
and `PreviewScenePresenter` (via `ScenePresenterBase`) own one `Scene` per project and keep it
in sync by implementing `Biz` listener interfaces. Presenters take interactors by reference and
expose `I…Provider` interfaces (`ISceneProvider`) to the rest of App.

Rules
- Presenters never store business state that an interactor should own.
- A presenter reacts to events; it does not poll the model each frame.
- Render/imgui-specific helpers (`…RenderHelper`, `…Updater`, node components, visitors) are
  how presenters extend `Scene` — not by adding members to `Scene`.

### Platform services and globals

`App::AppServices` and `Biz::Platform::PlatformServices` are the only service locators. They
exist for genuinely process-wide objects (dialog manager, notification center, app config,
theme). Do not add new entries without approval, and never use them from `Biz` interactors or
`Domain` code; pass dependencies explicitly instead.

### Assertions and errors

`ASSERT`/`ASSERT_VAL`/`PANIC` (from `Slic3r/Assert.hpp`) enforce invariants in release;
`DEBUG_ASSERT` is the debug-only `assert`. Recoverable failures use `tl::expected`
(`Slic3r/expected.hpp`) or exceptions at API boundaries, not boolean returns plus logging.

---

## 6. Threading model

- All interactor and presenter APIs are **main-thread only**, as are all listener callbacks.
- Background work is a `Biz::Platform::JobManager::Job`: it runs on a worker thread, reports
  progress through `ProgressTracker`, supports cancellation, and delivers `on_result` /
  `on_exception` back on the main thread through `IMainThreadDispatcher`.
- Code that must hop to the main thread calls `dispatch_on_main_thread`; it never touches
  `wx` or imgui from a worker.
- Tests use `StdMainThreadDispatcher` and the `JobManagerScope` / `ScopedThreadDispatcher`
  test utilities to run jobs deterministically.

---

## 7. The slicing backend: libslic3r

`src/libslic3r` is the slicing backend. It takes the `Slic3r::Domain` model (what was loaded
from 3MF and edited through the interactors) together with the evaluated configuration and
turns it into G-code: `Print`/`PrintObject`/`Layer`/`LayerRegion`, perimeters and `Arachne`,
`Fill`, supports and `BranchingTree`, `SLA`, `GCode` generation and post-processing, plus the
3MF/STEP/STL format readers and writers. Its headers use the `libslic3r/` include prefix and
the top-level `Slic3r::` namespace, and its tests live in `tests/` (`fff_print`, `sla_print`).

It is the oldest, most battle-tested code in the tree. Change only if needed and take extra care.

Position in the layer model: the backend sits beside Biz. It depends on `slic3r-domain`,
`slic3r-biz-algorithms`/`-cgal-algorithms`, `slic3r-biz-parser`, `libpgcode` and third-party
geometry libraries. It is used by Biz (`Biz::Slicing`, `Biz::Format`, `Biz::ResultExport`) and
never by Domain. It must never depend on `slic3r-shared`, `slic3r-platform` or any App code.

Rules
- **Output stability.** A change must not alter the generated G-code for existing projects
  unless that is the explicit goal. Say in the plan which print paths are affected and run the
  `tests/` suites (`ctest --test-dir <build> -R 'fff_print|sla_print'`).
- **Locality.** Keep diffs inside the step or feature you are changing. The backend is organised
  by print steps (`PrintSteps.hpp`); do not cross step boundaries without reason.
- **Data in, data out.** The backend reads Domain and config, writes results (`SLAResult`,
  `SlicingStatus`, G-code, thumbnails). It does not call interactors, show UI, or touch
  application state; cancellation and progress go through its existing callbacks
  (`CanceledException`, status callbacks).
- `Slic3r::Domain` never includes `libslic3r/`. If the backend needs a new input, the type is
  added to Domain and the backend consumes it, not the other way round.
- `Slic3r::App` should not include `libslic3r/` directly; reach the backend through a Biz
  subsystem that owns the use case.
- The backend's historic style is not a template for new code; new code there still follows
  `CodeStyle.md` while matching local conventions in the file it touches.
- `src/slic3r/` (old GUI, `Config/`, `Utils/`) is **not** the backend and is not built. Do not
  edit, include or revive it; if something in it is needed, port it into the proper layer as a
  separate task.

---

## 8. Known debt (do not add to it)

Measured on 2026-10-23. Each item is tracked in `tools/check_layers_baseline.txt` where the
checker can see it. Fixing any of these is a separate, approved task; the rule for everyone
else is simply *do not add another instance*.

| Debt | Where | Count |
|---|---|---|
| Biz includes App | `Biz/Utils/MeshRaycaster`, `Biz/Emboss/{TextLines,SurfaceDrag,TextPresetManager}`, `Biz/Preset/ValueMapBuilder` in `slic3r-shared`; `Biz/WX/{FontManager,FontUtils,SecretStore,SingleInstanceChecker}` in `slic3r-shared-wx` | 12 files, 24 includes |
| Library cycle | `libvgcode` ↔ `slic3r-shared` link each other | 1 |
| README/CMake mismatch | `slic3r-platform-wx` links `slic3r-shared` although its README promises `slic3r-platform` only | 1 |
| Oversized core classes | `PresetInteractor` (1k header / 4k source lines), `ProjectInteractor`, `SceneInteractor` | 3 |

---

## 9. Decision guide

**Is it part of the domain data model?** It is stored in 3MF or presets, edited by interactors,
or consumed by the slicing backend (a bed, a model volume, a preset, a config value) → `Domain`.
Data that only moves between Biz and App (a result, a progress report, a view model) → the Biz
subsystem that produces it.

**Does it turn the model into toolpaths or G-code?** → the slicing backend (`libslic3r`),
following §7.

**Is it an operation on data with no external effects?** Pure function of its inputs, no
listeners, no state → `Biz::Algorithms` (or the subsystem's own `…Utils` if it is specific).

**Is it a use case?** It changes application state, may take time, may need to notify others
→ a Biz interactor (new one in its own subsystem, or an existing one if it is clearly that
interactor's responsibility and the owner agrees).

**Does it decide how something looks or responds to input?** → App presenter / controller /
widget. If it needs a native window, file dialog or OS API → `App::WX` / `App::Desktop`
behind an `App::Platform` or `Biz::Platform` interface.

**Does it need something from a higher layer?** → stop; apply §2 *Dependency inversion*.

**Does it need something from `ProjectInteractor`/`PresetInteractor`/`SceneInteractor`?** →
take the interactor as a constructor dependency and read `CoreInteractors.md` before adding
anything to them.

---

## 10. Enforcement

- `python3 tools/check_layers.py` scans every `slic3r-*` library (plus `libvgcode`,
  `libpgcode`) and reports include-level violations of the layer rules (Domain→Biz/App,
  Biz→App, Domain→backend, wx outside wx libs, base→layers). It fails on anything not listed
  in `tools/check_layers_baseline.txt`. Run it before every commit; CI is expected to run it too.
- CMake is the authority for library-level dependencies; a change to `target_link_libraries`
  is reviewed against §3.
- Review checklist for any PR touching `src/slic3r-*`: layer of each new file is right; no new
  upward include; listeners used instead of back-references; new public API has `@brief`;
  tests added next to the subsystem; core classes untouched or change approved.
