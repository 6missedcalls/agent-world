#!/bin/sh
# Standalone per-user installer. Keep all Python imports out of the checkout and
# user site, including when this file is downloaded next to an untrusted module.
set -eu
if command -v python3 >/dev/null 2>&1 && python3 -I -S -c 'import sys; sys.exit(sys.version_info < (3, 9))' 2>/dev/null; then
    interpreter=python3
elif command -v python >/dev/null 2>&1 && python -I -S -c 'import sys; sys.exit(sys.version_info < (3, 9))' 2>/dev/null; then
    interpreter=python
else
    echo 'Agent World requires Python 3.9 or newer to install.' >&2
    exit 1
fi
exec "$interpreter" -I -S - "$0" "$@" <<'PY'
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shlex
import shutil
import stat
import subprocess
import sys
import tempfile
from urllib.error import HTTPError
from urllib.parse import urlsplit
from urllib.request import HTTPRedirectHandler, build_opener
import zipfile

REPO = "6missedcalls/agent-world"
WORKFLOW = REPO + "/.github/workflows/release.yml"
LIMIT = 256 * 1024 * 1024
APP = "Agent World.app"
MAC_HELPERS = (APP + "/Contents/Helpers/agent-world", APP + "/Contents/Helpers/agent-world-runner")
MAC_EXECUTABLES = {*MAC_HELPERS, APP + "/Contents/MacOS/Agent World"}

SPARKLE = APP + "/Contents/Frameworks/Sparkle.framework/"
SPARKLE_LINKS = {SPARKLE + name: "Versions/Current/" + name for name in (
    "Sparkle", "Autoupdate", "Updater.app", "Resources", "XPCServices", "Modules", "Headers", "PrivateHeaders")}
SPARKLE_LINKS[SPARKLE + "Versions/Current"] = "B"
SPARKLE_TOOLS = {SPARKLE + "Versions/B/" + path for path in (
    "Sparkle", "Autoupdate", "Updater.app/Contents/MacOS/Updater",
    "XPCServices/Installer.xpc/Contents/MacOS/Installer", "XPCServices/Downloader.xpc/Contents/MacOS/Downloader")}


def fail(message):
    raise SystemExit("Agent World: " + message)


def release_version(script, explicit):
    if explicit is None:
        cmake = script.resolve().parent.parent / "CMakeLists.txt"
        if cmake.is_file():
            match = re.search(r"(?m)^project\(AgentWorld VERSION (\S+) ", cmake.read_text(encoding="utf-8"))
            if match:
                explicit = match.group(1)
    if not explicit or not re.fullmatch(r"(?:0|[1-9][0-9]*)(?:\.(?:0|[1-9][0-9]*)){2}", explicit):
        fail("supply an exact release version with --version X.Y.Z.")
    return explicit


def platform_info():
    arch = platform.machine().lower()
    if sys.platform == "darwin" and arch in ("arm64", "x86_64"):
        return "macos-universal", Path.home() / "Applications" / "Agent World"
    if arch in ("x86_64", "amd64"):
        if sys.platform == "linux":
            return "linux-x64", Path.home() / ".local/opt/agent-world"
        if sys.platform == "win32" and os.environ.get("LOCALAPPDATA"):
            return "windows-x64", Path(os.environ["LOCALAPPDATA"]) / "Programs/Agent World"
    fail("no package for this system. See knowledge/operations/desktop.md for source builds.")


class ReleaseRedirect(HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        target = urlsplit(newurl)
        if target.scheme != "https" or target.netloc not in {
            "github.com", "release-assets.githubusercontent.com", "objects.githubusercontent.com"
        }:
            fail("unexpected release download redirect.")
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def fetch(url, archive, local):
    # Take one private snapshot even for a user-supplied local download.
    source = local.open("rb") if local else build_opener(ReleaseRedirect()).open(url, timeout=60)
    digest = hashlib.sha256()
    with source, archive.open("xb") as out:
        while chunk := source.read(1024 * 1024):
            if out.tell() + len(chunk) > LIMIT:
                fail("release archive exceeds the download limit.")
            digest.update(chunk)
            out.write(chunk)
    return digest.hexdigest()


def github():
    gh = shutil.which("gh")
    # Older Windows Pythons also search the current directory. Never load a
    # local gh.exe from the same directory as a freshly downloaded ZIP.
    if not gh or not Path(gh).is_absolute() or (os.name == "nt" and Path(gh).suffix.lower() != ".exe"):
        fail("install and sign in to GitHub CLI or supply an independently trusted --sha256.")
    return gh


def latest(script, parent, target):
    def api(endpoint):
        return json.loads(subprocess.check_output(
            [github(), "api", "--hostname", "github.com", f"repos/{REPO}/{endpoint}"], timeout=30))

    release = api("releases/latest")
    if (not isinstance(release, dict) or release.get("immutable") is not True
            or release.get("draft") is not False or release.get("prerelease") is not False):
        fail("the update must be an immutable, published stable release.")
    tag = release.get("tag_name")
    if not isinstance(tag, str) or not tag.startswith("v") or not tag[1:]:
        fail("expected a versioned release tag.")
    version = release_version(script, tag[1:])
    sha = release.get("target_commitish")
    if not isinstance(sha, str) or not re.fullmatch("[0-9a-f]{40}", sha):
        fail("missing release source commit.")
    ref = api("git/ref/tags/" + tag)
    if not isinstance(ref, dict) or not isinstance(ref.get("object"), dict) or (
            ref["object"].get("type"), ref["object"].get("sha")) != ("commit", sha):
        fail("the release tag does not point to its source commit.")
    asset = f"agent-world-{version}-{target}.zip"
    matches = [a for a in release.get("assets", []) if isinstance(a, dict) and a.get("name") == asset]
    if (len(matches) != 1 or matches[0].get("state") != "uploaded" or
            not re.fullmatch("sha256:[0-9a-f]{64}", str(matches[0].get("digest")))):
        fail("missing or ambiguous update digest.")
    if parent.is_dir():
        key = lambda value: tuple(map(int, value.split(".")))
        installed = [key(p.name) for p in parent.iterdir() if p.is_dir() and
                     re.fullmatch(r"[0-9]{1,12}\.[0-9]{1,12}\.[0-9]{1,12}", p.name)]
        if installed and max(installed) > key(version):
            fail("refusing to downgrade an installed release.")
    return version, sha, matches[0]["digest"].split(":")[1]


def verify(archive, digest, expected, source=None):
    if expected is not None:
        if digest != expected.lower():
            fail("SHA-256 mismatch. Check your trusted release information.")
        return
    command = [github(), "attestation", "verify", str(archive), "--hostname", "github.com",
               "--repo", REPO, "--signer-workflow", WORKFLOW, "--source-ref",
               "refs/heads/main", "--deny-self-hosted-runners"]
    if source:
        command.extend(["--source-digest", source])
    subprocess.run(command, check=True, timeout=120)


def safe_name(entry):
    name = entry.orig_filename
    parts = name.split("/")
    if (len(parts) < 2 or parts[0] != "agent-world" or name != entry.filename or
            stat.S_IFMT(entry.external_attr >> 16) not in (0, stat.S_IFREG) or
            entry.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED) or entry.flag_bits & 1):
        fail("invalid ZIP entry.")
    for part in parts:
        if (not part or part.endswith((".", " ")) or re.search(r'[\\:*?"<>|\x00-\x1f]', part) or
                re.match(r"(?i)^(con|prn|aux|nul|com[1-9]|lpt[1-9])(\.|$)", part)):
            fail("unsafe ZIP path.")
    return "/".join(parts[1:])


def build_source(project, staged, target):
    print(f"Building from trusted local source in {project}", flush=True)
    with tempfile.TemporaryDirectory(prefix="aw-build-") as build:
        configure = ["cmake", "-S", str(project), "-B", build, "-DCMAKE_BUILD_TYPE=Release",
                     "-DAGENT_WORLD_BUILD_WINDOW=ON", "-DBUILD_TESTING=OFF"]
        if target == "windows-x64":
            vcpkg = os.environ.get("VCPKG_ROOT") or os.environ.get("VCPKG_INSTALLATION_ROOT")
            if not vcpkg:
                fail("set VCPKG_ROOT to a bootstrapped vcpkg checkout. See knowledge/operations/desktop.md.")
            toolchain = Path(vcpkg) / "scripts/buildsystems/vcpkg.cmake"
            configure += ["-A", "x64", f"-DCMAKE_TOOLCHAIN_FILE={toolchain}",
                          "-DVCPKG_TARGET_TRIPLET=x64-windows-static"]
        elif target == "macos-universal":
            configure += ["-G", "Unix Makefiles"]
        subprocess.run(configure, check=True)
        subprocess.run(["cmake", "--build", build, "--config", "Release", "--parallel", "4"], check=True)
        subprocess.run(["cmake", "--install", build, "--config", "Release",
                        "--prefix", str(staged), "--component", "game"], check=True)
        if target == "macos-universal":
            for name in MAC_EXECUTABLES:
                if not (staged / name).is_file() or not os.access(staged / name, os.X_OK):
                    fail(f"incomplete local build, missing executable {name}")
            # Only a freshly compiled local app may use the build's ad hoc signature.
            subprocess.run(["/usr/bin/codesign", "--verify", "--deep", "--strict", str(staged / APP)], check=True)
            return APP
        ext = ".exe" if target == "windows-x64" else ""
        window = "bin/agent-world-window" + ext
        for name in ("bin/agent-world" + ext, window, "bin/Jersey10-Regular.ttf"):
            if not (staged / name).is_file():
                fail(f"incomplete local build, missing {name}")
        return window


def unpack(archive, root, version, target):
    # Never follow an archive link during extraction. Only reconstruct the
    # pinned framework layout from constants once all file writes are done.
    ext = ".exe" if target == "windows-x64" else ""
    window = "bin/agent-world-window" + ext
    mac = target == "macos-universal"
    executables = MAC_EXECUTABLES if mac else {"bin/agent-world" + ext, window}
    seen, links = set(), set()
    with zipfile.ZipFile(archive) as package:
        if len(package.infolist()) > 4096 or sum(e.file_size for e in package.infolist()) > LIMIT + 1024:
            fail("release archive exceeds extraction limits.")
        for entry in package.infolist():
            if mac and stat.S_ISLNK(entry.external_attr >> 16):
                name = entry.orig_filename.removeprefix("agent-world/")
                if (name not in SPARKLE_LINKS or entry.filename != "agent-world/" + name
                        or name in links or entry.file_size > 64
                        or package.read(entry) != SPARKLE_LINKS[name].encode()):
                    fail("invalid framework link.")
                links.add(name)
                continue
            name = safe_name(entry)
            if mac and name != "VERSION" and not name.startswith(APP + "/Contents/"):
                fail("unexpected macOS file outside the app.")
            if name.casefold() in seen:
                fail("duplicate ZIP entry.")
            seen.add(name.casefold())
            path = root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            with package.open(entry) as source, path.open("xb") as out:
                shutil.copyfileobj(source, out)
            path.chmod(0o755 if name in executables or (mac and name in SPARKLE_TOOLS) else 0o644)
    if mac and (links or any(name.startswith(SPARKLE.casefold()) for name in seen)):
        if links != SPARKLE_LINKS.keys() or any(not (root / name).is_file() for name in SPARKLE_TOOLS):
            fail("incomplete Sparkle framework.")
        for name, target_path in SPARKLE_LINKS.items():
            (root / name).symlink_to(target_path)
    if (root / "VERSION").read_bytes() != (version + "\n").encode("ascii"):
        fail("the archive version does not match the requested release.")
    if any(not (root / name).is_file() for name in executables):
        fail("missing executable for this platform.")
    if mac:
        # Require notarized Developer ID signatures on the app and both tools.
        # Gatekeeper assesses the top-level bundle. Helpers are bare executables.
        requirement = "anchor apple generic and certificate leaf[field.1.2.840.113635.100.6.1.13] exists and notarized"
        for item in (APP, *MAC_HELPERS):
            subprocess.run(["/usr/bin/codesign", "--verify", "--deep", "--strict",
                            "-R=" + requirement, str(root / item)], check=True)
        subprocess.run(["/usr/sbin/spctl", "--assess", "--type", "execute", str(root / APP)], check=True)
        return APP
    if not (root / "bin/Jersey10-Regular.ttf").is_file():
        fail("missing the bundled font.")
    return window


def main():
    parser = argparse.ArgumentParser(prog="quick-install.sh", allow_abbrev=False,
        description="Install Agent World for this user. Leaves hooks and settings alone.")
    parser.add_argument("--update", action="store_true", help="verify and install the latest stable release beside older versions")
    parser.add_argument("--from-source", action="store_true", help="build from this trusted local checkout")
    parser.add_argument("--version", help="exact X.Y.Z version, defaults to the checkout's CMake project")
    parser.add_argument("--sha256", help="independently trusted ZIP digest in place of GitHub attestation")
    parser.add_argument("--archive", type=Path, help="verify and install an already downloaded ZIP")
    args = parser.parse_args(sys.argv[2:])
    script = Path(sys.argv[1]).resolve()
    project = script.parent.parent
    if args.from_source:
        if any(value is not None for value in (args.version, args.archive, args.sha256)):
            parser.error("--from-source cannot be combined with --version, --archive or --sha256")
        if script.parent.name != "script" or not (project / "src/window.cpp").is_file():
            fail("--from-source requires the installer in a trusted Agent World checkout.")
    if args.sha256 is not None and not re.fullmatch("[a-fA-F0-9]{64}", args.sha256):
        fail("--sha256 requires 64 hexadecimal characters.")
    target, parent = platform_info()
    if target == "windows-x64" and not args.from_source and not args.archive:
        fail("For Windows, verify AgentWorld-Setup.exe from GitHub Releases (unsigned) or use --from-source in a trusted checkout.")
    if not parent.is_absolute() or parent.is_symlink():
        fail("expected an absolute per-user install directory.")
    source = published_digest = None
    if args.update:
        if args.from_source or any(v is not None for v in (args.version, args.archive, args.sha256)):
            parser.error("--update takes no version, local archive, digest override or source option")
        version, source, published_digest = latest(script, parent, target)
    else:
        version = release_version(script, args.version)
    destination = parent / (f"source-{version}" if args.from_source else version)
    if os.path.lexists(destination):
        fail(f"already present at {destination}. Choose another version or move it aside.")
    parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".install-", dir=parent) as temp:
        staged = Path(temp) / "agent-world"
        if args.from_source:
            launch = build_source(project, staged, target)
        else:
            asset = f"agent-world-{version}-{target}.zip"
            url = f"https://github.com/{REPO}/releases/download/v{version}/{asset}"
            print(f"Verifying {asset}" if args.archive else f"Downloading {url}", flush=True)
            archive = Path(temp) / asset
            digest = fetch(url, archive, args.archive)
            if published_digest is not None and digest != published_digest:
                fail("the ZIP differs from the published release digest.")
            verify(archive, digest, args.sha256, source)
            launch = unpack(archive, staged, version, target)
        staged.rename(destination)
    kind = "local build" if args.from_source else "release"
    print(f"Installed Agent World {kind} {version} in {destination}")
    print(("open " if target == "macos-universal" else "") + shlex.quote((destination / launch).as_posix()))


if __name__ == "__main__":
    try:
        main()
    except HTTPError as exc:
        fail(f"download returned HTTP {exc.code}. Check the published release and version.")
    except (OSError, subprocess.SubprocessError, zipfile.BadZipFile, RuntimeError, ValueError) as exc:
        fail(f"installation stopped. {exc}")
PY
