#!/usr/bin/env python3
"""Fail when a tracked file with a blocked game or binary extension leaks into the repository.

Policy: docs/legal-provenance.md.
"""

import argparse
import os
import subprocess
import sys
from pathlib import Path, PurePosixPath

ROOT = Path(__file__).resolve().parents[2]

BLOCKED_EXTENSIONS = frozenset((
    ".ba2",
    ".esm",
    ".esp",
    ".esl",
    ".bk2",
    ".nif",
    ".dds",
    ".hkx",
    ".swf",
    ".dll",
    ".exe",
    ".xwm",
    ".fuz",
))

MAX_SYNTHETIC_FIXTURE_BYTES = 100 * 1024

ALLOWED_FIXTURE_DIRS = (
    "Radicle/testdata/",
    "Radicle/tests/fixtures/",
)

LEGACY_OVERSIZED_FIXTURES = {
    "Radicle/tests/fixtures/hkx/Meshes/Actors/Character/Behaviors/RaiderRootBehavior.hkx": 145440,
    "Radicle/tests/fixtures/hkx/Meshes/Actors/Character/Behaviors/SyncedAnimBehavior.hkx": 144544,
    "Radicle/tests/fixtures/hkx/Meshes/Actors/Character/Behaviors/WeaponBehavior.hkx": 1134752,
}


def tracked_files_from_ref(root, ref):
    out = subprocess.run(
        ["git", "ls-tree", "-r", "-l", "-z", ref],
        cwd=root,
        check=True,
        capture_output=True,
    ).stdout.decode("utf-8")
    entries = []
    for record in filter(None, out.split("\0")):
        meta, path = record.split("\t", 1)
        parts = meta.split()
        if len(parts) < 4 or parts[1] != "blob" or parts[3] == "-":
            continue
        entries.append((path, int(parts[3])))
    return entries


def tracked_files_from_worktree(root):
    out = subprocess.run(
        ["git", "ls-files", "-z"],
        cwd=root,
        check=True,
        capture_output=True,
    ).stdout.decode("utf-8")
    root_path = Path(root)
    entries = []
    for path in filter(None, out.split("\0")):
        disk_path = root_path / Path(*PurePosixPath(path).parts)
        if disk_path.is_file() and not disk_path.is_symlink():
            entries.append((path, os.path.getsize(disk_path)))
    return entries


def find_violations(
    entries,
    allowed_dirs=ALLOWED_FIXTURE_DIRS,
    max_bytes=MAX_SYNTHETIC_FIXTURE_BYTES,
    legacy_oversized=LEGACY_OVERSIZED_FIXTURES,
):
    violations = []
    for path, size in entries:
        ext = PurePosixPath(path).suffix.lower()
        if ext not in BLOCKED_EXTENSIONS:
            continue
        if not any(path.startswith(prefix) for prefix in allowed_dirs):
            violations.append((path, size, f"blocked extension {ext} outside allowlisted fixture directories"))
            continue
        if size > max_bytes:
            legacy_cap = legacy_oversized.get(path)
            if legacy_cap is None:
                violations.append((path, size, f"blocked extension {ext} exceeds {max_bytes} byte synthetic fixture limit ({size} bytes)"))
            elif size > legacy_cap:
                violations.append((path, size, f"grandfathered fixture grew beyond frozen cap of {legacy_cap} bytes ({size} bytes)"))
    return sorted(violations)


def main(argv=None):
    parser = argparse.ArgumentParser(description="Guard against committing proprietary game assets or binaries.")
    parser.add_argument("--root", default=str(ROOT), help="repository root directory")
    parser.add_argument("--ref", default=None, help="optional git ref to inspect via git ls-tree")
    args = parser.parse_args(argv)
    root = Path(args.root)
    entries = tracked_files_from_ref(root, args.ref) if args.ref else tracked_files_from_worktree(root)
    violations = find_violations(entries)
    for path, _size, reason in violations:
        print(f"::error::asset leak guard: {path} ({reason})")
    print(f"asset leak guard: scanned {len(entries)} tracked files, {len(violations)} violation(s)")
    return 1 if violations else 0


if __name__ == "__main__":
    sys.exit(main())
