#!/usr/bin/env python3
"""Fail configure/CI when Radicle's build structure drifts.

Four checks, all read-only:
  lists      every src/**/*.cpp and tests/**/*.cpp is named by the CMake lists
             (platform-specific sources may instead be named by CMakeLists.txt);
  forwarders no new include/fo4/**/*.hpp is a shim whose only content is one
             include, comments and #pragma once;
  cycles     no module-level include cycle outside the baseline. The graph
             reads src/**/*.{cpp,hpp,h} and include/fo4/**/*.{hpp,h}, with
             edges from "fo4/<module>/", root "fo4/<name>.h*" (module "(root)")
             and relative "../" includes (resolved against the including file)
             in angle or quoted form. Top-level src
             files form the "(src)" consumer, and the umbrella include/fo4/fo4.hpp
             is skipped;
  layers     every module include follows the static layer DAG, so a layer
             cannot include upward even when RADICLE_SHARED compiles the
             layers as OBJECT libraries.

Both baselines are empty: no forwarders and no module cycles remain. Add an
entry only for a deliberate, temporary module move; a stale baseline entry is
harmless, a new violation is not.

Exit codes: 0 clean, 1 violations. Messages use GitHub ::error:: annotations.
"""

from __future__ import annotations

import os
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

KNOWN_FORWARDERS: frozenset[str] = frozenset()

UMBRELLA_HEADER = "include/fo4/fo4.hpp"

KNOWN_CYCLES: frozenset[frozenset[str]] = frozenset()

LAYER_MODULES: dict[str, frozenset[str]] = {
    "core": frozenset({"core", "text", "save", "actor_state", "binary", "io", "localization", "seq", "plugin_core", "policy", "fomod"}),
    "esm": frozenset({"plugin", "loadorder", "mods", "patch", "schema", "forms", "quest", "environment", "archive", "texture", "land", "patchers"}),
    "assets": frozenset({"nif", "video", "math", "anim", "audio", "cloth", "lod", "previs", "hkx", "material", "asset_pipeline", "navmesh", "weapon", "vehicle", "vehicle_mesh"}),
    "papyrus": frozenset({"pex", "papyrus", "graph", "pex_analysis"}),
    "flash": frozenset({"swf", "flash", "abc", "avm2"}),
    "avm1": frozenset({"avm1"}),
    "f4se": frozenset({"f4se"}),
    "checks": frozenset({"checks", "diagnostics"}),
}

LAYER_DEPENDENCIES: dict[str, frozenset[str]] = {
    "core": frozenset(),
    "esm": frozenset({"core"}),
    "flash": frozenset({"core", "avm1"}),
    "avm1": frozenset(),
    "checks": frozenset({"esm"}),
    "assets": frozenset({"esm", "flash"}),
    "papyrus": frozenset({"checks"}),
    "f4se": frozenset({"papyrus"}),
}

NON_LAYER_MODULES = frozenset({"c_api"})

SOURCE_REF = re.compile(r'(?:(?<![\w./-])|(?<=\}/))(src/[^"\'\s#]+\.cpp)')
TEST_REF = re.compile(r'(?:(?<![\w./-])|(?<=\}/))(tests/[^"\'\s#]+\.cpp)')
INCLUDE_REF = re.compile(
    r'^\s*#\s*include\s+[<"](?:fo4/(?:([A-Za-z0-9_]+)/|[A-Za-z0-9_]+\.h)|((?:\.\./)+[^"<>]+))'
)
INCLUDE_LINE = re.compile(r'#\s*include\b')
BLOCK_COMMENT = re.compile(r'/\*.*?\*/', re.DOTALL)
LINE_COMMENT = re.compile(r'//.*')


SOURCE_ADDING = re.compile(r'^\s*(?:list\s*\(\s*APPEND|add_executable|add_library|target_sources)\b', re.IGNORECASE)


def annotation(file: str | None, message: str) -> str:
    def escape(text: str, property_value: bool) -> str:
        text = text.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")
        return text.replace(":", "%3A").replace(",", "%2C") if property_value else text

    target = f" file={escape(file, True)}" if file is not None else ""
    return f"::error{target}::{escape(message, False)}"


def posix(path: Path, root: Path) -> str:
    return path.relative_to(root).as_posix()


def refs(text: str, pattern: re.Pattern[str]) -> set[str]:
    found = set()
    for line in text.splitlines():
        found |= set(pattern.findall(line.split("#", 1)[0]))
    return found


def list_violations(root: Path = ROOT) -> list[str]:
    listed = set()
    for fragment in sorted((root / "cmake").glob("sources_*.cmake")):
        listed |= refs(fragment.read_text(encoding="utf-8"), SOURCE_REF)
    # Platform-specific sources live in CMakeLists.txt, not in a fragment.
    depth = 0
    for line in (root / "CMakeLists.txt").read_text(encoding="utf-8").splitlines():
        code = line.split("#", 1)[0]
        if depth == 0 and not SOURCE_ADDING.match(code):
            continue
        listed |= refs(code, SOURCE_REF)
        depth = max(0, depth + code.count("(") - code.count(")"))

    listed_tests = set()
    for fragment in sorted((root / "cmake").glob("tests_*.cmake")):
        listed_tests |= refs(fragment.read_text(encoding="utf-8"), TEST_REF)

    disk = {posix(path, root) for path in (root / "src").rglob("*.cpp")}
    disk_tests = {posix(path, root) for path in (root / "tests").rglob("*.cpp")}

    problems = []
    for path in sorted(disk - listed):
        problems.append(
            annotation(path, f"{path} is not in cmake/sources_*.cmake; "
            "add it to the matching FO4_SOURCES_* set, or to CMakeLists.txt if it is platform-specific.")
        )
    for path in sorted(listed - disk):
        problems.append(
            annotation(path, f"cmake/sources_*.cmake lists {path}, but the file does not exist; "
            "remove the stale entry or restore the file.")
        )
    for path in sorted(disk_tests - listed_tests):
        problems.append(
            annotation(path, f"{path} is not in cmake/tests_*.cmake; "
            "add it to the matching FO4_TESTS_* set, or to FO4_TEST_SUPPORT_SOURCES for shared fixtures.")
        )
    for path in sorted(listed_tests - disk_tests):
        problems.append(
            annotation(path, f"cmake/tests_*.cmake lists {path}, but the file does not exist; "
            "remove the stale entry or restore the file.")
        )
    print(f"lists: {len(disk)} sources, {len(disk_tests)} tests checked")
    return problems


def is_forwarder(text: str) -> bool:
    code = LINE_COMMENT.sub("", BLOCK_COMMENT.sub("", text))
    lines = [line.strip() for line in code.splitlines() if line.strip()]
    includes = [line for line in lines if INCLUDE_LINE.match(line)]
    return len(includes) == 1 and all(line == "#pragma once" or line in includes for line in lines)


def forwarder_violations(root: Path = ROOT) -> list[str]:
    problems = []
    for path in sorted((root / "include" / "fo4").rglob("*.hpp")):
        if not is_forwarder(path.read_text(encoding="utf-8", errors="ignore")):
            continue
        name = posix(path, root)
        if name in KNOWN_FORWARDERS:
            continue
        problems.append(
            annotation(name, f"{name} is a forwarder-only header (one include, nothing but comments and #pragma once); "
            "include the real target header directly and delete this file, or add it to KNOWN_FORWARDERS "
            "only for a deliberate module move.")
        )
    print(f"forwarders: {len(KNOWN_FORWARDERS)} known shims checked")
    return problems


def module_of(path: Path, root: Path) -> str:
    parts = path.relative_to(root).parts
    if parts[0] == "src":
        return parts[1] if len(parts) > 2 else "(src)"
    return parts[2] if len(parts) > 3 else "(root)"


def relative_module(path: Path, include: str, root: Path) -> str | None:
    resolved = Path(os.path.normpath(path.parent / include))
    try:
        parts = resolved.relative_to(root).parts
    except ValueError:
        return None
    if parts[:1] == ("src",) or parts[:2] == ("include", "fo4"):
        return module_of(resolved, root)
    return None


def include_graph(root: Path) -> dict[str, set[str]]:
    graph: dict[str, set[str]] = {}
    files = [path for pattern in ("*.cpp", "*.hpp", "*.h") for path in (root / "src").rglob(pattern)]
    files += [path for pattern in ("*.hpp", "*.h") for path in (root / "include" / "fo4").rglob(pattern)]
    for path in files:
        if posix(path, root) == UMBRELLA_HEADER:
            continue
        module = module_of(path, root)
        for line in path.read_text(encoding="utf-8", errors="ignore").splitlines():
            match = INCLUDE_REF.match(line)
            if match is None:
                continue
            if match.group(2):
                target = relative_module(path, match.group(2), root)
                if target is None:
                    continue
            else:
                target = match.group(1) or "(root)"
            if target != module:
                graph.setdefault(module, set()).add(target)
    return graph


def strongly_connected(graph: dict[str, set[str]]) -> list[set[str]]:
    index: dict[str, int] = {}
    low: dict[str, int] = {}
    stack: list[str] = []
    on_stack: set[str] = set()
    components: list[set[str]] = []
    counter = 0

    def visit(node: str) -> None:
        nonlocal counter
        index[node] = low[node] = counter
        counter += 1
        stack.append(node)
        on_stack.add(node)
        for nxt in graph.get(node, ()):
            if nxt not in index:
                visit(nxt)
                low[node] = min(low[node], low[nxt])
            elif nxt in on_stack:
                low[node] = min(low[node], index[nxt])
        if low[node] == index[node]:
            component = set()
            while True:
                member = stack.pop()
                on_stack.discard(member)
                component.add(member)
                if member == node:
                    break
            components.append(component)

    for node in sorted(set(graph) | {nxt for edges in graph.values() for nxt in edges}):
        if node not in index:
            visit(node)
    return components


def cycle_path(component: set[str], graph: dict[str, set[str]]) -> list[str]:
    start = sorted(component)[0]

    def walk(node: str, path: list[str]) -> list[str] | None:
        for nxt in sorted(graph.get(node, ())):
            if nxt not in component:
                continue
            if nxt == start:
                return path + [start]
            if nxt not in path:
                found = walk(nxt, path + [nxt])
                if found is not None:
                    return found
        return None

    return walk(start, [start]) or [start, start]


def cycle_violations(root: Path = ROOT) -> list[str]:
    graph = include_graph(root)
    components = [component for component in strongly_connected(graph) if len(component) > 1]
    problems = []
    for component in sorted(components, key=lambda item: sorted(item)):
        if any(component <= known for known in KNOWN_CYCLES):
            continue
        path = " -> ".join(cycle_path(component, graph))
        problems.append(
            annotation(None, f"module include cycle: {path}; move the shared declaration to a leaf module instead of "
            "including across modules.")
        )
    print(f"cycles: {len(components)} checked")
    return problems


def layer_owners() -> dict[str, str]:
    return {module: layer for layer, modules in LAYER_MODULES.items() for module in modules}


def layer_closure(layer: str) -> set[str]:
    allowed: set[str] = set()
    pending = list(LAYER_DEPENDENCIES[layer])
    while pending:
        dependency = pending.pop()
        if dependency in allowed:
            continue
        allowed.add(dependency)
        pending.extend(LAYER_DEPENDENCIES[dependency])
    return allowed


def layer_violations(root: Path = ROOT) -> list[str]:
    owners = layer_owners()
    allowed = {layer: layer_closure(layer) for layer in LAYER_MODULES}
    graph = include_graph(root)
    modules = set(graph) | {target for targets in graph.values() for target in targets}
    problems = []
    for module in sorted(modules - set(owners) - NON_LAYER_MODULES - {"(src)", "(root)"}):
        problems.append(
            annotation(None, f"module {module} is not assigned to a Radicle layer; "
            "add it to LAYER_MODULES in tools/check_project_structure.py.")
        )
    for source, targets in sorted(graph.items()):
        source_layer = owners.get(source)
        if source_layer is None:
            continue
        for target in sorted(targets):
            target_layer = owners.get(target)
            if target_layer is None or target_layer == source_layer or target_layer in allowed[source_layer]:
                continue
            problems.append(
                annotation(None, f"layer include direction: {source} ({source_layer}) includes {target} ({target_layer}); "
                "a layer may only include itself and layers below it in the static DAG.")
            )
    print(f"layers: {len(modules)} modules checked")
    return problems


def main() -> int:
    problems = list_violations() + forwarder_violations() + cycle_violations() + layer_violations()
    for problem in problems:
        print(problem)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
