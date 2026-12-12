import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import table_parts  # noqa: E402

OUTPUT = Path("generated_demo.cpp")


def source(rows):
    lines = [
        "// Constraint: generated for the test.",
        '#include "demo.hpp"',
        "",
        "#include <array>",
        "#include <cstdint>",
        "",
        "namespace fo4::schema {",
        "namespace {",
        "",
        "constexpr std::uint8_t k_pool_0[1] = {0x00};",
        "constexpr std::uint8_t k_pool_1[1] = {0x01};",
        "constexpr Row k_generated_big[] = {",
    ]
    lines += [f"  {{{index}, k_pool_{index % 2}}}," for index in range(rows)]
    lines += ["};", "", "constexpr Row k_generated_small[] = {", "  {7, nullptr},", "};", "", "}  // namespace", "",
              "std::span<const Row> generated_big() noexcept { return k_generated_big; }",
              "std::span<const Row> generated_small() noexcept { return k_generated_small; }",
              "", "}  // namespace fo4::schema"]
    return "\n".join(lines) + "\n"


class SplitFilesTests(unittest.TestCase):
    def test_a_table_within_the_cap_stays_one_file(self):
        text = source(10)
        self.assertEqual(table_parts.split_files(text, OUTPUT, cap=10), {OUTPUT: text})

    def test_a_long_table_is_split_into_ordered_parts_behind_one_accessor(self):
        files = table_parts.split_files(source(25), OUTPUT, cap=10)
        self.assertEqual([path.name for path in files],
                         ["generated_demo_0.cpp", "generated_demo_1.cpp", "generated_demo_2.cpp",
                          "generated_demo.cpp"])
        rows = []
        for path in list(files)[:3]:
            rows += [line for line in files[path].splitlines() if line.startswith("  {")]
        self.assertEqual(rows, [f"  {{{index}, k_pool_{index % 2}}}," for index in range(25)])
        main = files[OUTPUT]
        self.assertIn("std::array<Row, 25> rows;", main)
        self.assertIn("for (const auto part : {generated_big_part_0(), generated_big_part_1(), "
                      "generated_big_part_2()})", main)
        self.assertIn("#include <algorithm>\n#include <array>", main)
        self.assertIn("generated_small() noexcept { return k_generated_small; }", main)
        self.assertNotIn("k_pool_", main)

    def test_each_part_keeps_only_the_pooled_rows_it_uses(self):
        files = table_parts.split_files(source(25), OUTPUT, cap=1)
        first = files[OUTPUT.with_name("generated_demo_0.cpp")]
        self.assertIn("k_pool_0", first)
        self.assertNotIn("k_pool_1", first)

    def test_a_split_table_needs_a_one_line_accessor(self):
        text = source(25).replace("generated_big() noexcept { return k_generated_big; }",
                                  "generated_big() noexcept { return {}; }")
        with self.assertRaisesRegex(ValueError, "no one-line accessor"):
            table_parts.split_files(text, OUTPUT, cap=10)

    def test_a_part_over_the_line_limit_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "over 1000"):
            table_parts.split_files(source(2000), OUTPUT, cap=1500)


class RunTests(unittest.TestCase):
    def test_check_reports_stale_missing_and_orphan_parts_and_the_writer_repairs_them(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "generated_demo.cpp"
            files = table_parts.split_files(source(25), output, cap=10)
            self.assertEqual(table_parts.run(files, output, False, "demo"), 0)
            self.assertEqual(table_parts.run(files, output, True, "demo"), 0)
            orphan = output.with_name("generated_demo_9.cpp")
            orphan.write_text("x", encoding="utf-8")
            output.with_name("generated_demo_1.cpp").unlink()
            output.write_text("drift", encoding="utf-8")
            self.assertEqual(table_parts.run(files, output, True, "demo"), 1)
            self.assertEqual(table_parts.run(files, output, False, "demo"), 0)
            self.assertFalse(orphan.exists())
            self.assertEqual(table_parts.run(files, output, True, "demo"), 0)


if __name__ == "__main__":
    unittest.main()
