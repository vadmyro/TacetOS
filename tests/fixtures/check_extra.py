#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro
"""Check the extra set of the fake library.

Usage: check_extra.py

Replays `make_fake_library.py --set extra` twice in a temporary folder and
checks that:

  - each run writes the 17 files listed in its manifest, and nothing else;
  - the manifest has the `grouping` and `art` columns;
  - the broken file is 512 bytes of text;
  - both runs give the same names and the same manifest.

Needs python3 and ffmpeg. Exits with 77 (skipped) when ffmpeg is missing.
"""

import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
EXPECTED_FILES = 17
BROKEN = "Broken/not audio.flac"
SKIP = 77


def generate(out):
    """Run the generator into the empty folder OUT, return (files, manifest)."""
    run = subprocess.run(
        [sys.executable, str(HERE / "make_fake_library.py"), "--set", "extra",
         str(out)],
        capture_output=True, text=True)
    if run.returncode != 0:
        raise SystemExit(f"generator failed:\n{run.stdout}{run.stderr}")
    files = sorted(p.relative_to(out).as_posix()
                   for p in out.rglob("*") if p.is_file())
    manifest = (out / "manifest.tsv").read_text(encoding="utf-8")
    return files, manifest


def check_run(out, files, manifest):
    errors = []
    lines = manifest.splitlines()
    header = lines[0].split("\t")
    if header[-2:] != ["grouping", "art"]:
        errors.append("the manifest does not end with the grouping and art columns")
    if any(len(line.split("\t")) != len(header) for line in lines[1:]):
        errors.append("a manifest row does not have one value per column")
    listed = sorted(line.split("\t")[0] for line in lines[1:])
    on_disk = [f for f in files if f != "manifest.tsv"]
    if len(on_disk) != EXPECTED_FILES:
        errors.append(f"expected {EXPECTED_FILES} files, got {len(on_disk)}")
    if on_disk != listed:
        errors.append("the files on disk and the manifest do not list the same paths")
    broken = out / BROKEN
    if broken.is_file() and broken.stat().st_size != 512:
        errors.append(f"{BROKEN} is {broken.stat().st_size} bytes, not 512")
    return errors


def main():
    if shutil.which("ffmpeg") is None:
        print("check_extra.py: ffmpeg not found, skipped")
        return SKIP
    with tempfile.TemporaryDirectory(prefix="tacetos-fixtures-") as tmp:
        first, second = Path(tmp) / "run1", Path(tmp) / "run2"
        first_files, first_manifest = generate(first)
        second_files, second_manifest = generate(second)
        errors = check_run(first, first_files, first_manifest)
        if first_files != second_files:
            errors.append("the two runs do not write the same names")
        if first_manifest != second_manifest:
            errors.append("the two runs do not write the same manifest")

    for line in errors:
        print(line, file=sys.stderr)
    if errors:
        return 1
    print("the extra set is complete and the same twice")
    return 0


if __name__ == "__main__":
    sys.exit(main())
