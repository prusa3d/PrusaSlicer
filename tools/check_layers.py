#!/usr/bin/env python3
"""Check include-level layering rules of the slic3r-* libraries.

Rules (see doc/Architecture.md):

  L1  Slic3r::Domain code must not include Slic3r/Biz/** or Slic3r/App/**.
  L2  Slic3r::Biz code must not include Slic3r/App/**.
  L3  Slic3r::Domain code must not include slicing-backend libslic3r/** headers
      (the backend consumes Domain, never the reverse).
  L4  wxWidgets headers are allowed only in the toolkit libraries
      (slic3r-platform-wx, slic3r-shared-wx, slic3r-app-desktop, slic3r-app-launcher).
  L5  slic3r-base must not include Slic3r/Domain|Biz|App.

Known pre-existing violations are listed in tools/check_layers_baseline.txt. The check fails
only on violations that are not in the baseline, so the baseline can only shrink. After
deliberately fixing some, run with --update-baseline.

Usage:
  python3 tools/check_layers.py                 # check the whole tree against the baseline
  python3 tools/check_layers.py path/to/file..  # check only the given files (e.g. from a hook)
  python3 tools/check_layers.py --all           # ignore the baseline, list everything
  python3 tools/check_layers.py --update-baseline

Exit status: 0 when no new violations, 1 otherwise, 2 on usage errors.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BASELINE = Path(__file__).resolve().parent / "check_layers_baseline.txt"

SCAN_GLOBS = ("src/slic3r-*", "src/libvgcode", "src/libpgcode")
SKIP_DIR_NAMES = {"build", "CMakeFiles", ".git", "node_modules"}
SOURCE_SUFFIXES = {".hpp", ".cpp", ".h", ".ipp", ".mm", ".inl"}

WX_LIBS = {"slic3r-platform-wx", "slic3r-shared-wx", "slic3r-app-desktop", "slic3r-app-launcher"}
LAYERS = ("Domain", "Biz", "App")

INCLUDE_RE = re.compile(r'^\s*#\s*include\s*[<"]([^">]+)[">]')


def lib_of(path: Path) -> str:
    """Return the library directory name (e.g. 'slic3r-shared') of a file under src/."""
    rel = path.relative_to(ROOT)
    return rel.parts[1] if len(rel.parts) > 1 and rel.parts[0] == "src" else ""


def layer_of(path: Path, lib: str) -> str | None:
    """Return 'Domain' | 'Biz' | 'App' | 'Base' | None from the file's position in the tree."""
    parts = path.relative_to(ROOT).parts
    if "Slic3r" in parts:
        idx = parts.index("Slic3r")
        if idx + 1 < len(parts) and parts[idx + 1] in LAYERS:
            return parts[idx + 1]
        if lib == "slic3r-base":
            return "Base"
    return None


def is_test_file(path: Path) -> bool:
    return "test" in path.relative_to(ROOT).parts


def classify_include(inc: str) -> str | None:
    if inc.startswith("Slic3r/Domain/"):
        return "Domain"
    if inc.startswith("Slic3r/Biz/"):
        return "Biz"
    if inc.startswith("Slic3r/App/"):
        return "App"
    if inc.startswith("libslic3r/"):
        return "Backend"
    if inc.startswith("wx/"):
        return "Wx"
    return None


def check_file(path: Path) -> list[str]:
    lib = lib_of(path)
    layer = layer_of(path, lib)
    test = is_test_file(path)
    rel = path.relative_to(ROOT).as_posix()
    out: list[str] = []
    try:
        text = path.read_text(encoding="utf-8", errors="replace")
    except OSError as exc:  # unreadable file: report, do not crash
        return [f"{rel}: <unreadable: {exc}>  [IO]"]

    for line in text.splitlines():
        m = INCLUDE_RE.match(line)
        if not m:
            continue
        inc = m.group(1)
        kind = classify_include(inc)
        if kind is None:
            continue
        rule = None
        if kind == "Wx" and lib not in WX_LIBS:
            rule = "L4"
        elif not test:
            if layer == "Domain" and kind in ("Biz", "App"):
                rule = "L1"
            elif layer == "Biz" and kind == "App":
                rule = "L2"
            elif layer == "Domain" and kind == "Backend":
                rule = "L3"
            elif layer == "Base" and kind in ("Domain", "Biz", "App"):
                rule = "L5"
        if rule:
            out.append(f"{rel}: {inc}  [{rule}]")
    return out


def iter_sources(paths: list[Path]) -> list[Path]:
    files: list[Path] = []
    for p in paths:
        if p.is_file():
            if p.suffix in SOURCE_SUFFIXES:
                files.append(p.resolve())
            continue
        for f in p.rglob("*"):
            if f.suffix in SOURCE_SUFFIXES and not (SKIP_DIR_NAMES & set(f.parts)):
                files.append(f.resolve())
    return sorted(set(files))


def default_scan_dirs() -> list[Path]:
    dirs: list[Path] = []
    for pattern in SCAN_GLOBS:
        dirs.extend(d for d in ROOT.glob(pattern) if d.is_dir())
    return dirs


def read_baseline() -> set[str]:
    if not BASELINE.exists():
        return set()
    return {
        ln.strip()
        for ln in BASELINE.read_text(encoding="utf-8").splitlines()
        if ln.strip() and not ln.lstrip().startswith("#")
    }


def write_baseline(entries: list[str]) -> None:
    header = (
        "# Known layering violations tolerated by tools/check_layers.py.\n"
        "# This list may only shrink. Regenerate with: python3 tools/check_layers.py --update-baseline\n"
        "# Format: <file>: <include>  [<rule>]\n"
    )
    BASELINE.write_text(header + "\n".join(sorted(entries)) + "\n", encoding="utf-8")


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("paths", nargs="*", help="files or directories to check (default: all slic3r-* libs)")
    ap.add_argument("--all", action="store_true", help="ignore the baseline and list every violation")
    ap.add_argument("--update-baseline", action="store_true", help="rewrite the baseline from the current tree")
    args = ap.parse_args(argv)

    if args.paths:
        targets = []
        for p in args.paths:
            path = Path(p)
            if not path.is_absolute():
                path = (Path.cwd() / path).resolve()
            try:
                path.relative_to(ROOT)
            except ValueError:
                print(f"error: {p} is outside the repository", file=sys.stderr)
                return 2
            targets.append(path)
    else:
        targets = default_scan_dirs()

    violations: list[str] = []
    for f in iter_sources(targets):
        violations.extend(check_file(f))

    if args.update_baseline:
        if args.paths:
            print("error: --update-baseline requires a full scan (no paths)", file=sys.stderr)
            return 2
        write_baseline(violations)
        print(f"baseline written: {len(violations)} entries -> {BASELINE.relative_to(ROOT)}")
        return 0

    baseline = set() if args.all else read_baseline()
    new = [v for v in violations if v not in baseline]
    stale = sorted(baseline - set(violations)) if not args.paths and not args.all else []

    if new:
        print(f"{len(new)} layering violation(s) not in baseline:")
        for v in new:
            print("  " + v)
    if stale:
        print(f"\n{len(stale)} baseline entr{'y' if len(stale) == 1 else 'ies'} no longer present (remove them with --update-baseline):")
        for v in stale:
            print("  " + v)
    if not new:
        suffix = "" if args.all else f" ({len(violations)} tolerated by baseline)"
        print(f"check_layers: OK{suffix}")
        return 0
    return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
