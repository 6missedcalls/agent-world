"""Produce desktop packages and a clean source snapshot. Never publish or sign."""
import argparse
import hashlib
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import zipfile

# Also work with python -I in a reviewed checkout.
sys.path.insert(0, str(Path(__file__).resolve().parent))
import desktop_assets
import package_release as release

DMG = "AgentWorld.dmg"
DEB = "AgentWorld-amd64.deb"
EXE = "AgentWorld-Setup.exe"
APP = "Agent World.app"
ROOT = release.ROOT
REPO = "https://github.com/6missedcalls/agent-world"


def run(*args, **options):
    return subprocess.run(args, check=True, **options)


def make_dmg(stage, output, *, require_ticket=False):
    app = stage / APP
    run("/usr/bin/codesign", "--verify", "--deep", "--strict", app)
    with tempfile.TemporaryDirectory() as folder:
        image = Path(folder) / "image"
        image.mkdir()
        run("/usr/bin/ditto", app, image / APP)
        (image / "Applications").symlink_to("/Applications")
        dmg = output / DMG
        run("/usr/bin/hdiutil", "create", "-quiet", "-volname", "Agent World", "-fs", "HFS+",
            "-format", "UDZO", "-srcfolder", image, dmg)
        run("/usr/bin/hdiutil", "verify", "-quiet", dmg)
        mount = Path(folder) / "mount"
        run("/usr/bin/hdiutil", "attach", "-readonly", "-nobrowse", "-quiet", "-mountpoint", mount, dmg)
        try:
            if os.readlink(mount / "Applications") != "/Applications":
                raise ValueError("Missing Applications shortcut")
            run("/usr/bin/ditto", mount / APP, Path(folder) / APP)
            run("/usr/bin/codesign", "--verify", "--deep", "--strict", Path(folder) / APP)
            if require_ticket:
                run("/usr/bin/xcrun", "stapler", "validate", Path(folder) / APP)
            run("/usr/bin/diff", "-qr", "--no-dereference", app, Path(folder) / APP)
        finally:
            run("/usr/bin/hdiutil", "detach", "-quiet", mount)


def deb_tree(stage, root):
    # Resolve both executables beside their font even through /usr/bin links.
    lib = root / "usr/lib/agent-world"
    shutil.copytree(stage / "bin", lib)
    shutil.copytree(stage / "share", root / "usr/share")
    doc = root / "usr/share/doc/agent-world"
    shutil.copytree(stage / "licenses", doc / "licenses")
    shutil.copyfile(stage / "licenses/AgentWorld/LICENSE", doc / "copyright")
    commands = root / "usr/bin"
    commands.mkdir(parents=True)
    for program in ("agent-world", "agent-world-window"):
        (commands / program).symlink_to("../lib/agent-world/" + program)
        (lib / program).chmod(0o755)
    return lib


def make_deb(stage, output, version):
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        root = work / "package"
        lib = deb_tree(stage, root)
        (work / "debian").mkdir()
        (work / "debian/control").write_text(
            "Source: agent-world\nSection: devel\nPriority: optional\n\n"
            "Package: agent-world\nArchitecture: amd64\nDescription: Agent World\n")
        metadata = run("dpkg-shlibdeps", "-O", lib / "agent-world", lib / "agent-world-window",
                       cwd=work, capture_output=True, text=True).stdout
        deps = next(line.split("=", 1)[1] for line in metadata.splitlines()
                    if line.startswith("shlibs:Depends="))
        if not deps or "libc6" not in deps:
            raise ValueError("Missing runtime dependencies")
        (root / "DEBIAN").mkdir()
        (root / "DEBIAN/control").write_text(
            f"Package: agent-world\nVersion: {version}\nArchitecture: amd64\n"
            "Section: devel\nPriority: optional\nMaintainer: Agent World <6missedcalls@users.noreply.github.com>\n"
            f"Homepage: {REPO}\nDepends: {deps}, xdg-utils, libgl1, libxrandr2, libxi6, "
            "libxcursor1, libxinerama1, fonts-dejavu-core, fonts-dejavu-extra\n"
            "Description: Watch coding agents on a map of floating project islands\n")
        run("dpkg-deb", "--root-owner-group", "-Zxz", "--build", root, output / DEB)


def make_windows(stage, output, version):
    compiler = Path(os.environ["ProgramFiles(x86)"]) / "NSIS/makensis.exe"
    run(compiler, "/V2", "/WX", f"/DVERSION={version}", f"/DSTAGE={stage}",
        f"/DOUTPUT={output / EXE}", ROOT / "script/agent-world.nsi")


def native(stage, output, target, version):
    if version != release.project_version():
        raise ValueError("Wrong project version")
    output.mkdir(parents=True, exist_ok=True)
    if any(os.path.lexists(output / f) for f in (DMG, DEB, EXE)):
        raise ValueError("Use a fresh native output directory")
    # Validate executable architectures, exact inventories, artwork and notices
    # before passing the same reviewed bytes to a host packager.
    with tempfile.TemporaryDirectory() as folder:
        release.package(stage, Path(folder), target, version)
    if target == "macos-universal":
        make_dmg(stage, output)
    elif target == "linux-x64":
        make_deb(stage, output, version)
    elif target == "windows-x64":
        make_windows(stage, output, version)


ROOT_FILES = {".gitattributes", ".gitignore", "CMakeLists.txt", "CONTRIBUTING.md", "LICENSE",
              "README.md", "QUICKSTART.md", "SECURITY.md", "THIRD_PARTY.md", "vcpkg.json",
              "Install Agent World.command", "install", "release", "script/hooks", ".github/CODEOWNERS", "tests/portable_voice/CMakeLists.txt",
              "script/verify_mac.swift", "tests/test_windows_install.ps1", *release.INTEGRATIONS,
              "tests/openclaw_actions.mjs", "tests/openclaw_gateway.mjs", "tests/openclaw_observer.mjs"}
SOURCE_TYPES = {
    ".github": {".yml", ".md", ".lock"}, "assets": {".md", ".json", ".txt"},
    "src": {".cpp", ".hpp", ".mm", ".in", ".desktop"}, "cmake": {".cmake"},
    "tests": {".cpp", ".hpp", ".mm", ".py"}, "knowledge": {".md"},
    "script": {".ps1", ".py", ".sh", ".txt", ".nsi"},
    "third_party": {".h", ".c", ".md", ".txt"},
}


def public_file(name, mode):
    path = PurePosixPath(name)
    if path.parts[0] in {".codex", "website"}:
        return False
    if (mode not in {"100644", "100755"} or not re.fullmatch(r"[a-zA-Z0-9_./ -]+", name)
            or any(p in {"", ".", ".."} for p in name.split("/"))
            or (name not in ROOT_FILES and path.suffix not in SOURCE_TYPES.get(path.parts[0], set()))):
        raise ValueError(f"Review unexpected source entry {name!r}")
    return True


def entry(archive, name, data, mode):
    item = zipfile.ZipInfo(name)
    item.create_system = 3
    item.external_attr = (stat.S_IFREG | mode) << 16
    archive.writestr(item, data, compress_type=zipfile.ZIP_DEFLATED)


def source_files(revision, version):
    # Read Git objects, never ignored files, local configuration or build trees.
    if not re.fullmatch(r"[0-9a-f]{40}", revision):
        raise ValueError("Use the full reviewed Git object ID")
    def git(*args):
        return subprocess.check_output(["git", "--no-replace-objects", *args], cwd=ROOT)
    tree = git("ls-tree", "-rz", revision)
    files = {}
    names = set()
    for row in tree.split(b"\0"):
        if not row:
            continue
        meta, raw = row.split(b"\t", 1)
        mode, kind, oid = meta.decode().split()
        name = raw.decode()
        if not public_file(name, mode):
            continue
        if kind != "blob" or name.casefold() in names:
            raise ValueError("Unexpected or colliding source entries")
        names.add(name.casefold())
        data = git("cat-file", "blob", oid)
        if b"\0" in data or data.startswith(b"version https://git-lfs.github.com/spec/"):
            raise ValueError("Only text source files may be published")
        data.decode("utf-8")
        files[name] = (data, int(mode, 8) & 0o777)
    if (not ROOT_FILES <= files.keys() or
            f"project(AgentWorld VERSION {version} LANGUAGES CXX)".encode() not in files["CMakeLists.txt"][0].splitlines()
            or files["assets/manifest.json"][0] != (ROOT / "assets/manifest.json").read_bytes()):
        raise ValueError("Incomplete source or mismatched project version or assets")
    return files


def source(output, revision, version):
    files = source_files(revision, version)
    assets = desktop_assets.resolve()
    output.mkdir(parents=True, exist_ok=True)
    prefix = "agent-world-" + version
    with tempfile.TemporaryDirectory(dir=output) as folder:
        for name, content in assets.items():
            path = Path(folder, name)
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(content)
        asset = output / desktop_assets.NAME
        desktop_assets.pack(Path(folder), asset)
        with zipfile.ZipFile(output / f"{prefix}-source.zip", "x") as archive:
            for name, (data, mode) in sorted(files.items()):
                entry(archive, f"{prefix}/{name}", data, mode)
            # The resolver looks beside the checkout. The complete archive
            # works without a second download or a private GitHub account.
            entry(archive, asset.name, asset.read_bytes(), 0o644)


def cask(dmg, version):
    if not re.fullmatch(release.VERSION, version) or dmg.name != DMG:
        raise ValueError("Expected AgentWorld.dmg and a release version")
    linux = dmg.with_name(f"agent-world-{version}-linux-x64.zip")
    for asset in (dmg, linux):
        if asset.is_symlink() or not asset.is_file() or not asset.stat().st_size:
            raise ValueError(f"Expected a complete release asset: {asset.name}")
    downloads = REPO + "/releases/download/v#{version}"
    return f'''cask "agent-world" do
  version "{version}"
  name "Agent World"
  desc "Watch coding agents on floating project islands"
  homepage "https://playagentworld.com/"

  on_macos do
    sha256 "{hashlib.sha256(dmg.read_bytes()).hexdigest()}"
    url "{downloads}/{DMG}"
    auto_updates true
    depends_on macos: :ventura

    app "{APP}"
  end

  on_linux do
    sha256 "{hashlib.sha256(linux.read_bytes()).hexdigest()}"
    url "{downloads}/agent-world-#{{version}}-linux-x64.zip"
    depends_on arch: :x86_64

    binary "agent-world/bin/agent-world-window"
    binary "agent-world/bin/agent-world"
  end
end
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--version", required=True)
    options = parser.add_mutually_exclusive_group(required=True)
    options.add_argument("--target", choices=release.TARGETS)
    options.add_argument("--source", metavar="COMMIT")
    options.add_argument("--cask", type=Path, metavar="DMG",
                         help="Generate the Homebrew cask from the DMG and the matching Linux x64 ZIP beside it")
    parser.add_argument("--stage", type=Path)
    args = parser.parse_args()
    if not re.fullmatch(release.VERSION, args.version):
        parser.error("Expected an X.Y.Z version")
    output = args.output.resolve()
    if args.source:
        source(output, args.source, args.version)
    elif args.cask:
        recipe = cask(args.cask, args.version)
        output.mkdir(parents=True, exist_ok=True)
        with (output / "agent-world.rb").open("x") as file:
            file.write(recipe)
    elif args.stage:
        native(args.stage.resolve(), output, args.target, args.version)
    else:
        parser.error("Native packaging requires --stage")


if __name__ == "__main__":
    main()
