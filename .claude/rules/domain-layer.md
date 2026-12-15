---
paths:
  - "src/slic3r-domain/**"
  - "src/**/Slic3r/Domain/**"
---

# Slic3r::Domain — the domain data model

You are editing the lowest application layer. Read `doc/Architecture.md` §3.1 and §6 first.

- Membership test: is this entity stored in 3MF or presets, edited by interactors, or consumed
  by the slicing backend? If not, it is a helper data type and belongs to the Biz subsystem
  that produces it (or to App), not here.
- Only data, invariants, simple queries, cheap derived values and (de)serialization support.
- Allowed includes: `Slic3r/Domain/**`, top-level `Slic3r/*.hpp` from `slic3r-base`, STL,
  Eigen/boost geometry helpers already used here. **Forbidden:** `Slic3r/Biz/**`,
  `Slic3r/App/**`, `libslic3r/**`, `wx/**`, threads, OS or toolkit types.
- Logging is allowed through `Slic3r/Log.hpp` from `slic3r-base` (`SPDLOG_INFO`,
  `SPDLOG_ERROR`, …); no other logging facility.
- File I/O: a few existing classes do it (`ProjectDirectoryStorage`, the file existence checks
  in `Bed`). They are tolerated as is, but new I/O does not go into Domain. Put it in the Biz
  subsystem that owns the use case and keep Domain to (de)serialization of in-memory data.
- No pointers to interactors, listeners or presenters. If something must be announced, return a
  change description and let Biz publish it.
- Being used by several subsystems does not make a type Domain; passing the membership test
  above does. The backend consumes Domain, never the reverse: a new slicing input is added
  here and read by `libslic3r`, not imported from it.
- Changing a persisted shape (3MF, preset YAML, app config, undo snapshot, cereal archive)
  requires a migration plan and explicit approval before editing.
- Keep classes `final` unless designed for inheritance; prefer value semantics; mark queries
  `const`.
- Comments describe the data contract only. Never name the tool, feature or app that uses it.
- Tests: `src/slic3r-domain/test/Slic3r/Domain/<Subject>Tests.cpp`, target `slic3r-domain-tests`.
- Domain is not localized. User-visible text (config labels, tooltips) is only *marked* with the
  file-local `L(...)` for `xgettext`; translation happens in Biz and display in App. Never add
  `_u8L`, `Biz::_u8` or an I18N include here (see `.claude/rules/localization.md`).
