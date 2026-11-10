---
paths:
  - "src/slic3r-shared/include/Slic3r/Biz/ProjectInteractor.hpp"
  - "src/slic3r-shared/src/Slic3r/Biz/ProjectInteractor.cpp"
  - "src/slic3r-shared/include/Slic3r/Biz/Preset/PresetInteractor*.hpp"
  - "src/slic3r-shared/src/Slic3r/Biz/Preset/PresetInteractor*.cpp"
  - "src/slic3r-shared/include/Slic3r/Biz/Scene/SceneInteractor*.hpp"
  - "src/slic3r-shared/src/Slic3r/Biz/Scene/SceneInteractor*.cpp"
  - "src/slic3r-shared/include/Slic3r/App/Scene/Scene.hpp"
  - "src/slic3r-shared/src/Slic3r/App/Scene/Scene.cpp"
  - "src/slic3r-shared/include/Slic3r/App/Scene/Node.hpp"
  - "src/slic3r-shared/src/Slic3r/App/Scene/Node.cpp"
---

# STOP: core class

You are about to edit `ProjectInteractor`, `PresetInteractor`, `SceneInteractor`, `Scene` or
`Node`. These are extension-by-composition only. Read `doc/CoreInteractors.md` before
continuing.

Before making any edit here, state in your plan which of these applies and get approval:

1. Bug fix inside an existing method, behaviour-preserving otherwise. (Allowed; still mention it.)
2. New listener interface + a single `invoke_listeners` call. (Needs approval, usually fine.)
3. New public method, member, constructor parameter, base class, or header include.
   (Needs approval; first show why a new small interactor, an existing accessor, a listener,
   or a provider interface cannot do the job.)
4. Change of an existing listener method signature. (Needs approval; list every implementer.)
5. Change to the listener wiring in `ProjectInteractor`'s constructor. (Needs approval.)

Never:
- store a pointer/reference to a presenter, dialog, scene or any App type in an interactor;
- add model/preset/project knowledge to `Scene` or `Node`;
- invoke listeners before the interactor's state is consistent, or inline inside a batch that
  already uses `InvokeLaterBag`;
- add a `Slic3r/App/` include to these headers.

Any change here needs a test in `src/slic3r-shared/test/Slic3r/Biz/…` or `…/App/Scene/…`
and a run of `slic3r-shared-tests` with the result reported verbatim.
