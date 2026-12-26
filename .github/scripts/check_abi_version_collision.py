#!/usr/bin/env python3
"""Fail a pull request whose C API header has a malformed ABI major.minor or lowers it below the base branch's.

Requires: run from a checkout of the pull request with the base branch reachable from `origin`
and `GITHUB_BASE_REF` set, or `--base` passed. Exit codes: 0 clear, 1 a problem, 2 could not run.
"""

import argparse
import os
import re
import subprocess
import sys

HEADER = "Radicle/include/fo4/c_api.h"
HEADER_GLOB = "Radicle/include/fo4/c_api*.h"
MINOR_LIMIT = 100000


def read_version(text):
    parts = []
    for name in ("MAJOR", "MINOR"):
        found = re.search(
            r"^[ \t]*#[ \t]*define[ \t]+RADICLE_ABI_" + name + r"[ \t]+(\d+)[uUlL]*[ \t]*(?://[^\r\n]*)?\r?$",
            text, re.MULTILINE)
        if found is None:
            return None
        parts.append(int(found.group(1)))
    return tuple(parts)


IGNORED = re.compile(r"\s*(?:$|/\*|//|\*|#\s*define\s+RADICLE_ABI_(?:MAJOR|MINOR|VERSION)\b)")


GUARD = re.compile(r"\s*#\s*(?:if|ifdef|ifndef|else|elif|endif)\b")
ENUM_VALUE = re.compile(r"\s*[A-Za-z_]\w*(?:\s*=\s*(?P<val>[^,;{}]+))?$")
# A new member must fit an int, or the enum (and every out-parameter of it) can grow.
APPENDED = re.compile(
    r"\s*[A-Za-z_]\w*(?P<eq>\s*=\s*(?:-(?:0|[1-9]\d{0,8}|0[xX][0-9A-Fa-f]{1,7})"
    r"|(?:0|[1-9]\d{0,8}|0[xX][0-9A-Fa-f]{1,7})[uU]?))?\s*,?\s*(?://.*|/\*.*\*/\s*)?$"
)
INT_LITERAL = re.compile(r"^\s*([+-]?(?:0[xX][0-9A-Fa-f]+|\d+))[uUlL]*\s*$")
HUNK_HEADER = re.compile(r"^ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@")
OLD_FILE_HEADER = re.compile(r"(?m)^--- (?:a/)?(.+)$")
INT32_MAX = 2147483647
INT32_MIN = -2147483648


def code_lines(lines, sign):
    return [line[1:].rstrip() for line in lines
            if line.startswith(sign) and not line.startswith(sign * 3 + " ") and not IGNORED.match(line[1:])]


def strip_comments(source):
    def repl(match):
        text = match.group(0)
        return "\n" * text.count("\n") if text.startswith("/*") else ""
    return re.sub(r"//[^\n]*|/\*[\s\S]*?\*/", repl, source)


def enum_ranges(source):
    """Return 1-based (open_brace_line, close_brace_line) for each top-level enum body."""
    if not source:
        return []
    clean = strip_comments(source)
    ranges = []
    pos = 0
    while True:
        match = re.search(r"\benum\b", clean[pos:])
        if not match:
            break
        cursor = pos + match.end()
        brace = clean.find("{", cursor)
        semi = clean.find(";", cursor)
        if brace == -1 or (semi != -1 and semi < brace):
            pos = cursor
            continue
        depth = 0
        end = -1
        for i in range(brace, len(clean)):
            if clean[i] == "{":
                depth += 1
            elif clean[i] == "}":
                depth -= 1
                if depth == 0:
                    end = i
                    break
        if end == -1:
            break
        open_line = clean.count("\n", 0, brace) + 1
        close_line = clean.count("\n", 0, end) + 1
        ranges.append((open_line, close_line))
        pos = end + 1
    return ranges


def implicit_appended_fit_int(prev_text, appended):
    if all(APPENDED.match(line).group("eq") is not None for line in appended):
        return True
    match = ENUM_VALUE.match(prev_text)
    if not match or not match.group("val"):
        return True
    lit = INT_LITERAL.match(match.group("val"))
    if not lit:
        return False
    val = int(lit.group(1), 0)
    return INT32_MIN <= val and val + len(appended) <= INT32_MAX


def parse_hunk_deletions(lines, old_start):
    """Return list of (old_line_number, text) for non-ignored deleted lines."""
    result = []
    old_line = old_start
    for line in lines[1:]:
        if line.startswith("-") and not line.startswith("--- "):
            if not IGNORED.match(line[1:]):
                result.append((old_line, line[1:].rstrip()))
            old_line += 1
        elif line.startswith(" "):
            old_line += 1
    return result


def parse_file_hunks(file_section):
    parsed = []
    for hunk in re.split(r"(?m)^@@", file_section)[1:]:
        lines = hunk.splitlines()
        hdr = HUNK_HEADER.match(lines[0]) if lines else None
        old_start = int(hdr.group(1)) if hdr else 0
        old_count = int(hdr.group(2)) if (hdr and hdr.group(2) is not None) else 1
        parsed.append((old_start, old_count, code_lines(lines, "+"), parse_hunk_deletions(lines, old_start)))
    return parsed


def has_preceding_enum_edit(parsed_hunks, hunk_idx, enclosing, old_line):
    for other_idx, (o_start, o_count, o_add, o_del) in enumerate(parsed_hunks):
        if other_idx == hunk_idx or (not o_add and not o_del):
            continue
        o_end = o_start + max(o_count - 1, 0)
        if enclosing[0] <= o_start < old_line or enclosing[0] <= o_end < old_line:
            return True
    return False


def is_safe_enum_comma_append(text, index, added):
    appended = added[index + 1:]
    return (bool(ENUM_VALUE.match(text))
            and added[index:index + 1] == [text + ","]
            and bool(appended)
            and all(APPENDED.match(line) for line in appended)
            and implicit_appended_fit_int(text, appended))


def count_file_deletions(file_section, sources):
    file_match = OLD_FILE_HEADER.search(file_section)
    path = file_match.group(1).strip() if file_match else ""
    ranges = enum_ranges(sources.get(path, ""))
    guarded = any(GUARD.match(line) for line in code_lines(file_section.splitlines(), "+"))
    parsed_hunks = parse_file_hunks(file_section)
    count = 0
    for hunk_idx, (_, _, added, deleted) in enumerate(parsed_hunks):
        for index, (old_line, text) in enumerate(deleted):
            enclosing = next((r for r in ranges if r[0] < old_line < r[1]), None)
            safe = (not guarded
                    and enclosing is not None
                    and not has_preceding_enum_edit(parsed_hunks, hunk_idx, enclosing, old_line)
                    and is_safe_enum_comma_append(text, index, added))
            if not safe:
                count += 1
    return count


def deleted_lines(diff, base_sources=None):
    sources = base_sources or {}
    return sum(
        count_file_deletions(section, sources)
        for section in re.split(r"(?m)^diff --git", diff)
        if section.strip()
    )


def problems(head, base, changed_headers, deleted=0):
    if head is None:
        return ["{} does not define RADICLE_ABI_MAJOR and RADICLE_ABI_MINOR as plain numbers.".format(HEADER)]
    if head[1] >= MINOR_LIMIT:
        return ["RADICLE_ABI_MINOR {} must stay below {}, or RADICLE_ABI_VERSION overlaps the next major.".format(
            head[1], MINOR_LIMIT)]
    if not changed_headers or base is None:
        return []
    if head < base:
        return ["this pull request edits {} but its ABI {}.{} is below the base branch's {}.{}. "
                "The minor may not go backwards; rebase and keep it at or above the base.".format(
                    ", ".join(changed_headers), head[0], head[1], base[0], base[1])]
    if head == base:
        return ["this pull request edits {} but keeps ABI {}.{}; bump RADICLE_ABI_MINOR (or MAJOR).".format(
            ", ".join(changed_headers), head[0], head[1])]
    if deleted and head[0] <= base[0]:
        return ["this pull request deletes {} non-comment header line(s), which may remove or change a signature or struct layout; "
                "bump RADICLE_ABI_MAJOR above the base branch's {}.".format(deleted, base[0])]
    return []


def git(*arguments):
    return subprocess.run(("git",) + arguments, check=True, capture_output=True, text=True).stdout


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--base", default=os.environ.get("GITHUB_BASE_REF", ""))
    arguments = parser.parse_args(argv)
    if not arguments.base:
        print("::error::GITHUB_BASE_REF is empty; this check only runs on a pull request")
        return 2
    try:
        head = read_version(git("show", "HEAD:" + HEADER))
        git("fetch", "--no-tags", "origin", arguments.base)
        base = read_version(git("show", "FETCH_HEAD:" + HEADER))
        changed = [path for path in
                   git("diff", "--name-only", "FETCH_HEAD...HEAD", "--", HEADER_GLOB).split("\n") if path]
        base_sources = {}
        for path in changed:
            try:
                base_sources[path] = git("show", "FETCH_HEAD:" + path)
            except subprocess.CalledProcessError:
                base_sources[path] = ""
        deleted = deleted_lines(git("diff", "-U0", "--no-color", "FETCH_HEAD...HEAD", "--", HEADER_GLOB), base_sources)
    except subprocess.CalledProcessError as error:
        print("::error::cannot read the headers ({}); the gate needs them, so this is exit 2, not a pass".format(error))
        return 2
    found = problems(head, base, changed, deleted)
    for problem in found:
        print("::error::{}".format(problem))
    print("ABI: this pull request {}, base branch {}.".format(head, base))
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
