import re
from pathlib import Path

PART_ROW_CAP = 600
MAX_FILE_LINES = 1000
ARRAY_OPEN = re.compile(r"^constexpr (?P<type>.+?) (?P<name>k_\w+)\[\d*\] = \{$")
ONE_LINE = re.compile(r"^constexpr .+? (?P<name>k_\w+)\[\d*\] = \{.*\};$")
ACCESSOR = re.compile(r"^std::span<const (?P<type>.+)> (?P<accessor>generated_\w+)\(\) noexcept \{ return (?P<name>k_\w+); \}$")


def parse_body(body):
    items = []
    index = 0
    while index < len(body):
        line = body[index]
        opened = ARRAY_OPEN.match(line)
        single = ONE_LINE.match(line)
        if opened and not single:
            end = body.index("};", index)
            items.append({"kind": "array", "type": opened["type"], "name": opened["name"], "rows": body[index + 1:end]})
            index = end + 1
            continue
        items.append({"kind": "one" if single else "raw", "name": single["name"] if single else None, "line": line})
        index += 1
    return items


def part_name(name: str, index: int) -> str:
    return f"{name}_part_{index}"


def accessor_name(name: str) -> str:
    return name.replace("k_generated_", "generated_", 1)


def split_files(text: str, output: Path, cap: int = PART_ROW_CAP):
    lines = text.split("\n")
    start = lines.index("namespace {")
    end = lines.index("}  // namespace")
    prefix, body, suffix = lines[:start], lines[start + 1:end], lines[end + 1:]
    items = parse_body(body)
    big = [item for item in items if item["kind"] == "array" and len(item["rows"]) > cap]
    if not big:
        return {output: text}

    accessors = {}
    for line in suffix:
        found = ACCESSOR.match(line)
        if found:
            accessors[found["name"]] = found
    for item in big:
        if item["name"] not in accessors:
            raise ValueError(f"{item['name']} has no one-line accessor to split behind")

    def used(names_text):
        return [item["line"] for item in items if item["kind"] == "one" and re.search(rf"\b{item['name']}\b", names_text)]

    files = {}
    declarations = []
    combiners = {}
    number = 0
    for item in big:
        chunks = [item["rows"][at:at + cap] for at in range(0, len(item["rows"]), cap)]
        calls = []
        for index, chunk in enumerate(chunks):
            name = part_name(item["name"], index)
            accessor = accessor_name(name)
            declaration = f"std::span<const {item['type']}> {accessor}() noexcept"
            declarations.append(declaration + ";")
            calls.append(f"{accessor}()")
            file_lines = (prefix + ["namespace {", ""] + used("\n".join(chunk)) + [f"constexpr {item['type']} {name}[] = {{"] +
                          chunk + ["};", "", "}  // namespace", "", f"{declaration} {{ return {name}; }}", "",
                          "}  // namespace fo4::schema"])
            if len(file_lines) > MAX_FILE_LINES:
                raise ValueError(f"{output.stem}_{number}.cpp would have {len(file_lines)} lines, over {MAX_FILE_LINES}")
            files[output.with_name(f"{output.stem}_{number}.cpp")] = "\n".join(file_lines) + "\n"
            number += 1
        struct = "Table_" + accessor_name(item["name"])
        combiners[item["name"]] = [
            f"struct {struct} {{",
            f"  std::array<{item['type']}, {len(item['rows'])}> rows;",
            f"  {struct}() {{",
            "    auto out = rows.begin();",
            "    for (const auto part : {" + ", ".join(calls) + "})",
            "      out = std::copy(part.begin(), part.end(), out);",
            "  }",
            "};",
            struct,
        ]

    kept_rows = "\n".join(row for item in items if item["kind"] == "array" and item["name"] not in combiners for row in item["rows"])
    main_body = []
    for item in items:
        if item["kind"] == "array" and item["name"] in combiners:
            main_body += combiners[item["name"]][:-1]
        elif item["kind"] == "array":
            main_body += [f"constexpr {item['type']} {item['name']}[] = {{"] + item["rows"] + ["};"]
        elif item["kind"] == "one":
            if re.search(rf"\b{item['name']}\b", kept_rows):
                main_body.append(item["line"])
        else:
            main_body.append(item["line"])

    main_suffix = []
    for line in suffix:
        found = ACCESSOR.match(line)
        if found and found["name"] in combiners:
            struct = combiners[found["name"]][-1]
            main_suffix += [f"std::span<const {found['type']}> {found['accessor']}() noexcept {{",
                            f"  static const {struct} table;", "  return table.rows;", "}"]
        else:
            main_suffix.append(line)

    main_prefix = list(prefix)
    main_prefix.insert(main_prefix.index("#include <array>"), "#include <algorithm>")
    spans = main_prefix.index("namespace fo4::schema {") + 1
    main_prefix[spans:spans] = declarations + [""]
    files[output] = "\n".join(main_prefix + ["namespace {"] + main_body + ["}  // namespace"] + main_suffix)
    if len(files[output].split("\n")) > MAX_FILE_LINES:
        raise ValueError(f"{output.name} would have {len(files[output].split(chr(10)))} lines, over {MAX_FILE_LINES}")
    return files


def stale_part_files(files, output: Path):
    return sorted(path for path in output.parent.glob(f"{output.stem}_[0-9]*.cpp") if path not in files)


def run(files, output: Path, check: bool, label: str) -> int:
    stale = [path for path, text in files.items() if not path.exists() or path.read_text(encoding="utf-8") != text]
    orphans = stale_part_files(files, output)
    if check:
        for path in stale:
            print(f"generated {label} is stale: {path}")
        for path in orphans:
            print(f"generated {label} has an orphan part: {path}")
        return 1 if stale or orphans else 0
    output.parent.mkdir(parents=True, exist_ok=True)
    for path, text in files.items():
        with path.open("w", encoding="utf-8", newline="\n") as handle:
            handle.write(text)
    for path in orphans:
        path.unlink()
    return 0
