#!/usr/bin/env python3
"""Fail CI when Radicle state modules introduce mutable global or static singleton state."""

from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

SCANNED_MODULES = ("actor_state", "quest", "save", "papyrus")
SCANNED_DIRS = tuple(
    (base, module)
    for base in ("include/fo4", "src")
    for module in SCANNED_MODULES
)

KNOWN_MUTABLE_GLOBALS = frozenset({
    ("src/papyrus/workspace/secure_source_snapshot.cpp", "readHook"),
    ("src/papyrus/workspace/secure_source_snapshot.cpp", "beforeOpenHook"),
    ("src/papyrus/workspace/secure_source_snapshot_windows.cpp", "beforeOpenHook"),
    ("src/papyrus/workspace/secure_source_snapshot_windows.cpp", "readHook"),
    ("src/papyrus/workspace/secure_source_snapshot_windows.cpp", "afterDirectoryOpenHook"),
})

NON_VAR_PREFIX = re.compile(
    r"^(?:using|typedef|static_assert|namespace|friend|return|throw|delete|"
    r"co_return|co_yield|case|default|goto|break|continue|asm|__asm__)\b"
)
TYPE_DEF_PREFIX = re.compile(
    r"^(?:template\s*<[^>]*>\s*)?(?:class|struct|union|enum(?:\s+class|\s+struct)?)\b"
)
TYPE_BLOCK_HEADER = re.compile(
    r"\b(?:class|struct|union|enum(?:\s+class|\s+struct)?)\b"
    r"(?:\s+\[\[[^\]]*\]\])*"
    r"(?:\s+[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*)?"
    r"(?:\s+final)?"
    r"(?:\s*:\s*[^{;]*)?\s*$"
)
EXTERN_LANG_BLOCK = re.compile(r'\bextern\s+""\s*$')
ACCESS_LABEL = re.compile(r"^(?:(?:public|private|protected)\s*:\s*)+")
ATTRIBUTE_PREFIX = re.compile(r"^(?:\[\[[^\]]*\]\]\s*)+")
FUNC_PTR_DECL = re.compile(r"\(\s*\*\s*([A-Za-z_]\w*)\s*\)")
IDENT = re.compile(r"[A-Za-z_]\w*")
QUALIFIER_TOKENS = frozenset({
    "static", "extern", "inline", "thread_local", "const", "constexpr",
    "constinit", "volatile", "mutable", "register", "unsigned", "signed",
    "short", "long", "struct", "class", "enum", "union", "typename", "auto",
})


def annotation(file: str | None, message: str, line: int | None = None) -> str:
    def escape(text: str, property_value: bool) -> str:
        text = text.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")
        return text.replace(":", "%3A").replace(",", "%2C") if property_value else text

    parts = []
    if file is not None:
        parts.append(f"file={escape(file, True)}")
    if line is not None:
        parts.append(f"line={line}")
    props = f" {','.join(parts)}" if parts else ""
    return f"::error{props}::{escape(message, False)}"


def posix(path: Path, root: Path) -> str:
    return path.relative_to(root).as_posix()


def strip_comments_and_strings(text: str) -> str:
    out: list[str] = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == "/" and i + 1 < n and text[i + 1] == "/":
            i += 2
            while i < n and text[i] != "\n":
                i += 1
            continue
        if c == "/" and i + 1 < n and text[i + 1] == "*":
            i += 2
            while i + 1 < n and not (text[i] == "*" and text[i + 1] == "/"):
                if text[i] == "\n":
                    out.append("\n")
                i += 1
            i += 2
            out.append(" ")
            continue
        if c == "R" and i + 1 < n and text[i + 1] == '"':
            if i == 0 or not (text[i - 1].isalnum() or text[i - 1] == "_"):
                j = i + 2
                while j < n and text[j] != "(" and text[j] != "\n":
                    j += 1
                if j < n and text[j] == "(":
                    delim = text[i + 2 : j]
                    end_marker = f"){delim}\""
                    end = text.find(end_marker, j + 1)
                    if end != -1:
                        out.append('""')
                        out.append("\n" * text[j + 1 : end].count("\n"))
                        i = end + len(end_marker)
                        continue
        if c in ('"', "'"):
            q = c
            out.append(q)
            i += 1
            while i < n:
                if text[i] == "\\" and i + 1 < n:
                    if text[i + 1] == "\n":
                        out.append("\n")
                    i += 2
                    continue
                if text[i] == q:
                    out.append(q)
                    i += 1
                    break
                if text[i] == "\n":
                    out.append("\n")
                i += 1
            continue
        out.append(c)
        i += 1

    cleaned_lines: list[str] = []
    in_preproc = False
    for line in "".join(out).splitlines():
        if in_preproc:
            cleaned_lines.append("")
            in_preproc = line.rstrip().endswith("\\")
            continue
        if line.lstrip().startswith("#"):
            cleaned_lines.append("")
            in_preproc = line.rstrip().endswith("\\")
            continue
        cleaned_lines.append(line)
    return "\n".join(cleaned_lines)


def strip_template_args(text: str) -> str:
    out: list[str] = []
    depth = 0
    for ch in text:
        if ch == "<":
            depth += 1
            out.append(" ")
        elif ch == ">" and depth > 0:
            depth -= 1
            out.append(" ")
        elif depth == 0:
            out.append(ch)
    return "".join(out)


def split_decl_head(stmt: str) -> str:
    angle = 0
    paren = 0
    for idx, ch in enumerate(stmt):
        if ch == "<":
            angle += 1
        elif ch == ">" and angle > 0:
            angle -= 1
        elif ch == "(":
            paren += 1
        elif ch == ")" and paren > 0:
            paren -= 1
        elif angle == 0 and paren == 0 and ch in ("=", "{"):
            return stmt[:idx].strip()
    return stmt.strip()


def is_const_variable(decl_head: str) -> bool:
    flat = strip_template_args(decl_head)
    if re.search(r"\bconstexpr\b", flat):
        return True
    if not re.search(r"\bconst\b", flat):
        return False
    without_fn_ptr = FUNC_PTR_DECL.sub(" ", flat)
    if "*" in without_fn_ptr:
        tail = without_fn_ptr.rsplit("*", 1)[1]
        return bool(re.search(r"\bconst\b", tail))
    return True


def extract_symbol_name(decl_head: str) -> str | None:
    fn_match = FUNC_PTR_DECL.search(decl_head)
    if fn_match:
        return fn_match.group(1)
    flat = strip_template_args(decl_head)
    if "(" in flat:
        flat = flat.split("(", 1)[0]
    if "[" in flat:
        flat = flat.split("[", 1)[0]
    idents = IDENT.findall(flat)
    for name in reversed(idents):
        if name not in QUALIFIER_TOKENS:
            return name
    return None


def is_mutable_state_declaration(stmt: str, scope: str) -> tuple[bool, str | None]:
    s = ACCESS_LABEL.sub("", stmt.strip())
    s = ATTRIBUTE_PREFIX.sub("", s).strip()
    if not s or NON_VAR_PREFIX.match(s):
        return False, None
    if EXTERN_LANG_BLOCK.match(s):
        return False, None

    decl_head = split_decl_head(s)
    if not decl_head:
        return False, None

    if TYPE_DEF_PREFIX.match(decl_head) and "=" not in s and "{" not in s:
        after_kw = TYPE_DEF_PREFIX.sub("", decl_head, count=1).strip()
        if ":" in after_kw or len(IDENT.findall(strip_template_args(after_kw))) <= 1:
            return False, None

    has_static = bool(re.search(r"\bstatic\b", decl_head))
    has_extern = bool(re.search(r"\bextern\b", decl_head))
    if scope == "type":
        if not has_static:
            return False, None
    elif scope == "block":
        if not (has_static or has_extern):
            return False, None
        if not re.match(
            r"^(?:(?:inline|const|constexpr|constinit|volatile|thread_local|static|extern)\s+)*"
            r"(?:static|extern)\b",
            decl_head,
        ):
            return False, None
    elif scope != "ns":
        return False, None

    if "(" in decl_head and not FUNC_PTR_DECL.search(decl_head):
        if scope in ("ns", "type") or (scope == "block" and has_extern and not has_static):
            return False, None

    if re.search(r"\bthread_local\b", decl_head):
        return False, None
    if is_const_variable(decl_head):
        return False, None

    symbol = extract_symbol_name(decl_head)
    if symbol is None:
        return False, None

    flat = strip_template_args(decl_head)
    if "(" in flat and not FUNC_PTR_DECL.search(flat):
        flat = flat.split("(", 1)[0]
    if "[" in flat:
        flat = flat.split("[", 1)[0]
    if len(IDENT.findall(flat)) < 2:
        return False, None

    return True, symbol


def scan_text(text: str, rel_path: str) -> list[tuple[int, str, str]]:
    clean = strip_comments_and_strings(text)
    findings: list[tuple[int, str, str]] = []

    scope_stack: list[str] = []
    buf: list[str] = []
    buf_line = 1
    paren_depth = 0
    init_brace_depth = 0

    def current_scope() -> str:
        if not scope_stack or all(s == "ns" for s in scope_stack):
            return "ns"
        return scope_stack[-1]

    for lineno, line in enumerate(clean.splitlines(), 1):
        for ch in line:
            if ch == "(":
                paren_depth += 1
                if not buf:
                    buf_line = lineno
                buf.append(ch)
            elif ch == ")":
                if paren_depth > 0:
                    paren_depth -= 1
                buf.append(ch)
            elif ch == "{" and paren_depth == 0:
                if init_brace_depth > 0:
                    init_brace_depth += 1
                    buf.append(ch)
                    continue
                prefix = " ".join("".join(buf).split())
                prefix_clean = ATTRIBUTE_PREFIX.sub("", ACCESS_LABEL.sub("", prefix)).strip()
                scope = current_scope()
                if "=" in prefix_clean:
                    init_brace_depth = 1
                    buf.append(ch)
                elif scope == "ns":
                    if re.search(r"\bnamespace\b", prefix_clean) or EXTERN_LANG_BLOCK.match(prefix_clean):
                        scope_stack.append("ns")
                        buf.clear()
                    elif TYPE_BLOCK_HEADER.search(prefix_clean):
                        scope_stack.append("type")
                        buf.clear()
                    elif ")" in prefix_clean:
                        scope_stack.append("block")
                        buf.clear()
                    else:
                        init_brace_depth = 1
                        buf.append(ch)
                elif scope == "type":
                    if TYPE_BLOCK_HEADER.search(prefix_clean):
                        scope_stack.append("type")
                        buf.clear()
                    elif ")" in prefix_clean:
                        scope_stack.append("block")
                        buf.clear()
                    else:
                        init_brace_depth = 1
                        buf.append(ch)
                else:
                    if TYPE_BLOCK_HEADER.search(prefix_clean):
                        scope_stack.append("type")
                        buf.clear()
                    elif (
                        not prefix_clean
                        or ")" in prefix_clean
                        or re.search(r"\b(?:else|do|try)\s*$", prefix_clean)
                    ):
                        scope_stack.append("block")
                        buf.clear()
                    else:
                        init_brace_depth = 1
                        buf.append(ch)
            elif ch == "}" and paren_depth == 0:
                if init_brace_depth > 0:
                    init_brace_depth -= 1
                    buf.append(ch)
                else:
                    if scope_stack:
                        scope_stack.pop()
                    buf.clear()
            elif ch == ";" and paren_depth == 0 and init_brace_depth == 0:
                stmt = " ".join("".join(buf).split())
                if stmt:
                    scope = current_scope()
                    bad, symbol = is_mutable_state_declaration(stmt, scope)
                    if bad and symbol is not None:
                        if (rel_path, symbol) not in KNOWN_MUTABLE_GLOBALS:
                            findings.append((buf_line, symbol, scope))
                buf.clear()
            else:
                if not buf and not ch.isspace():
                    buf_line = lineno
                if buf or not ch.isspace():
                    buf.append(ch)
        if buf:
            buf.append(" ")

    return findings


def state_boundary_violations(root: Path = ROOT) -> list[str]:
    files: list[Path] = []
    problems: list[str] = []
    for base, module in SCANNED_DIRS:
        directory = root / base / module
        rel_dir = f"{base}/{module}"
        if not directory.is_dir():
            problems.append(
                annotation(
                    rel_dir,
                    f"expected Radicle state-boundary directory '{rel_dir}' is missing; "
                    "update SCANNED_MODULES/SCANNED_DIRS in Radicle/tools/check_state_boundary.py if a module moved.",
                )
            )
            continue
        patterns = ("*.hpp", "*.h") if base == "include/fo4" else ("*.cpp", "*.hpp", "*.h")
        dir_files = sorted({path for pattern in patterns for path in directory.rglob(pattern)})
        if not dir_files:
            problems.append(
                annotation(
                    rel_dir,
                    f"expected Radicle state-boundary directory '{rel_dir}' contains no C/C++ files; "
                    "update SCANNED_MODULES/SCANNED_DIRS in Radicle/tools/check_state_boundary.py if a module moved.",
                )
            )
            continue
        files.extend(dir_files)

    scope_labels = {
        "ns": "namespace-scope mutable global",
        "type": "non-const static class member",
        "block": "non-const function-local static",
    }
    for path in sorted(set(files)):
        rel = posix(path, root)
        text = path.read_text(encoding="utf-8", errors="ignore")
        for lineno, symbol, scope in scan_text(text, rel):
            kind = scope_labels.get(scope, "mutable static/global state")
            problems.append(
                annotation(
                    rel,
                    f"{rel}:{lineno}: {kind} '{symbol}' violates Radicle state boundary; "
                    "keep mutable live game/quest/save state in OpenCw.Simulation (or mark immutable data const/constexpr, "
                    "or use thread_local for scratch error buffers).",
                    line=lineno,
                )
            )
    print(f"state-boundary: {len(files)} files checked, {len(KNOWN_MUTABLE_GLOBALS)} baselined test hooks")
    return problems


def main() -> int:
    problems = state_boundary_violations()
    for problem in problems:
        print(problem, file=sys.stderr)
    return 1 if problems else 0


if __name__ == "__main__":
    raise SystemExit(main())
