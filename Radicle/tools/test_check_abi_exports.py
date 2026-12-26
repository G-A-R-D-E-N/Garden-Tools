#!/usr/bin/env python3
import contextlib
import io
import tempfile
import unittest
from pathlib import Path

import check_abi_exports

HEADER = """#define RADICLE_API __declspec(dllexport)
#define RADICLE_ABI_MAJOR {major}u
/* RADICLE_API int radicle_commented(void); */
RADICLE_API int radicle_first(void);
RADICLE_API const char* radicle_second(
    int value);
"""


class CheckAbiExportsTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        root = Path(directory.name)
        (root / "fo4").mkdir()
        self.header = root / "fo4" / "c_api.h"
        self.inventory = root / "abi_exports.txt"
        self.args = ["--include-dir", str(root), "--inventory", str(self.inventory)]
        self.declare(HEADER.format(major=7))
        self.assertEqual(self.run_check("--write")[0], 0)

    def declare(self, text):
        self.header.write_text(text, encoding="utf-8")

    def run_check(self, *extra):
        errors = io.StringIO()
        with contextlib.redirect_stderr(errors):
            code = check_abi_exports.main([*self.args, *extra])
        return code, errors.getvalue()

    def test_written_inventory_lists_declarations_and_passes(self):
        self.assertEqual(self.inventory.read_text(encoding="utf-8"),
                         "# ABI major 7\nradicle_first\nradicle_second\n")
        self.assertEqual(self.run_check(), (0, ""))

    def test_new_export_fails_until_recorded(self):
        self.declare(HEADER.format(major=7) + "RADICLE_API void radicle_third(void);\n")
        code, errors = self.run_check()
        self.assertEqual(code, 1)
        self.assertIn("radicle_third", errors)
        self.assertEqual(self.run_check("--write")[0], 0)
        self.assertEqual(self.run_check()[0], 0)

    def test_removal_needs_a_major_bump(self):
        self.declare(HEADER.format(major=7).replace("radicle_first", "radicle_renamed"))
        for extra in ((), ("--write",)):
            code, errors = self.run_check(*extra)
            self.assertEqual(code, 1)
            self.assertIn("radicle_first", errors)
        self.declare(HEADER.format(major=8).replace("radicle_first", "radicle_renamed"))
        self.assertEqual(self.run_check()[0], 1)
        self.assertEqual(self.run_check("--write")[0], 0)
        self.assertEqual(self.run_check()[0], 0)

    def test_exported_data_is_reported_as_unreadable(self):
        self.declare(HEADER.format(major=7) + "RADICLE_API extern int radicle_value;\n")
        self.assertEqual(self.run_check()[0], 2)


if __name__ == "__main__":
    unittest.main()
