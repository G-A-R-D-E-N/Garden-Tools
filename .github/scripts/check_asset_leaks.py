#!/usr/bin/env python3
"""Fail when a tracked file with a blocked game or binary extension leaks into the repository.

Policy: docs/legal-provenance.md.
"""

import argparse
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

# Constraint: exact path and git blob id; a fixture directory alone allows nothing, and no game file is added here.
PINNED_FIXTURES = {
    "Radicle/testdata/FW_HeatherSurvivalPatch.esp":
        "cfc021fc2b1b9cc54c44e86309f68cdbe6d596af",
    "Radicle/testdata/SlowTime.esp":
        "2c14931f0294ee3306c08c66b9e829c8b346c159",
}


def tracked_files_from_ref(root, ref):
    out = subprocess.run(
        ["git", "ls-tree", "-r", "-z", ref],
        cwd=root,
        check=True,
        capture_output=True,
    ).stdout.decode("utf-8")
    entries = []
    for record in filter(None, out.split("\0")):
        meta, path = record.split("\t", 1)
        _mode, kind, blob = meta.split()
        if kind == "blob":
            entries.append((path, blob))
    return entries


def tracked_files_from_index(root):
    out = subprocess.run(
        ["git", "ls-files", "-s", "-z"],
        cwd=root,
        check=True,
        capture_output=True,
    ).stdout.decode("utf-8")
    entries = []
    for record in filter(None, out.split("\0")):
        meta, path = record.split("\t", 1)
        entries.append((path, meta.split()[1]))
    return entries


def find_violations(entries, pinned=None):
    pinned = PINNED_FIXTURES if pinned is None else pinned
    violations = []
    for path, blob in entries:
        ext = PurePosixPath(path).suffix.lower()
        if ext not in BLOCKED_EXTENSIONS:
            continue
        expected = pinned.get(path)
        if expected is None:
            violations.append((path, blob, f"blocked extension {ext} is not a pinned fixture"))
        elif blob != expected:
            violations.append((path, blob, f"pinned fixture content changed from blob {expected} to {blob}"))
    return sorted(violations)


def main(argv=None):
    parser = argparse.ArgumentParser(description="Guard against committing proprietary game assets or binaries.")
    parser.add_argument("--root", default=str(ROOT), help="repository root directory")
    parser.add_argument("--ref", default=None, help="optional git ref to inspect via git ls-tree")
    args = parser.parse_args(argv)
    root = Path(args.root)
    entries = tracked_files_from_ref(root, args.ref) if args.ref else tracked_files_from_index(root)
    violations = find_violations(entries)
    for path, _blob, reason in violations:
        print(f"::error::asset leak guard: {path} ({reason})")
    print(f"asset leak guard: scanned {len(entries)} tracked files, {len(violations)} violation(s)")
    return 1 if violations else 0


if __name__ == "__main__":
    sys.exit(main())
