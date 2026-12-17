# Working with the core interactors and the Scene

Four classes sit at the centre of the application and almost everything depends on them:

| Class | Layer / header | Size (2026-10) | Role |
|---|---|---|---|
| `Biz::ProjectInteractor` | `Slic3r/Biz/ProjectInteractor.hpp` | 770 h / 1500 cpp lines | Root interactor: owns the list of projects, the selected project/config container, and **all other interactors** (`PresetInteractor`, `SceneInteractor`, `SlicingInteractor`, `ArrangeInteractor`, …). Wires their listeners in its constructor. |
| `Biz::Preset::PresetInteractor` | `Slic3r/Biz/Preset/PresetInteractor.hpp` | 1050 h / 4100 cpp lines | Preset selection, evaluation, overrides and persistence per config container; publishes `IPresetChangedListener`, `ISlicingInputChangedListener`, `IMacroOverridesChangedListener`. |
| `Biz::Scene::SceneInteractor` | `Slic3r/Biz/Scene/SceneInteractor.hpp` | 740 h lines | Logical scene: object/bed selection, transforms, bed tracking, virtual beds; publishes `Biz::Scene::ISceneChangedListener`, `ISceneSelectionChangedListener`. Knows nothing about rendering. |
| `App::Scene::Scene` | `Slic3r/App/Scene/Scene.hpp` | — | Scene graph: nodes, camera, lights, picking, render passes. Knows nothing about the domain model. |

Because they are hubs, every added member, method or include on them has a large blast radius:
longer compile times for the whole app, more coupling, and a bigger surface to keep consistent.
The goal is therefore that **they stop growing**. New behaviour lives *around* them.

## The one rule

> New code depends on the core interactor. The core interactor never depends on new code.

Concretely: your class receives `Biz::ProjectInteractor&` (or, better, the narrowest child
such as `Biz::Preset::PresetInteractor&`) in its constructor, registers itself as a listener,
and calls the interactor's existing API. The interactor does not get a pointer to your class, a
member of your type, a forward declaration of it, or a method that exists only for you.

## How to extend without growing them

Pick the first option that works.

### 1. Read through existing accessors

Most questions are answerable from the existing `const` API: `project_interactor.workbench()`,
`preset_interactor.selected_config_container_context()`, `scene_interactor.object_selection(id)`
etc. Browse the header and the `@name` groups before assuming something is missing.

### 2. React through an existing listener interface

Implement the relevant `I…Listener`, register with `ListenerScope`. There are 33+ listener
interfaces; the ones published by the core classes are listed at the top of each header in the
`WithListeners<…>` base list.

### 3. Add a new small interactor

A new use case gets its own `XxxInteractor` in its own subsystem directory
(`Biz/Xxx/XxxInteractor.hpp`). It takes the core interactors by reference, owns its own
`…Context` per project if needed, and publishes its own listener interface. Construct and wire
it in the composition root (`DesktopApp`, CLI setup) next to the other interactors.

Only when other *Biz* code must reach it through `ProjectInteractor` is it added as a member
there, and that is an approved change (it was done for `PrintModeInteractor`; it is the
exception, not the pattern).

### 4. Add a new listener interface (approval required, usually granted)

If the interactor already does the thing but does not announce it, add a new
`I…Listener` file next to it, add it to the `WithListeners<…>` list, and add exactly one
`invoke_listeners<…>` call at the point where the state is consistent. No other changes to the
class. Explain in the plan which existing method emits the event and why no existing listener
covers it.

### 5. Add a provider interface instead of a back-reference

If an interactor needs a capability that only App can supply (ask the user, open a file,
generate a thumbnail), declare `I…Provider`/`I…Handler` in Biz and pass it into the
constructor, like `IThumbnailImageGenerator` or `IPresetDialogManager`. Never store a
`Presenter*`, `Dialog*` or `Scene*` in Biz.

### 6. Add a public method or member (approval required, rarely granted)

Acceptable only when the operation genuinely belongs to the invariant the interactor protects
(for example a new kind of selection change in `SceneInteractor`). The plan must show why
options 1–5 do not work. Private helpers that only shorten an existing public method are fine
but go into the `.cpp` as free functions in an anonymous namespace when they do not need
member access.

## Per-class notes

### ProjectInteractor

- It is the composition root *for Biz*. Listener wiring between interactors lives in its
  constructor; keep new wiring there (or in the app root), not scattered in other classes.
- Accessors return child interactors by reference (`preset_interactor()`,
  `scene_interactor()`); pass *those* on, not the whole `ProjectInteractor`, when a class needs
  only one of them.
- It implements many listener interfaces itself (`ISlicingInputChangedListener`,
  `IUserAccountListener`, …). Before adding another one ask whether a child interactor is the
  right listener instead.

### PresetInteractor

- State is nested: `ProjectContext` per project → `ConfigContainerContext` per config
  container. Add fields to these structs only for state the preset system itself owns.
- Mutating entry points batch notifications through an `InvokeLaterBag`; a new mutation must
  follow the same pattern (collect, then invoke once) rather than invoking listeners inline.
- Loading/saving is delegated to `Biz::Preset::IO::*` (`PresetLoader`, `PresetSaver`, …).
  New file-format work goes there, not into the interactor.
- Anything that changes which presets are selected or how values are evaluated has
  observable effects on slicing; it needs a test in `test/Slic3r/Biz/Preset/`.

### SceneInteractor

- It is the *logical* scene. "Where is the selected object" is here; "what colour is its
  outline" is not. If your change mentions pixels, colours, nodes or the camera, it belongs in
  an App presenter.
- Selection, transformation and bed tracking are tightly coupled through `BedTrackingChanges`;
  changes to any of the three must keep listener payloads complete, because presenters rebuild
  nodes from them.
- Transient previews (e.g. `VirtualBedPreview`) live in the context but are never serialized
  or undone; mark new transient state the same way in a comment.

### App::Scene::Scene

- Domain-free by design. It must not include `Slic3r/Domain/Model*`, `Project`, `Workbench`,
  `Preset` or `Biz::Scene::SceneInteractor`.
- Extension points, in order of preference: node components (`IRenderNodeComponent`,
  `IRaycastNodeComponent`, `IImguiRenderNodeComponent`), node tags, `NodeVisitor`s,
  `ISceneRenderCustomizer`, and the `…RenderHelper`/`…Updater` classes owned by presenters.
- The mapping model → nodes is a presenter responsibility (`PlaterScenePresenter`,
  `PreviewScenePresenter`, `BedNodeBuilder`). Do not teach `Scene` or `Node` about model ids
  beyond the generic tags that already exist.

## Checklist: changes that need explicit approval

- Any new public method, member, constructor parameter or base class on the four classes.
- Any new include in their headers.
- Any change to an existing listener method signature.
- Adding a new entry to `AppServices` / `PlatformServices`.
- New fields in `*ProjectContext` / `*ConfigContainerContext` that are persisted or undone.
- Any change to the listener wiring in `ProjectInteractor`'s constructor.

## Minimal example: a new feature across layers

Goal: show a warning badge in the sidebar when the selected preset is a vendor preset that has
a newer version available.

```
include/Slic3r/Biz/PresetFreshness/
    IPresetFreshnessListener.hpp      // on_preset_freshness_changed(project_id, container_id, Freshness)
    PresetFreshnessInteractor.hpp     // ctor(PresetInteractor&, PresetUpdaterInteractor&)
                                      // implements IPresetChangedListener, IPresetUpdaterResultListener
include/Slic3r/App/PresetFreshness/
    PresetFreshnessBadge.hpp          // Yoga widget; ctor(PresetFreshnessInteractor&); ListenerScope member
test/Slic3r/Biz/PresetFreshness/
    PresetFreshnessInteractorTests.cpp
```

Nothing in `PresetInteractor` or `PresetUpdaterInteractor` changes. The new interactor is
constructed in `DesktopApp` after `ProjectInteractor`, and the badge is created by the sidebar
code that already receives the interactors it needs.
