#!/usr/bin/env python3
"""Package one tested, freshly staged desktop build without executing its contents."""
import argparse
import hashlib
import json
from pathlib import Path
import plistlib
import re
import stat
import struct
import zipfile


ROOT = Path(__file__).resolve().parents[1]
RESOURCES = {"assets/" + name: digest for name, digest in
             json.loads((ROOT / "assets/manifest.json").read_bytes())["files"].items()}
# Ship only the reviewed adapters, never dependencies or local device state.
INTEGRATIONS = (
    "integrations/hermes/observe.py",
    "integrations/openclaw/index.js",
    "integrations/openclaw/identity.js",
    "integrations/openclaw/openclaw.plugin.json",
    "integrations/openclaw/package.json",
    "integrations/openclaw-client/actions.mjs",
    "integrations/openclaw-client/reviews.mjs",
    "integrations/openclaw-client/gateway.mjs",
    "integrations/openclaw-client/bridge.mjs",
)
TARGETS = ("macos-universal", "linux-x64", "windows-x64")
APP = "Agent World.app/Contents/"
VERSION = r"(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)"
MAX_BYTES = 256 * 1024 * 1024


def project_version():
    cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    match = re.search(r"^project\(AgentWorld\s+VERSION\s+(" + VERSION + r")(?=\s|\))", cmake, re.M)
    if not match:
        raise ValueError("Expected a three-part AgentWorld project version")
    return match.group(1)


def layout(target):
    """Return the precise paths installed by the desktop CMake targets."""
    if target not in TARGETS:
        raise ValueError("Unknown desktop target")
    mac = target == "macos-universal"
    resource = APP + "Resources/" if mac else "bin/"
    licenses = resource + "Licenses/" if mac else "licenses/"
    assets = {
        resource + "Jersey10-Regular.ttf": "assets/Jersey10-Regular.ttf",
        licenses + "AgentWorld/LICENSE": "LICENSE",
        licenses + "Jersey10/OFL.txt": "assets/OFL.txt",
        licenses + "md4c/LICENSE.md": "third_party/md4c/LICENSE.md",
        licenses + "raylib/NOTICE.txt": "third_party/raylib/NOTICE.txt",
    }
    assets.update({resource + path: path for path in INTEGRATIONS})
    required = {licenses + "raylib/LICENSE"}
    if mac:
        binaries = {APP + "MacOS/Agent World", APP + "Helpers/agent-world", APP + "Helpers/agent-world-runner"}
        required.update({APP + "Info.plist", APP + "_CodeSignature/CodeResources"})
        assets[resource + "AgentWorld.icns"] = "assets/icons/AgentWorld.icns"
    else:
        suffix = ".exe" if target == "windows-x64" else ""
        binaries = {"bin/agent-world" + suffix, "bin/agent-world-window" + suffix}
        required.add("licenses/whisper.cpp/LICENSE")
        assets["licenses/whisper.cpp/NOTICE.txt"] = "third_party/whisper.cpp/NOTICE.txt"
        if target == "windows-x64":
            required.update("licenses/vcpkg/" + pkg + "/copyright" for pkg in
                            ("boost-json", "curl", "libuv", "openssl", "sdl2", "sqlite3"))
        else:
            assets["licenses/boost/NOTICE.txt"] = "third_party/boost/NOTICE.txt"
            assets["share/icons/hicolor/256x256/apps/agent-world.png"] = "assets/icons/agent-world.png"
            assets["share/applications/agent-world-window.desktop"] = "src/portable/agent-world-window.desktop"
    return required | binaries | assets.keys(), binaries, assets


def check_binary(target, name, data):
    # Reject obvious architecture or format mix-ups before the build is
    # labeled. The native CLI and GUI smoke tests are separate release gates.
    valid = False
    if target == "linux-x64" and len(data) >= 64:
        valid = (data[:6] == b"\x7fELF\x02\x01" and data[16:18] in (b"\x02\0", b"\x03\0")
                 and data[18:20] == b"\x3e\0")
    elif target == "windows-x64" and len(data) >= 64:
        pe = struct.unpack_from("<I", data, 60)[0]
        valid = (data[:2] == b"MZ" and pe >= 64 and data[pe:pe+6] == b"PE\0\0\x64\x86"
                 and data[pe+24:pe+26] == b"\x0b\x02")
    elif target == "macos-universal" and len(data) >= 48:
        # Apple's universal binary header is big endian. Both Mach-O
        # executables in this release are little-endian 64-bit slices.
        cpus = set()
        if data[:8] == b"\xca\xfe\xba\xbe\0\0\0\x02":
            for entry in (8, 28):
                cpu, _, start, size, _ = struct.unpack_from(">5I", data, entry)
                if (start >= 48 and size >= 32 and start + size <= len(data)
                        and data[start:start+8] == struct.pack("<II", 0xFEEDFACF, cpu)
                        and data[start+12:start+16] == b"\x02\0\0\0"):
                    cpus.add(cpu)
        valid = cpus == {0x01000007, 0x0100000C}
    if not valid:
        raise ValueError(f"Wrong executable format or architecture for {target}: {name}")


def staged_files(path):
    info = path.lstat()
    if stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
        raise ValueError(f"Staging links are forbidden: {path}")
    if stat.S_ISDIR(info.st_mode):
        for child in path.iterdir():
            yield from staged_files(child)
    elif stat.S_ISREG(info.st_mode) and info.st_nlink == 1:
        yield path, info.st_size
    else:
        raise ValueError(f"Unexpected file type or hard link: {path}")


def package(stage, output, target, version):
    if version != project_version():
        raise ValueError("Release version must match the CMake project version")
    required, binaries, assets = layout(target)
    if output.resolve().is_relative_to(stage.resolve()):
        raise ValueError("Place release archives outside the staging directory")
    entries = {"VERSION": (version + "\n").encode("ascii")}
    total = 0
    for path, size in staged_files(stage):
        name = path.relative_to(stage).as_posix()
        # Static Windows dependencies include additional transitive notices.
        notice = target == "windows-x64" and re.fullmatch(
            r"licenses/vcpkg/[a-z0-9][a-z0-9-]*/copyright", name)
        ticket = target == "macos-universal" and name == APP + "CodeResources"
        if name not in required and not notice and not ticket:
            raise ValueError(f"Unexpected staged file: {name}")
        total += size
        if size == 0 or total > MAX_BYTES:
            raise ValueError(f"Empty file or oversized release: {name}")
        data = path.read_bytes()
        if len(data) != size:
            raise ValueError(f"Staging changed while packaging: {name}")
        if name in binaries:
            check_binary(target, name, data)
        if name in assets:
            source = assets[name]
            if source in RESOURCES:
                matches = hashlib.sha256(data).hexdigest() == RESOURCES[source]
            else:
                matches = data == (ROOT / source).read_bytes()
            if not matches:
                raise ValueError(f"Staged resource differs from source: {name}")
        if name == APP + "Info.plist":
            info = plistlib.loads(data)
            if any(info.get(key) != version for key in ("CFBundleVersion", "CFBundleShortVersionString")):
                raise ValueError("App bundle version mismatch")
        entries[name] = data
    missing = required - entries.keys()
    if missing:
        raise ValueError("Missing staged files: " + ", ".join(sorted(missing)))

    # Read and validate all bytes before writing. Refuse to overwrite an
    # existing candidate or append stale files to another build.
    output.mkdir(parents=True, exist_ok=True)
    destination = output / f"agent-world-{version}-{target}.zip"
    with zipfile.ZipFile(destination, "x") as archive:
        for name in sorted(entries):
            item = zipfile.ZipInfo("agent-world/" + name)  # Fixed ZIP epoch.
            item.create_system = 3
            item.external_attr = (stat.S_IFREG | (0o755 if name in binaries else 0o644)) << 16
            archive.writestr(item, entries[name], compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    return destination


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", required=True, choices=TARGETS)
    parser.add_argument("--version", required=True)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    try:
        print(package(args.stage, args.output, args.target, args.version))
    except (OSError, ValueError, plistlib.InvalidFileException) as error:
        parser.error(str(error))
