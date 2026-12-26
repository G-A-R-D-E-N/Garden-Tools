import unittest

import check_abi_version_collision as check

HEADER_TEXT = ("#ifndef FO4_C_API_H\n"
               "  #define RADICLE_ABI_MAJOR 1u\n"
               "#define RADICLE_ABI_MINOR 517u // note\r\n"
               "#define RADICLE_ABI_VERSION (RADICLE_ABI_MAJOR * 100000u + RADICLE_ABI_MINOR)\n")
HEADERS = ["Radicle/include/fo4/c_api.h"]


class ReadVersionTest(unittest.TestCase):
    def test_reads_major_and_minor_with_suffix_indent_comment_and_crlf(self):
        self.assertEqual((1, 517), check.read_version(HEADER_TEXT))

    def test_the_old_single_integer_header_has_no_version(self):
        self.assertIsNone(check.read_version("#define RADICLE_ABI_VERSION 516u\n"))

    def test_a_header_with_only_one_part_has_no_version(self):
        self.assertIsNone(check.read_version("#define RADICLE_ABI_MAJOR 1u\n"))

    def test_an_expression_is_not_a_plain_number(self):
        self.assertIsNone(check.read_version("#define RADICLE_ABI_MAJOR 1u\n#define RADICLE_ABI_MINOR (2u + 3u)\n"))


MINOR_BUMP_DIFF = """\
--- a/Radicle/include/fo4/c_api.h
+++ b/Radicle/include/fo4/c_api.h
@@ -14,4 +14,4 @@
-{OPEN} old rule text
-
+{OPEN} new rule text
+
 typedef int unchanged_t;
-#define RADICLE_ABI_MINOR 517u
+#define RADICLE_ABI_MINOR 518u
@@ -45,0 +46 @@
+RADICLE_API uint32_t radicle_new_export(void);
""".replace("{OPEN}", "/" + "*")

SIGNATURE_DIFF = MINOR_BUMP_DIFF + """\
@@ -60 +61 @@
-int a(void);
+int a(int);
"""


ENUM_BASE = {"x.h": "enum E {\n  X,\n  A = 5\n};\n"}
ENUM_IMPLICIT_BASE = {"x.h": "enum E {\n  X,\n  A\n};\n"}


class DeletedLinesTest(unittest.TestCase):
    def test_version_defines_comments_blanks_and_additions_count_nothing(self):
        self.assertEqual(0, check.deleted_lines(MINOR_BUMP_DIFF))

    def test_a_deleted_signature_counts(self):
        self.assertEqual(1, check.deleted_lines("--- a/x.h\n+++ b/x.h\n@@ -1 +1 @@\n-int a(void);\n+int a(int);\n"))

    def test_a_trailing_comma_before_a_new_enum_value_counts_nothing(self):
        diff = "--- a/x.h\n+++ b/x.h\n@@ -3 +3,2 @@\n-  A = 5\n+  A = 5,\n+  B = 6\n"
        self.assertEqual(0, check.deleted_lines(diff, ENUM_BASE))

    def test_a_trailing_comma_outside_an_enum_still_counts(self):
        diff = "--- a/x.h\n+++ b/x.h\n@@ -2 +2,2 @@\n-  A\n+  A,\n+  B\n"
        non_enum = {"x.h": "int vals[] = {\n  A\n};\n"}
        self.assertEqual(1, check.deleted_lines(diff, non_enum))
        self.assertEqual(1, check.deleted_lines(diff))

    def test_a_renumbered_enum_value_still_counts(self):
        diff = "--- a/x.h\n+++ b/x.h\n@@ -3 +3,2 @@\n-  A = 5\n+  A = 6,\n+  B = 7\n"
        self.assertEqual(1, check.deleted_lines(diff, ENUM_BASE))

    def test_an_added_line_excuses_only_one_deletion(self):
        diff = "--- a/x.h\n+++ b/x.h\n@@ -2,2 +2,2 @@\n-  A\n-  A\n+  A,\n+  B\n"
        self.assertEqual(1, check.deleted_lines(diff, ENUM_IMPLICIT_BASE))

    def test_an_appended_value_too_wide_for_an_int_still_counts(self):
        for value in ("0x100000000", "4294967296", "1ull << 40", "BIG", "-1u", "-1U", "-0x1u"):
            diff = "--- a/x.h\n+++ b/x.h\n@@ -3 +3,2 @@\n-  A\n+  A,\n+  B = {}\n".format(value)
            self.assertEqual(1, check.deleted_lines(diff, ENUM_IMPLICIT_BASE), value)
        for value in ("-1", "1u", "0x10U"):
            diff = "--- a/x.h\n+++ b/x.h\n@@ -3 +3,2 @@\n-  A\n+  A,\n+  B = {}\n".format(value)
            self.assertEqual(0, check.deleted_lines(diff, ENUM_IMPLICIT_BASE), value)

    def test_an_implicit_appended_value_after_int_max_still_counts(self):
        for last_val in ("2147483647", "0xffffffff"):
            base = {"x.h": "enum E {{\n  A = {}\n}};\n".format(last_val)}
            diff = "--- a/x.h\n+++ b/x.h\n@@ -2 +2,2 @@\n-  A = {0}\n+  A = {0},\n+  B\n".format(last_val)
            self.assertEqual(1, check.deleted_lines(diff, base), last_val)

    def test_a_guard_added_in_another_hunk_of_the_file_still_counts(self):
        header = "diff --git a/x.h b/x.h\n--- a/x.h\n+++ b/x.h\n"
        append = "@@ -3 +4,2 @@\n-  A\n+  A,\n+  B\n"
        self.assertEqual(1, check.deleted_lines(
            header + "@@ -1,0 +2 @@\n+#if X\n" + append + "@@ -5,0 +8 @@\n+#endif\n", ENUM_IMPLICIT_BASE))
        other = "diff --git a/y.h b/y.h\n--- a/y.h\n+++ b/y.h\n@@ -1,0 +2 @@\n+#if X\n"
        self.assertEqual(0, check.deleted_lines(header + append + other, ENUM_IMPLICIT_BASE))

    def test_a_trailing_comma_on_a_parameter_still_counts(self):
        diff = "--- a/x.h\n+++ b/x.h\n@@ -1 +1,2 @@\n-    int a\n+    int a,\n+    int b\n"
        self.assertEqual(1, check.deleted_lines(diff))

    def test_a_matching_line_elsewhere_in_the_hunk_does_not_hide_a_renumber(self):
        diff = "--- a/x.h\n+++ b/x.h\n@@ -3 +3,2 @@\n-  A = 5\n+  A = 6,\n+  A = 5,\n"
        self.assertEqual(1, check.deleted_lines(diff, ENUM_BASE))

    def test_a_value_inserted_before_an_implicit_one_still_counts(self):
        diff = "--- a/x.h\n+++ b/x.h\n@@ -3 +3,3 @@\n-  A\n+  B,\n+  A,\n+  C\n"
        self.assertEqual(1, check.deleted_lines(diff, ENUM_IMPLICIT_BASE))

    def test_an_earlier_hunk_insertion_in_same_enum_still_counts(self):
        diff = ("diff --git a/x.h b/x.h\n--- a/x.h\n+++ b/x.h\n"
                "@@ -2,0 +3 @@\n+  Y,\n"
                "@@ -3 +4,2 @@\n-  A\n+  A,\n+  C\n")
        self.assertEqual(1, check.deleted_lines(diff, ENUM_IMPLICIT_BASE))

    def test_a_comma_next_to_a_new_preprocessor_guard_still_counts(self):
        diff = "--- a/x.h\n+++ b/x.h\n@@ -3 +3,3 @@\n-  A\n+  A,\n+  B\n+#endif\n"
        self.assertEqual(1, check.deleted_lines(diff, ENUM_IMPLICIT_BASE))

    def test_an_empty_diff_counts_nothing(self):
        self.assertEqual(0, check.deleted_lines(""))

    def test_a_minor_bump_diff_needs_no_major(self):
        self.assertEqual([], check.problems((1, 518), (1, 517), HEADERS, check.deleted_lines(MINOR_BUMP_DIFF)))

    def test_the_same_diff_with_a_deleted_signature_needs_a_major(self):
        found = check.problems((1, 518), (1, 517), HEADERS, check.deleted_lines(SIGNATURE_DIFF))
        self.assertEqual(1, len(found))
        self.assertIn("bump RADICLE_ABI_MAJOR", found[0])


class ProblemsTest(unittest.TestCase):
    def test_a_missing_version_fails(self):
        self.assertEqual(1, len(check.problems(None, (1, 517), HEADERS)))

    def test_a_minor_at_the_limit_fails(self):
        self.assertEqual(1, len(check.problems((1, check.MINOR_LIMIT), (1, 517), HEADERS)))

    def test_a_lower_minor_with_a_changed_header_fails(self):
        self.assertEqual(1, len(check.problems((1, 516), (1, 517), HEADERS)))

    def test_a_lower_version_without_a_header_change_passes(self):
        self.assertEqual([], check.problems((1, 516), (1, 517), []))

    def test_unchanged_headers_with_the_same_version_pass(self):
        self.assertEqual([], check.problems((1, 517), (1, 517), []))

    def test_a_changed_header_with_the_same_version_fails(self):
        found = check.problems((1, 517), (1, 517), HEADERS)
        self.assertEqual(1, len(found))
        self.assertIn("keeps ABI 1.517; bump RADICLE_ABI_MINOR (or MAJOR)", found[0])

    def test_a_changed_header_with_a_minor_bump_passes(self):
        self.assertEqual([], check.problems((1, 518), (1, 517), HEADERS))

    def test_a_downgrade_with_a_changed_header_fails(self):
        self.assertEqual(1, len(check.problems((1, 516), (1, 517), HEADERS)))
        self.assertEqual(1, len(check.problems((0, 900), (1, 517), HEADERS)))

    def test_deleted_header_lines_need_a_major_bump(self):
        self.assertEqual(1, len(check.problems((1, 518), (1, 517), HEADERS, deleted=3)))
        self.assertEqual([], check.problems((2, 0), (1, 517), HEADERS, deleted=3))
        self.assertEqual([], check.problems((1, 518), (1, 517), HEADERS, deleted=0))

    def test_a_higher_major_may_restart_the_minor(self):
        self.assertEqual([], check.problems((2, 0), (1, 517), HEADERS))

    def test_a_base_without_major_and_minor_cannot_be_compared(self):
        self.assertEqual([], check.problems((1, 517), None, HEADERS))


if __name__ == "__main__":
    unittest.main()
