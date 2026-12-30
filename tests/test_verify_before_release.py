"""The local release loop must never turn a partial or flaky run into a pass."""
from pathlib import Path
import subprocess
import tarfile
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

from script import check_depot, verify_before_release as gate


@patch("builtins.print", new=lambda *args, **kwargs: None)
class LocalGate(unittest.TestCase):
    def test_requires_consecutive_passes(self):
        run = Mock()
        with self.assertRaises(ValueError):
            gate.repeat(1, run, lambda: "one")
        gate.repeat(2, run, lambda: "one")
        self.assertEqual(run.call_count, 2)

    def test_failure_is_not_retried(self):
        run = Mock(side_effect=[None, ValueError("failure"), None])
        with self.assertRaisesRegex(ValueError, "failure"):
            gate.repeat(3, run, lambda: "one")
        self.assertEqual(run.call_count, 2)

    def test_source_change_discards_pass(self):
        run = Mock()
        with self.assertRaisesRegex(ValueError, "Source changed"):
            gate.repeat(2, run, Mock(side_effect=["one", "two"]))
        run.assert_called_once()

    @patch("script.verify_before_release.subprocess.check_output")
    def test_source_includes_untracked_and_modified_files(self, git):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            git.side_effect = [b"head", b"a\0", b"head", b"a\0", b"head", b"a\0new.hpp\0"]
            file = root / "a"
            file.write_text("original")
            first = gate.fingerprint(root)
            file.write_text("edited")
            second = gate.fingerprint(root)
            (root / "new.hpp").touch()
            self.assertEqual(len({first, second, gate.fingerprint(root)}), 3)
            self.assertIn("--others", git.call_args.args[0])

    def test_missing_or_skipped_desktop_cases_stop_the_loop(self):
        with tempfile.TemporaryDirectory() as folder:
            report = Path(folder) / "tests.xml"
            report.write_text("<testsuite/>")
            with self.assertRaisesRegex(ValueError, "runner-stale"):
                gate.check_results(report, apple=True, windows=False)
            report.write_text('<testsuite><testcase name="integration" status="notrun"/></testsuite>')
            with self.assertRaisesRegex(ValueError, "did not pass"):
                gate.check_results(report, apple=False, windows=True)

    def test_each_desktop_requires_all_three_setup_tests(self):
        setup = {"setup-profiles", "setup-wizard", "setup-delivery"}
        common = {"integration", "island-visibility", "character-workflows", "plugin-skills", "prompt-composer"}
        portable = {"portable-chat", "voice-workflow"}
        mac = {"update-guard", "chat-view", "runner-stale", "runner-restart", "legacy-upgrade", "reference-upgrade"}
        with tempfile.TemporaryDirectory() as folder:
            report = Path(folder) / "tests.xml"

            def write(names):
                cases = "".join(f'<testcase name="agent-world-{name}" status="run"/>' for name in sorted(names))
                report.write_text(f"<testsuite>{cases}</testsuite>")

            for platform, extra in (("macOS", mac | {"provider-path"}),
                                    ("Linux", portable | {"provider-path"}), ("Windows", portable)):
                flags = {"apple": platform == "macOS", "windows": platform == "Windows"}
                passed = common | extra | setup
                write(passed)
                gate.check_results(report, **flags)
                if {"darwin": "macOS", "win32": "Windows", "linux": "Linux"}.get(sys.platform) == platform:
                    gate.main(["--check-report", str(report)])
                for missing in setup:
                    with self.subTest(platform=platform, missing=missing):
                        write(passed - {missing})
                        with self.assertRaisesRegex(ValueError, "Missing desktop tests: agent-world-" + missing):
                            gate.check_results(report, **flags)

    def test_hosted_report_mode_fails_closed_and_cannot_replace_a_local_run(self):
        with tempfile.TemporaryDirectory() as folder:
            report = Path(folder) / "tests.xml"
            args = ["--check-report", str(report)]
            for xml in (None, "<invalid", "<testsuite/>"):
                if xml is not None:
                    report.write_text(xml)
                with self.assertRaisesRegex(SystemExit, "Desktop test report rejected"):
                    gate.main(args)
            with patch("sys.stderr"):
                for extra in ([folder], ["--passes", "2"], ["--validator", folder]):
                    with self.assertRaises(SystemExit) as error:
                        gate.main(args + extra)
                    self.assertEqual(error.exception.code, 2)

    @patch("script.verify_before_release.verify")
    @patch("script.verify_before_release.fingerprint", return_value="one")
    def test_default_local_cli_still_requires_both_passes(self, _fingerprint, verify):
        directories = ["native", "portable"] if sys.platform == "darwin" else ["native"]
        gate.main(directories)
        self.assertEqual(verify.call_count, 2)
        verify.assert_called_with([Path(path).resolve() for path in directories], None)
        with patch("sys.stderr"), self.assertRaises(SystemExit):
            gate.main(directories[:-1])


@patch("builtins.print", new=lambda *args, **kwargs: None)
class DepotTests(unittest.TestCase):
    def test_only_committed_files_leave_the_checkout(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "script").mkdir()
            (root / "script/depot-linux.Dockerfile").write_text("FROM scratch")
            (root / "source").write_text("saved")
            (root / ".env").write_text("local only")

            def git(*args):
                return subprocess.check_output(["git", *args], cwd=root, text=True).strip()

            git("init", "-q")
            git("add", "-f", "source")
            git("-c", "user.name=Test", "-c", "user.email=test@example.invalid",
                "-c", "commit.gpgsign=false", "commit", "-qm", "sample")
            commit = git("rev-parse", "HEAD")
            (root / "source").write_text("unsaved")
            reply = "different"

            def invoke(args, cwd, check):
                if args[0] == "git":
                    return subprocess.run(args, cwd=cwd, check=check)
                self.assertEqual(args[:2], ["depot", "build"])
                self.assertEqual(args[args.index("--no-cache-filter") + 1], "verify")
                self.assertNotIn("--push", args)
                context = Path(cwd) / args[-1]
                self.assertEqual({p.name for p in context.iterdir()}, {"source.tar", "Dockerfile"})
                with tarfile.open(context / "source.tar") as archive:
                    self.assertEqual(archive.getnames(), ["source"])
                    self.assertEqual(archive.extractfile("source").read(), b"saved")
                out = Path(cwd) / "output"
                out.mkdir()
                (out / "commit").write_text(reply)
                (out / "tests.xml").write_text("<testsuite/>")

            with patch.object(check_depot, "ROOT", root), patch.object(check_depot, "subprocess", wraps=subprocess) as cli:
                cli.run.side_effect = invoke
                with self.assertRaisesRegex(ValueError, "different revision"):
                    check_depot.check("project", "HEAD")
                reply = commit
                with self.assertRaisesRegex(ValueError, "Missing desktop tests"):
                    check_depot.check("project", "HEAD")
                self.assertFalse((root / "reports").exists())
