#!/usr/bin/env python3
"""Compare the C ABI functions declared in fo4/c_api*.h with the checked-in inventory abi_exports.txt.

Run with --write after adding an export. Exit codes: 0 clear, 1 the inventory differs, 2 could not run.
"""

import argparse
import re
import sys
from pathlib import Path

RADICLE = Path(__file__).resolve().parents[1]
COMMENT = re.compile(r"//[^\n]*|/\*[\s\S]*?\*/")
PREPROCESSOR = re.compile(r"^[ \t]*#(?:[^\n]*\\\n)*[^\n]*", re.MULTILINE)
EXPORT = re.compile(r"\bRADICLE_API\b[^;{}()]*?\b([A-Za-z_]\w*)\s*\(")
MAJOR = re.compile(r"^[ \t]*#[ \t]*define[ \t]+RADICLE_ABI_MAJOR[ \t]+(\d+)", re.MULTILINE)
RECORDED_MAJOR = re.compile(r"# ABI major (\d+)")


def declared_exports(include_dir):
    headers = sorted((include_dir / "fo4").glob("c_api*.h"))
    if not headers:
        raise ValueError(f"no fo4/c_api*.h under {include_dir}")
    names = set()
    major = None
    for header in headers:
        text = header.read_text(encoding="utf-8")
        found = MAJOR.search(text)
        if found:
            major = int(found.group(1))
        code = PREPROCESSOR.sub("", COMMENT.sub(" ", text))
        matches = EXPORT.findall(code)
        if len(matches) != len(re.findall(r"\bRADICLE_API\b", code)):
            raise ValueError(f"{header.name} has a RADICLE_API declaration that is not a function")
        names.update(matches)
    if major is None:
        raise ValueError("no header defines RADICLE_ABI_MAJOR")
    return major, names


def recorded_exports(inventory):
    lines = inventory.read_text(encoding="utf-8").splitlines()
    found = RECORDED_MAJOR.fullmatch(lines[0]) if lines else None
    if not found:
        raise ValueError(f"{inventory.name} must start with '# ABI major <n>'")
    return int(found.group(1)), {line for line in lines[1:] if line}


def write_inventory(inventory, major, names):
    text = "".join(f"{line}\n" for line in [f"# ABI major {major}", *sorted(names)])
    inventory.write_bytes(text.encode("utf-8"))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--include-dir", type=Path, default=RADICLE / "include")
    parser.add_argument("--inventory", type=Path, default=RADICLE / "abi_exports.txt")
    parser.add_argument("--write", action="store_true")
    args = parser.parse_args(argv)
    try:
        major, names = declared_exports(args.include_dir)
        if args.write and not args.inventory.exists():
            recorded_major, recorded = major, set()
        else:
            recorded_major, recorded = recorded_exports(args.inventory)
    except (OSError, ValueError) as error:
        print(error, file=sys.stderr)
        return 2

    removed = sorted(recorded - names)
    added = sorted(names - recorded)
    if removed and major <= recorded_major:
        for name in removed:
            print(f"removed export without an ABI major bump: {name}", file=sys.stderr)
        return 1
    if args.write:
        write_inventory(args.inventory, major, names)
        return 0
    for name in removed:
        print(f"export no longer declared: {name}", file=sys.stderr)
    for name in added:
        print(f"export not in the inventory: {name}", file=sys.stderr)
    if removed or added or major != recorded_major:
        print("run: python Radicle/tools/check_abi_exports.py --write", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
