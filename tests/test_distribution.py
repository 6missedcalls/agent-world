"""Host-independent release contracts. Native builders also run real install tests."""
import hashlib
import os
import plistlib
from pathlib import Path
import tempfile
import sys
import unittest
from unittest.mock import Mock, patch

from script import distribute as dist
from script import release_mac as mac


class DistributionTests(unittest.TestCase):
    def test_release_credentials_never_enter_ci_or_export_files(self):
        for marker in ("CI", "GITHUB_ACTIONS", "RUNNER_ENVIRONMENT"):
            with self.subTest(marker=marker), patch.dict(os.environ, {marker: "1"}, clear=True), \
                    patch.object(sys, "platform", "darwin"), patch.object(mac, "output") as query:
                with self.assertRaisesRegex(ValueError, "outside CI"):
                    mac.check_owner("a"*40, "B"*40)
                query.assert_not_called()
        with tempfile.TemporaryDirectory() as temp, patch.object(mac.dist, "run") as run, \
                patch.object(mac.dist, "make_dmg") as make_dmg, patch.object(mac, "verify_signatures") as verify, \
                patch.object(mac, "output", return_value='{"status":"Accepted"}') as submit:
            work = Path(temp)
            app = work / mac.dist.APP
            mac.sign_app(app, "identity", work)
            calls = [c.args for c in run.call_args_list if "--sign" in c.args]
            self.assertEqual([c[-1].name for c in calls], ["Installer.xpc", "Downloader.xpc", "Updater.app",
                             "Autoupdate", "Sparkle.framework", "agent-world", "agent-world-runner", "Agent World.app"])
            self.assertTrue(all("--entitlements" not in c for c in calls[:-1]))
            self.assertEqual(plistlib.loads((work/"audio.plist").read_bytes()), {"com.apple.security.device.audio-input": True})
            def check_staged_app(stage, destination, *, require_ticket):
                self.assertTrue(require_ticket)
                self.assertEqual((stage, destination), (work, work/"signed"))
                run.assert_any_call(mac.XCRUN, "stapler", "staple", app)
                run.assert_any_call(mac.XCRUN, "stapler", "validate", app)
                self.assertEqual(submit.call_count, 1)

            make_dmg.side_effect = check_staged_app
            mac.notarize_and_feed(work, work, Path("tools"), "identity", "1.2.3")
            make_dmg.assert_called_once()
            calls = [c.args for c in run.call_args_list]
            self.assertEqual([c.args for c in submit.call_args_list], [
                (mac.XCRUN, "notarytool", "submit", path, "--keychain-profile", mac.PROFILE,
                 "--wait", "--output-format", "json")
                for path in (work/"notarization.zip", work/"signed/AgentWorld.dmg")])
            index = next(i for i, c in enumerate(calls) if c[0] == Path("tools/generate_appcast"))
            for item in (app, work/"signed/AgentWorld.dmg"):
                self.assertIn((mac.XCRUN, "stapler", "validate", item), calls[:index])
            for c in calls[index:]:
                self.assertEqual(c[1:3], ("--account", mac.ACCOUNT))
                self.assertNotIn("--ed-key-file", c)
            verify.assert_called_once_with(work/"signed", "1.2.3", mac.public_key())

    def test_only_valid_developer_id_application_is_selected(self):
        with patch.object(mac, "output") as listing:
            listing.return_value = '\n'.join('  1) '+ 'A'*40 + ' "' + kind + ': Team"'
                                              for kind in ("Apple Development", "Apple Distribution", "Developer ID Installer"))
            with self.assertRaisesRegex(ValueError, "No valid Developer ID Application"):
                mac.identity()
            listing.return_value += '\n  2) ' + 'B'*40 + ' "Developer ID Application: Team"'
            with patch.object(mac.subprocess, "run", return_value=Mock(returncode=1)) as config:
                with self.assertRaisesRegex(ValueError, "Choose the Agent World identity"):
                    mac.identity()
                self.assertEqual(config.call_args.args[0], ["git", "config", "--local", "--get", "agentworld.signingIdentity"])
                config.return_value = Mock(returncode=0, stdout="B"*40+"\n")
                self.assertEqual(mac.identity(), "B"*40)
                config.return_value.stdout = "F"*40
                with self.assertRaisesRegex(ValueError, "unavailable"):
                    mac.identity()
            listing.return_value += '\n  3) ' + 'C'*40 + ' "Developer ID Application: Other"'
            self.assertEqual(mac.identity("C"*40), "C"*40)
            with self.assertRaisesRegex(ValueError, "unavailable"):
                mac.identity("A"*40)

    def test_apple_rejection_stops_before_stapling_or_generating_updates(self):
        for accept_app in (False, True):
            results = ['{"status":"Accepted"}'] * int(accept_app) + ['{"status":"Invalid"}']
            with self.subTest(accept_app=accept_app), tempfile.TemporaryDirectory() as temp, \
                    patch.object(mac.dist, "run") as run, patch.object(mac.dist, "make_dmg") as make_dmg, \
                    patch.object(mac, "output", side_effect=results):
                work = Path(temp)
                with self.assertRaisesRegex(ValueError, "Apple did not accept"):
                    mac.notarize_and_feed(work, work, Path("tools"), "identity", "1.2.3")
                self.assertEqual(make_dmg.called, accept_app)
                calls = [c.args for c in run.call_args_list]
                self.assertEqual([c[-1] for c in calls if "staple" in c], [work/mac.dist.APP] if accept_app else [])
                self.assertFalse(any(c[0] == Path("tools/generate_appcast") for c in calls))

    def test_release_installs_exact_zip_in_temporary_home_and_validates_ticket(self):
        with tempfile.TemporaryDirectory() as temp, patch.object(mac.dist, "run") as run:
            work = Path(temp)
            archive = work/"agent-world-1.2.3-macos-universal.zip"
            archive.write_bytes(b"test archive")
            mac.check_zip_install(archive, work, "1.2.3")
            install, validate = run.call_args_list
            self.assertEqual(install.args, ("/bin/sh", mac.dist.ROOT/"script/quick-install.sh", "--version",
                                           "1.2.3", "--archive", archive, "--sha256",
                                           hashlib.sha256(archive.read_bytes()).hexdigest()))
            home = work/"installer-test"
            self.assertEqual(install.kwargs["env"]["HOME"], str(home))
            self.assertEqual(validate.args, (mac.XCRUN, "stapler", "validate",
                                             home/"Applications/Agent World/1.2.3/Agent World.app"))

    def test_mac_release_requires_embedded_helpers_and_pinned_key(self):
        key = "a"*43+"="
        with tempfile.TemporaryDirectory() as temp, patch.object(mac.dist, "run"), \
                patch.object(mac, "output", return_value="arm64 x86_64"):
            root = Path(temp)
            contents = root / "Contents"
            for binary in ("MacOS/Agent World", "Helpers/agent-world", "Helpers/agent-world-runner",
                           "Frameworks/Sparkle.framework/Versions/B/Sparkle"):
                path = contents / binary
                path.parent.mkdir(parents=True, exist_ok=True)
                path.touch()
            info = dict(CFBundleIdentifier=mac.BUNDLE, CFBundleShortVersionString="1.2.3", CFBundleVersion="1.2.3",
                        CFBundlePackageType="APPL", CFBundleExecutable="Agent World", SUPublicEDKey=key,
                        SUFeedURL=mac.FEED, SURequireSignedFeed=True, SUVerifyUpdateBeforeExtraction=True,
                        SURequireFeedBundleIdentifier=True, SUAllowsPackageUpdates=False, SUAllowsAutomaticUpdates=False,
                        SUAutomaticallyUpdate=False, SUEnableAutomaticChecks=False, SUScheduledCheckInterval=86400,
                        SUAllowsKeyRotationBeforeExtraction=False)
            for change in ({"SUPublicEDKey": "b"*43+"="}, {"SUFeedURL": "https://example.org"},
                           {"CFBundleVersion": "0.0.1"}, {"SUAllowsAutomaticUpdates": True},
                           {"SURequireSignedFeed": False}, {"SUVerifyUpdateBeforeExtraction": False}, {}):
                (contents / "Info.plist").write_bytes(plistlib.dumps({**info, **change}))
                if change:
                    with self.subTest(change=change), self.assertRaises(ValueError):
                        mac.check_app(root, "1.2.3", key)
                else:
                    mac.check_app(root, "1.2.3", key)
            (contents/"Helpers/agent-world").rename(root/"agent-world")
            with self.assertRaisesRegex(ValueError, "embedded binary"):
                mac.check_app(root, "1.2.3", key)

    def test_public_source_boundary(self):
        for path in (*dist.release.INTEGRATIONS, "tests/openclaw_gateway.mjs", "tests/openclaw_actions.mjs",
                     "tests/openclaw_observer.mjs", "src/setup/service.cpp", "tests/test_setup.py", "install", ".github/workflows/release.yml",
                     "script/agent-world.nsi", "script/hooks", "knowledge/operations/setup.md"):
            self.assertTrue(dist.public_file(path, "100644"))
        for private in ("website/dist/index.html", ".codex/agents/astra.toml"):
            self.assertFalse(dist.public_file(private, "100644"))
        for path in ("integrations/openclaw/device.json", "integrations/node_modules/index.js",
                     "tests/unreviewed.mjs", "private.key", "build/test.py", "src/../abc.cpp", "tests/fake.exe",
                     "test/.env", "script/secret.p12", "tmp/note.md", "assets/private.png", "src/name\n.cpp"):
            with self.subTest(path=path), self.assertRaises(ValueError):
                dist.public_file(path, "100644")
        for mode in ("120000", "160000"):
            with self.assertRaises(ValueError):
                dist.public_file("src/file.cpp", mode)
        with self.assertRaises(ValueError):
            dist.source(Path("."), "main", "0.1.0")

    def test_cask_pins_each_platform_to_its_own_release_asset(self):
        with tempfile.TemporaryDirectory() as temp:
            dmg = Path(temp, "AgentWorld.dmg")
            dmg.write_bytes(b"final image after notarization")
            linux = Path(temp, "agent-world-1.2.3-linux-x64.zip")
            linux.write_bytes(b"verified Linux release archive")
            recipe = dist.cask(dmg, "1.2.3")
            self.assertIn('version "1.2.3"', recipe)
            self.assertIn('homepage "https://playagentworld.com/"', recipe)
            _, platforms = recipe.split("on_macos do")
            macos, ubuntu = platforms.split("on_linux do")
            for block, asset in ((macos, dmg), (ubuntu, linux)):
                self.assertIn('sha256 "'+hashlib.sha256(asset.read_bytes()).hexdigest()+'"', block)
                filename = asset.name.replace("1.2.3", "#{version}")
                self.assertIn('url "'+dist.REPO+'/releases/download/v#{version}/'+filename+'"', block)
            self.assertIn('auto_updates true', macos)
            self.assertIn('app "Agent World.app"', macos)
            self.assertIn('depends_on macos: :ventura', macos)
            self.assertIn('depends_on arch: :x86_64', ubuntu)
            for command in ("agent-world", "agent-world-window"):
                self.assertIn(f'binary "agent-world/bin/{command}"', ubuntu)
            self.assertNotIn("auto_updates", ubuntu)
            self.assertNotIn("latest", recipe)
            self.assertNotIn("postflight", recipe)
            for invalid in ('0.1.0"\n', "latest", "../../bad"):
                with self.assertRaises(ValueError):
                    dist.cask(dmg, invalid)

    def test_cask_requires_both_downloads_for_the_selected_version(self):
        with tempfile.TemporaryDirectory() as temp:
            dmg = Path(temp, "AgentWorld.dmg")
            dmg.write_bytes(b"mac")
            Path(temp, "agent-world-1.2.2-linux-x64.zip").write_bytes(b"older build")
            linux = Path(temp, "agent-world-1.2.3-linux-x64.zip")
            with self.assertRaises(ValueError):
                dist.cask(dmg, "1.2.3")
            linux.touch()
            with self.assertRaises(ValueError):
                dist.cask(dmg, "1.2.3")
            linux.write_bytes(b"linux")
            dmg.write_bytes(b"")
            with self.assertRaises(ValueError):
                dist.cask(dmg, "1.2.3")

    @unittest.skipIf(sys.platform == "win32", "Debian links are exercised on POSIX hosts")
    def test_debian_layout_keeps_relay_and_font_beside_window(self):
        with tempfile.TemporaryDirectory() as temp:
            stage = Path(temp, "stage")
            root = Path(temp, "root")
            for file in ("bin/agent-world", "bin/agent-world-window", "bin/Jersey10-Regular.ttf",
                         "licenses/AgentWorld/LICENSE", "share/applications/agent-world-window.desktop"):
                path = stage / file
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(file.encode())
            lib = dist.deb_tree(stage, root)
            for exe in ("agent-world", "agent-world-window"):
                self.assertEqual((root/"usr/bin"/exe).resolve(), (lib/exe).resolve())
                self.assertEqual((lib/exe).stat().st_mode & 0o777, 0o755)
            self.assertTrue((lib/"Jersey10-Regular.ttf").is_file())
            self.assertTrue((root/"usr/share/doc/agent-world/copyright").is_file())
            self.assertTrue((root/"usr/share/applications/agent-world-window.desktop").is_file())

    def test_stale_native_output_and_unvalidated_stage_are_rejected(self):
        with tempfile.TemporaryDirectory() as temp, patch.object(dist, "make_dmg") as packager:
            root = Path(temp)
            stage = root/"stage"
            stage.mkdir()
            version = dist.release.project_version()
            with self.assertRaises(ValueError):
                dist.native(stage, root/"out", "macos-universal", version)
            (root/"out"/dist.DMG).write_bytes(b"previous")
            with self.assertRaisesRegex(ValueError, "fresh"):
                dist.native(stage, root/"out", "macos-universal", version)
            self.assertEqual((root/"out"/dist.DMG).read_bytes(), b"previous")
            packager.assert_not_called()

    def test_windows_installer_stays_per_user_and_does_not_edit_hook_profiles(self):
        recipe = (dist.ROOT / "script/agent-world.nsi").read_text()
        self.assertIn("RequestExecutionLevel user", recipe)
        self.assertIn("WriteUninstaller", recipe)
        self.assertIn("CreateShortcut", recipe)
        self.assertIn("WriteRegStr HKCU", recipe)
        for unexpected in ("HKLM", "hooks.json", "settings.json", "ExecShell", 'RMDir /r "$INSTDIR"'):
            self.assertNotIn(unexpected, recipe)
        self.assertNotIn("Program Files", recipe)


if __name__ == "__main__":
    unittest.main()
