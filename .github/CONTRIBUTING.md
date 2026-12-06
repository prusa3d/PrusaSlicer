Did you encounter an issue with using PrusaSlicer? Fear not! This guide will help you to write a good bug report in just a few, simple steps.

There is a good chance that the issue, you have encountered, is already reported. Please check the [list of reported issues](https://github.com/prusa3d/PrusaSlicer/issues) before creating a new issue report. If you find an existing issue report, feel free to add further information to that report.

If possible, please include the following information when [reporting an issue](https://github.com/prusa3d/PrusaSlicer/issues/new):
* PrusaSlicer version (See the about dialog for the version number. If running from git, please include the git commit ID from `git rev-parse HEAD` also.)
* Operating system type + version
* Steps to reproduce the issue, including:
    * Command line parameters used, if any
    * PrusaSlicer configuration file (Use ``Export Config...`` from the ``File`` menu - please don't export a bundle)
    * Expected result
    * Actual result
    * Any error messages
* If the issue is related to G-code generation, please include the following:
    * STL, OBJ or AMF input file (please make sure the input file is not broken, e.g. non-manifold, before reporting a bug)
    * a screenshot of the G-code layer with the issue (e.g. using [Pronterface](https://github.com/kliment/Printrun))

Please make sure only to include one issue per report. If you encounter multiple, unrelated issues, please report them as such.

Simon Tatham has written an excellent on article on [How to Report Bugs Effectively](http://www.chiark.greenend.org.uk/~sgtatham/bugs.html) which is well worth reading, although it is not specific to PrusaSlicer.


## Pull request titles and version numbers (Filament Edition)

Pull requests are squash-merged, so a pull request's title becomes its commit on `master`, and the titles merged since the last release decide the next version number. Titles follow [Conventional Commits](https://www.conventionalcommits.org/):

    type(scope): Subject

* `type` is one of:
    * `feat`: something a user can newly do, or that now works differently
    * `fix`: something that didn't work as intended
    * `perf`, `refactor`, `docs`, `test`, `build`, `ci`, `chore`, `revert`
* `scope` is optional: the area in lowercase, such as `printer-sync`, `filamentdb`, `calibration`, `gui` or `macos`.
* `Subject` says what the change does, in the imperative, without a period at the end.
* `!` before the colon marks a breaking change: `feat(presets)!: Store filament presets per nozzle`.

The **PR title** check fails on a title that doesn't fit.

The Filament Edition number (`1.17.6` in `PrusaSlicer-2.9.7-Filament-Edition-1.17.6`) follows [Semantic Versioning](https://semver.org/), whatever PrusaSlicer release it is based on. A release takes the largest step that any pull request merged since the last release asks for:

| Merged since the last release | Step | From 1.17.6 |
|---|---|---|
| A breaking change (`!`): projects, presets or settings from the last release no longer work as they did unless the user acts | major | 2.0.0 |
| A `feat`, which includes porting a new PrusaSlicer release (`feat(upstream): Port PrusaSlicer 2.9.8`) | minor | 1.18.0 |
| Only `fix`, `perf` and the other types | patch | 1.17.7 |

Changes of the types `docs`, `test`, `build`, `ci` and `chore` alone don't need a release.

The pull request that sets the number changes only `version.inc` and is titled `chore(release): Bump version to Filament-Edition-X.Y.Z`. The release is tagged `vX.Y.Z-filament-edition` on its merge commit.
