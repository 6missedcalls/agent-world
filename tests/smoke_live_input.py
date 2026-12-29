"""Exercise installed CLIs with a second prompt while the first local response is blocked."""
from http.server import ThreadingHTTPServer
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading

from smoke_window_restart import action, child, wait
from test_character_workflows import TurnStub, use_local_endpoint


class HoldFirst(TurnStub):
    def do_POST(self):
        if self.path.split("?", 1)[0].endswith(("/responses", "/messages")):
            data = self.rfile.read(int(self.headers["Content-Length"]))
            self.rfile = io.BytesIO(data)
            self.server.requests.append(data)
            self.server.started.set()
            assert self.server.release.wait(20)
        super().do_POST()


def test(binary, root, provider, model, server):
    project, state = root / "project", root / "state"
    for folder in (project, state, root / "codex", root / "claude"):
        folder.mkdir(mode=0o700)
    env = dict(HOME=str(root), PATH=os.environ["PATH"], CODEX_HOME=str(root / "codex"),
               CLAUDE_CONFIG_DIR=str(root / "claude"), DISABLE_TELEMETRY="1", DISABLE_ERROR_REPORTING="1",
               CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC="1")
    use_local_endpoint(root, f"http://127.0.0.1:{server.server_port}", env)
    (project / "AGENTS.md").write_text("Use the project-local guidance.\n")
    roster = state / "characters.json"
    roster.write_text(json.dumps({"projects": [], "characters": [{
        "id": "lead", "name": "Lead", "project": str(project), "model": model,
        "provider": provider, "orchestrator": True, "messages": []}]}))
    roster.chmod(0o600)
    sock = state / "runner.sock"
    runner = subprocess.Popen([binary, state], env=env)
    try:
        wait(sock.is_socket)
        action(sock, "send", id="lead", prompt="Initial request", delegate=True)
        assert server.started.wait(12), action(sock, "snapshot")
        method = b"Codex's native subagents" if provider == "codex" else b"Claude Code's built-in Agent tool"
        assert method in server.requests[0] and b"Initial request" in server.requests[0], "Missing delegation instructions"
        pid = child(runner.pid)
        initial = action(sock, "snapshot")
        action(sock, "send", id="lead", prompt="Live followup 7582")
        wait(lambda: action(sock, "snapshot")["progress"] in ("Follow-up received", "Sending follow-up"), 5)
        current = action(sock, "snapshot")
        assert child(runner.pid) == pid and current["running"]
        print(provider, current["progress"], flush=True)
        server.release.set()
        wait(lambda: not action(sock, "snapshot")["pending"], 25)
        final = action(sock, "snapshot")
        print(provider, len(server.requests), final["messages"][-1], flush=True)
        assert initial["session"] and initial["session"] == final["session"]
        assert final["messages"][-1]["reply"]
        assert sum(r.count(b"Live followup 7582") for r in server.requests) == 1
        if provider=="claude":
            assert sum(message["reply"] for message in final["messages"]) == 2
    finally:
        server.release.set()
        runner.terminate()
        runner.wait(timeout=5)


if __name__ == "__main__":
    for provider, model in [("codex", "gpt-6.2-astra"), ("claude", "sonnet")]:
        with tempfile.TemporaryDirectory(prefix="aw-live-", dir="/tmp") as tmp, \
                ThreadingHTTPServer(("127.0.0.1", 0), HoldFirst) as server:
            server.requests = []
            server.started = threading.Event()
            server.release = threading.Event()
            threading.Thread(target=server.serve_forever, daemon=True).start()
            try:
                test(Path(sys.argv[1]).resolve(), Path(tmp).resolve(), provider, model, server)
            finally:
                server.shutdown()
