#!/usr/bin/env python3
"""Verify character turns with CLI fixtures, or installed CLIs pointed at loopback."""

from http.server import ThreadingHTTPServer
import json
import os
from pathlib import Path
import shlex
import shutil
import stat
import subprocess
import sys
import tempfile
import threading
import time
import uuid

from smoke_providers import ResponsesStub
import provider_fixture as peer


def reference_turn(method):
    """Match a real app-server's cwd-scoped reply, including unusable candidates."""
    request = json.loads(sys.stdin.readline())
    project = Path.cwd()
    path = str(project / ".agents/skills/check/SKILL.md")
    plugin_path = str(project.parent / "installed plugins/aw-tools/skills/check/SKILL.md")
    listed = request["method"] == "skills/list"
    unavailable = (project / ".no-skills-api").exists()
    if listed:
        assert request["params"]["cwds"] == [str(project)]
        if unavailable:
            peer.emit(id=request["id"], error={"code": -32601, "message": "Unknown method"})
        else:
            skill = dict(name="check", enabled=True, path=path, scope="repo")
            plugin = dict(name="aw-tools:check", pluginId="aw-tools@fixture", enabled=True,
                          path=plugin_path, scope="user")
            peer.emit(id=request["id"], result={"data": [
                dict(cwd=str(project), skills=[dict(skill, scope="user", path=str(project / "user/SKILL.md")),
                     skill, dict(skill, name="disabled", enabled=False), dict(skill, name="fenced"),
                     plugin, dict(plugin, name="aw-tools:off", enabled=False),
                     dict(skill, name="inline"), dict(skill, name="bad", path="relative/SKILL.md")]),
                dict(cwd=str(project.parent), skills=[dict(skill, path=str(project.parent / "SKILL.md")),
                     dict(plugin, scope="repo", path=path)])]})
        request = json.loads(sys.stdin.readline())
    assert request["method"] == method, request
    params = request["params"]
    if params["input"]:
        text = params["input"][0]["text"]
        assert listed == ("$check" in text or "$aw-tools:check" in text), text
        expected = [{"type": "text", "text": text}]
        if listed and not unavailable:
            if "$check" in text:
                expected.append({"type": "skill", "name": "check", "path": path})
            if "$aw-tools:check" in text:
                expected.append({"type": "skill", "name": "aw-tools:check", "path": plugin_path})
        assert params["input"] == expected, params
    else:
        assert not listed, "Worker reports must not request skill metadata"
    return params


def claude_text(content):
    if isinstance(content, str):
        return content
    assert len(content) == 2 and all(block["type"] == "text" for block in content)
    assert content[0]["text"].startswith("Use Claude Code's built-in Agent tool")
    assert content[1]["text"].startswith("/check ")
    return "\n\n".join(block["text"] for block in content)


def watch_stdin():
    eof = threading.Event()

    def wait_for_close():
        if not sys.stdin.read():
            eof.set()

    threading.Thread(target=wait_for_close, daemon=True).start()
    return eof


def routing_fixture(prompt, initial):
    def result(text, *uuids):
        peer.emit(type="result", subtype="success", result=text, user_message_uuids=list(uuids))

    if "Goal: Plan while receiving a follow-up" in prompt:
        peer.emit(type="system", subtype="init", session_id="planner", model="claude-test")
        # A live steer would change the expected response from JSON into prose.
        # Read until the planning turn closes, including a possible early input.
        lines = []
        reader = threading.Thread(target=lambda: lines.append(sys.stdin.readline()), daemon=True)
        reader.start()
        reader.join(.35)
        worker = prompt.split("\nRoster:\n")[1].split()[0]
        if lines and lines[0]:
            steer = json.loads(lines[0])
            peer.emit(type="command_lifecycle", state="queued", command_uuid=steer["uuid"])
        result(json.dumps({"tasks": [{"character": worker, "prompt": "Assigned during follow-up"}]}),
               initial["uuid"])
        reader.join(3)
        assert lines, "Planning input stayed open"
        if lines[0]:
            result("Status delivered", json.loads(lines[0])["uuid"])
        else:
            result("Duplicate after plan", initial["uuid"])
            result("Unrelated after plan", str(uuid.uuid4()))
    elif prompt == "Status during planning":
        result("Status delivered", initial["uuid"])
    elif prompt == "Assigned during follow-up":
        result("Assigned work done", initial["uuid"])
    elif prompt.startswith("Compile the following teammate reports") and "Assigned work done" in prompt:
        result("Team synthesis done", initial["uuid"])
    elif "Goal: Missing assignment reply" in prompt:
        worker = prompt.split("\nRoster:\n")[1].split()[0]
        result(json.dumps({"tasks": [{"character": worker, "prompt": "Answer only the steer"}]}),
               initial["uuid"])
    elif prompt == "Answer only the steer":
        peer.emit(type="system", subtype="init", session_id="assigned-worker", model="claude-test")
        steer = json.loads(sys.stdin.readline())
        assert steer["message"]["content"] == "Status of assignment"
        result("Still working", steer["uuid"])
    elif prompt.startswith("Report from Member."):
        result("Status reviewed", initial["uuid"])
    elif prompt.startswith("Compile the following teammate reports") and "did not answer" in prompt:
        assert "Still working" not in prompt
        result("Missing assignment noted", initial["uuid"])
    elif prompt == "Ignore stale results":
        peer.emit(type="system", subtype="init", session_id="courier", model="claude-test")
        eof = watch_stdin()
        result("Wrong earlier result", str(uuid.uuid4()))
        assert not eof.wait(.25), "An unrelated UUID closed the pending turn"
        peer.emit(type="result", subtype="success", result="Actual answer", user_message_uuid=initial["uuid"])
        assert eof.wait(3)
        result("Repeated message", initial["uuid"])
        result("Wrong final result", str(uuid.uuid4()))
    elif prompt in ("Route separately", "Route together", "Route reversed", "Route legacy", "Route legacy together"):
        peer.emit(type="system", subtype="init", session_id="courier", model="claude-test")
        steer = json.loads(sys.stdin.readline())
        assert steer["message"]["content"] == "Status during delivery"
        if prompt.startswith("Route legacy"):
            for request in (initial, steer):
                peer.emit(type="user", isReplay=True, message=request["message"])
            if prompt.endswith("together"):
                result("Combined response")
            else:
                result("Implemented the feature, tests failed")
                result("Status delivered")
            return True
        peer.emit(type="command_lifecycle", state="queued", command_uuid=steer["uuid"])
        if prompt == "Route together":
            result("Combined response", initial["uuid"], steer["uuid"])
        elif prompt == "Route reversed":
            eof = watch_stdin()
            result("Status delivered", steer["uuid"])
            peer.emit(type="command_lifecycle", state="completed", command_uuid=steer["uuid"])
            assert not eof.wait(.25), "A tagged steer closed stdin before the initial reply"
            result("Implemented the feature, tests failed", initial["uuid"])
            assert eof.wait(3)
        else:
            result("Implemented the feature, tests failed", initial["uuid"])
            result("Status delivered", steer["uuid"])
    elif prompt in ("Request review", "Request live review"):
        result(prompt, initial["uuid"])
    elif prompt == "Await a report" or (prompt.startswith("Report from Courier.") and
                                       prompt.endswith("Request live review")):
        peer.emit(type="system", subtype="init", session_id="reviewer", model="claude-test")
        steer = json.loads(sys.stdin.readline())
        peer.emit(type="command_lifecycle", state="queued", command_uuid=steer["uuid"])
        if prompt == "Await a report":
            assert steer["message"]["content"].endswith("Request review")
            result("Initial user answer", initial["uuid"])
            result("Review only", steer["uuid"])
        else:
            assert steer["message"]["content"] == "Status during review"
            result("Review only", initial["uuid"])
            result("Live user answer", steer["uuid"])
    elif prompt.startswith(("Report from Courier.", "Report from Lead.")):
        result("Report reviewed", initial["uuid"])
    else:
        return False
    return True


def runner_fixture(prompt, session, cwd, initial):
    if routing_fixture(prompt, initial):
        return True
    if prompt in ("diagnostic-tail", "diagnostic-invalid"):
        data = ("é".encode() + b"0"*2047 if prompt == "diagnostic-tail" else b"left\xffright")
        sys.stderr.buffer.write(data)
        sys.stderr.buffer.flush()
        raise SystemExit(1)
    if prompt == "diagnostic-head":
        peer.emit(type="result", subtype="error", is_error=True, result="x"*2047 + "é")
        return True
    if prompt.startswith("worker-"):
        peer.emit(type="system", subtype="init", session_id=session, model="claude-test")
        peer.emit(type="system", subtype="task_started", session_id=session, task_id="worker",
                  run_id="active", task_type="local_agent", is_backgrounded=True)
        peer.emit(type="result", subtype="success", result="Waiting for worker")
        if prompt != "worker-missing":
            peer.emit(type="system", subtype="task_notification", session_id=session, task_id="worker",
                      run_id="old" if prompt == "worker-mismatch" else "active",
                      status={"worker-failed": "failed", "worker-stopped": "stopped"}.get(prompt, "completed"))
        if prompt == "worker-complete":
            eof = watch_stdin()
            assert not eof.wait(.25), "Closed Claude's input before the parent answered"
            peer.emit(type="result", subtype="success", result="Worker finished")
            assert eof.wait(3)
        elif prompt == "worker-stopped":
            peer.emit(type="result", subtype="success", result="Stopped early")
        return True
    if prompt in ("limit-first", "limit-second"):
        (cwd / prompt).touch()
        if prompt == "limit-first":
            deadline = time.monotonic() + 6
            while not (cwd / "release-first").exists():
                assert time.monotonic() < deadline, "Never released the first worker"
                time.sleep(.01)
        peer.emit(type="result", subtype="success", result=prompt)
        return True
    return False


def codex_progress(session):
    # Claude's result shape must not close a Codex stream.
    peer.emit(type="result", subtype="success", result="Wrong provider")
    for kind in ("commandExecution", "fileChange", "mcpToolCall", "collabAgentToolCall"):
        peer.emit(method="item/started", params=dict(threadId=session, turnId="turn",
                  item=dict(type=kind, command="hidden fixture input")))
    peer.finish(session, "Codex done")


def claude_progress(session, initial):
    peer.emit(type="system", subtype="init", session_id=session, model="claude-test")
    peer.emit(method="turn/completed", params=dict(threadId=session, turn=dict(id="turn", status="completed")))
    peer.emit(type="stream_event", event=dict(type="content_block_start",
              content_block=dict(type="tool_use", input="hidden fixture input")))
    for task in ("a", "b"):
        peer.emit(type="system", subtype="task_started", session_id=session, task_id=task,
                  task_type="local_agent", run_id="active", is_backgrounded=True)
    for task in ("b", "a"):
        peer.emit(type="system", subtype="task_notification", session_id=session, task_id=task,
                  run_id="active", status="completed")
    peer.emit(type="result", subtype="success", result="Claude done", user_message_uuid=initial["uuid"])


def fixture(provider, args):
    codex = provider == "codex"
    cwd = Path.cwd()
    if codex and args[0]=="app-server" and not (cwd / "AGENTS.md").exists():
        assert args[1:] == ["--listen", "stdio://"]
        init = json.loads(sys.stdin.readline())
        assert init["method"] == "initialize"
        print(json.dumps({"id": init["id"], "result": {"userAgent": "fixture"}}), flush=True)
        assert json.loads(sys.stdin.readline())["method"] == "initialized"
        for cursor in [None, "second page"]:
            request = json.loads(sys.stdin.readline())
            assert request["method"] == "model/list"
            assert not request["params"]["includeHidden"] and request["params"].get("cursor") == cursor
            rows = ([{"model": "new-model-99", "displayName": "New model"},
                     {"model": "unsupported", "hidden": True}] if cursor is None else
                    [{"model": "gpt-6.2-astra", "displayName": "Astra", "isDefault": True},
                     {"model": "new-model-99"}, {"model": "--version"}])
            print(json.dumps({"id": request["id"], "result": {"data": rows,
                  "nextCursor": "second page" if cursor is None else None}}), flush=True)
        assert not sys.stdin.read()
        return
    if not codex and "--safe-mode" in args:
        assert "--no-session-persistence" in args and "--safe-mode" in args and "--strict-mcp-config" in args
        init = json.loads(sys.stdin.readline())
        assert init["type"] == "control_request" and init["request"]["subtype"] == "initialize"
        models = [{"value": "default", "displayName": "Default", "resolvedModel": "claude-test"},
                  {"value": "sonnet", "displayName": "Sonnet", "resolvedModel": "claude-test"},
                  {"value": "claude-new[1m]", "displayName": "New"}, {"value": "blocked", "disabled": True}]
        print(json.dumps({"type": "control_response", "response": {"subtype": "success",
              "request_id": init["request_id"], "response": {"models": models}}}), flush=True)
        assert not sys.stdin.read()
        return
    assert (cwd / "AGENTS.md").is_file(), cwd
    if (cwd / ".mismatch-on-resume").exists():
        if codex:
            peer.receive("initialize")
            peer.emit(id=1, result={"userAgent": "fixture"})
            peer.receive("initialized")
            assert peer.receive("thread/resume")["threadId"] == "codex-fixture-session"
            peer.emit(id=2, result={"thread": {"id": "wrong-session"}, "model": "wrong-model"})
        else:
            assert args[args.index("--resume")+1] == "claude-fixture-session"
            json.loads(sys.stdin.readline())
            peer.emit(type="system", subtype="init", session_id="wrong-session", model="wrong-model")
            peer.emit(type="result", subtype="success", result="Wrong conversation")
        assert not sys.stdin.read(), "Unexpected session received more input"
        return
    if codex and args[0] == "queue":
        assert args[args.index("--thread") + 1] == "fixture-chat"
        assert args[args.index("--message") + 1] == "From Agent World character Worker\n\nclaude reply"
        assert "--resume" in args
        assert not sys.stdin.read(), "Noninteractive queue command must receive EOF"
        if (cwd / ".fixture-queue-failure").exists():
            print("fixture queue unavailable", file=sys.stderr)
            sys.exit(1)
        marker = cwd / ".fixture-report-queued"
        if marker.exists():
            print("Warning: message was queued, but could not resume thread fixture-chat", file=sys.stderr)
        marker.touch()
        return
    if codex:
        params, prompt, session = peer.start(reference_turn)
        if prompt == "Progress probe":
            return codex_progress(session)
        if params["model"] in ("resume-under", "resume-at", "resume-over"):
            peer.finish(session, "bounded reply")
            return
        if params["model"] in ("team-lead", "early-worker", "late-worker"):
            team_fixture(params["model"], prompt, session, cwd)
            return
        assert params["model"] == "gpt-6.2-astra"
        assert ("threadId" in params) == (prompt != "First turn")
    else:
        assert "--input-format" in args and "--replay-user-messages" in args
        assert args[args.index("--model")+1] == "sonnet"
        session = "claude-fixture-session"
        initial = json.loads(sys.stdin.readline())
        message = initial["message"]
        prompt = claude_text(message["content"])
        if prompt == "Progress probe":
            return claude_progress(session, initial)
        if runner_fixture(prompt, session, cwd, initial):
            return
        if prompt != "First turn":
            assert args[args.index("--resume")+1] == session
        peer.emit(type="system", subtype="init", session_id=session, model="claude-test")
        if prompt.endswith("Receive a report while busy"):
            assert uuid.UUID(initial["uuid"]).version == 4
            peer.emit(type="command_lifecycle", state="started", command_uuid=initial["uuid"])
        peer.emit(type="user", isReplay=True, message=message)

    reply = f"{provider} reply"
    mentions = ('$aw-tools:check $aw-tools:off' if codex else '/check') + ' @"docs/café plan.md" @src/main.cpp#L2 https://example.org/a?q=1&b=2'
    def delegated(text):
        if codex:
            return text.startswith("Use Codex's native subagents") and text.endswith("\n\n" + mentions)
        return text.startswith("Use Claude Code's built-in Agent tool") and text.endswith("\n\n" + mentions)

    if prompt == "Delay report for recovery":
        (cwd / "sender-ready").touch()
        deadline = time.monotonic() + 8
        while not (cwd / "release-report").exists():
            assert time.monotonic() < deadline, "Never released the delayed report"
            time.sleep(.01)
    elif prompt == mentions:
        reply = "references received"
    elif delegated(prompt):
        reply = "delegated references received"
    elif prompt == ("`echo $inline` $check $check $aw-tools:check $aw-tools:check "
                    "$disabled $missing $bad\n```\n$fenced\n```"):
        reply = "skill list checked"
    elif prompt == "Finish during discovery":
        assert peer.receive("skills/list")["cwds"] == [str(cwd)]
        reply = "finished before lookup"
    elif prompt.endswith("Live input"):
        steering_team = prompt.endswith("Delegated Live input")
        if codex:
            params = reference_turn("turn/steer")
            assert params["threadId"] == session and params["expectedTurnId"] == "turn"
            text = params["input"][0]["text"]
            assert delegated(text) if steering_team else text == "Follow up while busy\n" + mentions
            peer.emit(id=4, result={"turnId": "turn"})
        else:
            message = json.loads(sys.stdin.readline())["message"]
            text = claude_text(message["content"])
            assert delegated(text) if steering_team else text == "Follow up while busy\n" + mentions
            peer.emit(type="result", subtype="success", result="first")
            blocks = message["content"] if steering_team else [{"type": "text", "text": text}]
            peer.emit(type="user", isReplay=True, message={"role": "user", "content": blocks})
        reply = "steered"
    elif prompt.endswith("Receive a report while busy"):
        if codex:
            (cwd / "recipient-ready").touch()
            report = peer.receive("turn/start")
            (cwd / "received-report").touch()
            assert report["threadId"] == session and report["input"] == []
            content = report["toolOutput"]
            assert content["namespace"] == "agent_world" and content["name"] == "worker_report"
            assert content["output"].startswith("Report from Worker") and "claude reply" in content["output"]
            # The report arrives precisely as the previous turn ends. The CLI
            # admits it as a new turn on the same connection.
            peer.emit(method="item/completed", params={"threadId": session, "turnId": "turn",
                      "item": {"type": "agentMessage", "text": "first reply"}})
            peer.emit(method="turn/completed", params={"threadId": session,
                      "turn": {"id": "turn", "status": "completed"}})
            peer.emit(id=4, result={"turn": {"id": "report-turn"}})
            steer = peer.receive("turn/steer")
            assert steer["expectedTurnId"] == "report-turn" and steer["input"][0]["text"] == "Status after report"
            peer.emit(id=5, result={"turnId": "report-turn"})
            peer.emit(method="item/completed", params={"threadId": session, "turnId": "report-turn",
                      "item": {"type": "agentMessage", "text": "received both messages"}})
            peer.emit(method="turn/completed", params={"threadId": session,
                      "turn": {"id": "report-turn", "status": "completed"}})
            assert not sys.stdin.read()
            return
        peer.emit(type="system", subtype="task_started", session_id=session, task_id="child",
                  run_id="active", task_type="local_agent", is_backgrounded=True)
        peer.emit(type="result", subtype="success", result="first reply")
        peer.emit(type="system", subtype="task_notification", session_id=session, task_id="child",
                  run_id="older", status="completed")
        report = json.loads(sys.stdin.readline())
        content = report["message"]["content"]
        assert content.startswith("Report from Lead") and "codex reply" in content
        peer.emit(type="command_lifecycle", state="queued", command_uuid=report["uuid"])
        followup = json.loads(sys.stdin.readline())
        assert followup["message"]["content"] == "Status after report"
        assert len({uuid.UUID(m["uuid"]) for m in [initial, report, followup]}) == 3
        peer.emit(type="command_lifecycle", state="queued", command_uuid=followup["uuid"])
        peer.emit(type="system", subtype="task_notification", session_id=session, task_id="child",
                  run_id="active", status="completed")
        peer.emit(type="result", subtype="success", result="worker report reviewed")
        peer.emit(type="command_lifecycle", state="completed", command_uuid=report["uuid"])
        # The user message is still running. Closing stdin here can terminate
        # other in-session work, even if stdout still has a result to drain.
        eof = watch_stdin()
        assert not eof.wait(.12), "stdin closed while a command was outstanding"
        peer.emit(type="result", subtype="success", result="received both messages",
                  user_message_uuids=[report["uuid"], followup["uuid"]])
        assert eof.wait(3), "stdin stayed open after Claude answered the accepted commands"
        return
    elif prompt.endswith("Native team check"):
        method = "Codex's native subagents" if codex else "Claude Code's built-in Agent tool"
        assert method in prompt and "Return a JSON object" not in prompt
        reply = f"{provider} native request"
    elif "Return a JSON object" in prompt:
        uid = prompt.split("\nRoster:\n")[1].split()[0]
        reply = json.dumps({"tasks": [{"character": uid, "prompt": "/check Assigned task"}]})
    elif prompt == "Assigned task from the team lead:\n\n/check Assigned task":
        reply = "claude completed delegated work"
    elif prompt.startswith("Report from Worker"):
        reply = "codex received report"
    elif prompt.startswith("Compile the following teammate reports"):
        assert "claude completed delegated work" in prompt
        reply = "codex synthesized team reports"
    if codex:
        peer.finish(session, reply)
    else:
        peer.emit(type="result", subtype="success", result=reply)
        assert not sys.stdin.read()


def team_fixture(model, prompt, session, project):
    def wait_marker(name):
        deadline = time.monotonic() + 8
        while not (project / name).exists():
            assert time.monotonic() < deadline, "Team stalled before " + name
            time.sleep(.01)

    if model == "early-worker":
        wait_marker("lead-listening")
        answer = "early result"
    elif model == "late-worker":
        wait_marker("release-last-worker")
        answer = "late result"
    elif "Roster:\n" in prompt:
        ids = [row.split()[0] for row in prompt.split("Roster:\n")[1].splitlines()]
        answer = json.dumps({"tasks": [{"character": uid, "prompt": "work"} for uid in ids]})
    elif prompt == "Status while workers run":
        (project / "lead-listening").touch()
        report = peer.receive("turn/start")
        assert report["threadId"] == session and report["input"] == []
        assert "early result" in report["toolOutput"]["output"]
        peer.emit(id=4, result={"turn": {"id": "turn"}})
        answer = "reviewed early result"
    else:
        assert prompt.startswith("Compile the following teammate reports")
        assert "early result" in prompt and "late result" in prompt
        answer = "combined both reports"
    peer.finish(session, answer)


class TurnStub(ResponsesStub):
    def do_POST(self):
        request = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        if self.path.endswith("/responses"):
            assert request["model"] == "gpt-6.2-astra", request["model"]
            assert "Use the project-local guidance." in json.dumps(request)
            item = {"id": "msg_local", "type": "message", "role": "assistant", "status": "completed",
                    "content": [{"type": "output_text", "text": "codex reply", "annotations": []}]}
            response = {"id": "resp_local", "object": "response", "created_at": 0,
                        "model": request["model"], "status": "completed", "output": [item],
                        "usage": {"input_tokens": 2, "output_tokens": 2, "total_tokens": 4}}
            events = [{"type": "response.created", "response": {**response, "status": "in_progress", "output": []}},
                      {"type": "response.output_item.added", "output_index": 0, "item": {**item, "content": []}},
                      {"type": "response.output_item.done", "output_index": 0, "item": item},
                      {"type": "response.completed", "response": response}]
        elif self.path.split("?", 1)[0].endswith("/messages"):
            assert "sonnet" in request["model"], request["model"]
            assert "Use the project-local guidance." in json.dumps(request)
            if hasattr(self.server, "claude_inputs"):
                self.server.claude_inputs.append(request["messages"][-1]["content"])
            message = {"id": "msg_local", "type": "message", "role": "assistant", "content": [],
                       "model": request["model"], "stop_reason": None, "stop_sequence": None,
                       "usage": {"input_tokens": 2, "output_tokens": 0}}
            events = [{"type": "message_start", "message": message},
                      {"type": "content_block_start", "index": 0, "content_block": {"type": "text", "text": ""}},
                      {"type": "content_block_delta", "index": 0, "delta": {"type": "text_delta", "text": "claude reply"}},
                      {"type": "content_block_stop", "index": 0},
                      {"type": "message_delta", "delta": {"stop_reason": "end_turn", "stop_sequence": None},
                       "usage": {"output_tokens": 2}}, {"type": "message_stop"}]
        else:
            self.send_error(404)
            return
        payload = "".join(f"event: {event['type']}\ndata: {json.dumps(event)}\n\n" for event in events)
        self.reply(payload.encode(), "text/event-stream")


def use_local_endpoint(root, endpoint, env):
    (root / "codex" / "config.toml").write_text(f'''model_provider = "offline_smoke"
check_for_update_on_startup = false

[model_providers.offline_smoke]
name = "Local model stub"
base_url = "{endpoint}/v1"
wire_api = "responses"
request_max_retries = 0
stream_max_retries = 0

[analytics]
enabled = false
''')
    env.update(OPENAI_BASE_URL=endpoint + "/v1", OPENAI_API_KEY="local-fixture-only",
               ANTHROPIC_BASE_URL=endpoint, ANTHROPIC_API_KEY="local-fixture-only",
               CODEX_DISABLE_WEBSOCKETS="1")


def install_claude_references(project):
    # The directory and command path are canonical, even with a display name.
    for path, body in [("skills/aw-check/SKILL.md", "AW_SKILL_BODY <$ARGUMENTS>"),
                       ("commands/aw/review.md", "AW_COMMAND_BODY <$0> <$1>")]:
        file = project / ".claude" / path
        file.parent.mkdir(parents=True)
        file.write_text(f"---\nname: alternate-{file.stem.lower()}\ndescription: Test references\n---\n{body}\n")


def check_claude_references(inputs):
    assert len(inputs) >= 4, "Missing Claude requests"
    expected = ['AW_SKILL_BODY <send "two words">', 'AW_SKILL_BODY <delegate "two words">',
                "AW_COMMAND_BODY <send> <two words>", "AW_COMMAND_BODY <delegate> <two words>"]
    for i, (contents, marker) in enumerate(zip(inputs[-4:], expected)):
        texts = [block["text"] for block in contents if block.get("type") == "text"]
        command = "aw-check" if i < 2 else "aw:review"
        verb = "delegate" if i % 2 else "send"
        assert any(f"<command-name>/{command}</command-name>" in text and
                   f'<command-args>{verb} "two words"</command-args>' in text for text in texts), \
            f"Wrong slash command or arguments for /{command}"
        assert any(marker in text for text in texts), f"Claude dropped or changed skill arguments in {marker}"
        team = [text for text in texts if "Use Claude Code's built-in Agent tool" in text]
        assert len(team) == i % 2, f"Claude lost or repeated delegation in {marker}"
        assert not any(marker in text for text in team), "Delegation leaked into a skill argument"


def run(binary, installed):
    with tempfile.TemporaryDirectory(prefix="agent-world-characters-") as temporary:
        root = Path(temporary).resolve()
        project, other, state, bin_dir = (root / folder for folder in ("project with spaces", "other", "state", "bin"))
        for directory in (project, other, bin_dir):
            directory.mkdir()
        if os.name == "nt":
            subprocess.run([sys.argv[3], "init", "--state-dir", state], check=True, timeout=5)
        else:
            state.mkdir(mode=0o700)
        (state / "codex-project-links.tsv").write_text(f"fixture-chat\t{other}\t{project}\n")
        (project / "AGENTS.md").write_text("# Instructions\nUse the project-local guidance.\n")
        env = {"PATH": os.environ["PATH"], "HOME": str(root), "CODEX_HOME": str(root / "codex"),
               "CLAUDE_CONFIG_DIR": str(root / "claude"), "DISABLE_AUTOUPDATER": "1", "DISABLE_TELEMETRY": "1",
               "DISABLE_ERROR_REPORTING": "1", "CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC": "1"}
        if os.name == "nt":
            env.update({key: os.environ[key] for key in ("SYSTEMROOT", "TEMP", "TMP") if key in os.environ})
            env.update(AW_FIXTURE_PYTHON=sys.executable, AW_FIXTURE_SCRIPT=str(Path(__file__).resolve()),
                       USERPROFILE=str(root), LOCALAPPDATA=str(root), PYTHONUTF8="1")
        command = [binary, state, project, other]
        if installed:
            (root / "codex").mkdir()
            (root / "claude").mkdir()
            install_claude_references(project)
            with ThreadingHTTPServer(("127.0.0.1", 0), TurnStub) as server:
                server.claude_inputs = []
                thread = threading.Thread(target=server.serve_forever, daemon=True)
                thread.start()
                endpoint = f"http://127.0.0.1:{server.server_port}"
                use_local_endpoint(root, endpoint, env)
                try:
                    subprocess.run([*command, "--real"], env=env, check=True, timeout=80)
                    check_claude_references(server.claude_inputs)
                    print("Installed Claude skill and namespaced command expanded for Send and Delegate.")
                finally:
                    server.shutdown()
                    thread.join()
        else:
            for name in ("codex", "claude"):
                if os.name == "nt":
                    shutil.copyfile(sys.argv[2], bin_dir / (name + ".exe"))
                    continue
                launcher = bin_dir / name
                args = (sys.executable, str(Path(__file__).resolve()), "--fixture", name)
                launcher.write_text(f'#!/bin/sh\nexec {shlex.join(args)} "$@"\n')
                launcher.chmod(0o700)
            env["PATH"] = str(bin_dir) + os.pathsep + env["PATH"]
            subprocess.run(command, env=env, check=True, timeout=45)
        if os.name != "nt":
            assert stat.S_IMODE((state / "characters.json").stat().st_mode) == 0o600


if __name__ == "__main__":
    if sys.argv[1] == "--fixture":
        fixture(sys.argv[2], sys.argv[3:])
    else:
        run(Path(sys.argv[1]).resolve(), "--real" in sys.argv[2:])
