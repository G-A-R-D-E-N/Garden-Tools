import os
from pathlib import Path
import subprocess
import tempfile
import textwrap
import unittest


class PublicCiCleanupTest(unittest.TestCase):
    def _step_script(self, name):
        names = ['.github/workflows/delete-finished-ci-branches.yml',
                 '.github/public-ci/workflows/delete-finished-ci-branches.yml']
        path = next(Path(n) for n in names if Path(n).exists())
        text = path.read_text().split(f'- name: {name}', 1)[1]
        return textwrap.dedent(text.split('        run: |\n', 1)[1].split('\n      - name:', 1)[0])

    def _deployment_sweep_script(self):
        return self._step_script('Delete finished deployments')

    def test_branch_sweep_deletes_old_finished_branches_and_fails_when_delete_fails(self):
        script = self._step_script('Delete ci branches whose runs have all finished')
        cases = [(0, 0, ['deleted refs/heads/ci/pr-old', 'deleted refs/heads/nomad/old-stray']),
                 (1, 1, ['could not delete refs/heads/ci/pr-old', 'could not delete refs/heads/nomad/old-stray'])]
        for delete_status, expected, lines in cases:
            with self.subTest(delete_status=delete_status), tempfile.TemporaryDirectory() as tmp:
                fake = Path(tmp) / 'gh'
                fake.write_text('#!/bin/bash\n'
                                'echo "$*" >> calls\n'
                                'case "$*" in\n'
                                '  *"git/matching-refs/heads/"*)\n'
                                '    printf "%s\\n" \\\n'
                                '      "refs/heads/main 0000" \\\n'
                                '      "refs/heads/ci/main 1111" \\\n'
                                '      "refs/heads/ci/pr-old aaaa" \\\n'
                                '      "refs/heads/ci/pr-new bbbb" \\\n'
                                '      "refs/heads/ci/pr-busy cccc" \\\n'
                                '      "refs/heads/nomad/old-stray dddd" \\\n'
                                '      "refs/heads/chore/new-stray eeee" ;;\n'
                                '  *"git/commits/0000"*) echo 2000-01-01T00:00:00Z ;;\n'
                                '  *"git/commits/1111"*) echo 2000-01-01T00:00:00Z ;;\n'
                                '  *"git/commits/aaaa"*) echo 2000-01-01T00:00:00Z ;;\n'
                                '  *"git/commits/bbbb"*) echo 2999-01-01T00:00:00Z ;;\n'
                                '  *"git/commits/cccc"*) echo 2000-01-01T00:00:00Z ;;\n'
                                '  *"git/commits/dddd"*) echo 2000-01-01T00:00:00Z ;;\n'
                                '  *"git/commits/eeee"*) echo 2999-01-01T00:00:00Z ;;\n'
                                '  *"actions/runs?head_sha=aaaa"*) echo 0 ;;\n'
                                '  *"actions/runs?head_sha=cccc"*) echo 1 ;;\n'
                                '  *"actions/runs?head_sha=dddd"*) echo 0 ;;\n'
                                f'  *"-X DELETE repos/example/repo/git/refs/heads/"*) exit {delete_status} ;;\n'
                                'esac\n'
                                'exit 0\n')
                fake.chmod(0o755)
                env = dict(os.environ, PATH=tmp + os.pathsep + os.environ['PATH'], REPO='example/repo')
                result = subprocess.run(['bash', '-c', script], cwd=tmp, env=env,
                                        capture_output=True, text=True)
                calls = (Path(tmp) / 'calls').read_text().splitlines()
            self.assertEqual(expected, result.returncode, result.stderr)
            self.assertEqual(lines, result.stdout.splitlines())
            deletes = [c for c in calls if '-X DELETE' in c]
            self.assertEqual([
                'api -X DELETE repos/example/repo/git/refs/heads/ci/pr-old',
                'api -X DELETE repos/example/repo/git/refs/heads/nomad/old-stray',
            ], deletes)

    def test_branch_sweep_only_deletes_old_finished_garden_tools_ci_deployments(self):
        script = self._deployment_sweep_script()
        with tempfile.TemporaryDirectory() as tmp:
            fake = Path(tmp) / 'gh'
            fake.write_text('#!/bin/bash\n'
                            'echo "$*" >> calls\n'
                            'case "$*" in\n'
                            '  *"deployments?environment=garden-tools-ci&per_page=100"*)\n'
                            '    printf "%s\\n" "11 2000-01-01T00:00:00Z" "12 2999-01-01T00:00:00Z" \\\n'
                            '      "13 2000-01-01T00:00:00Z" "14 2000-01-01T00:00:00Z" \\\n'
                            '      "15 2000-01-01T00:00:00Z" "16 2000-01-01T00:00:00Z" ;;\n'
                            '  *"deployments/11/statuses"*) echo success ;;\n'
                            '  *"deployments/13/statuses"*) echo in_progress ;;\n'
                            '  *"deployments/14/statuses"*) echo queued ;;\n'
                            '  *"deployments/15/statuses"*) echo pending ;;\n'
                            '  *"deployments/16/statuses"*) echo inactive ;;\n'
                            'esac\n'
                            'exit 0\n')
            fake.chmod(0o755)
            env = dict(os.environ, PATH=tmp + os.pathsep + os.environ['PATH'], REPO='example/repo')
            result = subprocess.run(['bash', '-c', script], cwd=tmp, env=env,
                                    capture_output=True, text=True)
            self.assertEqual(0, result.returncode, result.stderr)
            calls = (Path(tmp) / 'calls').read_text().splitlines()
        self.assertIn('environment=garden-tools-ci', calls[0])
        self.assertEqual(['deleted deployment 11', 'deleted deployment 16'], result.stdout.splitlines())
        deletes = [c for c in calls if '-X DELETE' in c]
        self.assertEqual([
            'api -X DELETE repos/example/repo/deployments/11',
            'api -X DELETE repos/example/repo/deployments/16',
        ], deletes)

    def test_branch_sweep_reports_and_fails_when_deployment_delete_fails(self):
        script = self._deployment_sweep_script()
        for delete_status, expected, line in [(0, 0, 'deleted deployment 21'),
                                              (1, 1, 'could not delete deployment 21')]:
            with self.subTest(delete_status=delete_status), tempfile.TemporaryDirectory() as tmp:
                fake = Path(tmp) / 'gh'
                fake.write_text('#!/bin/bash\n'
                                'echo "$*" >> calls\n'
                                'case "$*" in\n'
                                '  *"deployments?environment=garden-tools-ci&per_page=100"*)\n'
                                '    echo "21 2000-01-01T00:00:00Z" ;;\n'
                                '  *"deployments/21/statuses"*) echo success ;;\n'
                                f'  *"-X DELETE"*) exit {delete_status} ;;\n'
                                'esac\n'
                                'exit 0\n')
                fake.chmod(0o755)
                env = dict(os.environ, PATH=tmp + os.pathsep + os.environ['PATH'],
                           REPO='example/repo')
                result = subprocess.run(['bash', '-c', script], cwd=tmp, env=env,
                                        capture_output=True, text=True)
                calls = (Path(tmp) / 'calls').read_text().splitlines()
                self.assertEqual(expected, result.returncode, result.stderr)
                self.assertEqual([line], result.stdout.splitlines())
            if delete_status == 1:
                self.assertTrue([c for c in calls if '-X POST' in c and 'state=inactive' in c])

    def test_transient_delete_error_is_retried_and_persistent_error_fails(self):
        workflow = Path('.github/workflows/public-ci-cleanup.yml')
        if not workflow.exists():
            workflow = Path('.github/public-ci/workflows/public-ci-cleanup.yml')
        script = textwrap.dedent(workflow.read_text().split('        run: |\n')[1].split('\n      - name:', 1)[0])
        for failures, expected in [(1, 0), (3, 1)]:
            with self.subTest(failures=failures), tempfile.TemporaryDirectory() as tmp:
                fake = Path(tmp) / 'gh'
                fake.write_text('#!/bin/bash\n'
                                'if [[ "$*" != *"-X DELETE"* ]]; then\n'
                                '  echo "123 ci/pr-1 old 2000-01-01T00:00:00Z"; exit 0\n'
                                'fi\n'
                                'n=0; [[ -f count ]] && n=$(<count); n=$((n+1)); echo "$n" > count\n'
                                '[[ $n -gt $FAILURES ]]\n')
                fake.chmod(0o755)
                sleep = Path(tmp) / 'sleep'
                sleep.write_text('#!/bin/bash\nexit 0\n')
                sleep.chmod(0o755)
                env = dict(os.environ, PATH=tmp + os.pathsep + os.environ['PATH'],
                           REPO='example/repo', BRANCH='ci/pr-1', CURRENT='current',
                           FAILURES=str(failures))
                result = subprocess.run(['bash', '-c', script], cwd=tmp, env=env,
                                        capture_output=True, text=True)
                self.assertEqual(expected, result.returncode, result.stderr)
                self.assertEqual(min(failures + 1, 3), int((Path(tmp) / 'count').read_text()))

    def test_only_old_deployments_are_made_inactive_then_deleted(self):
        workflow = Path('.github/workflows/public-ci-cleanup.yml')
        if not workflow.exists():
            workflow = Path('.github/public-ci/workflows/public-ci-cleanup.yml')
        script = textwrap.dedent(workflow.read_text().split('        run: |\n')[2])
        with tempfile.TemporaryDirectory() as tmp:
            fake = Path(tmp) / 'gh'
            fake.write_text('#!/bin/bash\n'
                            'echo "$*" >> calls\n'
                            'case "$*" in\n'
                            '  *"&page="*) echo 7 ;;\n'
                            '  *"deployments/7/statuses"*) echo success ;;\n'
                            'esac\n'
                            'exit 0\n')
            fake.chmod(0o755)
            env = dict(os.environ, PATH=tmp + os.pathsep + os.environ['PATH'], REPO='example/repo')
            result = subprocess.run(['bash', '-c', script], cwd=tmp, env=env,
                                    capture_output=True, text=True)
            self.assertEqual(0, result.returncode, result.stderr)
            calls = (Path(tmp) / 'calls').read_text().splitlines()
        self.assertIn('environment=garden-tools-ci', calls[0])
        self.assertIn('&page=1 ', calls[1])
        self.assertEqual(['deleted deployment 7'], result.stdout.splitlines())
        posts = [c for c in calls if '-X POST' in c]
        self.assertEqual(['api -X POST repos/example/repo/deployments/7/statuses -f state=inactive'], posts)
        deletes = [c for c in calls if '-X DELETE' in c]
        self.assertEqual(['api -X DELETE repos/example/repo/deployments/7'], deletes)


if __name__ == '__main__':
    unittest.main()
