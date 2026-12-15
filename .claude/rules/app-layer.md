---
paths:
  - "src/**/Slic3r/App/**"
---

# Slic3r::App — application / presentation layer

Read `doc/Architecture.md` §3.3, §4 and §5 first.

- May include Domain, Biz and App. Inside `slic3r-shared`, `slic3r-platform` and
  `slic3r-render` it must stay toolkit-free: **no `wx/**`, GTK, Win32 or Cocoa**. Those belong
  to `slic3r-platform-wx`, `slic3r-shared-wx`, `slic3r-app-desktop`, `slic3r-app-launcher`
  behind an `App::Platform`/`Biz::Platform` interface.
- Presentation reacts to interactor events (listeners) and performs actions by calling
  interactor methods. It never mutates `Domain` objects directly when an interactor API exists,
  and never duplicates business state that an interactor owns.
- Presenters, controllers and widgets take interactors by reference in the constructor and hold
  a `ListenerScope` member for each subscription. No lookups through globals except the
  documented `AppServices` entries.
- `App::Scene::Scene` and `Node` stay domain-free. Extend via node components, tags, visitors,
  `ISceneRenderCustomizer`, or presenter-owned helpers; never by adding model knowledge to them.
- UI built with imgui goes through `App::Yoga` widgets, which live in their own library
  `slic3r-app-yoga`; follow an existing widget as template and add a
  `src/slic3r-app-yoga/test/Slic3r/App/Yoga/<Widget>Tests.cpp` (target `slic3r-app-yoga-tests`)
  for layout/behaviour logic.
- Composition (constructing interactors and presenters, wiring) happens in `DesktopApp` /
  CLI setup, not inside library classes.
- Localised strings use the existing `_L`/`_u8L` style helpers of the surrounding file; never
  hard-code user-visible English in a new string literal without them. `// TRN` comments for
  translators go exactly one line above the call (see `.claude/rules/localization.md`).
