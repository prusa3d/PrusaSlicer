# Architecture

This document describes how our code (located in the `src/*`) is organised: libraries, layers,
namespaces, the patterns used to connect them, and the rules that keep the dependency graph
acyclic. It complements `CodeStyle.md` (how code looks) and the per-library `README.md`
files (what one library is for). Agents and reviewers treat the **Rules** in each section
as hard requirements.

## 1. Source tree

PrusaSlicer is split into a set of static libraries. Cyclic dependencies among libraries are forbidden. 
See [CodeStyle](CodeStyle.md)'s _Directory structure and files_.

## 2. Backend vs frontend

Historically, at the top-level we split application into two parts:

- (slicing) backend: component that takes data model of 3MF and slices it into GCode.
- frontend: the rest of the application like UI and 3D scene editor.

## 3. Layers: Domain, Biz, App

The whole app (across multiple libraries) is split into three layers:

- `Domain`: data model entities used between backend and frontend, or outside our app (e.g. 3MF),
- `Biz`: business logic (use cases) without UI, so it can be used in CLI as well as in GUI app,
- `App`: application and presentation: implements UI and 3D scene editor

The allowed dependency direction is `Domain` <-- `Biz` <-- `App` (transitively, i.e. `Domain` <-- `App` is allowed). 
The opposite dependency would form a cycle and is forbidden. If needed, use _dependency inversion_ pattern (see below).

The layer of a file is given by its namespace and path: `Slic3r::Domain::*`, `Slic3r::Biz::*`, `Slic3r::App::*`. 
Files directly in `Slic3r::` (from `slic3r-base`) are below all layers.

### 3.1 Domain

Bottom layer, it is **domain data model**, `Workbench` is root object, that holds whole data model across multiple projects 
(3MF files), along with global data like loaded presets.

Used only for *important* entities that are used across frontend and backend, or come from outside the application: 
3MF and preset yaml files, or external systems such as the material database or Prusa Connect.
It is *not* general place to put all data model entities. The test is: would this type have to survive a round trip 
through 3MF or another external system, or be understood by the slicing backend? If not, it is not `Domain`. A 
result, a progress report or a view of presets that only travels between `Biz` and `App` is defined in the `Biz` 
subsystem that produces it. A type shared by two subsystems goes to the lower one or to a new small subsystem 
below both, not here (see §6, rule 5).

Do not include any use case logic here, this is plain data model layer. Helpers are allowed only if they have no 
external dependency beyond `slic3r-base` (logging via `Slic3r/Log.hpp` is fine). Do not add new file I/O here; the 
few existing cases (`ProjectDirectoryStorage`, `Bed` file checks) are tolerated, new I/O belongs to `Biz`.

Do not reference any upper layers.

### 3.2 Biz

Middle layer, it is headless (no GUI/TUI, no 3D rendering) business logic aka use cases (a.k.a. Interactors), operating on data model 
from `Domain` layer, providing listener interfaces to be implemented in `App` layer.

It is a cross-platform implementation; OS-specific parts are reached through `slic3r-platform` interfaces.

It implements core interactors:
- ProjectInteractor: 
  - top-level entry point providing project-specific operations
  - wires core interactors
  - contains all other interactors (we will move from this pattern in future to separate the component container)
- SceneInteractor:
  - operates on 3D scene data (transforms, adding objects and volumes from meshes, mesh operations)
- PresetInteractor:
  - manipulates print configuration of selected config-container and/or object.
- SlicingInteractor:
  - entry point to slicing backend

These core interactors grow only when a change belongs to their core responsibility; that should be as rare as 
reasonably possible. Everything else takes the interactor it needs as a constructor dependency and lives next to it 
as a small interactor or listener. See [CoreInteractors](CoreInteractors.md) for the extension options and when a 
change to the core needs approval.

The slicing backend (`libslic3r` library) is considered as internal part of the `Biz` layer. For historical reasons it 
lives directly in the `Slic3r` namespace (it predates the layer split and is the oldest code in the tree), so the 
"layer is given by namespace" rule above does not apply to it: treat `libslic3r` as `Biz`. The `App` layer should 
prefer `SlicingInteractor` (and other components of the `Biz` layer) over accessing `libslic3r` directly; some App code 
still includes it, do not add new such includes without a reason.

### 3.3 App

Top layer, it implements user interface, 3D rendering and input handling, i.e. the application logic. The core of `App` 
layer is located in `slic3r-shared` library. `slic3r-shared` never talks to the OS directly. It has no dependency on 
wxWidgets or any other OS-specific API; the only platform-level code it uses is the C++ standard library and libraries 
we treat as cross-platform (boost, including `boost::filesystem`, curl, fmt, TBB). Everything else that depends on the 
OS or the UI toolkit, such as native dialogs, file explorer, secrets or the render canvas, is reached through an 
interface declared in `slic3r-platform` (preferred) or in `slic3r-shared` itself, and implemented in 
`slic3r-platform-wx` or `slic3r-shared-wx`.

The top-level modules on this layer are:
- `slic3r-app-launcher` the top-most small shell, reads command line arguments and decides which of the following 
   modules to run
- `slic3r-app-cli` a CLI interface to manipulate and slice 3MF files, etc.
- `slic3r-app-desktop` a wxWidgets based desktop application. It can use wxWidgets directly, but it shouldn't contain 
   much of the app logic, as this would be tied to the desktop app. In the future we may introduce support for other 
   platforms like Emscripten or Mobile OSes.

The top-level modules are also the composition root: `DesktopApp` and `CLIRuntime` construct the `ProjectInteractor`, 
the presenters and the platform implementations, and wire them together. Library classes never construct or look up 
each other; they receive their dependencies in the constructor.


## 4. Cross-platform approach
 
To support cross-platform development, a few libraries together form a platform-agnostic runtime:

- `slic3r-platform`: Core of the runtime, 
  - it provides core services for the `Biz` layer like:
    - `IMainThreadDispatcher`: enqueues a function to be called on main thread. 
    - `JobManager`: parallel job execution,
    - `IRenderRequestHandler`: a notification back to app layer that something changed and rendering may be needed.
    All platform services, these and more, are reachable through the `Biz::Platform::PlatformServices` singleton (service locator).
    `PlatformServices` is the one global `Biz` and `App` code may use to reach the runtime; `App::AppServices` is its 
    `App`-level counterpart and is never used from `Biz` or `Domain`. Both exist for process-wide objects only; prefer 
    passing a dependency in the constructor, and do not add new entries without approval.
  - and also provides application building blocks (for `App` layer) like:
    - `AbstractRenderCanvas`: a component that provides rendering context, process input events, and hosts
       an implementation of `AbstractRenderModule`, passing input events to it and letting it render its stuff.
    - `AbstractRenderModule`: represents a full-screen module, that is implemented as inherited child class.
    - Interfaces for OS specific actions like `IFileExplorerHandler`
- `slic3r-platform-wx`: Provides wxWidgets specific implementations
- `slic3r-render`: Provides abstract _Render Hardware Interface_ (aka RHI) and its OpenGL implementation to facilitate 
  3D rendering. We may later add or switch to a Vulkan/Metal implementation. 
- `slic3r-app-yoga` (namespace `App::Yoga`): our cross-platform UI widget set, rendered with ImGui and laid out by the 
  Yoga layout engine. Application UI is built from these widgets, not from toolkit-specific ones.
- `slic3r-base`: Provides lowest layer small OS-agnostic helpers for diagnostic log messages (`Slic3r/Log.hpp`) and 
  assertions (`Slic3r/Assert.hpp`). It just wraps the libassert and spdlog libraries, using their original APIs like 
  `ASSERT` and `SPDLOG_INFO` macros. When switching to a platform where these libs cannot be used (like Emscripten), 
  we will provide an implementation of these APIs for that platform.

Threading model: all interactor, presenter and listener APIs are main-thread only. Background work is a 
`JobManager::Job` running on a worker thread; its result is delivered back on the main thread through 
`IMainThreadDispatcher`, which is also the only way for any code to hop to the main thread.

## 5. Dependency inversion

A lower layer sometimes needs something from a higher one, typically `Biz` needing a confirmation dialog or a file 
picker from `App`. Including the upper layer is forbidden (it creates a cycle), so the dependency is turned around. 
Pick the first option that fits:

1. **Return data, don't call.** Let the lower-layer function return a result and let the caller act on it. 
   Cheapest option, no interfaces at all. `Domain` never notifies anyone; it is mutated by `Biz`, and the interactor 
   that mutated it announces the change.
2. **Provider / handler interface.** Use it when the lower layer needs one specific capability and an answer: 
   a dialog result, a file path, a secret. The lower layer declares `IXxxProvider` or `IXxxHandler` 
   (e.g. `Biz::IMessageDialogProvider`), takes it as a constructor argument and never knows who implements it. 
   There is exactly one implementation at a time, passed in at the composition root.
3. **Listener interface.** Use it when the lower layer only announces that something happened and several parts 
   of the application may want to react. The publisher declares `IXxxListener` next to itself, derives from 
   `WithListeners<IXxxListener, ...>` and invokes the listeners once its state is consistent. Subscribers implement 
   the interface and hold a `ListenerScope` member, which unsubscribes automatically. Listener methods have an 
   empty default body, so adding an event does not break existing implementers.
4. **Move the code down.** If the thing you need is really domain or business level, it is in the wrong layer. 
   Propose moving it as a separate task instead of inverting anything.

Never: `#include` a header of an upper layer, forward-declare an upper-layer class and store a pointer to it, or use 
a singleton or global to reach an upper-layer object.

## 6. Dependency rules

The dependency graph is not enumerated here; CMake is the authority. New dependencies are judged by these rules:

1. **Acyclic rule.** Dependencies form a DAG at every level: between libraries, between layers, between 
   subsystems. A cycle is forbidden. The one that exists is recorded as debt and must not be copied. If the obvious 
   implementation needs a cycle, apply dependency inversion (§5) instead.
2. **Layer rule.** A file may include files of its own layer and of lower layers only 
   (`Domain` <-- `Biz` <-- `App`), plus `slic3r-base`. A library's layer is the highest layer it contains, and a 
   library may link only libraries of the same or a lower layer.
3. **Platform rule.** OS- and toolkit-specific code lives only in libraries whose name carries the toolkit 
   (`-wx`, `-desktop`, `-launcher`). Every other library is platform-agnostic: it reaches the OS through 
   `slic3r-platform` interfaces and may use only the C++ standard library and third-party libraries we treat as 
   cross-platform (boost, curl, fmt, TBB).
4. **Backend rule.** `libslic3r` depends on `Domain` and on the `slic3r-biz-*` algorithm libraries, never on 
   `slic3r-shared`, `slic3r-platform` or `App`. The frontend reaches it through `Biz` (see §3.2).
5. **Shared type rule.** When two subsystems need the same type, the type moves to the one the other already 
   depends on. If neither depends on the other, it gets a new, smaller subsystem that both can depend on. 
   `Domain` is not the place for it, unless it passes the domain data model test (§3.1).
6. **Third-party rule.** A new third-party library is an architectural decision, not a convenience; propose it 
   first. Link it `PRIVATE` unless it appears in the library's public headers.

Enforcement: `tools/check_layers.py` checks rules 1 to 4 at include level against a baseline of known exceptions; 
new `target_link_libraries` edges are reviewed against rules 1 to 6.

## 7. Subsystems and naming

A **subsystem** is a small, cohesive part of one layer with its own directory: namespace `Slic3r::<Layer>::<Subsystem>` 
maps to `include/Slic3r/<Layer>/<Subsystem>/`, `src/Slic3r/<Layer>/<Subsystem>/` and 
`test/Slic3r/<Layer>/<Subsystem>/`. A feature usually spans two subsystems of the same name, e.g. `Biz/PresetUpdater/` 
(interactor, job, listener interfaces, result types) and `App/PresetUpdater/` (controller, dialog, notifications). 
New code goes into a subsystem directory; create one as soon as a second related file appears. Files directly in 
`Biz/` or `App/` are either project-wide (`ProjectInteractor`, `AppServices`) or historical.

Class name suffixes tell the reader the role and the layer:

| Suffix | Role | Layer |
|---|---|---|
| `…Interactor` | Stateful use case; owns the state of one feature, publishes listeners | `Biz` |
| `I…Listener` | Interface of `on_…` callbacks with empty default bodies; declared next to its publisher | publisher's layer |
| `I…Provider`, `I…Handler` | Inverted dependency: a capability the layer needs but cannot implement (§5) | declared below, implemented above |
| `…Presenter` | Turns interactor state into a scene or UI representation; listens to interactors | `App` |
| `…Controller` | Drives a UI flow or a device (dialog sequence, 3D mouse) | `App` |
| `…Manager` | Owns and hands out a set of resources or components (textures, geometries, gizmos) | any |
| `…Job` | Unit of background work for `JobManager` | `Biz` |
| `…Scope` | RAII guard (`ListenerScope`, test scopes) | any |

`…Helper` and `…Utils` are free functions in a namespace, not classes.

