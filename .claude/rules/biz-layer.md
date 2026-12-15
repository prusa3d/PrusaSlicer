---
paths:
  - "src/slic3r-biz-*/**"
  - "src/**/Slic3r/Biz/**"
---

# Slic3r::Biz — use-case layer

Cross-platform business logic. Read `doc/Architecture.md` §3.2, §5 and §7 first.

- Allowed includes: `Slic3r/Domain/**`, `Slic3r/Biz/**`, top-level `Slic3r/*.hpp`,
  `libslic3r/**` (the slicing backend, see below), and cross-platform third-party APIs such as
  boost (filesystem included), curl, fmt, TBB. **Forbidden:** `Slic3r/App/**` (no scene,
  render, imgui, dialog, Yoga), `wx/**`, GTK/Win32/Cocoa.
- Need user interaction or an OS facility? Declare an `I…Provider`/`I…Handler` interface here and
  take it in the constructor; App implements it. Never reach for `AppServices` from Biz.
- Threads only through `Biz::Platform::JobManager::Job`; main-thread hops through
  `IMainThreadDispatcher`. Listener callbacks always run on the main thread.
- New use case = new `XxxInteractor` in its own subsystem directory `Biz/Xxx/`, with its own
  `I…Listener` next to it, constructed at the composition root. Do not grow an existing
  interactor; see `doc/CoreInteractors.md`.
- Publish with `WithListeners<…>`; subscribe with `ListenerScope`. Add events by adding a
  method with an empty default body, never by changing an existing signature without approval.
- `libslic3r/` is the slicing backend and Biz is its client. Include it where the use case
  needs it, preferably from `.cpp` files or the owning subsystem's headers, so App never has to.
- Result/progress/view types that only travel between Biz and App are defined here next to the
  interactor, not in `Slic3r::Domain` (see `doc/Architecture.md` §3.1).
- State keyed by `Domain::SelectionId` goes into a `…Context` struct owned by the interactor.
- Tests live in `<lib>/test/Slic3r/Biz/<Subsystem>/<Subject>Tests.cpp`, tagged
  `"[<subsystem>]"`. Interactor changes without tests are incomplete.
