import contextlib
import io
import os
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import check_asset_leaks as check

GIT_ENV = dict(
    os.environ,
    GIT_AUTHOR_NAME="Nomad",
    GIT_AUTHOR_EMAIL="nomad@example.invalid",
    GIT_COMMITTER_NAME="Nomad",
    GIT_COMMITTER_EMAIL="nomad@example.invalid",
)


PINNED_BLOB = "a" * 40
OTHER_BLOB = "b" * 40


class FindViolationsTest(unittest.TestCase):
    def test_ignores_non_blocked_extensions_regardless_of_location(self):
        entries = [
            ("Radicle/src/foo.cpp", OTHER_BLOB),
            ("docs/legal-provenance.md", OTHER_BLOB),
            ("assets/data.json", OTHER_BLOB),
        ]
        self.assertEqual([], check.find_violations(entries))

    def test_rejects_every_blocked_extension_anywhere_without_a_pin(self):
        entries = [(f"Radicle/src/leak{ext}", OTHER_BLOB) for ext in sorted(check.BLOCKED_EXTENSIONS)]
        entries.append(("PluginEditTool/UPPER.NIF", OTHER_BLOB))
        entries.append(("PluginEditTool/Plugin.ESP", OTHER_BLOB))
        violations = check.find_violations(entries)
        self.assertEqual(len(entries), len(violations))
        for path, _blob, reason in violations:
            self.assertIn("is not a pinned fixture", reason, path)

    def test_rejects_small_game_mesh_dropped_into_a_fixture_dir(self):
        entries = [
            ("Radicle/testdata/previs/oracles/00000FEC_0A82376A_OC.NIF", OTHER_BLOB),
            ("Radicle/tests/fixtures/tiny.esp", OTHER_BLOB),
        ]
        self.assertEqual([path for path, _ in entries], [row[0] for row in check.find_violations(entries)])

    def test_allows_pinned_fixture_and_rejects_changed_content(self):
        path = "Radicle/testdata/synth.esp"
        pinned = {path: PINNED_BLOB}
        self.assertEqual([], check.find_violations([(path, PINNED_BLOB)], pinned))
        violations = check.find_violations([(path, OTHER_BLOB)], pinned)
        self.assertEqual(1, len(violations))
        self.assertIn("content changed", violations[0][2])

    def test_pins_only_name_blocked_files_in_fixture_dirs(self):
        for path, blob in check.PINNED_FIXTURES.items():
            self.assertTrue(path.startswith(("Radicle/testdata/", "Radicle/tests/fixtures/")), path)
            self.assertIn(Path(path).suffix.lower(), check.BLOCKED_EXTENSIONS, path)
            self.assertRegex(blob, "^[0-9a-f]{40}$", path)
            self.assertNotIn("previs/oracles", path)


class GitIntegrationTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.repo = Path(self.tmp.name)
        self.addCleanup(self.tmp.cleanup)
        self.git("init", "-q")

    def git(self, *args):
        return subprocess.run(
            ["git", *args],
            cwd=self.repo,
            env=GIT_ENV,
            check=True,
            capture_output=True,
            text=True,
        ).stdout

    def commit_files(self, files):
        for rel, data in files.items():
            target = self.repo / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            if isinstance(data, bytes):
                target.write_bytes(data)
            else:
                target.write_text(data, encoding="utf-8")
        self.git("add", "-A")
        self.git("-c", "core.hooksPath=", "-c", "commit.gpgsign=false", "commit", "-q", "-m", "fixture")

    def run_main(self, *args):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = check.main(list(args))
        return code, out.getvalue()

    def test_clean_repo_passes_in_worktree_and_ref_modes(self):
        self.commit_files({
            "Radicle/src/main.cpp": "int main() { return 0; }\n",
            "Radicle/testdata/synth.esp": b"TES4" + b"\x00" * 60,
        })
        blob = self.git("rev-parse", "HEAD:Radicle/testdata/synth.esp").strip()
        with mock.patch.dict(check.PINNED_FIXTURES, {"Radicle/testdata/synth.esp": blob}):
            code, output = self.run_main("--root", str(self.repo))
            self.assertEqual(0, code, output)
            self.assertIn("0 violation(s)", output)

            code_ref, output_ref = self.run_main("--root", str(self.repo), "--ref", "HEAD")
            self.assertEqual(0, code_ref, output_ref)
            self.assertIn("0 violation(s)", output_ref)

    def test_leaky_repo_fails_in_worktree_and_ref_modes(self):
        self.commit_files({
            "Radicle/src/Fallout4.esm": b"TES4" + b"\x00" * 32,
            "Radicle/testdata/game_mesh.nif": b"\x00" * 2048,
        })
        code, output = self.run_main("--root", str(self.repo))
        self.assertEqual(1, code, output)
        self.assertIn("::error::asset leak guard: Radicle/src/Fallout4.esm", output)
        self.assertIn("::error::asset leak guard: Radicle/testdata/game_mesh.nif", output)

        code_ref, output_ref = self.run_main("--root", str(self.repo), "--ref", "HEAD")
        self.assertEqual(1, code_ref, output_ref)
        self.assertIn("::error::asset leak guard: Radicle/src/Fallout4.esm", output_ref)
        self.assertIn("::error::asset leak guard: Radicle/testdata/game_mesh.nif", output_ref)


class RepositoryTest(unittest.TestCase):
    def test_current_repository_passes_asset_leak_guard(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = check.main(["--root", str(check.ROOT)])
        self.assertEqual(0, code, out.getvalue())


if __name__ == "__main__":
    unittest.main()
