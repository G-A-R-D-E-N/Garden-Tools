#!/usr/bin/env python3
"""Self-tests for pr_hygiene.py against sample C++, C# and TypeScript diffs."""
import importlib.util
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location("pr_hygiene", Path(__file__).resolve().parent / "pr_hygiene.py")
hygiene = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(hygiene)

NATIVE = "Radicle/src/esm"
FRONTEND = "PluginEditTool/rust-host/frontend/src"
INTEROP = "Radicle/bindings/csharp/Radicle.Interop"
CPP_TEST = "Radicle/tests/esm/record_tests.cpp"
CS_TEST = "Radicle/bindings/csharp/Radicle.Interop.Tests/ArchiveTests.cs"


def new_file(path, lines):
    body = "".join(f"+{line}\n" for line in lines)
    return (f"diff --git a/{path} b/{path}\nnew file mode 100644\n--- /dev/null\n+++ b/{path}\n"
            f"@@ -0,0 +1,{len(lines)} @@\n{body}")


def deleted_file(path, count):
    body = "".join(f"-line {index}\n" for index in range(count))
    return (f"diff --git a/{path} b/{path}\ndeleted file mode 100644\n--- a/{path}\n+++ /dev/null\n"
            f"@@ -1,{count} +0,0 @@\n{body}")


def edited_file(path, added, removed=0, context=("{",)):
    body = "".join(f" {line}\n" for line in context)
    body += "".join(f"-old {index}\n" for index in range(removed))
    body += "".join(f"+{line}\n" for line in added)
    return (f"diff --git a/{path} b/{path}\n--- a/{path}\n+++ b/{path}\n"
            f"@@ -10,{len(context) + removed} +10,{len(context) + len(added)} @@\n{body}")


def code(count, prefix="int value"):
    return [f"{prefix}{index} = {index};" for index in range(count)]


def run(*diffs, labels=(), sizes=None):
    files = hygiene.parse_unified_diff("".join(diffs))
    return hygiene.evaluate(files, labels, lambda path: (sizes or {}).get(path))


def messages(items):
    return " | ".join(message for _, message in items)


class SizeCapTest(unittest.TestCase):
    def test_large_cpp_and_cs_deletions_never_count_against_the_caps(self):
        diffs = [deleted_file(f"{NATIVE}/old{index}.cpp", 900) for index in range(40)]
        diffs += [deleted_file(f"{INTEROP}/Old{index}.cs", 900) for index in range(20)]
        report = run(*diffs, edited_file(f"{NATIVE}/kept.cpp", code(20), removed=400),
                     sizes={f"{NATIVE}/kept.cpp": 2400})
        self.assertEqual([], report.errors)
        self.assertEqual([], report.warnings)
        self.assertEqual((0, 1), (report.stats["net_prod"], report.stats["files"]))

    def test_net_prod_loc_over_3500_needs_the_label(self):
        diffs = [new_file(f"{NATIVE}/part{index}.cpp", code(900)) for index in range(2)]
        diffs += [new_file(f"{INTEROP}/Part{index}.cs", code(900)) for index in range(2)]
        self.assertIn("over the hard cap", messages(run(*diffs).errors))
        labeled = run(*diffs, labels=["approved-large-pr"])
        self.assertEqual([], labeled.errors)
        self.assertIn("allowed by approved-large-pr", messages(labeled.warnings))

    def test_soft_caps_warn_and_file_counts_fail_past_fifty(self):
        soft = run(*[new_file(f"docs/note{index}.md", ["text"]) for index in range(26)])
        self.assertEqual([], soft.errors)
        self.assertIn("soft cap", messages(soft.warnings))
        hard = run(*[new_file(f"docs/note{index}.md", ["text"]) for index in range(51)])
        self.assertIn("50 files", messages(hard.errors))

    def test_generated_lock_snapshot_and_binary_files_are_not_counted(self):
        report = run(new_file("Radicle/generated/fo4/schema/generated_fields.inc", code(4000)),
                     new_file("Radicle/src/schema/generated/records.cpp", code(4000)),
                     new_file("Radicle/bindings/csharp/tests/abi_layout_probe_fx.cpp", code(1700)),
                     new_file("Radicle/schema/fallout4/fields.json", code(4000)),
                     new_file("PluginEditTool/rust-host/frontend/package-lock.json", code(4000)),
                     "diff --git a/Radicle/testdata/a.esp b/Radicle/testdata/a.esp\nnew file mode 100644\n"
                     "Binary files /dev/null and b/Radicle/testdata/a.esp differ\n")
        self.assertEqual([], report.errors)
        self.assertEqual((0, 0), (report.stats["net_prod"], report.stats["files"]))

    def test_edited_abi_layout_probe_over_1500_lines_passes(self):
        path = "Radicle/bindings/csharp/tests/abi_layout_probe_fx.cpp"
        report = run(edited_file(path, code(200)), sizes={path: 1550})
        self.assertEqual([], report.errors)
        self.assertEqual([], report.warnings)


class FileSizeTest(unittest.TestCase):
    def test_new_source_files_warn_past_1000_and_fail_past_1500(self):
        self.assertIn("target under 1000", messages(run(new_file(f"{INTEROP}/Mid.cs", code(1200))).warnings))
        self.assertIn("hard cap 1500", messages(run(new_file(f"{NATIVE}/big.cpp", code(1600))).errors))
        self.assertIn("hard cap 1500", messages(run(new_file(f"{FRONTEND}/Big.tsx", code(1600))).errors))

    def test_an_edited_file_growing_past_1500_fails(self):
        for path in (f"{NATIVE}/grow.cpp", f"{INTEROP}/Grow.cs"):
            report = run(edited_file(path, code(80)), sizes={path: 1450})
            self.assertIn("grows from 1450 to 1530", messages(report.errors))

    def test_a_legacy_file_over_1500_that_shrinks_or_holds_passes(self):
        for path in (f"{NATIVE}/legacy.cpp", f"{INTEROP}/Legacy.cs"):
            for added, removed in ((10, 40), (5, 5)):
                report = run(edited_file(path, code(added), removed=removed), sizes={path: 2400})
                self.assertEqual([], report.errors)
                self.assertEqual([], report.warnings)


class TestBudgetTest(unittest.TestCase):
    def test_test_bloat_ratio_fails_without_the_label(self):
        for test in (CPP_TEST, CS_TEST):
            diffs = (edited_file(f"{NATIVE}/feature.cpp", code(100)), edited_file(test, code(320)))
            self.assertIn("test budget exceeded", messages(run(*diffs).errors))
            self.assertEqual([], run(*diffs, labels=["test-backfill"]).errors)
            self.assertEqual([], run(edited_file(f"{NATIVE}/feature.cpp", code(300)), diffs[1]).errors)

    def test_more_than_three_new_test_files_fail(self):
        diffs = [new_file(f"Radicle/tests/unit/Case{index}Tests.cpp", code(5)) for index in range(2)]
        diffs += [new_file(f"{FRONTEND}/case{index}.test.ts", code(5)) for index in range(2)]
        self.assertIn("4 new test files", messages(run(*diffs).errors))

    def test_test_paths_follow_the_repo_layout(self):
        for path in ("Radicle/tests/core/x.cpp", "PluginEditTool/rust-host/crates/radicle-host/tests/x.rs",
                     "Radicle/tools/foo_test.cpp", "tools/ci/test_x.py", f"{FRONTEND}/a.test.tsx", CS_TEST):
            self.assertTrue(hygiene.is_test(path), path)
        self.assertFalse(hygiene.is_test("Radicle/src/avm2/hit_test.cpp"))
        self.assertTrue(hygiene.is_runtime("PluginEditTool/rust-host/crates/radicle-host/src/lib.rs"))
        self.assertTrue(hygiene.is_runtime(f"{FRONTEND}/App.tsx"))
        self.assertFalse(hygiene.is_runtime("PluginEditTool/native/src/app/io.cpp"))
        self.assertFalse(hygiene.is_runtime("PluginEditTool/web/src/io.ts"))


class BannedPatternTest(unittest.TestCase):
    def assertBanned(self, diff, fragment):
        self.assertIn(fragment, messages(run(diff).errors))

    def test_banned_cs_test_patterns_fail(self):
        self.assertBanned(edited_file(CS_TEST, ['var text = File.ReadAllText("x");']), "File.ReadAllText")
        self.assertBanned(edited_file(CS_TEST, ["var all = Directory.GetFiles(root);"]), "File.ReadAllText")
        self.assertBanned(edited_file(CS_TEST, ["Assert.True(true);"]), "Assert.True(true)")
        self.assertBanned(edited_file(CS_TEST, ['[Fact(Skip = "flaky")]']), "skipped")
        self.assertBanned(edited_file(CS_TEST, ['[Theory(Skip = "flaky")]']), "skipped")
        self.assertBanned(edited_file(CS_TEST, ["[Ignore]"]), "skipped")

    def test_banned_gtest_patterns_fail(self):
        for line in ("EXPECT_TRUE(true);", "ASSERT_TRUE( true );", "TEST(Records, DISABLED_Loads) {"):
            self.assertBanned(edited_file(CPP_TEST, [line]), "DISABLED_")
        self.assertEqual([], run(edited_file(CPP_TEST, ["EXPECT_TRUE(loaded);"])).errors)

    def test_runtime_stubs_and_empty_catches_fail(self):
        self.assertBanned(edited_file(f"{NATIVE}/loader.cpp", ["// TODO: implement"]), "unimplemented TODO")
        self.assertBanned(edited_file(f"{INTEROP}/Loader.cs", ["try { Load(); } catch { }"]), "empty catch")
        self.assertBanned(edited_file(f"{INTEROP}/Loader.cs", ["catch (IOException)", "{", "}"]), "empty catch")
        self.assertBanned(edited_file(f"{NATIVE}/io.cpp", ["catch (...) {}"]), "empty catch")
        self.assertBanned(edited_file(f"{FRONTEND}/io.ts", ["} catch (error) {}"]), "empty catch")
        self.assertEqual([], run(edited_file(f"{NATIVE}/io.cpp", ["catch (...) {", "log_error();", "}"])).errors)

    def test_parallel_files_fail(self):
        for name in ("loader_v2.cpp", "Loader_old.cs", "panel_legacy.tsx", "cell_prototype.hpp"):
            self.assertBanned(new_file(f"{NATIVE}/{name}", code(70)), "parallel")

    def test_suppressions_need_an_id_and_a_reason(self):
        path = f"{INTEROP}/Loader.cs"
        self.assertBanned(edited_file(path, ["#pragma warning disable"]), "#pragma")
        self.assertBanned(edited_file(path, ["#pragma warning disable CA1806"]), "#pragma")
        self.assertEqual([], run(edited_file(path, ["#pragma warning disable CA1806 /* ABI probe */"])).errors)
        native = f"{NATIVE}/io.cpp"
        self.assertBanned(edited_file(native, ["#pragma warning(disable : 4996)"]), "#pragma")
        self.assertEqual([], run(edited_file(native, ["#pragma warning(disable : 4996) /* CRT name */"])).errors)
        self.assertBanned(edited_file(native, ["int x; // NOLINT"]), "NOLINT")
        self.assertBanned(edited_file(native, ["int x; // NOLINT(bugprone-x)"]), "NOLINT")
        self.assertBanned(edited_file(native, ["// NOLINTNEXTLINE"]), "NOLINT")
        self.assertEqual([], run(edited_file(native, ["int x; // NOLINT(bugprone-x): ABI layout"])).errors)
        self.assertEqual([], run(edited_file(native, ["// NOLINTEND"])).errors)

    def test_banned_text_in_tooling_and_docs_is_not_runtime_code(self):
        self.assertEqual([], run(edited_file("docs/REPO_HYGIENE.md", ["TODO: implement", "catch {}"])).errors)


class SplittingTest(unittest.TestCase):
    def test_partial_splits_and_micro_files_warn(self):
        report = run(new_file(f"{INTEROP}/Archive.Reader.cs", ["public partial class Archive"] + code(80)),
                     new_file(f"{NATIVE}/tiny.cpp", code(12)))
        self.assertEqual([], report.errors)
        self.assertIn("splits partial type Archive", messages(report.warnings))
        self.assertIn("new 12-line file", messages(report.warnings))

    def test_a_source_generated_partial_in_its_own_file_is_not_a_split(self):
        report = run(new_file(f"{INTEROP}/NativeMethods.cs", ["internal static partial class NativeMethods"] + code(80)))
        self.assertEqual([], report.warnings)


class GitHubFilesTest(unittest.TestCase):
    def test_api_patches_and_missing_patches_are_read(self):
        files = [hygiene.from_api_file({"filename": f"{INTEROP}/A.cs", "status": "modified",
                                        "patch": "@@ -1,1 +1,2 @@\n {\n+catch { }"}),
                 hygiene.from_api_file({"filename": "PluginEditTool/images/b.png", "status": "added",
                                        "additions": 0, "deletions": 0})]
        report = hygiene.evaluate(files, [], lambda path: 10)
        self.assertIn("empty catch", messages(report.errors))
        self.assertTrue(files[1].binary)
        self.assertEqual("failure", hygiene.status_line(report)["state"])


if __name__ == "__main__":
    unittest.main()
