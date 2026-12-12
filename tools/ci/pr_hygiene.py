#!/usr/bin/env python3
"""PR hygiene gate for GardenTools (Goal f01edffd1c25 phase 2).

Checks one pull request diff for size caps, source file size, fake splitting, test bloat and banned
patterns. Deletions never count against a cap. Generated, lock and binary files are not counted.

Usage:
  pr_hygiene.py --repo OWNER/NAME --pr NUMBER [--status-line]   reads the PR through `gh api`
  pr_hygiene.py --diff FILE [--base REF] [--label NAME ...]       reads a unified diff ("-" for stdin)

Exits 1 when a hard gate fails and 0 otherwise. With --status-line it always exits 0 and prints one
JSON object {"state": "success"|"failure", "description": "..."} for a commit status.
"""
import argparse
import json
import os
import re
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import PurePosixPath
from urllib.parse import quote

LARGE_LABEL = "approved-large-pr"
BACKFILL_LABEL = "test-backfill"
WARN_NET_PROD = 1500
FAIL_NET_PROD = 3500
WARN_FILES = 25
FAIL_FILES = 50
WARN_FILE_LOC = 1000
FAIL_FILE_LOC = 1500
MICRO_FILE_LOC = 60
TEST_LOC_FLOOR = 300
TEST_RATIO = 1.5
MAX_NEW_TEST_FILES = 3

SIZED_SOURCE = (".cpp", ".cc", ".h", ".hpp", ".cs", ".ts", ".tsx")
BRACE_CODE = (".cs", ".cpp", ".cc", ".cxx", ".c", ".h", ".hh", ".hpp", ".hxx", ".inl",
              ".inc", ".js", ".mjs", ".cjs", ".ts", ".tsx", ".jsx", ".hlsl")
CPP_CODE = (".cpp", ".cc", ".cxx", ".c", ".h", ".hh", ".hpp", ".hxx", ".inl", ".inc")
CODE = BRACE_CODE + (".py", ".ps1", ".psm1", ".sh", ".bash", ".bat", ".csproj", ".props", ".targets",
                     ".cmake", ".yml", ".yaml", ".toml")
CODE_NAMES = ("CMakeLists.txt", "Makefile", "Dockerfile")
LOCK_NAMES = ("package-lock.json", "yarn.lock", "pnpm-lock.yaml", "packages.lock.json", "poetry.lock",
              "Cargo.lock", "go.sum", "Pipfile.lock")
GENERATED = re.compile(r"(^Radicle/bindings/csharp/tests/abi_layout_probe[^/]*\.cpp$|\.g\.cs|\.g\.i\.cs|"
                       r"\.Designer\.cs|\.generated\.[^/]+|\.min\.(js|css)|\.map|\.snap|\.lock)$", re.IGNORECASE)
GENERATED_DIRS = ("obj", "bin", "node_modules", "dist", "generated", "__snapshots__")
SNAPSHOT_ROOTS = ("Radicle/schema/",)
BINARY = (".png", ".jpg", ".jpeg", ".gif", ".bmp", ".tga", ".dds", ".ico", ".ktx", ".exr", ".hdr",
          ".webp", ".nupkg", ".zip", ".7z", ".gz", ".dll", ".exe", ".so", ".dylib", ".a", ".lib",
          ".pdb", ".bin", ".ba2", ".esm", ".esp", ".esl", ".nif", ".hkx", ".wav", ".ogg", ".mp3",
          ".fuz", ".ttf", ".otf", ".woff", ".woff2", ".swf", ".pex", ".xwm", ".psc")
TEST_ROOTS = ("Radicle/tests/",)
TEST_NAME = re.compile(r"(Tests?\.cs|^test_[^/]*\.py|_tests?\.py|\.(test|spec)\.[cm]?[jt]sx?)$")
CPP_TEST_NAME = re.compile(r"_tests?\.(cpp|cc)$")
NATIVE_SOURCE = ("Radicle/src/", "PluginEditTool/native/src/")
RUNTIME_ROOTS = ("Radicle/src/", "PluginEditTool/native/src/", "PluginEditTool/web/src/")
SHIPPED_ROOTS = RUNTIME_ROOTS + ("Radicle/include/", "Radicle/bindings/csharp/Radicle.Interop/",
                                 "Radicle/bindings/csharp/Radicle.FlashShim/", "PluginEditTool/native/apps/",
                                 "PluginEditTool/native/include/")
PARALLEL_NAME = re.compile(r"_(v2|old|legacy|prototype)\.", re.IGNORECASE)

TEST_IO = re.compile(r"\b(File\.ReadAllText|Directory\.GetFiles)\b")
TEST_FAKE = re.compile(r"Assert\.True\(\s*true\s*\)|\[\s*(Fact|Theory)\s*\(\s*Skip\b|\[\s*Ignore\b")
GTEST_FAKE = re.compile(r"\b(EXPECT|ASSERT)_TRUE\(\s*true\s*\)|\bDISABLED_\w")
UNFINISHED = re.compile(r"TODO:\s*implement", re.IGNORECASE)
EMPTY_CATCH = re.compile(r"\bcatch\s*(\([^)]*\))?\s*\{\s*\}")
PRAGMA = re.compile(r"#\s*pragma\s+warning\s*(?P<msvc>\(\s*)?disable\b(?P<rest>.*)")
DIAGNOSTIC_ID = re.compile(r"\b([A-Z]{2,}\d{3,}|\d{4})\b")
NOLINT = re.compile(r"\bNOLINT(?P<kind>NEXTLINE|BEGIN|END)?\b(?P<rest>.*)")
NOLINT_ARGS = re.compile(r"^\((?P<ids>[^)]*)\)(?P<reason>.*)")
PARTIAL_TYPE = re.compile(r"\bpartial\s+(?:class|struct|record|interface)\s+(?P<name>[A-Za-z_][A-Za-z0-9_]*)")
HUNK = re.compile(r"^@@ -(\d+)(?:,\d+)? \+(\d+)(?:,\d+)? @@")


@dataclass
class FileDiff:
    path: str
    old_path: str = None
    status: str = "modified"
    binary: bool = False
    patch_missing: bool = False
    added_count: int = 0
    removed_count: int = 0
    added: list = field(default_factory=list)
    hunks: list = field(default_factory=list)


@dataclass
class Report:
    errors: list = field(default_factory=list)
    warnings: list = field(default_factory=list)
    stats: dict = field(default_factory=dict)

    def error(self, message, path=None):
        self.errors.append((path, message))

    def warn(self, message, path=None):
        self.warnings.append((path, message))


def suffix(path):
    return PurePosixPath(path).suffix.lower()


def is_binary(diff):
    return diff.binary or suffix(diff.path) in BINARY


def is_ignored(diff):
    path, name = diff.path, PurePosixPath(diff.path).name
    parts = PurePosixPath(path).parts[:-1]
    return (is_binary(diff) or name in LOCK_NAMES or GENERATED.search(path) is not None
            or any(part in GENERATED_DIRS for part in parts) or path.startswith(SNAPSHOT_ROOTS))


def is_code(diff):
    name = PurePosixPath(diff.path).name
    return not is_ignored(diff) and (suffix(diff.path) in CODE or name in CODE_NAMES)


def is_test(path):
    pure = PurePosixPath(path)
    folders = [part.lower() for part in pure.parts[:-1]]
    return (path.startswith(TEST_ROOTS)
            or any(part in ("tests", "test") or part.endswith((".tests", ".test")) for part in folders)
            or TEST_NAME.search(pure.name) is not None
            or (CPP_TEST_NAME.search(pure.name) is not None and not path.startswith(NATIVE_SOURCE)))


def is_runtime(path):
    return path.startswith(RUNTIME_ROOTS) and not is_test(path)


def is_shipped(path):
    return path.startswith(SHIPPED_ROOTS) and not is_test(path)


def is_generated_cs(path):
    return path.endswith(".cs") and GENERATED.search(path) is not None


def read_hunks(diff, lines):
    hunk = None
    new_line = 0
    for line in lines:
        header = HUNK.match(line)
        if header:
            new_line = int(header.group(2))
            hunk = []
            diff.hunks.append(hunk)
            continue
        if hunk is None or line.startswith("\\"):
            continue
        if line.startswith("+"):
            diff.added.append((new_line, line[1:]))
            hunk.append((line[1:], new_line))
            new_line += 1
        elif line.startswith("-"):
            diff.removed_count += 1
        else:
            hunk.append((line[1:], None))
            new_line += 1
    diff.added_count = len(diff.added)


def strip_prefix(path, prefix):
    path = path.split("\t")[0]
    return None if path == "/dev/null" else path[len(prefix):] if path.startswith(prefix) else path


def parse_unified_diff(text):
    files, current, body = [], None, []

    def finish():
        if current is not None:
            read_hunks(current, body)
            files.append(current)

    for line in text.splitlines():
        if line.startswith("diff --git "):
            finish()
            old, _, new = line[len("diff --git a/"):].partition(" b/")
            current, body = FileDiff(path=new, old_path=old), []
        elif current is None:
            continue
        elif not body and line.startswith("new file mode"):
            current.status, current.old_path = "added", None
        elif not body and line.startswith("deleted file mode"):
            current.status = "removed"
        elif not body and line.startswith("rename to "):
            current.status, current.path = "renamed", line[len("rename to "):]
        elif not body and line.startswith("rename from "):
            current.old_path = line[len("rename from "):]
        elif not body and line.startswith("Binary files "):
            current.binary = True
        elif not body and line.startswith("--- "):
            old = strip_prefix(line[4:], "a/")
            if old is None:
                current.status, current.old_path = "added", None
        elif not body and line.startswith("+++ "):
            new = strip_prefix(line[4:], "b/")
            if new is None:
                current.status = "removed"
            else:
                current.path = new
        elif line.startswith("@@") or body:
            body.append(line)
    finish()
    return files


def from_api_file(item):
    diff = FileDiff(path=item["filename"], old_path=item.get("previous_filename") or item["filename"],
                    status=item.get("status", "modified"))
    if diff.status == "added":
        diff.old_path = None
    patch = item.get("patch")
    if patch is None:
        diff.patch_missing = True
        diff.added_count = int(item.get("additions", 0))
        diff.removed_count = int(item.get("deletions", 0))
        diff.binary = diff.added_count == 0 and diff.removed_count == 0 and diff.status != "renamed"
    else:
        read_hunks(diff, patch.splitlines())
    return diff


def scan_added(diff, report):
    path, ext, test = diff.path, suffix(diff.path), is_test(diff.path)
    runtime_code = is_shipped(path) and ext in CODE
    for line_no, text in diff.added:
        where = f"{path}:{line_no}"
        if ext == ".cs" and test and TEST_IO.search(text):
            report.error(f"{where} adds File.ReadAllText or Directory.GetFiles to a test; "
                         "test behavior instead of reading source or fixture folders", path)
        if ext == ".cs" and test and TEST_FAKE.search(text):
            report.error(f"{where} adds Assert.True(true), a skipped [Fact]/[Theory] or [Ignore]", path)
        if ext in CPP_CODE and test and GTEST_FAKE.search(text):
            report.error(f"{where} adds EXPECT_TRUE(true), ASSERT_TRUE(true) or a DISABLED_ test", path)
        if runtime_code and UNFINISHED.search(text):
            report.error(f"{where} adds an unimplemented TODO to runtime code", path)
        if ext == ".cs" or ext in CPP_CODE:
            pragma = PRAGMA.search(text)
            if pragma and not suppression_ok(pragma.group("rest")):
                report.error(f"{where} adds #pragma warning disable without a diagnostic ID and reason", path)
        if ext in CPP_CODE:
            nolint = NOLINT.search(text)
            if nolint and nolint.group("kind") != "END" and not nolint_ok(nolint.group("rest")):
                report.error(f"{where} adds NOLINT without a check name and reason", path)
    if runtime_code and ext in BRACE_CODE:
        for line_no in empty_catches(diff):
            report.error(f"{path}:{line_no} adds an empty catch block to runtime code", path)


def suppression_ok(rest):
    code, _, comment = split_comment(rest)
    return DIAGNOSTIC_ID.search(code) is not None and re.search(r"\w", comment) is not None


def split_comment(rest):
    match = re.search(r"//|/\*", rest)
    if match is None:
        return rest, "", ""
    return rest[:match.start()], match.group(), rest[match.end():]


def nolint_ok(rest):
    match = NOLINT_ARGS.match(rest)
    return (match is not None and match.group("ids").strip() != ""
            and re.search(r"\w", match.group("reason")) is not None)


def empty_catches(diff):
    found = []
    for hunk in diff.hunks:
        text, owners = "", []
        for content, line_no in hunk:
            text += content + "\n"
            owners.append((len(text), line_no))
        for match in EMPTY_CATCH.finditer(text):
            start = 0
            touched = []
            for end, line_no in owners:
                if end > match.start() and start < match.end() and line_no is not None:
                    touched.append(line_no)
                start = end
            if touched:
                found.append(touched[0])
    return found


def check_file_size(diff, report, old_lines):
    path = diff.path
    if suffix(path) not in SIZED_SOURCE or is_ignored(diff) or diff.status == "removed":
        return
    if diff.status == "added":
        size = diff.added_count
        if size > FAIL_FILE_LOC:
            report.error(f"{path} is a new file with {size} lines (hard cap {FAIL_FILE_LOC}); "
                         "extract a cohesive collaborator instead", path)
        elif size > WARN_FILE_LOC:
            report.warn(f"{path} is a new file with {size} lines (target under {WARN_FILE_LOC})", path)
        return
    if diff.added_count <= diff.removed_count:
        return
    before = old_lines(diff.old_path or path)
    if before is None:
        report.warn(f"{path} grows but its previous length could not be read", path)
        return
    after = before + diff.added_count - diff.removed_count
    if after > FAIL_FILE_LOC:
        report.error(f"{path} grows from {before} to {after} lines (hard cap {FAIL_FILE_LOC})", path)
    elif after > WARN_FILE_LOC:
        report.warn(f"{path} grows from {before} to {after} lines (target under {WARN_FILE_LOC})", path)


def check_splitting(files, report):
    owners = {}
    for diff in files:
        if (diff.status == "added" and is_runtime(diff.path) and is_code(diff)
                and not diff.patch_missing and diff.added_count < MICRO_FILE_LOC):
            report.warn(f"{diff.path} is a new {diff.added_count}-line file in runtime code; "
                        f"co-locate helpers under {MICRO_FILE_LOC} lines with their owner", diff.path)
        if not diff.path.endswith(".cs") or is_generated_cs(diff.path):
            continue
        stem = PurePosixPath(diff.path).name[:-len(".cs")]
        for line_no, text in diff.added:
            match = PARTIAL_TYPE.search(text)
            if match is None:
                continue
            name = match.group("name")
            owners.setdefault(name, set()).add(diff.path)
            if diff.status == "added" and stem != name:
                report.warn(f"{diff.path}:{line_no} splits partial type {name} into another file; "
                            "keep it cohesive or extract a collaborator", diff.path)
    for name, paths in sorted(owners.items()):
        if len(paths) > 1:
            report.warn(f"partial type {name} is declared in {len(paths)} files in this PR: "
                        f"{', '.join(sorted(paths))}")


def evaluate(files, labels, old_lines):
    report = Report()
    labels = set(labels)
    prod_added = prod_removed = test_added = new_test_files = changed = 0
    for diff in files:
        if is_ignored(diff):
            continue
        if diff.added_count > 0:
            changed += 1
        if diff.status in ("added", "renamed") and PARALLEL_NAME.search(PurePosixPath(diff.path).name):
            report.error(f"{diff.path} is a parallel _v2/_old/_legacy/_prototype file; "
                         "replace the original instead", diff.path)
        if not is_code(diff):
            continue
        if is_test(diff.path):
            test_added += diff.added_count
            new_test_files += diff.status == "added"
        else:
            prod_added += diff.added_count
            prod_removed += diff.removed_count
        if diff.patch_missing and diff.added_count:
            report.warn(f"{diff.path} has no patch from GitHub, so its added lines were not scanned", diff.path)
        scan_added(diff, report)
        check_file_size(diff, report, old_lines)
    check_splitting([diff for diff in files if not is_ignored(diff)], report)
    net_prod = max(0, prod_added - prod_removed)
    report.stats = {"net_prod": net_prod, "prod_added": prod_added, "test_added": test_added,
                    "files": changed, "new_test_files": new_test_files}
    size = f"{net_prod} net added prod LOC, {changed} changed files"
    if net_prod > FAIL_NET_PROD or changed > FAIL_FILES:
        if LARGE_LABEL in labels:
            report.warn(f"{size}: over the hard cap, allowed by {LARGE_LABEL}")
        else:
            report.error(f"{size}: over the hard cap ({FAIL_NET_PROD} LOC or {FAIL_FILES} files); "
                         f"split the PR or ask a maintainer for {LARGE_LABEL}")
    elif net_prod > WARN_NET_PROD or changed > WARN_FILES:
        report.warn(f"{size}: over the soft cap ({WARN_NET_PROD} LOC or {WARN_FILES} files)")
    bloated = test_added > TEST_LOC_FLOOR and test_added > TEST_RATIO * prod_added
    if bloated or new_test_files > MAX_NEW_TEST_FILES:
        text = (f"{test_added} added test LOC against {prod_added} added prod LOC, "
                f"{new_test_files} new test files")
        if BACKFILL_LABEL in labels:
            report.warn(f"test budget exceeded ({text}), allowed by {BACKFILL_LABEL}")
        else:
            report.error(f"test budget exceeded ({text}); add cases to existing suites or ask a "
                         f"maintainer for {BACKFILL_LABEL}")
    return report


def gh_api(*args, accept=None):
    argv = ["gh", "api", *args]
    if accept:
        argv[2:2] = ["-H", f"Accept: {accept}"]
    return subprocess.run(argv, check=True, capture_output=True, encoding="utf-8",
                           errors="replace").stdout


def count_lines(text):
    return text.count("\n") + (1 if text and not text.endswith("\n") else 0)


def github_input(repo, number):
    meta = json.loads(gh_api(f"repos/{repo}/pulls/{number}",
                             "--jq", "{base: .base.sha, labels: [.labels[].name]}"))
    raw = gh_api(f"repos/{repo}/pulls/{number}/files?per_page=100", "--paginate", "--jq", ".[]")
    files = [from_api_file(json.loads(line)) for line in raw.splitlines() if line.strip()]

    def old_lines(path):
        try:
            return count_lines(gh_api(f"repos/{repo}/contents/{quote(path)}?ref={meta['base']}",
                                      accept="application/vnd.github.raw"))
        except subprocess.CalledProcessError:
            return None

    return files, meta["labels"], old_lines


def diff_input(source, base):
    text = sys.stdin.read() if source == "-" else open(source, encoding="utf-8", errors="replace").read()

    def old_lines(path):
        if not base:
            return None
        try:
            return count_lines(subprocess.run(["git", "show", f"{base}:{path}"], check=True,
                                              capture_output=True, encoding="utf-8",
                                              errors="replace").stdout)
        except (OSError, subprocess.CalledProcessError):
            return None

    return parse_unified_diff(text), old_lines


def escape(value, prop=False):
    value = value.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")
    return value.replace(":", "%3A").replace(",", "%2C") if prop else value


def status_line(report):
    stats = report.stats
    if report.errors:
        first = report.errors[0][1]
        more = f" (+{len(report.errors) - 1} more)" if len(report.errors) > 1 else ""
        return {"state": "failure", "description": (first + more)[:140]}
    text = f"{stats['net_prod']} net prod LOC, {stats['files']} files, {len(report.warnings)} warnings"
    return {"state": "success", "description": text[:140]}


def print_report(report):
    in_actions = os.environ.get("GITHUB_ACTIONS") == "true"
    for kind, items in (("error", report.errors), ("warning", report.warnings)):
        for path, message in items:
            if in_actions:
                where = f" file={escape(path, prop=True)}" if path else ""
                print(f"::{kind}{where}::{escape(message)}")
            else:
                print(f"{kind}: {message}")
    stats = report.stats
    print(f"PR hygiene: {stats['net_prod']} net added prod LOC, {stats['test_added']} added test LOC, "
          f"{stats['files']} changed files, {len(report.errors)} errors, {len(report.warnings)} warnings")
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as out:
            out.write("### PR hygiene\n\n")
            out.write(f"Net added prod LOC {stats['net_prod']}, added test LOC {stats['test_added']}, "
                      f"changed files {stats['files']}.\n\n")
            for kind, items in (("Error", report.errors), ("Warning", report.warnings)):
                for _, message in items:
                    out.write(f"- **{kind}:** {message.replace(chr(10), ' ')}\n")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--repo")
    parser.add_argument("--pr", type=int)
    parser.add_argument("--diff")
    parser.add_argument("--base")
    parser.add_argument("--label", action="append", default=[])
    parser.add_argument("--status-line", action="store_true")
    args = parser.parse_args(argv)
    if args.diff:
        files, old_lines = diff_input(args.diff, args.base)
        labels = args.label
    elif args.repo and args.pr:
        files, labels, old_lines = github_input(args.repo, args.pr)
    else:
        parser.error("give --repo and --pr, or --diff")
    report = evaluate(files, labels, old_lines)
    if args.status_line:
        print(json.dumps(status_line(report)))
        return 0
    print_report(report)
    return 1 if report.errors else 0


if __name__ == "__main__":
    sys.exit(main())
