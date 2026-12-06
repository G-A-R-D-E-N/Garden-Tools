#!/usr/bin/env python3

import argparse
import re
import sys
from pathlib import Path

COMPONENTS = Path(__file__).resolve().parents[1] / "native" / "src" / "plugin" / "backend" / "RadiclePluginComponents.cpp"
QUOTED = re.compile(r'"([A-Z][A-Z0-9_]{3})"')


def check_components(xedit: str, components: str) -> list:
    problems = []
    base = re.search(r"sigBaseObjects\s*:\s*TwbSignatures\s*=\s*\[(.*?)\];", xedit, re.S)
    allowed = set(re.findall(r"'(\w{4})'", base.group(1))) if base else set()
    if len(re.findall(r"wbFormIDCkNoReach\('Component', sigBaseObjects\)", xedit)) != 2:
        problems.append("COBJ, MISC component members no longer all use sigBaseObjects")
    items = re.search(r"kItems\[\][^{]*\{(.*?)\};", components, re.S)
    if items is None:
        raise SystemExit("pattern not found: kItems[]")
    outside = sorted(set(QUOTED.findall(items.group(1))) - allowed)
    if outside:
        problems.append(f"SetComponents item signatures outside sigBaseObjects: {outside}")
    return problems


def main() -> int:
    parser = argparse.ArgumentParser(description="Compare the FO4IDE SetComponents item list with the pinned xEdit definitions.")
    parser.add_argument("xedit_definitions", type=Path, help="Core/wbDefinitionsFO4.pas from the pinned xEdit checkout")
    args = parser.parse_args()
    problems = check_components(args.xedit_definitions.read_text(encoding="latin-1"), COMPONENTS.read_text(encoding="utf-8"))
    for line in problems:
        print(line)
    print(f"component rule checked, {len(problems)} differences")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
