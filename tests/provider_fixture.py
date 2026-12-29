"""Small, strict stdio peer shared by the offline runner and turn tests."""
import json
from pathlib import Path
import sys


def emit(**message):
    print(json.dumps(message), flush=True)


def receive(method):
    entry = json.loads(sys.stdin.readline())
    assert entry["method"] == method, entry
    return entry.get("params", {})


def start(read_turn=receive):
    receive("initialize")
    emit(id=1, result={"userAgent": "fixture"})
    receive("initialized")
    thread = json.loads(sys.stdin.readline())
    params = thread["params"]
    assert Path(params["cwd"]) == Path.cwd()
    assert params["sandbox"] == "workspace-write" and params["approvalPolicy"] == "never"
    model = params["model"]
    if model == "fail-before-session":
        emit(id=2, error={"code": -32000, "message": "Fixture declined thread creation"})
        raise SystemExit(1)
    session = "codex-fixture-session" if model == "gpt-6.2-astra" else model
    assert thread["method"] == ("thread/resume" if "threadId" in params else "thread/start")
    assert params.get("threadId", session) == session
    response = dict(id=2, result={"thread": {"id": session}, "model": model})
    sizes = {"resume-under": -1, "resume-at": 0, "resume-over": 1}
    if model in sizes and thread["method"] == "thread/resume":
        # Split a valid response across many reads, with the newline in the
        # last write. The server then waits for a turn just like app-server.
        size = 2 * 1024 * 1024 + sizes[model]
        line = json.dumps(response).encode().ljust(size)
        sys.stdout.buffer.write(line[:-128])
        sys.stdout.buffer.flush()
        sys.stdout.buffer.write(line[-128:] + b"\n")
        sys.stdout.buffer.flush()
    else:
        emit(**response)
    turn = read_turn("turn/start")
    if model == "resume-over" and thread["method"] == "thread/resume":
        Path(".oversize-turn-started").touch()
    assert turn["threadId"] == session
    emit(id=3, result={"turn": {"id": "turn"}})
    if turn["input"]:
        prompt = turn["input"][0]["text"]
    else:
        report = turn["toolOutput"]
        assert report["namespace"] == "agent_world" and report["name"] == "worker_report"
        prompt = report["output"]
    return params, prompt, session


def finish(session, answer):
    for thread in ["another-thread", session]:
        emit(method="item/completed", params={"threadId": thread, "turnId": "turn",
             "item": {"type": "agentMessage", "text": answer if thread == session else "wrong"}})
        emit(method="turn/completed", params={"threadId": thread,
             "turn": {"id": "turn", "status": "completed"}})
    assert not sys.stdin.read()
