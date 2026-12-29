"""Exercise the installer with simulated builds, local ZIPs and no network."""
import contextlib
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch
import zipfile


INSTALLER = Path(__file__).resolve().parents[1] / "script/quick-install.sh"
MAC = "macos-universal"
WIN = "windows-x64"
LINUX = "linux-x64"


class QuickInstallTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(prefix="agent world ")
        self.addCleanup(directory.cleanup)
        self.home = Path(directory.name)
        self.parent = self.home / "app installs"
        self.zip = self.home / "package.zip"
        self.installer = {"__name__": "quick_install"}
        self.gh = str(self.home / "bin" / "gh.exe")
        source = INSTALLER.read_text().split("<<'PY'\n", 1)[1].rsplit("\nPY", 1)[0]
        exec(compile(source, str(INSTALLER), "exec"), self.installer)
        self.version = self.installer["release_version"](INSTALLER, None)
        self.dest = self.parent / self.version

    def package(self, target=LINUX, extra=None, version=None):
        ext = ".exe" if target == WIN else ""
        if target == MAC:
            entries = ["Agent World.app/Contents/MacOS/Agent World",
                       "Agent World.app/Contents/Helpers/agent-world",
                       "Agent World.app/Contents/Helpers/agent-world-runner"]
        else:
            entries = ["bin/agent-world" + ext, "bin/agent-world-window" + ext, "bin/Jersey10-Regular.ttf"]
        with zipfile.ZipFile(self.zip, "w", compression=zipfile.ZIP_DEFLATED) as package:
            package.writestr("agent-world/VERSION", (version or self.version) + "\n")
            for entry in entries:
                package.writestr("agent-world/" + entry, b"fixture")
            if extra:
                package.writestr(extra, b"unsafe")
        return hashlib.sha256(self.zip.read_bytes()).hexdigest()

    def install(self, *args, target=LINUX, local=True):
        argv = ["-", str(INSTALLER), *args]
        if local:
            argv.extend(["--archive", str(self.zip)])
        with patch.dict(self.installer, platform_info=lambda: (target, self.parent)), \
                patch.object(sys, "argv", argv), contextlib.redirect_stdout(io.StringIO()):
            self.installer["main"]()

    def test_verified_update_keeps_previous_and_binds_tag_to_attestation(self):
        sha = "b" * 40
        previous = self.parent / "0.0.1"
        previous.mkdir(parents=True)
        (previous / "saved").write_bytes(b"rollback")
        digest = self.package(version="0.10.0")
        release = dict(tag_name="v0.10.0", target_commitish=sha, immutable=True, draft=False,
                       prerelease=False, assets=[dict(name="agent-world-0.10.0-linux-x64.zip",
                                                     state="uploaded", digest="sha256:" + digest)])
        ref = {"object": {"type": "commit", "sha": sha}}
        opener = Mock()
        with patch.dict(self.installer, build_opener=opener, github=lambda: self.gh), \
                patch.object(subprocess, "check_output", side_effect=[json.dumps(release), json.dumps(ref)]), \
                patch.object(subprocess, "run") as verify:
            opener.return_value.open.return_value = io.BytesIO(self.zip.read_bytes())
            self.install("--update", local=False)
            self.assertEqual(verify.call_args.args[0][-2:], ["--source-digest", sha])
            self.assertIn("--deny-self-hosted-runners", verify.call_args.args[0])
            self.assertIn("--signer-workflow", verify.call_args.args[0])
            self.assertTrue(verify.call_args.kwargs["check"])
        self.assertEqual((previous / "saved").read_bytes(), b"rollback")
        self.assertTrue((self.parent / "0.10.0/bin/agent-world-window").is_file())

    def test_update_rejects_unauthenticated_incomplete_stale_or_mutable_releases(self):
        sha = "a" * 40
        asset = dict(name="agent-world-1.0.0-linux-x64.zip", state="uploaded", digest="sha256:"+"1"*64)
        release = dict(tag_name="v1.0.0", target_commitish=sha, immutable=True, draft=False,
                       prerelease=False, assets=[asset])
        ref = {"object": {"type": "commit", "sha": sha}}
        for overrides, pointer in [
                ({"immutable": False}, ref), ({"prerelease": True}, ref), ({"draft": True}, ref),
                ({"target_commitish": "main"}, ref), ({"tag_name": "v../../bad"}, ref),
                ({"assets": []}, ref), ({"assets": [asset, asset]}, ref),
                ({"assets": [dict(asset, state="pending")]}, ref), ({}, {"object": {"sha": "new"}}),
                ({}, ref)]:
            with self.subTest(overrides=overrides, pointer=pointer), \
                    patch.dict(self.installer, github=lambda: self.gh, fetch=Mock(return_value="2"*64)), \
                    patch.object(subprocess, "check_output", side_effect=[json.dumps({**release, **overrides}),
                                                                        json.dumps(pointer)]), \
                    self.assertRaises(SystemExit):
                self.install("--update", local=False)
        self.assertFalse((self.parent / "1.0.0").exists())
        (self.parent / "2.0.0").mkdir(parents=True)
        with patch.dict(self.installer, github=lambda: self.gh), \
                patch.object(subprocess, "check_output", side_effect=[json.dumps(release), json.dumps(ref)]), \
                self.assertRaisesRegex(SystemExit, "downgrade"):
            self.install("--update", local=False)
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            self.install("--update", "--sha256", "f" * 64, local=False)

    def test_source_mode_is_explicit_and_excludes_archives(self):
        with patch.dict(self.installer, fetch=Mock(), build_source=Mock()):
            for opt, value in (("--archive", str(self.zip)), ("--version", "1.2.3"), ("--sha256", "a" * 64)):
                with self.subTest(opt=opt), contextlib.redirect_stderr(io.StringIO()), \
                        self.assertRaises(SystemExit) as error:
                    self.install("--from-source", opt, value, local=False)
                self.assertEqual(error.exception.code, 2)
            self.installer["fetch"].assert_not_called()
            self.installer["fetch"].side_effect = OSError("offline")
            with self.assertRaisesRegex(OSError, "offline"):
                self.install(local=False)
            self.installer["build_source"].assert_not_called()
        self.assertFalse(self.dest.exists())

    def test_local_build_installs_game_separately_and_never_overwrites(self):
        self.install("--sha256", self.package())
        source = self.parent / ("source-" + self.version)

        def cmake(command, check):
            self.assertTrue(check)
            self.assertEqual(command[0], "cmake")
            if command[1] == "--install":
                self.assertEqual(command[-2:], ["--component", "game"])
                folder = Path(command[command.index("--prefix") + 1]) / "bin"
                folder.mkdir(parents=True)
                for name in ("agent-world.exe", "agent-world-window.exe", "Jersey10-Regular.ttf"):
                    (folder / name).write_bytes(b"local")

        with patch.dict(os.environ, VCPKG_ROOT=str(self.home / "vcpkg")), \
                patch.object(subprocess, "run", side_effect=cmake) as run:
            self.install("--from-source", target=WIN, local=False)
            with self.assertRaisesRegex(SystemExit, "already present"):
                self.install("--from-source", target=WIN, local=False)
            self.assertEqual(run.call_count, 3)
            configure = run.call_args_list[0].args[0]
            self.assertEqual(configure[1:3], ["-S", str(INSTALLER.parents[1])])
            self.assertIn("-DVCPKG_TARGET_TRIPLET=x64-windows-static", configure)
            self.assertIn("-DAGENT_WORLD_BUILD_WINDOW=ON", configure)
            self.assertFalse(Path(configure[configure.index("-B") + 1]).exists())
        self.assertEqual((source / "bin/agent-world-window.exe").read_bytes(), b"local")
        self.assertEqual((self.dest / "bin/agent-world-window").read_bytes(), b"fixture")

    def test_local_build_failure_cleans_staging_without_downloading(self):
        fetch = Mock()
        with patch.dict(self.installer, fetch=fetch), patch.object(subprocess, "run") as run:
            run.side_effect = subprocess.CalledProcessError(1, "cmake")
            with self.assertRaises(subprocess.CalledProcessError):
                self.install("--from-source", local=False)
            run.side_effect = None
            with self.assertRaisesRegex(SystemExit, "incomplete local build"):
                self.install("--from-source", local=False)
            self.assertEqual(run.call_args.args[0][-2:], ["--component", "game"])
        fetch.assert_not_called()
        self.assertEqual(list(self.parent.iterdir()), [])

    def test_mac_source_requires_the_embedded_relay_before_installing(self):
        bundle = Path("Agent World.app/Contents")
        sources = [bundle / "MacOS/Agent World", bundle / "Helpers/agent-world-runner"]

        def build(command, check):
            self.assertTrue(check)
            if command[0] == "/usr/bin/codesign":
                self.assertEqual(command[1:-1], ["--verify", "--deep", "--strict"])
                return
            self.assertEqual(command[0], "cmake")
            if command[1] == "--install":
                target = Path(command[command.index("--prefix") + 1])
                for name in sources:
                    file = target / name
                    file.parent.mkdir(parents=True, exist_ok=True)
                    file.write_bytes(b"local")
                    file.chmod(0o755)

        with patch.object(subprocess, "run", side_effect=build):
            with self.assertRaisesRegex(SystemExit, "missing executable .*Helpers/agent-world"):
                self.install("--from-source", target=MAC, local=False)
            self.assertEqual(list(self.parent.iterdir()), [])
            sources.append(bundle / "Helpers/agent-world")
            self.install("--from-source", target=MAC, local=False)
        source = self.parent / ("source-" + self.version)
        self.assertEqual([path.name for path in source.iterdir()], ["Agent World.app"])

    def test_verified_personal_install_and_no_overwrite(self):
        digest = self.package()
        self.install("--sha256", digest.upper())
        window = self.dest / "bin/agent-world-window"
        self.assertEqual(window.read_bytes(), b"fixture")
        if os.name != "nt":
            self.assertEqual(stat.S_IMODE(window.stat().st_mode), 0o755)
            self.assertEqual(stat.S_IMODE((self.dest / "VERSION").stat().st_mode), 0o644)
        window.write_bytes(b"local copy")
        with self.assertRaisesRegex(SystemExit, "already present"):
            self.install("--sha256", digest)
        self.assertEqual(window.read_bytes(), b"local copy")
        self.assertEqual(list(self.parent.iterdir()), [self.dest])

    def test_windows_points_to_native_installer_before_any_network_request(self):
        for args in ((), ("--update",), ("--version", self.version)):
            with patch.dict(self.installer, build_opener=Mock(), latest=Mock()), \
                    self.assertRaisesRegex(SystemExit, r"AgentWorld-Setup\.exe.*unsigned.*--from-source"):
                self.install(*args, target=WIN, local=False)
        self.assertFalse(self.parent.exists())

    def test_release_url_and_attestation_are_scoped(self):
        self.package(LINUX)
        opener = Mock()
        with patch.dict(self.installer, build_opener=opener), \
                patch.object(shutil, "which", return_value=self.gh), patch.object(subprocess, "run") as run:
            opener.return_value.open.return_value = io.BytesIO(self.zip.read_bytes())
            self.install(target=LINUX, local=False)
            repo = "6missedcalls/agent-world"
            asset = f"agent-world-{self.version}-linux-x64.zip"
            url = f"https://github.com/{repo}/releases/download/v{self.version}/{asset}"
            opener.return_value.open.assert_called_once_with(url, timeout=60)
            command = run.call_args.args[0]
            self.assertEqual(Path(command[3]).name, asset)
            self.assertEqual(command[:3], [self.gh, "attestation", "verify"])
            self.assertEqual(command[4:], ["--hostname", "github.com", "--repo", repo,
                             "--signer-workflow", repo + "/.github/workflows/release.yml",
                             "--source-ref", "refs/heads/main", "--deny-self-hosted-runners"])
            self.assertTrue(run.call_args.kwargs["check"])
        self.assertTrue((self.dest / "bin/agent-world-window").is_file())

    def test_unverified_input_stops_before_parsing(self):
        self.zip.write_bytes(b"invalid ZIP")
        with self.assertRaisesRegex(SystemExit, "SHA-256 mismatch"):
            self.install("--sha256", "a" * 64)
        for unavailable in (None, "./gh.exe"):
            with patch.object(shutil, "which", return_value=unavailable), self.assertRaisesRegex(SystemExit, "GitHub CLI"):
                self.install()
        with patch.object(shutil, "which", return_value=self.gh), \
                patch.object(subprocess, "run", side_effect=subprocess.CalledProcessError(1, "gh")), \
                self.assertRaises(subprocess.CalledProcessError):
            self.install()
        self.assertEqual(list(self.parent.iterdir()), [])

    def test_reject_unsafe_or_wrong_version_zip(self):
        symlink = zipfile.ZipInfo("agent-world/symlink")
        symlink.external_attr = (stat.S_IFLNK | 0o777) << 16
        for name in ("agent-world/../../escape", "agent-world/../bad", "agent-world//bad",
                     "agent-world/bin/AGENT-WORLD", "agent-world/bin/bad:stream",
                     "agent-world/CON.txt", "agent-world/..\\bad", "/outside", symlink):
            with self.subTest(name=name), self.assertRaises(SystemExit):
                self.install("--sha256", self.package(extra=name))
        with self.assertRaisesRegex(SystemExit, "archive version"):
            self.install("--sha256", self.package(version="9.9.9"), "--version", "1.2.3")
        self.assertEqual(list(self.parent.iterdir()), [])

    def test_no_unpinned_download_or_foreign_redirect(self):
        for bad in ("latest", "main", "1.2.3/..", "v1.0.0", "1.0.0\n", "1.2.3-rc1", "01.0.0"):
            with self.subTest(version=bad), self.assertRaisesRegex(SystemExit, "exact release"):
                self.install("--version", bad)
        handler = self.installer["ReleaseRedirect"]()
        for url in ("http://github.com/file.zip", "https://github.com.example.org/asset", "https://github.com@host/"):
            with self.subTest(url=url), self.assertRaisesRegex(SystemExit, "redirect"):
                handler.redirect_request(None, None, 302, "", {}, url)
        self.assertFalse(self.parent.exists())

    @unittest.skipIf(os.name == "nt", "Mac framework layout requires POSIX symlinks")
    def test_mac_only_reconstructs_the_pinned_framework(self):
        tools = self.installer["SPARKLE_TOOLS"]
        links = self.installer["SPARKLE_LINKS"]
        for issue in ("escape", "extra", "missing", ""):
            with self.subTest(issue=issue):
                self.package(MAC)
                with zipfile.ZipFile(self.zip, "a") as z:
                    for tool in tools:
                        z.writestr("agent-world/" + tool, b"binary")
                    for path, target in links.items():
                        if issue == "missing" and target == "B":
                            continue
                        if issue == "extra":
                            path += ".bad"
                        link = zipfile.ZipInfo("agent-world/" + path)
                        link.external_attr = (stat.S_IFLNK | 0o777) << 16
                        z.writestr(link, "../../escape" if issue == "escape" else target)
                digest = hashlib.sha256(self.zip.read_bytes()).hexdigest()
                with patch.object(subprocess, "run") as check:
                    if issue:
                        with self.assertRaisesRegex(SystemExit, "framework"):
                            self.install("--sha256", digest, target=MAC)
                        check.assert_not_called()
                    else:
                        self.install("--sha256", digest, target=MAC)
                        for path, target in links.items():
                            self.assertEqual(os.readlink(self.dest / path), target)
                        for path in tools:
                            self.assertTrue(os.access(self.dest / path, os.X_OK))

    def test_mac_requires_both_signature_and_gatekeeper(self):
        digest = self.package(MAC)
        for index, tool in enumerate(("codesign", "codesign", "codesign", "spctl")):
            with self.subTest(failure=index), patch.object(subprocess, "run", side_effect=[
                    *([None] * index), subprocess.CalledProcessError(1, tool)]) as check, \
                    self.assertRaises(subprocess.CalledProcessError):
                self.install("--sha256", digest, target=MAC)
            self.assertEqual(Path(check.call_args.args[0][0]).name, tool)
            self.assertFalse(self.dest.exists())
        with patch.object(subprocess, "run") as run:
            self.install("--sha256", digest, target=MAC)
            commands = [c.args[0] for c in run.call_args_list]
            self.assertEqual([c[0] for c in commands], ["/usr/bin/codesign"] * 3 + ["/usr/sbin/spctl"])
            app = Path(commands[0][-1])
            self.assertEqual(app.name, "Agent World.app")
            self.assertEqual([Path(c[-1]) for c in commands],
                             [app, app/"Contents/Helpers/agent-world", app/"Contents/Helpers/agent-world-runner", app])
            for command in commands[:-1]:
                self.assertIn("notarized", " ".join(command))
                self.assertIn("--strict", command)
            self.assertEqual(commands[-1][1:-1], ["--assess", "--type", "execute"])
            self.assertTrue(all(c.kwargs["check"] for c in run.call_args_list))
        self.assertFalse((self.dest / "bin").exists())
        helpers = self.dest / "Agent World.app/Contents/Helpers"
        for name in ("agent-world", "agent-world-runner"):
            self.assertTrue((helpers / name).is_file())
            if os.name != "nt":
                self.assertEqual(stat.S_IMODE((helpers / name).stat().st_mode), 0o755)

    def test_mac_rejects_entries_outside_the_app_before_signing_checks(self):
        digest = self.package(MAC, extra="agent-world/bin/agent-world")
        with patch.object(subprocess, "run") as run, self.assertRaisesRegex(SystemExit, "outside the app"):
            self.install("--sha256", digest, target=MAC)
        run.assert_not_called()
        self.assertFalse(self.dest.exists())

    @unittest.skipUnless(os.name == "posix", "requires a POSIX shell")
    def test_shell_entry_point_is_standalone_and_isolated(self):
        script = self.home / "quick-install.sh"
        shutil.copyfile(INSTALLER, script)
        (self.home / "hashlib.py").write_text("raise RuntimeError('untrusted import')")
        env = dict(os.environ, HOME=str(self.home), PYTHONPATH=str(self.home))
        result = subprocess.run(["sh", str(script), "--from-source"], cwd=INSTALLER.parents[1], env=env,
                                capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("trusted Agent World checkout", result.stderr)
        command = ["sh", str(script), "--version", "1.2.3", "--archive", str(self.zip)]
        self.package(version="1.2.3")
        result = subprocess.run([*command, "--sha256", "0" * 64], cwd=self.home, env=env,
                                capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("SHA-256 mismatch", result.stderr)
        if sys.platform == "linux" and os.uname().machine == "x86_64":
            digest = hashlib.sha256(self.zip.read_bytes()).hexdigest()
            subprocess.run([*command, "--sha256", digest], cwd=self.home, env=env, check=True, capture_output=True)
            self.assertTrue((self.home / ".local/opt/agent-world/1.2.3/bin/agent-world-window").is_file())
        self.assertFalse((self.home / ".codex").exists())
        self.assertFalse((self.home / ".claude").exists())


if __name__ == "__main__":
    unittest.main()
