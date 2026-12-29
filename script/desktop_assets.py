"""Resolve the separately distributed desktop artwork and font without writing to source."""
import argparse
import hashlib
from io import BytesIO
import json
import os
from pathlib import Path, PureWindowsPath
import tempfile
from urllib.parse import urlsplit
from urllib.request import urlopen
import zipfile


ROOT = Path(__file__).resolve().parents[1]
MANIFEST = json.loads((ROOT / "assets/manifest.json").read_text(encoding="utf-8"))
FILES = MANIFEST["files"]
NAME = MANIFEST["archive"]
LIMIT = 8 * 1024 * 1024


def verify(name, data):
    if hashlib.sha256(data).hexdigest() != FILES[name]:
        raise ValueError(f"Desktop asset differs from source manifest: {name}")
    return data


def validate_paths():
    for name in (*FILES, NAME):
        if not name or PureWindowsPath(name).anchor or "\\" in name or any(
                part in ("", ".", "..") for part in name.split("/")):
            raise ValueError(f"Invalid asset path: {name}")
    if "/" in NAME:
        raise ValueError("Expected a desktop archive filename")


def read_pack(data):
    validate_paths()
    if len(data) > LIMIT:
        raise ValueError("Desktop asset archive is too large")
    if hashlib.sha256(data).hexdigest() != MANIFEST["sha256"]:
        raise ValueError(f"Unexpected SHA-256 for {NAME}")
    with zipfile.ZipFile(BytesIO(data)) as archive:
        if sorted(archive.namelist()) != sorted(FILES) or sum(i.file_size for i in archive.infolist()) > LIMIT:
            raise ValueError("Unexpected desktop asset inventory")
        return {name: verify(name, archive.read(name)) for name in FILES}


def fetch(url):
    if urlsplit(url).scheme != "https":
        raise ValueError("The desktop asset URL must use HTTPS")
    with urlopen(url, timeout=45) as response:
        if urlsplit(response.geturl()).scheme != "https":
            raise ValueError("Insecure desktop asset redirect")
        return response.read(LIMIT + 1)


def resolve():
    validate_paths()
    explicit = os.environ.get("AGENT_WORLD_ASSET_ARCHIVE")
    if explicit:
        candidates = [Path(explicit).expanduser()]
    else:
        candidates = [ROOT.parent / NAME, Path.home() / ".local/share/agent-world" / NAME]
    for file in candidates:
        if file.is_file():
            with file.open("rb") as stream:
                return read_pack(stream.read(LIMIT + 1))
    url = os.environ.get("AGENT_WORLD_ASSET_URL")
    if not explicit and url:
        return read_pack(fetch(url))
    raise ValueError(f"Missing {NAME}. Put it beside the checkout or set AGENT_WORLD_ASSET_ARCHIVE. "
                     "See assets/icons/README.md.")


def pack(source, destination):
    """Recreate the reviewed ZIP with a fixed order, timestamp and file modes."""
    validate_paths()
    data = BytesIO()
    with zipfile.ZipFile(data, "w") as archive:
        for name in sorted(FILES):
            path = source / name
            if not path.resolve().is_relative_to(source.resolve()) or path.stat().st_size > LIMIT:
                raise ValueError(f"Invalid asset input: {name}")
            item = zipfile.ZipInfo(name)
            item.create_system = 3
            item.external_attr = 0o100644 << 16
            archive.writestr(item, verify(name, path.read_bytes()))
    payload = data.getvalue()
    read_pack(payload)
    with destination.open("xb") as output:
        output.write(payload)


def materialize(folder):
    folder = folder.resolve()
    if folder == ROOT or folder.is_relative_to(ROOT / "assets"):
        raise ValueError("Choose a build directory outside the source assets")
    files = resolve()
    for name, data in files.items():
        # Original artwork is for maintainers. License text comes from the repository.
        if name in ("icons/source.png", "OFL.txt"):
            continue
        target = folder / name
        if not target.resolve().is_relative_to(folder):
            raise ValueError("Asset output escapes the build directory")
        if target.is_file() and target.read_bytes() == data:
            continue
        target.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=target.parent, delete=False) as output:
            temporary = Path(output.name)
            output.write(data)
        try:
            temporary.chmod(0o644)
            temporary.replace(target)
        finally:
            temporary.unlink(missing_ok=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path, help="Build asset directory, or ZIP file with --pack")
    parser.add_argument("--pack", type=Path, metavar="DIR", help="Repack a verified external directory")
    args = parser.parse_args()
    try:
        if args.pack:
            pack(args.pack, args.destination)
        else:
            materialize(args.destination)
    except (OSError, ValueError, zipfile.BadZipFile) as exc:
        parser.error(str(exc))
