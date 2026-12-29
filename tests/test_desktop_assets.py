"""Offline checks for the separately distributed desktop resources."""
import hashlib
from io import BytesIO
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

from script import desktop_assets as assets


def digest(data):
    return hashlib.sha256(data).hexdigest()


def archive(files, compression=zipfile.ZIP_STORED):
    data = BytesIO()
    with zipfile.ZipFile(data, "w") as pack:
        for name, content in sorted(files.items()):
            item = zipfile.ZipInfo(name)
            item.create_system = 3
            item.external_attr = 0o100644 << 16
            pack.writestr(item, content, compress_type=compression)
    return data.getvalue()


class DesktopAssets(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.build = self.root / "build resources"
        self.source = self.root / "originals"
        self.local = self.root / assets.NAME
        self.files = {name: name.encode() for name in assets.FILES}
        for name, content in self.files.items():
            path = self.source / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(content)
        self.data = archive(self.files)
        hashes = {name: digest(content) for name, content in self.files.items()}
        manifest = dict(assets.MANIFEST, files=hashes, sha256=digest(self.data))
        self.start(patch.multiple(assets, ROOT=self.root / "repo", FILES=hashes, MANIFEST=manifest))
        self.start(patch.object(Path, "home", return_value=self.root / "home"))
        self.start(patch.dict(os.environ, AGENT_WORLD_ASSET_ARCHIVE="", AGENT_WORLD_ASSET_URL=""))
        self.request = self.start(patch.object(assets, "urlopen"))

    def start(self, patcher):
        self.addCleanup(patcher.stop)
        return patcher.start()

    def test_pack_is_deterministic_and_never_overwrites(self):
        assets.pack(self.source, self.local)
        self.assertEqual(self.local.read_bytes(), self.data)
        font = self.source / "Jersey10-Regular.ttf"
        os.utime(font, (1000000000, 1000000000))
        second = self.root / "copy.zip"
        assets.pack(self.source, second)
        self.assertEqual(second.read_bytes(), self.data)
        with self.assertRaises(FileExistsError):
            assets.pack(self.source, second)
        font.write_bytes(b"changed")
        with self.assertRaises(ValueError):
            assets.pack(self.source, self.root / "bad.zip")

    def test_inventory_and_individual_hashes_even_with_matching_zip_digest(self):
        missing = dict(self.files)
        del missing["OFL.txt"]
        for files in (missing, self.files | {"extra": b"x"}, self.files | {"OFL.txt": b"changed"}):
            payload = archive(files)
            with patch.dict(assets.MANIFEST, sha256=digest(payload)), self.assertRaises(ValueError):
                assets.read_pack(payload)

    def test_oversized_expansion_even_with_valid_hashes(self):
        large = b"x" * (assets.LIMIT + 1)
        payload = archive(self.files | {"OFL.txt": large}, zipfile.ZIP_DEFLATED)
        self.assertLess(len(payload), assets.LIMIT)
        with patch.dict(assets.MANIFEST, sha256=digest(payload)), \
                patch.dict(assets.FILES, {"OFL.txt": digest(large)}), self.assertRaises(ValueError):
            assets.read_pack(payload)

    def test_explicit_archive_has_no_fallback(self):
        self.local.write_bytes(self.data)
        chosen = self.root / "explicit source.zip"
        os.environ.update(AGENT_WORLD_ASSET_ARCHIVE=str(chosen), AGENT_WORLD_ASSET_URL="https://example.org/a")
        with self.assertRaises(ValueError):
            assets.resolve()
        chosen.write_bytes(self.data[:-1])
        with self.assertRaises(ValueError):
            assets.resolve()
        chosen.write_bytes(self.data)
        self.assertEqual(assets.resolve(), self.files)
        self.request.assert_not_called()

    def test_require_https_including_redirects(self):
        with self.assertRaises(ValueError):
            assets.fetch("http://example.org/a")
        self.request.assert_not_called()
        response = self.request.return_value.__enter__.return_value
        response.geturl.return_value = "http://example.org/b"
        with self.assertRaises(ValueError):
            assets.fetch("https://example.org/a")
        response.read.assert_not_called()

    def test_runtime_only_and_stable_mtime(self):
        self.local.write_bytes(self.data)
        assets.materialize(self.build)
        runtime = set(self.files) - {"OFL.txt", "icons/source.png"}
        self.assertEqual({p.relative_to(self.build).as_posix() for p in self.build.rglob("*") if p.is_file()}, runtime)
        for name in runtime:
            file = self.build / name
            self.assertEqual(file.read_bytes(), self.files[name])
            os.utime(file, (1000000000, 1000000000))
        assets.materialize(self.build)
        for name in runtime:
            self.assertEqual((self.build / name).stat().st_mtime, 1000000000)
        self.request.assert_not_called()

    def test_no_output_through_external_symlink(self):
        self.local.write_bytes(self.data)
        self.build.mkdir()
        outside = self.root / "outside"
        outside.mkdir()
        try:
            (self.build / "icons").symlink_to(outside, target_is_directory=True)
        except OSError as exc:
            self.skipTest(str(exc))
        with self.assertRaises(ValueError):
            assets.materialize(self.build)
        self.assertEqual(list(outside.iterdir()), [])
