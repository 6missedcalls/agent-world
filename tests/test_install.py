"""Run the staged CLI outside its package, without build-time library paths."""
import json
import os
import re
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


root = Path(sys.argv[1]).resolve()
suffix = ".exe" if os.name == "nt" else ""
app = root / "Agent World.app/Contents"
if app.is_dir():
    window = app / "MacOS/Agent World"
    cli = app / "Helpers/agent-world"
    assert not (root / "bin").exists()
    assert (app / "Helpers/agent-world-runner").is_file()
    resources = app / "Resources"
    licenses = resources / "Licenses"
else:
    resources = root / "bin"
    licenses = root / "licenses"
    cli = resources / ("agent-world" + suffix)
    window = resources / ("agent-world-window" + suffix)
assert window.is_file() and cli.is_file()
repo = Path(__file__).resolve().parents[1]
assert (licenses / "AgentWorld/LICENSE").read_bytes() == (repo / "LICENSE").read_bytes()
assert (licenses / "md4c/LICENSE.md").read_bytes() == (repo / "third_party/md4c/LICENSE.md").read_bytes()
sys.path.insert(0, str(repo))
from script.desktop_assets import resolve, verify

if len(sys.argv) == 3:
    verified_assets = Path(sys.argv[2])
    def asset(name):
        return verify(name, (verified_assets / name).read_bytes())
else:
    asset = resolve().__getitem__

if app.is_dir():
    assert (resources / "AgentWorld.icns").read_bytes() == asset("icons/AgentWorld.icns")
else:
    png = asset("icons/agent-world.png")
    assert png in window.read_bytes(), "Missing embedded window icon"
assert (resources / "Jersey10-Regular.ttf").read_bytes() == asset("Jersey10-Regular.ttf")
assert (licenses / "Jersey10/OFL.txt").is_file()
if sys.platform != "darwin":
    for library in ("raylib", "whisper.cpp"):
        assert (root / "licenses" / library / "LICENSE").is_file()
        assert (root / "licenses" / library / "NOTICE.txt").read_bytes() == (
            repo / "third_party" / library / "NOTICE.txt").read_bytes()
if os.name == "nt":
    assert (root / "licenses/vcpkg/openssl/copyright").is_file()
    for binary in (cli, window):
        assert not re.search(rb"(?:MSVCP|VCRUNTIME|CONCRT)14[0-9][a-z0-9_]*\.dll\x00",
                             binary.read_bytes(), re.I), f"Unexpected shared MSVC runtime in {binary}"
    # The resource compiler embeds each ICO frame as a separate RT_ICON.
    ico = asset("icons/agent-world.ico")
    exe = window.read_bytes()
    assert "GLFW_ICON".encode("utf-16-le") in exe
    count = struct.unpack_from("<H", ico, 4)[0]
    assert count > 1
    for i in range(count):
        size, offset = struct.unpack_from("<II", ico, 6 + i * 16 + 8)
        assert ico[offset:offset + size] in exe, f"Missing Windows icon frame {i}"
if sys.platform.startswith("linux"):
    assert (root / "share/icons/hicolor/256x256/apps/agent-world.png").read_bytes() == png
    desktop = (root / "share/applications/agent-world-window.desktop").read_text().splitlines()
    assert {"Name=Agent World", "Icon=agent-world", "Exec=agent-world-window"}.issubset(desktop)

with tempfile.TemporaryDirectory() as scratch:
    # Validate that the staged window can load all dependencies without a
    # display or device. Argument parsing runs before InitWindow.
    runtime_env = {**os.environ, "PATH": ""}
    usage = subprocess.run([window, "--invalid"], cwd=scratch, env=runtime_env, capture_output=True, timeout=10)
    assert usage.returncode == 1 and b"Usage: Agent World" in usage.stderr, usage
    result = subprocess.run([cli, "simulate", "--state-dir", Path(scratch) / "state"],
                            cwd=scratch, env=runtime_env, capture_output=True, encoding="utf-8", check=True, timeout=10)
    assert len(json.loads(result.stdout)["agents"]) == 3
    # Exercise the exact embedded relay with no shell, compiler, Python or
    # other build-tree executable on its PATH. Exit status alone is fail-open.
    def relay(*args, data=None):
        return subprocess.run([cli, *args, "--state-dir", Path(scratch) / "hook test"],
                              cwd=scratch, env=runtime_env, input=data,
                              capture_output=True, check=True, encoding="utf-8", timeout=10).stdout

    relay("init")
    for provider in ("codex", "claude"):
        relay("hook", provider, data=json.dumps({"session_id": "package", "cwd": scratch,
                                                "hook_event_name": "UserPromptSubmit"}))
    delivered = json.loads(relay("snapshot"))["agents"]
    assert sorted((a["provider"], a["session_id"], a["last_event"]) for a in delivered) == [
        ("claude", "package", "turn_start"), ("codex", "package", "turn_start")], delivered
    if sys.platform.startswith("linux"):
        for binary in (window, cli):
            linked = subprocess.check_output(["ldd", binary], text=True)
            assert "not found" not in linked, linked
            # The builder has Boost installed, which can hide an accidental
            # dependency on its exact SONAME until the ZIP reaches another distro.
            assert not re.search(r"(?m)^\s*libboost_\S+\.so\b", linked), (binary, linked)
