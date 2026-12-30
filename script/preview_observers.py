"""Preview translated Hermes and OpenClaw events in a temporary desktop world."""

import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def preview(relay, viewer, root):
    project = root / "Observatory"
    project.mkdir()
    state = ["--state-dir", root / "state"]
    subprocess.run([relay, "init", *state], check=True)

    def emit(provider, event, model=None):
        row = {"hook_event_name": event, "cwd": str(project), "session_id": "demo-" + provider}
        if event.startswith("subagent_"):
            row["agent_id"] = "worker"
        if model:
            row["model"] = model
        subprocess.run([relay, "hook", provider, *state], input=json.dumps(row).encode(), check=True)

    def start():
        emit("hermes", "turn_start", "qwen3-coder")
        emit("openclaw", "turn_start", "gpt-5.4")
        emit("hermes", "subagent_start")
        emit("openclaw", "subagent_start", "gpt-5-mini")

    start()
    snapshot = json.loads(subprocess.check_output([relay, "snapshot", *state]))
    expected = {(p, w) for p in ("hermes", "openclaw") for w in (None, "worker")}
    if {(a["provider"], a["agent_id"]) for a in snapshot["agents"]} != expected:
        raise SystemExit("Use a relay built with Hermes and OpenClaw support.")

    print("Open Projects in the top left to see the simulated agents. Close the window to finish.",
          flush=True)
    with subprocess.Popen([viewer, *state]) as window:
        def closed(seconds):
            try:
                window.wait(timeout=seconds)
                return True
            except subprocess.TimeoutExpired:
                return False

        while not closed(12):
            emit("hermes", "subagent_stop")
            if closed(3):
                break
            emit("hermes", "turn_stop")
            emit("openclaw", "subagent_stop")
            if closed(3):
                break
            emit("openclaw", "turn_stop")
            if closed(5):
                break
            start()
        return window.returncode


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, help="Directory containing the desktop build")
    build = parser.parse_args().build.resolve()
    relay = build / ("agent-world.exe" if sys.platform == "win32" else "agent-world")
    viewer = build / {"darwin": "Agent World.app/Contents/MacOS/Agent World",
                      "win32": "agent-world-window.exe"}.get(sys.platform, "agent-world-window")
    if not (relay.is_file() and viewer.is_file()):
        parser.error("Provide a directory containing both the desktop game and the relay.")
    with tempfile.TemporaryDirectory(prefix="agent-world-preview-") as temp:
        sys.exit(preview(relay, viewer, Path(temp).resolve()))
