"""Exercise report-only commits in a disposable repository, never the checkout."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


@unittest.skipUnless(shutil.which("git"), "git required for isolated commit regression")
class ReportCommitTest(unittest.TestCase):
    def make_repo(self, root):
        repo = root / "repo"
        repo.mkdir()
        def git(*args):
            return subprocess.check_output(["git", "-C", str(repo), *args], text=True).strip()
        git("init", "-q")
        git("config", "user.email", "fixture@example.invalid")
        git("config", "user.name", "Fixture")
        (repo / "unrelated.txt").write_text("base\n")
        script = repo / "tools/probe/collect_electronic_detail.py"
        script.parent.mkdir(parents=True)
        shutil.copyfile(ROOT / "tools/probe/collect_electronic_detail.py", script)
        git("add", ".")
        git("commit", "-qm", "fixture")
        return repo, git

    def run_collector(self, repo, output_dir, root, extra=()):
        bindir = root / "bin"
        bindir.mkdir(exist_ok=True)
        journal = bindir / "journalctl"
        journal.write_text("#!/bin/sh\nprintf '%s\\n' 'ATOK detail component=engine event=detail_reply kind=0 request=113 session=1 title=SECRET'\n")
        journal.chmod(0o700)
        env = dict(os.environ, PATH=str(bindir) + os.pathsep + os.environ["PATH"])
        script = repo / "tools/probe/collect_electronic_detail.py"
        return subprocess.run([
            "python3", str(script), "--since", "2026-10-21 18:00:00",
            "--output-dir", str(output_dir), "--commit",
        ] + list(extra), cwd=repo, env=env, text=True, capture_output=True, timeout=20)

    def test_placement_since_collection_commits_only_new_sanitized_report(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repo, git = self.make_repo(root)
            (repo / "unrelated.txt").write_text("staged user change\n")
            git("add", "unrelated.txt")
            result = self.run_collector(repo, repo / "docs/evidence/runs", root,
                                        extra=("--placement",))
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            names = git("diff-tree", "--no-commit-id", "--name-only", "-r", "HEAD").splitlines()
            self.assertEqual(len(names), 2)
            self.assertTrue(all(p.startswith("docs/evidence/runs/") for p in names))
            self.assertEqual(git("diff", "--cached", "--name-only"), "unrelated.txt")
            for name in names:
                self.assertNotIn("SECRET", (repo / name).read_text())

    def test_report_commit_preserves_preexisting_index(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repo, git = self.make_repo(root)
            original_head = git("rev-parse", "HEAD")
            (repo / "unrelated.txt").write_text("staged user change\n")
            git("add", "unrelated.txt")
            result = self.run_collector(repo, repo / "docs/evidence/runs", root)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            names = git("diff-tree", "--no-commit-id", "--name-only", "-r", "HEAD").splitlines()
            self.assertEqual(len(names), 2)
            self.assertTrue(all(p.startswith("docs/evidence/runs/") for p in names))
            self.assertEqual(git("diff", "--cached", "--name-only"), "unrelated.txt")
            self.assertEqual(git("show", "HEAD:unrelated.txt"), "base")
            for name in names:
                self.assertNotIn("SECRET", (repo / name).read_text())

    def test_commit_rejects_in_repository_symlink_output_before_writing(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repo, git = self.make_repo(root)
            original_head = git("rev-parse", "HEAD")
            target = repo / "docs/evidence/real-runs"
            target.mkdir(parents=True)
            alias = repo / "docs/evidence/runs"
            alias.symlink_to(target, target_is_directory=True)
            result = self.run_collector(repo, alias, root)
            self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn("symlink", result.stderr)
            self.assertEqual(list(target.iterdir()), [])
            self.assertEqual(git("rev-parse", "HEAD"), original_head)
            self.assertEqual(git("status", "--porcelain").splitlines(), ["?? docs/"])


if __name__ == "__main__":
    unittest.main()
