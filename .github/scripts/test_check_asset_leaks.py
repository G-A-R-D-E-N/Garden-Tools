import contextlib
import io
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

import check_asset_leaks as check

GIT_ENV = dict(
    os.environ,
    GIT_AUTHOR_NAME="Nomad",
    GIT_AUTHOR_EMAIL="nomad@example.invalid",
    GIT_COMMITTER_NAME="Nomad",
    GIT_COMMITTER_EMAIL="nomad@example.invalid",
)


class FindViolationsTest(unittest.TestCase):
    def test_ignores_non_blocked_extensions_regardless_of_location_or_size(self):
        entries = [
            ("Radicle/src/foo.cpp", 500_000),
            ("docs/legal-provenance.md", 12_000),
            ("assets/data.json", 2_000_000),
        ]
        self.assertEqual([], check.find_violations(entries))

    def test_rejects_every_blocked_extension_outside_allowlisted_dirs(self):
        entries = [(f"Radicle/src/leak{ext}", 16) for ext in sorted(check.BLOCKED_EXTENSIONS)]
        entries.append(("PluginEditTool/UPPER.NIF", 16))
        entries.append(("PluginEditTool/Plugin.ESP", 16))
        entries.append(("BGS/tools/symrm/samples/tiny.hkx", 1024))
        violations = check.find_violations(entries)
        self.assertEqual(len(entries), len(violations))
        for path, _size, reason in violations:
            self.assertIn("outside allowlisted fixture directories", reason, path)

    def test_allows_tiny_synthetic_fixtures_up_to_size_limit(self):
        entries = [
            ("Radicle/testdata/tiny.esp", 64),
            ("Radicle/tests/fixtures/synthetic.nif", check.MAX_SYNTHETIC_FIXTURE_BYTES),
        ]
        self.assertEqual([], check.find_violations(entries))

    def test_rejects_oversized_file_inside_allowlisted_dir(self):
        entries = [
            ("Radicle/testdata/huge.ba2", check.MAX_SYNTHETIC_FIXTURE_BYTES + 1),
        ]
        violations = check.find_violations(entries)
        self.assertEqual(1, len(violations))
        self.assertEqual("Radicle/testdata/huge.ba2", violations[0][0])
        self.assertIn("exceeds", violations[0][2])

    def test_allows_frozen_legacy_oversized_fixtures_but_blocks_growth(self):
        path, cap = next(iter(check.LEGACY_OVERSIZED_FIXTURES.items()))
        self.assertEqual([], check.find_violations([(path, cap)]))
        violations = check.find_violations([(path, cap + 1)])
        self.assertEqual(1, len(violations))
        self.assertIn("grew beyond frozen cap", violations[0][2])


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
        code, output = self.run_main("--root", str(self.repo))
        self.assertEqual(0, code, output)
        self.assertIn("0 violation(s)", output)

        code_ref, output_ref = self.run_main("--root", str(self.repo), "--ref", "HEAD")
        self.assertEqual(0, code_ref, output_ref)
        self.assertIn("0 violation(s)", output_ref)

    def test_leaky_repo_fails_in_worktree_and_ref_modes(self):
        self.commit_files({
            "Radicle/src/Fallout4.esm": b"TES4" + b"\x00" * 32,
            "Radicle/testdata/too_big.nif": b"\x00" * (check.MAX_SYNTHETIC_FIXTURE_BYTES + 1),
        })
        code, output = self.run_main("--root", str(self.repo))
        self.assertEqual(1, code, output)
        self.assertIn("::error::asset leak guard: Radicle/src/Fallout4.esm", output)
        self.assertIn("::error::asset leak guard: Radicle/testdata/too_big.nif", output)

        code_ref, output_ref = self.run_main("--root", str(self.repo), "--ref", "HEAD")
        self.assertEqual(1, code_ref, output_ref)
        self.assertIn("::error::asset leak guard: Radicle/src/Fallout4.esm", output_ref)
        self.assertIn("::error::asset leak guard: Radicle/testdata/too_big.nif", output_ref)


class RepositoryTest(unittest.TestCase):
    def test_current_repository_passes_asset_leak_guard(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = check.main(["--root", str(check.ROOT)])
        self.assertEqual(0, code, out.getvalue())


if __name__ == "__main__":
    unittest.main()
