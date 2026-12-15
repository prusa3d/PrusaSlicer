---
paths:
  - "src/libslic3r/**"
  - "src/slic3r/**"
  - "tests/**"
---

# Slicing backend (libslic3r)

`src/libslic3r` turns the `Slic3r::Domain` model into G-code. It is actively developed and it is
the oldest, most battle-tested code in the tree, so changes are made with extra care.
Read `doc/Architecture.md` §3.2 first.

The public headers of libslic3r are its public contract: whatever they expose is what
the rest of the code can depend on. The goal is to keep that surface minimal, with as
few public headers as possible, each exposing as little as possible.

- Do not add a public header, or add declarations or includes to an existing one, when
  the thing can stay internal (a `.cpp` or a private header).
- Treat every edit to a public header as a contract change: make it deliberately, keep
  it small, and call it out explicitly instead of burying it in a larger diff.
- When touching libslic3r, look for chances to move things out of the public headers.
- **Output stability first.** Do not change generated G-code for existing projects unless that
is the task. Name the affected print steps in your plan.
- **Data in, data out.** Read Domain and config, produce results. Never call interactors, show
  UI, or depend on `slic3r-shared`, `slic3r-platform` or App code. Progress and cancellation use
  the existing callback mechanisms.
- New inputs are added to `Slic3r::Domain` and consumed here, never defined here and imported by
  Domain.
- Performance matters: the backend runs on large models and uses TBB parallelism. Do not add
  per-layer allocations, locks or logging in hot loops without measuring.
- Tests live in `tests/` (`fff_print`, `sla_print`, `libslic3r`). Run the relevant suite and
  report the summary line:
  `ctest --test-dir cmake-build-claude -R 'fff_print|sla_print' --output-on-failure`.
- `src/slic3r/**` is the dead old GUI tree, not the backend: do not edit, include or build it.
