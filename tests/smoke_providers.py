#!/usr/bin/env python3
"""Exercise installed providers using disposable settings and a loopback model stub."""

from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import selectors
import sqlite3
import subprocess
import sys
import tempfile
import threading
import time


PROJECT = Path(__file__).resolve().parents[1]
BINARY = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else None


class ResponsesStub(BaseHTTPRequestHandler):
    def reply(self, body, content_type):
        self.send_response(200)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        self.reply(b'{"object":"list","data":[]}', "application/json")

    def do_POST(self):
        self.rfile.read(int(self.headers["Content-Length"]))
        response = {"id": "resp_local", "object": "response", "created_at": 0,
                    "model": "gpt-5.4", "status": "completed", "output": [],
                    "usage": {"input_tokens": 2, "output_tokens": 2, "total_tokens": 4}}
        events = [{"type": "response.created", "response": {**response, "status": "in_progress"}},
                  {"type": "response.completed", "response": response}]
        body = "".join(f"data: {json.dumps(event)}\n\n" for event in events)
        self.reply(body.encode(), "text/event-stream")

    def log_message(self, *_):
        pass


def trust_scratch_hooks(cwd, env, hooks_path):
    with subprocess.Popen(["codex", "app-server", "--stdio"], cwd=cwd, env=env,
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL) as server, selectors.DefaultSelector() as reader:
        reader.register(server.stdout, selectors.EVENT_READ)
        buffered = b""

        def send(method, params=None, identifier=None):
            data = {"method": method}
            if params is not None:
                data["params"] = params
            if identifier is not None:
                data["id"] = identifier
            server.stdin.write((json.dumps(data) + "\n").encode())
            server.stdin.flush()

        def result(identifier):
            nonlocal buffered
            deadline = time.monotonic() + 8
            while time.monotonic() < deadline:
                while b"\n" in buffered:
                    line, buffered = buffered.split(b"\n", 1)
                    message = json.loads(line)
                    if message.get("id") == identifier:
                        return message["result"]
                if reader.select(max(0, deadline - time.monotonic())):
                    chunk = os.read(server.stdout.fileno(), 65536)
                    if not chunk:
                        break
                    buffered += chunk
            raise RuntimeError("Codex app-server response timed out")

        try:
            version = json.loads((PROJECT / "vcpkg.json").read_text())["version-string"]
            send("initialize", {"clientInfo": {"name": "agent-world-smoke", "version": version},
                                "capabilities": {"experimentalApi": True}}, 1)
            result(1)
            send("initialized")
            send("hooks/list", {"cwds": [str(cwd)]}, 2)
            listed = result(2)["data"][0]["hooks"]
            hooks = [entry for entry in listed if Path(entry["sourcePath"]) == hooks_path]
            assert len(hooks) == 7 and all(hook["trustStatus"] == "untrusted" for hook in hooks)
            assert any(Path(entry["sourcePath"]).name == "config.toml" for entry in listed)
            edits = [
                {"keyPath": f'hooks.state.{json.dumps(hook["key"])}.trusted_hash',
                 "value": hook["currentHash"], "mergeStrategy": "upsert"}
                for hook in hooks
            ]
            send("config/batchWrite", {"edits": edits, "reloadUserConfig": True}, 3)
            result(3)
            send("hooks/list", {"cwds": [str(cwd)]}, 4)
            updated = result(4)["data"][0]["hooks"]
            assert sum(hook["trustStatus"] == "trusted" for hook in updated) == 7
        finally:
            server.terminate()


def smoke(root, endpoint):
    codex = root / "codex"
    claude = root / "claude"
    state = root / "Agent World"
    projects = (root / "first-project", root / "second-project")
    for directory in (codex, claude, *projects):
        directory.mkdir()
    config = codex / "config.toml"
    inline = f'''model = "gpt-5.4"
model_provider = "offline_smoke"
model_context_window = 8000
check_for_update_on_startup = false

[model_providers.offline_smoke]
name = "Local model stub"
base_url = "{endpoint}"
wire_api = "responses"
request_max_retries = 0
stream_max_retries = 0

[analytics]
enabled = false

[[hooks.SessionStart]]
[[hooks.SessionStart.hooks]]
type = "command"
command = "true"
'''
    config.write_text(inline)
    env = {"HOME": str(root), "PATH": os.environ["PATH"], "CODEX_HOME": str(codex),
           "CLAUDE_CONFIG_DIR": str(claude), "DISABLE_AUTOUPDATER": "1", "DISABLE_TELEMETRY": "1",
           "DISABLE_ERROR_REPORTING": "1", "CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC": "1",
           "OPENAI_BASE_URL": endpoint, "ANTHROPIC_BASE_URL": endpoint}

    install = [PROJECT / "install", "--state-dir", state]
    if BINARY:
        install.extend(["--binary", BINARY])
    subprocess.run(install, cwd=root, env=env, check=True, timeout=25)
    assert config.read_text() == inline
    trust_scratch_hooks(projects[0], env, codex / "hooks.json")

    subprocess.run(["codex", "exec", "--skip-git-repo-check", "--color", "never", "--json",
                    "This is an isolated hook smoke test."], cwd=projects[0], env=env,
                   stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, check=True, timeout=15)
    subprocess.run(["claude", "--init-only", "--setting-sources", "user", "--strict-mcp-config"],
                   cwd=projects[1], env=env, stdin=subprocess.DEVNULL, check=True, timeout=15)

    with sqlite3.connect(state / "world.sqlite3") as database:
        rows = database.execute("SELECT provider, kind FROM inbox ORDER BY seq").fetchall()
    assert rows == [(0, 0), (0, 1), (0, 2), (0, 3), (1, 0), (1, 3)], rows
    result = subprocess.check_output([state / "agent-world", "snapshot", "--state-dir", state], env=env, timeout=5)
    snapshot = json.loads(result)
    assert {Path(project["root"]) for project in snapshot["projects"]} == set(projects)
    assert {(agent["provider"], agent["status"]) for agent in snapshot["agents"]} == {
        ("codex", "ended"), ("claude", "ended"),
    }
    print("Codex start, submit, stop, and end plus Claude Code start and end replayed into two projects.")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="agent-world-smoke-") as directory:
        with ThreadingHTTPServer(("127.0.0.1", 0), ResponsesStub) as stub:
            worker = threading.Thread(target=stub.serve_forever, daemon=True)
            worker.start()
            try:
                smoke(Path(directory).resolve(), f"http://127.0.0.1:{stub.server_port}/v1")
            finally:
                stub.shutdown()
                worker.join()
