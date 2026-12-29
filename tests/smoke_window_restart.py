#!/usr/bin/env python3
"""macOS desktop smoke test. Only the two disposable test windows are terminated."""
from http.server import ThreadingHTTPServer
import json
import os
from pathlib import Path
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import uuid

from test_character_workflows import TurnStub, use_local_endpoint

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "script"))
from verify_desktop import verify


class PausedReply(TurnStub):
    def do_POST(self):
        if self.path.endswith("/responses"):
            self.server.calls += 1
            self.server.started.set()
            assert self.server.release.wait(30), "Viewer failed to restart before deadline"
        super().do_POST()


def wait(predicate, timeout=15):
    deadline = time.monotonic() + timeout
    while not predicate():
        assert time.monotonic() < deadline, "Timed out waiting for window or provider"
        time.sleep(0.05)


def child(pid):
    children = subprocess.check_output(["/usr/bin/pgrep", "-P", str(pid)]).splitlines()
    assert len(children) == 1, "Expected just one child process"
    return int(children[0])


def action(sock, op, **fields):
    if op == "snapshot":
        request = dict(protocol=2, op=op, history=fields.get("history", ""))
    else:
        current = action(sock, "snapshot")
        request = dict(protocol=2, op="reviewed", requestID=str(uuid.uuid4()),
                       action=dict(op=op, project=current["project"],
                                   expectedRecipient=current["reports_to"],
                                   placementRevision=current["placementRevision"], **fields))
    payload = json.dumps(request).encode()
    with socket.socket(socket.AF_UNIX) as connection:
        connection.settimeout(3)
        connection.connect(str(sock))
        connection.sendall(struct.pack("!I", len(payload)) + payload)
        with connection.makefile("rb") as stream:
            size, = struct.unpack("!I", stream.read(4))
            response = json.loads(stream.read(size))
    assert not response["result"], response["result"]
    if op != "snapshot":
        assert response["known"] and response["requestID"] == request["requestID"]
        return
    c = response["state"]["characters"][0]
    if c.get("running") or c.get("queued"):
        assert response["restartSafe"] is False, "Sparkle would interrupt a live turn"
    if not fields.get("history") and c["revision"]:
        return action(sock, "snapshot", history=c["id"])
    return c


def test(binary, root, server):
    project, state = root / "project", root / "state"
    for folder in (project, state, root / "codex", root / "claude"):
        folder.mkdir(mode=0o700)
    env = dict(HOME=str(root), PATH=os.environ["PATH"], CODEX_HOME=str(root / "codex"),
               CLAUDE_CONFIG_DIR=str(root / "claude"), DISABLE_TELEMETRY="1", DISABLE_ERROR_REPORTING="1")
    use_local_endpoint(root, f"http://127.0.0.1:{server.server_port}", env)
    (project / "AGENTS.md").write_text("# Instructions\nUse the project-local guidance.\n")
    roster = state / "characters.json"
    roster.write_text(json.dumps({"projects": [], "characters": [{
        "id": "smoke", "name": "Smoke", "project": str(project), "model": "gpt-6.2-astra",
        "provider": "codex", "messages": []}]}))
    roster.chmod(0o600)
    sock = state / "runner.sock"
    command = [binary, "--state-dir", state]
    env["AGENT_WORLD_VERIFY_RUNNER"] = "1"
    helper = binary.parents[1] / "Helpers/agent-world-runner"
    initial, reopened = root / "initial.log", root / "reopened.log"
    with initial.open("wb") as stream:
        window = subprocess.Popen(command, env=env, stdout=stream)
    try:
        connected = verify(initial, binary, helper, viewer_pid=window.pid)
        action(sock, "send", id="smoke", prompt="First turn")
        assert server.started.wait(15), "Installed Codex never reached the local endpoint"
        current = action(sock, "snapshot")
        assert current["session"] and current["running"]
        runner = child(window.pid)
        assert runner == connected["runner"]["pid"]
        provider = child(runner)
        window.terminate()
        window.wait(timeout=5)
        with reopened.open("wb") as stream:
            window = subprocess.Popen(command, env=env, stdout=stream)
        reconnected = verify(reopened, binary, helper, viewer_pid=window.pid)
        assert reconnected["runner"] == connected["runner"], "Reopened viewer used a different helper"
        assert window.poll() is None and child(runner) == provider
        resumed = action(sock, "snapshot")
        assert resumed["running"] and resumed["session"] == current["session"]
        server.release.set()
        wait(lambda: not action(sock, "snapshot")["pending"])
        assert action(sock, "snapshot")["messages"][-1]["text"] == "codex reply"
        assert server.calls == 1, "Restart replayed a turn"
        # Leave the new window as the sole source of keepalives.
        time.sleep(7)
        assert window.poll() is None and sock.is_socket()
        action(sock, "send", id="smoke", prompt="Follow up")
        wait(lambda: not action(sock, "snapshot")["pending"])
        final = action(sock, "snapshot")
        assert server.calls == 2 and final["session"] == current["session"]
        assert len(final["messages"]) == 4 and final["messages"][-1]["text"] == "codex reply"
        print("Viewer restarted with the same runner, Codex process and session. Two prompts, two replies.")
    finally:
        server.release.set()
        if window.poll() is None:
            window.terminate()
            window.wait(timeout=5)
        wait(lambda: not sock.exists())


if __name__ == "__main__":
    path = sys.argv[1] if len(sys.argv) > 1 else "build-window/Agent World.app/Contents/MacOS/Agent World"
    with tempfile.TemporaryDirectory(prefix="aw-gui-", dir="/tmp") as tmp, \
            ThreadingHTTPServer(("127.0.0.1", 0), PausedReply) as server:
        server.calls = 0
        server.started = threading.Event()
        server.release = threading.Event()
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            test(Path(path).resolve(), Path(tmp).resolve(), server)
        finally:
            server.shutdown()
            thread.join()
