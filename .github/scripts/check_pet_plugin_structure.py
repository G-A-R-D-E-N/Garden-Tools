#!/usr/bin/env python3
"""Fail CI when PluginEditTool/native/src/plugin/ drifts from its domain folders.

Two checks, both read-only:
  flat      no .cpp or .hpp file sits directly in the plugin folder;
  lists     every .cpp under the folder is named by a native CMakeLists.txt.

Exit codes: 0 clean, 1 violations. Messages use GitHub ::error:: annotations.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PLUGIN = Path("PluginEditTool/native/src/plugin")
OWNING_LISTS = (
    Path("PluginEditTool/native/CMakeLists.txt"),
    Path("PluginEditTool/native/src/CMakeLists.txt"),
)
SOURCE_REF = re.compile(r"(?<![\w./-])plugin/[A-Za-z0-9_./-]+\.cpp")


def annotation(file: str | None, message: str) -> str:
    def escape(text: str, property_value: bool) -> str:
        text = text.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")
        return text.replace(":", "%3A").replace(",", "%2C") if property_value else text

    target = f" file={escape(file, True)}" if file is not None else ""
    return f"::error{target}::{escape(message, False)}"


def listed_sources(root: Path) -> set[str]:
    sources: set[str] = set()
    for relative in OWNING_LISTS:
        path = root / relative
        if path.is_file():
            sources.update(SOURCE_REF.findall(path.read_text(encoding="utf-8")))
    return sources


def violations(root: Path = ROOT) -> list[str]:
    plugin = root / PLUGIN
    if not plugin.is_dir():
        print("pet plugin: skipped (legacy native tree absent)")
        return []
    problems = []
    for path in sorted(plugin.iterdir()):
        if path.is_file() and path.suffix in {".cpp", ".hpp"}:
            name = path.relative_to(root).as_posix()
            problems.append(
                annotation(name, f"{name} sits directly in {PLUGIN.as_posix()}/; "
                "move it into the domain folder named after the fo4ide_plugin_<domain> library that compiles it.")
            )
    listed = listed_sources(root)
    for path in sorted(plugin.rglob("*.cpp")):
        source = path.relative_to(root / "PluginEditTool/native/src").as_posix()
        if source not in listed:
            name = path.relative_to(root).as_posix()
            problems.append(
                annotation(name, f"{name} is not in PluginEditTool/native/CMakeLists.txt or "
                "PluginEditTool/native/src/CMakeLists.txt; add it to the matching fo4ide_plugin_<domain> library.")
            )
    print(f"pet plugin: {len(listed)} listed sources checked")
    return problems


def main() -> int:
    problems = violations()
    for problem in problems:
        print(problem)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
