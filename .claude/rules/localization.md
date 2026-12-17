---
paths:
  - "src/slic3r-domain/**"
  - "src/slic3r-platform/**"
  - "src/slic3r-shared/**"
  - "src/slic3r-shared-wx/**"
  - "src/slic3r-app-*/**"
  - "src/libslic3r/**"
  - "resources/localization/**"
---

# Localization: `_u8L` and `// TRN`

User-visible strings are marked for gettext and translated at run time. `xgettext` (CMake target
`gettext_make_pot`, see `cmake/modules/Localization.cmake`) extracts them from the files listed
in `resources/localization/list.txt`, together with source comments that start with `TRN`
(`--add-comments=TRN`). Translators see only what that extraction produces.

- **Layers: Domain and the backend mark, Biz translates, App displays.**
  - `Slic3r::Domain` is not localized. It has no locale, no translation call and no I18N include.
    The config definitions (`ConfigDefs*.cpp`) wrap labels and tooltips in a file-local
    `L(...)` that returns its argument unchanged; it exists only so `xgettext` extracts the text.
    Never add `_u8L`, `Biz::_u8` or `Slic3r/Biz/I18N/I18N.hpp` to Domain.
  - `libslic3r` marks the same way. It translates through the callback that
    `SlicingInteractor` installs (`I18N_libslic3r::set_translate_callback(Biz::_u8)`), never
    through a locale of its own.
  - `Slic3r::Biz` owns the runtime: `Biz::_u8` / `_u8L` / `_ctx_u8L` / `_L_PLURAL_u8` in
    `Slic3r/Biz/I18N/I18N.hpp`, backed by boost::locale and the UI locale set by the App.
  - `Slic3r::App` translates marked Domain strings at display time, e.g.
    `Biz::_u8(def.label)`, `Biz::_u8(def.tooltip)`. Store the English source string in data
    structures; translate when it reaches a widget, never earlier, so caches and comparisons do
    not depend on the current locale.
- **Mark every user-visible English string** with the helper the surrounding file already uses:
  `Biz::_u8L` (mark and translate, `std::string`), `Biz::L` / `Biz::L_CONTEXT` (mark only, for
  text translated later), `Biz::_ctx_u8L`, `Biz::_L_PLURAL_u8`; in wx code `App::WX::_L`,
  `_CTX`, `_L_PLURAL`. Log messages, G-code, config keys, file names and identifiers are not
  translated.
- **`// TRN` placement is exact.** The comment goes on the line *directly above* the line that
  holds the `_u8L(...)` call with its string literal. Nothing in between: no blank line and no
  other code line, not even a lone `fmt::format(`. Otherwise `xgettext` drops the comment
  silently and the translator never sees it. Keep `_u8L(` and its literal on one line so that
  line is the one below the comment.

  ```cpp
  // TRN {} is the print host name, e.g. "OctoPrint".
  fmt::format(fmt::runtime(_u8L("Connection to {} works correctly.")), result.host_name)
  ```

  Wrong, the comment is lost:

  ```cpp
  // TRN {} is the print host name, e.g. "OctoPrint".
  fmt::format(
      fmt::runtime(_u8L("Connection to {} works correctly.")), result.host_name)
  ```

  A longer comment continues on the following `//` lines; the block still ends directly above
  the call.
- **Write a `// TRN` comment whenever the string alone does not tell a translator how it is
  used.** Always for format strings: say what each `{}`, `{0}`, `%1%` is, with an example value.
  Also for short labels, buttons, menu items, tooltips, and for fragments shown next to other
  strings. Say where the text appears first, then describe the arguments. Start the comment with
  `// TRN ` (one space, no colon).
- **Format strings:** `fmt::format(fmt::runtime(_u8L("...")), args...)`; a translated string is
  not a compile-time format. With two or more arguments use numbered placeholders (`{0}`, `{1}`)
  so translators can reorder them. Never build a sentence by concatenating translated fragments.
- **Plurals:** `_L_PLURAL_u8("{} unknown version", "{} unknown versions", n)`, never
  `n == 1 ? _u8L(...) : _u8L(...)`.
- The argument of a marking helper is a string literal. Do not pass variables or concatenations,
  and do not translate an already translated string.
- A new `.cpp`/`.hpp` that contains marked strings must be added to
  `resources/localization/list.txt`, otherwise its strings are never extracted.
- Do not reword existing English source strings as a side effect of another change; every
  change invalidates all translations of that string. Never edit `.po`, `.pot` or `.mo` files by
  hand.
