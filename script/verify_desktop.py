"""Confirm a new macOS viewer received a roster from the expected helper."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time


def build_ids(binary):
    output = subprocess.check_output(["/usr/bin/dwarfdump", "--uuid", binary], text=True)
    ids = {line.split()[1].upper() for line in output.splitlines() if line.startswith("UUID: ")}
    if not ids:
        raise RuntimeError(f"No executable UUID in {binary}")
    return ids


def verify(receipt, viewer, runner, *, viewer_pid=None, timeout=15):
    expected = {"viewer": build_ids(viewer), "runner": build_ids(runner)}
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        for line in receipt.read_bytes().splitlines(keepends=True):
            if not line.startswith(b"AgentWorldConnected ") or not line.endswith(b"\n"):
                continue
            peers = json.loads(line.split(b" ", 1)[1])
            for name, ids in expected.items():
                pid, uuid = peers[name]["pid"], peers[name]["uuid"]
                if type(pid) is not int or pid <= 0 or uuid.upper() not in ids:
                    raise RuntimeError(f"Connected {name} does not match this build (PID {pid}, UUID {uuid})")
                os.kill(pid, 0)  # Liveness check only. No signal is sent.
            if viewer_pid is not None and peers["viewer"]["pid"] != viewer_pid:
                raise RuntimeError("Receipt came from a different viewer")
            if peers["runner"]["pid"] == peers["viewer"]["pid"]:
                raise RuntimeError("Expected a detached runner")
            return peers
        time.sleep(0.1)
    raise RuntimeError("No verified snapshot from the new viewer. Check the desktop session and "
                       "runner connection. An older runner can keep working across a rebuild.")


def launch(app):
    contents = app / "Contents"
    viewer = contents / "MacOS/Agent World"
    runner = contents / "Helpers/agent-world-runner"
    subprocess.run(["/usr/bin/codesign", "--verify", "--deep", "--strict", app], check=True)
    with tempfile.TemporaryDirectory(prefix="aw-verify-") as temp:
        receipt = Path(temp) / "launch.log"
        receipt.touch(mode=0o600)
        subprocess.run(["/usr/bin/open", "-n", "--env", "AGENT_WORLD_VERIFY_RUNNER=1",
                        "--stdout", receipt, app], check=True)
        peers = verify(receipt, viewer, runner)
        for name, identity in peers.items():
            print(f"Verified {name} PID {identity['pid']}, UUID {identity['uuid']}")


if __name__ == "__main__":
    try:
        launch(Path(sys.argv[1]).resolve())
    except (OSError, RuntimeError, subprocess.CalledProcessError, ValueError, KeyError, TypeError) as exc:
        sys.exit(f"Desktop verification failed. {exc}")
