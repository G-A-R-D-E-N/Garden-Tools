#!/usr/bin/env python3
"""Generates the PC and PS4 member layouts of the Havok classes in HavokClassTypes.json.

Both platforms use 8-byte pointers. PC packfiles keep a base class's tail padding (MSVC); PS4
packfiles reuse it (layout rule byte 0x12 of the header). A class whose PC layout does not
reproduce HavokClassTypes.json, or whose PS4 layout cannot be decided, is left out.

Some members are 16-byte aligned without the metadata saying so. A member whose stored offset is
only reproduced that way is aligned to 16 on both platforms.
"""
import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from hkx_relayout_codegen import Walker, storage, up  # noqa: E402

POINTER = 8
WIDE = 16
ROOT = "hkBaseObject"


def polymorphic(walker, c):
    while c:
        if c == ROOT:
            return True
        c = walker.parent(c)
    return False


class PlatformWalker(Walker):
    """MSVC layout. Records the members that need 16-byte alignment to land on their stored offset."""

    def __init__(self, classes):
        super().__init__(classes)
        self.wide = set()
        self.ends = {}

    def extra_alignment(self, c):
        if self.t[c]["size"] is None:
            return 0
        return super().extra_alignment(c)

    def place(self, c, index, m, cur, p):
        natural = up(cur, self.align(m, p))
        if (c, index) not in self.wide and natural != m.get("offset") and up(cur, WIDE) == m.get("offset"):
            self.wide.add((c, index))
        return up(cur, WIDE) if (c, index) in self.wide else natural

    def base_end(self, base, parent_size):
        return parent_size

    def lay(self, c, p, extra):
        offsets = []
        base = self.parent(c)
        if base:
            parent = self.of(base, p)
            offsets += parent[0]
            cur = self.base_end(base, parent[1])
        else:
            cur = p if c == ROOT else 0
        class_align = self.t[c].get("align") or 0
        cur = up(cur, class_align)
        wide = 0
        for index, m in enumerate(self.t[c]["members"]):
            cur = self.place(c, index, m, cur, p)
            if (c, index) in self.wide:
                wide = WIDE
            offsets.append(cur)
            cur += self.width(m, p) * max(1, m["arrsize"])
        a = max(self.natural(c, p), extra, class_align, wide)
        self.ends[c] = cur
        return offsets, up(cur, a), a


class ReuseWalker(PlatformWalker):
    """Itanium layout: a polymorphic base ends at its last member, not at its rounded size."""

    def __init__(self, classes, msvc):
        super().__init__(classes)
        self.msvc = msvc
        self.wide = msvc.wide

    def extra_alignment(self, c):
        return self.msvc.extra_alignment(c)

    def place(self, c, index, m, cur, p):
        return up(cur, WIDE if (c, index) in self.wide else self.align(m, p))

    def base_end(self, base, parent_size):
        return self.ends[base] if polymorphic(self, base) else parent_size


def ambiguous_base(walker, c):
    """A base without a vtable that has tail padding: the ABI rule for it depends on facts the metadata lacks."""
    child, base = c, walker.parent(c)
    while base:
        if not polymorphic(walker, base):
            offsets, size, _ = walker.of(base, POINTER)
            members = walker.chain(base)
            end = max((offsets[i] + walker.width(m, POINTER) * max(1, m["arrsize"]) for i, m in enumerate(members)), default=0)
            if end != size and walker.t[child]["members"]:
                return True
        child, base = base, walker.parent(base)
    return False


def layouts(types):
    msvc = PlatformWalker(types)
    reuse = ReuseWalker(types, msvc)
    found = {}
    for name, entry in types.items():
        try:
            pc = msvc.of(name, POINTER)
            if pc[1] != entry["size"] and (entry["size"] is not None or not entry["members"]):
                continue
            skip = len(msvc.chain(name)) - len(entry["members"])
            if any(pc[0][skip + i] != m["offset"] for i, m in enumerate(entry["members"])):
                continue
            if ambiguous_base(msvc, name):
                continue
            ps4 = reuse.of(name, POINTER)
        except (SystemExit, KeyError, RecursionError):
            continue
        found[name] = (pc, ps4)

    while True:
        dropped = [
            name
            for name in found
            if any(m["vtype"] == "TYPE_STRUCT" and m["ctype"] in types and m["ctype"] not in found for m in msvc.chain(name))
            or (msvc.parent(name) and msvc.parent(name) not in found)
        ]
        if not dropped:
            return msvc, reuse, found
        for name in dropped:
            del found[name]


def member_row(msvc, reuse, found, m, pc_at, ps4_at):
    vtype = m["vtype"]
    count = max(1, m["arrsize"])
    pc_width = msvc.width(m, POINTER)
    ps4_width = reuse.width(m, POINTER)
    kind, element, element_size = "Plain", "", 0
    if vtype == "TYPE_STRUCT" and m["ctype"] in found:
        kind, element = "Struct", m["ctype"]
    elif vtype in ("TYPE_ARRAY", "TYPE_SIMPLEARRAY"):
        if m["vsub"] == "TYPE_STRUCT":
            kind, element = ("Array", m["ctype"]) if m["ctype"] in found else ("Opaque", "")
        elif m["vsub"] in ("TYPE_VOID", "TYPE_ARRAY"):
            kind = "Opaque"
    elif vtype == "TYPE_RELARRAY":
        kind = "RelArray"
        if m["vsub"] == "TYPE_STRUCT":
            element = m["ctype"] if m["ctype"] in found else ""
        else:
            element_size = storage(m["vsub"])
    return f'{{{pc_at}u, {ps4_at}u, {pc_width}u, {ps4_width}u, {count}u, K::{kind}, "{element}", {element_size}u}}'


def differences(msvc, found):
    memo = {}

    def differs(name):
        if name not in memo:
            memo[name] = False
            pc, ps4 = found[name]
            memo[name] = (
                pc[1] != ps4[1]
                or pc[0] != ps4[0]
                or any(m["vtype"] == "TYPE_STRUCT" and m["ctype"] in found and differs(m["ctype"]) for m in msvc.chain(name))
            )
        return memo[name]

    return {name: differs(name) for name in found}


def render(types):
    msvc, reuse, found = layouts(types)
    differs = differences(msvc, found)
    lines = [
        "// Constraint: generated by Radicle/tools/hkx_platform_codegen.py from Radicle/data/hkx/HavokClassTypes.json;",
        "// Constraint: never hand-edit, regenerate.",
        '#include "fo4/hkx/platform_layout.hpp"',
        "",
        "namespace fo4::hkx {",
        "namespace {",
        "",
        "using K = HkxPlatformMemberKind;",
        "",
    ]
    rows = []
    for name in sorted(found):
        pc, ps4 = found[name]
        members = [member_row(msvc, reuse, found, m, pc[0][i], ps4[0][i]) for i, m in enumerate(msvc.chain(name))]
        table = "{}"
        if members:
            table = f"k_platform_{name}"
            lines.append(f"constexpr HkxPlatformMember {table}[] = {{{', '.join(members)}}};")
        signature = int(types[name]["signature"], 16)
        flag = "true" if differs[name] else "false"
        rows.append(f'    {{"{name}", 0x{signature:08x}u, {pc[1]}u, {ps4[1]}u, {flag}, {table}}},')
    lines.append("")
    lines.append("constexpr HkxPlatformClass k_platform_classes[] = {")
    lines += rows
    lines.append("};")
    lines += [
        "",
        "}  // namespace",
        "",
        "std::span<const HkxPlatformClass> platform_classes() { return k_platform_classes; }",
        "",
        "}  // namespace fo4::hkx",
    ]
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--types", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    with open(args.types, encoding="utf-8") as handle:
        types = json.load(handle)["classes"]
    rendered = render(types)
    if args.check:
        try:
            with open(args.output, encoding="utf-8") as handle:
                current = handle.read()
        except FileNotFoundError:
            current = None
        if current != rendered:
            sys.stderr.write(f"{args.output} is stale; regenerate with hkx_platform_codegen.py\n")
            return 1
        return 0
    with open(args.output, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(rendered)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
