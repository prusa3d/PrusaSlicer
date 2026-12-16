---
paths:
  - "src/slic3r-app-yoga/**"
  - "src/slic3r-shared/**/Slic3r/App/**"
---

# Yoga UI

## `Slic3r::App::Yoga` is a framework

- Only reusable building blocks. App-specific widgets go to `Slic3r::App` in `slic3r-shared`.
- A block may contain other blocks. The test is reuse: `LayoutButton` (icon and/or text, as
  almost every button) is Yoga; `MaterialSettingsButton` (one use case) is not.

## Building UI

- Compose Yoga items. Outside Yoga override `render` only when composition cannot do the job.
- Create children with `parent->emplace_back<T>(...)`: the parent owns, you keep the raw pointer.
- New UI does not call `ImGui::` directly.
- Name items with `set_object_name()`: UI tests find them by name.
- Request a re-render with `set_style_dirty()`.
- `flex_shrink` defaults to 1: siblings of a `flex_grow` item need `set_flex_shrink(0)`.
- Sizes in relative units, preferably Figma pixels (`_fpx`): ratios survive a font size change.
- One place switching between contents: `StackLayout`, not toggling item visibility.
- Popups:
  - ImGui context popup: `ContextPopup` (e.g. `Menu`).
  - Stays open and can be interacted with: `Popup`.
  - Can be moved, resized or has a title bar: `Dialog`.

## Dynamic content

- `ObservableList` + `ListView` when items are added, changed or removed during the app's
  lifetime, or need searching, filtering, sorting or transforming (`ObservableListSearcher`,
  `ObservableListSortFilter`, `ObservableListTransformer`).
- A simple update method when items are built once and never change.

## Colors and icons

- Every color is named in `AbstractTheme` and defined in `Theme`. The ImGui style is injected
  from our theme; render code asks the theme for colors, never the ImGui style.
- Static icons are served by `Render::Icon` and named by how they look, not their use:
  `Icon::Plus`, not `Icon::AddNewObject`.
- Static icons have a transparent background and white foreground. White is recolored to
  `Color::Text` for light and dark mode, in both wxWidgets and Yoga.
- Render any icon (static) or image (dynamic) with `Yoga::Icon`.

## Callbacks

- Callbacks live in a nested `Callbacks` struct returned by the class getter
  (`Popup::callbacks()`, `Item::item_callbacks()`).
- They are for code outside Yoga. A class never consumes its own callbacks; it uses private
  virtual `…_internal` methods.
