import json
import os
import re
import tempfile
import subprocess
import unittest
import importlib.util
import sys
import types
from pathlib import Path
from unittest import mock

import native_ci_scope as scope

WORKFLOW = Path(__file__).resolve().parents[1] / "workflows" / "native-ci.yml"
GHRUNNERD = Path(__file__).resolve().parents[2] / "PluginEditTool/tools/ci/ghrunnerd.py"
if not WORKFLOW.exists():
    WORKFLOW = Path(__file__).resolve().parents[1] / "public-ci" / "workflows" / "native-ci.yml"


def fo4ide_line(value):
    return f"fo4ide={value}\n" if hasattr(scope, "needs_fo4ide") else ""


class NativeScopeTest(unittest.TestCase):
    @unittest.skipUnless(GHRUNNERD.exists(), "private runner script is not included in public exports")
    def test_a_wake_while_waiting_for_the_idle_lock_keeps_the_runner(self):
        spec = importlib.util.spec_from_file_location("ghrunnerd_test", GHRUNNERD)
        module = importlib.util.module_from_spec(spec)
        with mock.patch.dict(sys.modules, {"fcntl": types.ModuleType("fcntl")}):
            spec.loader.exec_module(module)
        unit = "runner"
        with mock.patch.object(module, "job_running", return_value=False), \
             mock.patch.object(module, "pending_units", return_value=[]), \
             mock.patch.object(module, "active_units", return_value=[unit]), \
             mock.patch.object(module.os.path, "exists", return_value=True), \
             mock.patch.object(module.os.path, "getmtime", side_effect=[0, 999]), \
             mock.patch.object(module.time, "time", return_value=1000), \
             mock.patch.object(module, "with_lock", side_effect=lambda fn: fn()), \
             mock.patch.object(module, "_drain"), mock.patch.object(module, "sh") as shell, \
             mock.patch.object(module.os, "unlink") as unlink:
            module.cmd_idle_stop()
        shell.assert_not_called()
        unlink.assert_not_called()

    def test_checked_in_radicle_test_lists_map_real_sources(self):
        root = Path(__file__).resolve().parents[2]
        self.assertEqual(["fo4_tests_core"],
                         scope.test_targets(["Radicle/tests/esm/test_achr_extra_rows.cpp"], root))

    def test_cmake_list_comments_do_not_disable_narrowing(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            lists = root / "Radicle/cmake"
            lists.mkdir(parents=True)
            (lists / "tests_core.cmake").write_text(
                "set(FO4_TESTS_CORE\n  tests/core/test_core.cpp\n  # keep-next\n)\n", encoding="utf-8")
            for group in ("papyrus", "flash", "assets"):
                (lists / f"tests_{group}.cmake").write_text(
                    f"set(FO4_TESTS_{group.upper()}\n  tests/{group}/test_{group}.cpp\n)\n", encoding="utf-8")
            self.assertEqual(["fo4_tests_core"], scope.test_targets(["Radicle/tests/core/test_core.cpp"], root))

    def test_targets_refusal_paths_fall_back_to_all(self):
        path = "Radicle/tests/core/test_core.cpp"
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            lists = root / "Radicle/cmake"
            lists.mkdir(parents=True)

            def write_group_files(core_text):
                (lists / "tests_core.cmake").write_text(core_text, encoding="utf-8")
                for group in ("papyrus", "flash", "assets"):
                    (lists / f"tests_{group}.cmake").write_text(
                        f"set(FO4_TESTS_{group.upper()}\n  tests/{group}/test_{group}.cpp\n)\n", encoding="utf-8")

            cases = (
                ("missing list file", lambda: (lists / "tests_core.cmake").unlink(missing_ok=True),
                 "set(FO4_TESTS_CORE\n  tests/core/test_core.cpp\n)\n"),
                ("cmake variable token", lambda: None,
                 "set(FO4_TESTS_CORE\n  tests/${VAR}.cpp\n)\n"),
                ("two sources on one line", lambda: None,
                 "set(FO4_TESTS_CORE\n  tests/a.cpp tests/b.cpp\n)\n"),
            )
            for label, setup, core_text in cases:
                with self.subTest(label=label):
                    write_group_files(core_text)
                    setup()
                    self.assertIsNone(scope.test_targets([path], root))

    def test_multiple_radicle_test_groups_are_selected_together(self):
        # Detects rebuilding every test binary when a PR only edits two test groups.
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            lists = root / "Radicle/cmake"
            lists.mkdir(parents=True)
            for group in ("core", "papyrus", "flash", "assets"):
                (lists / f"tests_{group}.cmake").write_text(
                    f"set(FO4_TESTS_{group.upper()}\n  tests/{group}/test_{group}.cpp\n)\n", encoding="utf-8")
            self.assertEqual(scope.test_targets(["Radicle/tests/core/test_core.cpp", "Radicle/tests/assets/test_assets.cpp"], root),
                             ["fo4_tests_assets", "fo4_tests_core"])
            self.assertIsNone(scope.test_targets(["Radicle/tests/unmapped.cpp"], root))
            self.assertIsNone(scope.test_targets(["Radicle/src/core.cpp"], root))

    def test_real_data_service_only_does_not_build_native(self):
        # Detects rebuilding all native code for runner configuration or Rust host/frontend changes.
        self.assertFalse(scope.needs_native(["ci/real-data-service/real_data_service.py",
                                             ".github/workflows/native-real-data.yml",
                                             "docs/code-notes/real-data-throttle.md"]))
        if "PluginEditTool/rust-host/" in getattr(scope, "NON_NATIVE_PREFIXES", ()):
            self.assertFalse(scope.needs_native(["PluginEditTool/rust-host/frontend/src/App.tsx", "docs/PREVIS.md"]))
            self.assertFalse(scope.needs_native(["PluginEditTool/rust-host/crates/fo4ide-host/src/main.rs"]))
        else:
            self.assertFalse(scope.needs_native(["docs/PREVIS.md"]))
            self.assertTrue(scope.needs_native(["PluginEditTool/rust-host/frontend/src/App.tsx", "docs/PREVIS.md"]))
        self.assertFalse(scope.needs_native([".github/workflows/pet-web-ci.yml"]))
        self.assertFalse(scope.needs_native([".github/public-ci/workflows/pet-web-ci.yml"]))
        self.assertTrue(scope.needs_native(["Radicle/docs/PREVIS.md"]))

    @unittest.skipUnless(hasattr(scope, "needs_fo4ide"), "public CI takes the scope script from main")
    def test_rust_host_changes_still_run_the_fo4ide_package(self):
        # Detects a Rust host PR skipping the only job that compiles and tests it.
        self.assertTrue(scope.needs_fo4ide(["PluginEditTool/rust-host/crates/fo4ide-host/src/main.rs"]))
        self.assertTrue(scope.needs_fo4ide(["Radicle/src/core.cpp"]))
        self.assertTrue(scope.needs_fo4ide([]))
        self.assertFalse(scope.needs_fo4ide(["docs/PREVIS.md"]))

    def test_web_mixed_with_native_or_radicle_still_builds_native(self):
        self.assertTrue(scope.needs_native(["PluginEditTool/rust-host/frontend/src/App.tsx",
                                            "Radicle/src/foo.cpp"]))

    def test_fo4ide_native_only_narrows_to_fo4ide_tests(self):
        # Legacy PluginEditTool/native is retired in favor of Rust/Tauri (PluginEditTool/rust-host),
        # so FO4IDE-only changes skip native C++ builds and Radicle/release changes build all Radicle targets.
        if "PluginEditTool/rust-host/" in getattr(scope, "NON_NATIVE_PREFIXES", ()):
            self.assertFalse(scope.needs_native(["PluginEditTool/rust-host/crates/fo4ide-host/src/main.rs"]))
        else:
            self.assertTrue(scope.needs_native(["PluginEditTool/rust-host/crates/fo4ide-host/src/main.rs"]))
        self.assertIsNone(scope.test_targets(["PluginEditTool/rust-host/crates/fo4ide-host/src/main.rs"]))
        self.assertIsNone(scope.test_targets(["Radicle/CMakeLists.txt"]))
        self.assertIsNone(scope.test_targets([".github/workflows/release.yml", "Radicle/src/foo.cpp"]))

    def test_native_build_inputs_and_unknown_paths_stay_conservative(self):
        # Detects skipping a native build when code, CMake, or its workflow changes.
        for path in ("Radicle/src/foo.cpp", "Radicle/CMakeLists.txt",
                     ".github/public-ci/workflows/native-ci.yml", "unknown/new.file"):
            with self.subTest(path=path):
                self.assertTrue(scope.needs_native([path]))
        self.assertTrue(scope.needs_native([]))

    def test_renamed_native_file_is_not_treated_as_ci_only(self):
        # Detects hiding native changes by moving the old path into docs.
        entries = [{"filename": "docs/old.cpp", "previous_filename": "Radicle/src/old.cpp"}]
        self.assertTrue(scope.needs_native(scope.file_paths(entries)))

    def test_private_pr_metadata_must_match_exported_head_and_base(self):
        # Detects a stale export, incomplete files list or API failure passing without native CI.
        head, base = "a" * 40, "b" * 40
        pr = {"head": {"sha": head}, "base": {"sha": base}, "changed_files": 1}
        files = [[{"filename": "ci/real-data-service/real_data_service.py"}]]
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp) / "output"
            for exported_base, entries, expected in ((base, files, "false"), ("c" * 40, files, "true"),
                                                       (base, [[]], "true")):
                output.write_text("", encoding="utf-8")
                results = [f"Source-Commit: {head}\nBase-Commit: {exported_base}",
                           json.dumps(pr), json.dumps(entries), json.dumps(pr)]
                with mock.patch.object(scope, "command", side_effect=results), \
                        mock.patch.object(scope.os, "environ", dict(os.environ, GITHUB_REF_NAME="ci/pr-1",
                                                                     GITHUB_OUTPUT=str(output))):
                    scope.main()
                self.assertEqual(output.read_text(encoding="utf-8"),
                                 f"native={expected}\ntargets=all\n" + fo4ide_line(expected))

            # A Rust host change skips the native jobs and must still report fo4ide.
            rust_only = [[{"filename": "PluginEditTool/rust-host/crates/fo4ide-host/src/lib.rs"}]]
            output.write_text("", encoding="utf-8")
            results = [f"Source-Commit: {head}\nBase-Commit: {base}",
                       json.dumps(pr), json.dumps(rust_only), json.dumps(pr)]
            with mock.patch.object(scope, "command", side_effect=results), \
                    mock.patch.object(scope.os, "environ", dict(os.environ, GITHUB_REF_NAME="ci/pr-1",
                                                                 GITHUB_OUTPUT=str(output))):
                scope.main()
            self.assertEqual(output.read_text(encoding="utf-8"), "native=false\ntargets=all\n" + fo4ide_line("true"))

    def test_api_failure_and_non_pr_branches_run_native(self):
        # Detects an API outage or main-branch export accidentally skipping builds.
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp) / "output"
            for branch in ("ci/pr-1", "ci/main"):
                output.write_text("", encoding="utf-8")
                with mock.patch.object(scope, "command", side_effect=subprocess.CalledProcessError(1, "gh")), \
                        mock.patch.object(scope.os, "environ", dict(os.environ, GITHUB_REF_NAME=branch,
                                                                     GITHUB_OUTPUT=str(output))):
                    scope.main()
                self.assertEqual(output.read_text(encoding="utf-8"), "native=true\ntargets=all\n" + fo4ide_line("true"))

    def run_scope(self, files, expected):
        head, base = "a" * 40, "b" * 40
        pr = {"head": {"sha": head}, "base": {"sha": base}, "changed_files": len(files)}
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            lists = root / "Radicle/cmake"
            lists.mkdir(parents=True)
            for group in ("core", "papyrus", "flash", "assets"):
                (lists / f"tests_{group}.cmake").write_text(
                    f"set(FO4_TESTS_{group.upper()}\n  tests/{group}/test_{group}.cpp\n)\n", encoding="utf-8")
            output = root / "output"
            output.write_text("", encoding="utf-8")
            results = [f"Source-Commit: {head}\nBase-Commit: {base}",
                       json.dumps(pr), json.dumps([files]), json.dumps(pr)]
            with mock.patch.object(scope, "command", side_effect=results), \
                    mock.patch.object(scope.os, "environ", dict(os.environ, GITHUB_REF_NAME="ci/pr-1",
                                                                 GITHUB_OUTPUT=str(output))):
                cwd = os.getcwd()
                os.chdir(root)
                try:
                    scope.main()
                finally:
                    os.chdir(cwd)
            self.assertEqual(output.read_text(encoding="utf-8"), f"native=true\ntargets={expected}\n" + fo4ide_line("true"))

    def test_test_only_pr_writes_narrowed_targets(self):
        self.run_scope([{"filename": "Radicle/tests/core/test_core.cpp"}], "fo4_tests_core")
        self.run_scope([{"filename": "Radicle/tests/core/test_core.cpp"},
                        {"filename": "Radicle/tests/assets/test_assets.cpp"}],
                       "fo4_tests_assets fo4_tests_core")

    def test_csharp_only_pr_narrows_to_the_csharp_target(self):
        if not hasattr(scope, "CSHARP_SOURCE"):
            return
        root = Path(__file__).resolve().parents[2]
        cs = "Radicle/bindings/csharp/Radicle.Interop/Core.cs"
        self.assertEqual(["radicle_csharp"], scope.test_targets([cs, "docs/code-notes/x.md"], root))
        self.assertEqual(["fo4_tests_core", "radicle_csharp"],
                         scope.test_targets([cs, "Radicle/tests/esm/test_achr_extra_rows.cpp"], root))
        self.assertIsNone(scope.test_targets([cs, "Radicle/src/io/atomic_write.cpp"], root))
        self.assertIsNone(scope.test_targets(["Radicle/bindings/csharp/Radicle.FlashShim/emitted_names.txt"], root))
        self.run_scope([{"filename": cs}, {"filename": "Radicle/bindings/csharp/tests/abi_stub.cpp"}], "radicle_csharp")
        cmake = (root / "Radicle/CMakeLists.txt").read_text(encoding="utf-8")
        self.assertIn("add_custom_target(radicle_csharp)", cmake)
        self.assertIn("set_tests_properties(radicle_csharp_bindings PROPERTIES LABELS radicle_csharp", cmake)

    def test_native_ci_workflow_sets_real_data_regex_at_workflow_level(self):
        text = WORKFLOW.read_text(encoding="utf-8")
        self.assertIn("REAL_DATA_TEST_REGEX:", text.split("jobs:", 1)[0])
        self.assertIn(': "${REAL_DATA_TEST_REGEX:?REAL_DATA_TEST_REGEX must be set at workflow level}"',
                      text)

    def test_native_ci_workflow_feeds_the_scope_targets_to_build_and_test(self):
        text = WORKFLOW.read_text(encoding="utf-8")
        self.assertIn("targets: ${{ steps.scope.outputs.targets }}", text)
        self.assertEqual(2, text.count("RADICLE_TEST_TARGETS: ${{ needs.scope.outputs.targets }}"))
        self.assertRegex(text, r"RADICLE_TEST_TARGET: \$\{\{ (?:matrix\.shard == .*\|\| )?needs\.scope\.outputs\.targets \}\}")
        self.assertIn('cmake --build build/native --target "${targets[@]}"', text)
        self.assertIn("cmake --build build\\native --target %RADICLE_TEST_TARGET%", text)

    def test_native_ci_workflow_label_pattern_selects_only_the_scoped_binaries(self):
        text = WORKFLOW.read_text(encoding="utf-8")
        self.assertIn('labels="${RADICLE_TEST_TARGETS// /|}"', text)
        found = re.search(r'-L "([^"\n]*\$labels[^"\n]*)"', text)
        self.assertIsNotNone(found)
        selected = re.compile(found.group(1).replace("$labels", "fo4_tests_assets|fo4_tests_core"))
        self.assertIsNotNone(selected.fullmatch("fo4_tests_core"))
        self.assertIsNotNone(selected.fullmatch("fo4_tests_assets"))
        self.assertIsNone(selected.fullmatch("fo4_tests_flash"))
        self.assertIsNone(selected.fullmatch("fo4_tests_core fo4_tests_assets"))
        self.assertIn("('^(' + (($env:RADICLE_TEST_TARGET -split ' ') -join '|') + ')$')", text)

    def test_scope_has_one_source_of_truth(self):
        # Constraint: one scope rule, so mixed groups must resolve through native_ci_scope.py.
        scripts = Path(__file__).resolve().parent
        self.assertFalse((scripts / "radicle_test_target.sh").exists())
        self.assertFalse((scripts / "test_radicle_test_target.py").exists())
        self.assertNotIn("radicle_test_target", WORKFLOW.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
