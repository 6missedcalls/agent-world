"""Release layout, cross-target header checks and untrusted staging cases."""
from pathlib import Path
import hashlib
import os
import plistlib
import stat
import struct
import tempfile
import unittest
from unittest.mock import patch
import zipfile

from script import package_release as release


VERSION = release.project_version()


def executable(target):
    # Minimal headers let each host test all three architecture gates. The
    # platform builds separately package and smoke-test actual binaries.
    data = bytearray(256)
    if target == "macos-universal":
        struct.pack_into(">II", data, 0, 0xCAFEBABE, 2)
        for i, cpu in enumerate((0x01000007, 0x0100000C)):
            offset = 64 + 64 * i
            struct.pack_into(">5I", data, 8 + 20 * i, cpu, 0, offset, 64, 0)
            struct.pack_into("<4I", data, offset, 0xFEEDFACF, cpu, 0, 2)
    elif target == "windows-x64":
        data[:2] = b"MZ"
        struct.pack_into("<I", data, 60, 128)
        struct.pack_into("<4sH", data, 128, b"PE\0\0", 0x8664)
        struct.pack_into("<H", data, 152, 0x20B)
    else:
        data[:6] = b"\x7fELF\x02\x01"
        struct.pack_into("<HH", data, 16, 3, 62)
    return data


class ReleasePackageTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.output = self.root / "dist"
        # Offline unit fixtures. The native build jobs verify production bytes.
        self.resources = {name: name.encode() for name in release.RESOURCES}
        pins = patch.dict(release.RESOURCES, {
            name: hashlib.sha256(data).hexdigest() for name, data in self.resources.items()})
        pins.start()
        self.addCleanup(pins.stop)

    def stage(self, target="linux-x64"):
        stage = self.root / target
        names, binaries, assets = release.layout(target)
        if target == "windows-x64":
            names.add("licenses/vcpkg/zlib/copyright")
        for name in names:
            path = stage / name
            path.parent.mkdir(parents=True, exist_ok=True)
            if name in binaries:
                path.write_bytes(executable(target))
            elif name in assets and assets[name] in self.resources:
                path.write_bytes(self.resources[assets[name]])
            elif name in assets:
                path.write_bytes((release.ROOT / assets[name]).read_bytes())
            elif name.endswith("Info.plist"):
                path.write_bytes(plistlib.dumps({"CFBundleVersion": VERSION,
                                                 "CFBundleShortVersionString": VERSION}))
            else:
                path.write_bytes(b"fixture")
        return stage

    def test_observer_resources_are_exact_and_verified(self):
        installer = (release.ROOT / "script/agent-world.nsi").read_text()
        sources = set(release.INTEGRATIONS)
        self.assertEqual(len(sources), 9)
        for name in sources:
            native = name.replace("/", "\\")
            self.assertIn('File "${STAGE}\\bin\\' + native + '"', installer)
            self.assertIn('Delete "$INSTDIR\\bin\\' + native + '"', installer)
        for target in release.TARGETS:
            with self.subTest(target=target):
                stage = self.stage(target)
                root = stage / (release.APP + "Resources" if target == "macos-universal" else "bin")
                self.assertEqual({p.relative_to(root).as_posix() for p in
                                  (root / "integrations").rglob("*") if p.is_file()}, sources)
                extra = root / "integrations/openclaw-client/device.json"
                extra.write_bytes(b"fixture")
                with self.assertRaisesRegex(ValueError, "Unexpected staged file"):
                    release.package(stage, self.output, target, VERSION)
                extra.unlink()
                (root / "integrations/openclaw-client/bridge.mjs").write_bytes(b"modified")
                with self.assertRaisesRegex(ValueError, "differs from source"):
                    release.package(stage, self.output, target, VERSION)

    def test_members_permissions_version_and_repeatability(self):
        for target in release.TARGETS:
            with self.subTest(target=target):
                stage = self.stage(target)
                first = release.package(stage, self.output, target, VERSION)
                self.assertEqual(first.name, f"agent-world-{VERSION}-{target}.zip")
                with zipfile.ZipFile(first) as archive:
                    self.assertIsNone(archive.testzip())
                    self.assertEqual(archive.read("agent-world/VERSION"), (VERSION + "\n").encode())
                    self.assertEqual(archive.namelist(), sorted(set(archive.namelist())))
                    for item in archive.infolist():
                        self.assertTrue(item.filename.startswith("agent-world/"))
                        binary = item.filename.endswith(("/agent-world", "/agent-world.exe",
                            "/agent-world-window", "/agent-world-window.exe", "/agent-world-runner",
                            "/MacOS/Agent World"))
                        self.assertEqual(item.create_system, 3)
                        self.assertEqual(item.external_attr >> 16, stat.S_IFREG | (0o755 if binary else 0o644))
                    if target == "windows-x64":
                        self.assertIn("agent-world/licenses/vcpkg/zlib/copyright", archive.namelist())
                        self.assertIn("agent-world/bin/agent-world.exe", archive.namelist())
                    elif target == "macos-universal":
                        self.assertIn("agent-world/Agent World.app/Contents/Helpers/agent-world",
                                      archive.namelist())
                        self.assertIn("agent-world/Agent World.app/Contents/Helpers/agent-world-runner",
                                      archive.namelist())
                        self.assertTrue(all(name == "agent-world/VERSION" or
                                            name.startswith("agent-world/Agent World.app/Contents/")
                                            for name in archive.namelist()))
                    else:
                        self.assertIn("agent-world/bin/agent-world", archive.namelist())
                        self.assertIn("agent-world/share/applications/agent-world-window.desktop",
                                      archive.namelist())
                for path in stage.rglob("*"):
                    os.utime(path, (1580515200, 1580515200))
                second = release.package(stage, self.root / "again", target, VERSION)
                self.assertEqual(first.read_bytes(), second.read_bytes())
                with self.assertRaises(FileExistsError):
                    release.package(stage, self.output, target, VERSION)

    def test_embedded_dependency_notices_are_required_and_unchanged(self):
        for target in release.TARGETS:
            with self.subTest(target=target):
                stage = self.stage(target)
                folder = "Agent World.app/Contents/Resources/Licenses" if target == "macos-universal" else "licenses"
                libraries = ["raylib"] if target == "macos-universal" else ["raylib", "whisper.cpp"]
                if target == "linux-x64":
                    libraries.append("boost")
                for library in libraries:
                    notice = stage / folder / library / "NOTICE.txt"
                    original = notice.read_bytes()
                    notice.write_bytes(b"shortened notice")
                    with self.assertRaisesRegex(ValueError, "differs from source"):
                        release.package(stage, self.output, target, VERSION)
                    notice.unlink()
                    with self.assertRaisesRegex(ValueError, "Missing staged files"):
                        release.package(stage, self.output, target, VERSION)
                    notice.write_bytes(original)

    def test_rejects_modified_external_resources(self):
        for target, path in (("linux-x64", "share/icons/hicolor/256x256/apps/agent-world.png"),
                             ("windows-x64", "bin/Jersey10-Regular.ttf"),
                             ("macos-universal", release.APP + "Resources/AgentWorld.icns")):
            with self.subTest(target=target):
                stage = self.stage(target)
                (stage / path).write_bytes(b"modified")
                with self.assertRaisesRegex(ValueError, "differs from source"):
                    release.package(stage, self.output, target, VERSION)

    def test_target_format_and_slice_checks(self):
        for target in release.TARGETS:
            with self.subTest(target=target):
                stage = self.stage(target)
                path = stage / {"windows-x64": "bin/agent-world.exe", "linux-x64": "bin/agent-world",
                                "macos-universal": release.APP + "Helpers/agent-world"}[target]
                data = executable(target)
                # Remove Intel on macOS, or mark an x64 executable as ARM.
                if target == "macos-universal":
                    data[68] = 12
                elif target == "windows-x64":
                    struct.pack_into("<H", data, 132, 0xAA64)
                else:
                    struct.pack_into("<H", data, 18, 183)
                path.write_bytes(data)
                with self.assertRaisesRegex(ValueError, "architecture"):
                    release.package(stage, self.output, target, VERSION)
                path.write_bytes(b"short")
                with self.assertRaisesRegex(ValueError, "architecture"):
                    release.package(stage, self.output, target, VERSION)
                self.assertFalse(self.output.exists())

    def test_mac_rejects_old_split_and_duplicated_relay(self):
        stage = self.stage("macos-universal")
        relay = stage / release.APP / "Helpers/agent-world"
        old = stage / "bin/agent-world"
        old.parent.mkdir()
        old.write_bytes(relay.read_bytes())
        with self.assertRaisesRegex(ValueError, "Unexpected staged file"):
            release.package(stage, self.output, "macos-universal", VERSION)
        relay.unlink()
        with self.assertRaisesRegex(ValueError, "Unexpected staged file"):
            release.package(stage, self.output, "macos-universal", VERSION)
        old.unlink()
        with self.assertRaisesRegex(ValueError, "Missing staged files: .*Helpers/agent-world"):
            release.package(stage, self.output, "macos-universal", VERSION)

    def test_stapled_bundle_preserves_ticket(self):
        stage = self.stage("macos-universal")
        ticket = release.APP + "CodeResources"
        (stage / ticket).write_bytes(b"ticket fixture")
        output = release.package(stage, self.output, "macos-universal", VERSION)
        with zipfile.ZipFile(output) as archive:
            self.assertEqual(archive.read("agent-world/" + ticket), b"ticket fixture")

    def test_version_and_destination_are_not_arbitrary_paths(self):
        stage = self.stage("macos-universal")
        for version in ("../../other", "v" + VERSION, VERSION + "\n", VERSION + ".1"):
            with self.assertRaisesRegex(ValueError, "version"):
                release.package(stage, self.output, "macos-universal", version)
        with self.assertRaisesRegex(ValueError, "outside"):
            release.package(stage, stage / "dist", "macos-universal", VERSION)
        (stage / release.APP / "Info.plist").write_bytes(plistlib.dumps({"CFBundleVersion": "stale"}))
        with self.assertRaisesRegex(ValueError, "bundle version"):
            release.package(stage, self.output, "macos-universal", VERSION)
        self.assertFalse(self.output.exists())

    def test_rejects_stale_files_and_missing_notices(self):
        stage = self.stage()
        for name in (".env", "bin/config.toml", "bin/agent-world-runner", "VERSION"):
            extra = stage / name
            extra.write_bytes(b"must not be shipped")
            with self.assertRaisesRegex(ValueError, "Unexpected"):
                release.package(stage, self.output, "linux-x64", VERSION)
            extra.unlink()
        notice = stage / "licenses/AgentWorld/LICENSE"
        notice.write_bytes(b"stale notice")
        with self.assertRaisesRegex(ValueError, "differs"):
            release.package(stage, self.output, "linux-x64", VERSION)
        notice.unlink()
        with self.assertRaisesRegex(ValueError, "Missing"):
            release.package(stage, self.output, "linux-x64", VERSION)
        self.assertFalse(self.output.exists())

    @unittest.skipIf(os.name == "nt", "Creating symlinks may require Windows developer mode")
    def test_rejects_links_even_on_expected_paths(self):
        stage = self.stage()
        path = stage / "licenses/raylib/LICENSE"
        outside = self.root / "outside"
        path.rename(outside)
        os.link(outside, path)
        with self.assertRaisesRegex(ValueError, "hard link"):
            release.package(stage, self.output, "linux-x64", VERSION)
        path.unlink()
        path.symlink_to(outside)
        with self.assertRaisesRegex(ValueError, "links"):
            release.package(stage, self.output, "linux-x64", VERSION)
        self.assertFalse(self.output.exists())


if __name__ == "__main__":
    unittest.main()
