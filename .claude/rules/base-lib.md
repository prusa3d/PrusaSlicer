---
paths:
  - "src/slic3r-base/**"
  - "src/slic3r-platform/**"
---

# slic3r-base and slic3r-platform — foundation

- `slic3r-base` is below every layer: no `Slic3r/Domain|Biz|App` includes, system-level
  third-party deps only (spdlog, boost headers, libassert, tl::expected). If it needs more than
  that it does not belong here; put it in `slic3r-shared` or a `slic3r-biz-*` lib.
- `slic3r-platform` defines **contracts** (`IMainThreadDispatcher`, `JobManager`,
  `AbstractRenderCanvas`, `AbstractRenderModule`, listener utilities). Implementations live in
  `slic3r-platform-wx`/`-sdl` and the apps. Do not add toolkit code here.
- Fail-fast policy is part of the contract: `ASSERT`/`ASSERT_VAL`/`PANIC` fire in release.
  Never weaken them or add "graceful" fallbacks around them.
- Comments describe the contract only. Never mention which consumer (tool, app, feature,
  language server, preset tooling, …) relies on a function.
- Every public header is documented with Doxygen `@brief`; these headers are read by everyone.
- Changes here rebuild the whole tree. Keep diffs minimal and avoid touching widely included
  headers for cosmetic reasons.
