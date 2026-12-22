# PrusaSlicer releases file

This directory contains:
- [JSON schema](prusaslicer-releases.schema.json) of the releases file.
- [Example](prusaslicer-releases.example.json) of the releases file.

## Purpose

The application downloads the file periodically and shows a notification when
it lists a version higher than the running one. The notification only opens a
web page: the download page for a full release, the GitHub releases page for a
prerelease. The application never downloads an installer.

The file is maintained by hand and published at
`https://slicer-assets.prusa3d.com/app/prusaslicer-releases.json`.
The address can be overridden with the `PRUSA_APP_VERSION_URL` environment
variable for testing.

## Maintaining the file

- List the versions that are currently offered, usually the latest full
  release and the latest prerelease. The order does not matter: the
  application takes the highest full release and the highest prerelease.
- A full release newer than the running application is announced first. The
  prerelease is announced once that release is installed or skipped by the
  user, and only when it is higher than the listed full release.
- "Skip this version" is remembered separately for full releases and for
  prereleases, so skipping one never hides the other.
- Write the version exactly as the application reports it, for example
  `3.0.0` or `3.0.0-alpha13`. A version with a prerelease part (`-alpha13`,
  `-beta1`, `-rc2`) is a prerelease.
- Versions that are not higher than the running application are ignored, so
  old entries do no harm and may be removed at any time.
- Keep the file under 16 kB. A bigger file is not read.

## Compatibility rules

Every released application keeps reading this file, so the format may only
grow:

- `releases` and `version` keep their meaning forever.
- New fields may be added anywhere. The application ignores fields it does not
  know.
- An entry the application cannot read (no `version`, invalid version, not an
  object) is skipped, the other entries are still used.
- A file that is not valid JSON, or has no `releases` list, produces no
  notification and no error for the user.
