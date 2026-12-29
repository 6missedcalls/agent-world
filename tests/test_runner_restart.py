"""Exercise the window's real client, detached runner, and private fixture CLIs."""
import json
import os
from pathlib import Path
import shlex
import stat
import subprocess
import sys
import tempfile
import time
import provider_fixture as peer

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "script"))
from verify_desktop import verify


def wait(predicate, seconds=15):
    until = time.monotonic() + seconds
    while not predicate():
        assert time.monotonic() < until, "timed out waiting for runner or provider"
        time.sleep(0.05)


def provider():
    params, prompt, session = peer.start()
    model = params["model"]
    stage = model
    if model == "leader":
        assert params["threadId"] == "leader"
        if "Roster:\n" in prompt:
            stage = "plan"
            ids = [row.split()[0] for row in prompt.split("Roster:\n")[1].splitlines()]
            answer = json.dumps({"tasks": [{"character": i, "prompt": "work"} for i in ids]})
        elif prompt=="Status now":
            stage = "status"
            answer = "still working"
        elif prompt.startswith("Progress report from "):
            member = prompt.split("Progress report from ", 1)[1].split(".", 1)[0]
            stage = "partial-" + member
            assert "report " + member in prompt
            answer = "reviewed " + member
        else:
            stage = "summary"
            assert all("report " + name in prompt for name in ("One", "Two", "Three"))
            answer = "team finished"
    else:
        assert prompt == "work" and "threadId" not in params
        answer = "report " + model
    with Path("calls").open("a") as log:
        print(stage, os.getpid(), os.getppid(), file=log)
    if model != "leader":
        wait(lambda: Path("release").exists() or Path("release-" + model).exists(), 40)
    elif stage == "summary":
        wait(lambda: Path("release-summary").exists(), 15)
    peer.finish(session, answer)
    if stage == "summary":
        Path("summary-finished").touch()


def test(client, runner):
    with tempfile.TemporaryDirectory(prefix="aw-run-", dir="/tmp") as tmp:
        root = Path(tmp).resolve()
        state = root / "state"
        project = root / "project"
        state.mkdir(mode=0o700)
        project.mkdir()
        fake = root / "codex"
        fake.write_text("#!/bin/sh\nexec " + shlex.join([sys.executable, str(Path(__file__).resolve()), "fixture"]) + ' "$@"\n')
        fake.chmod(0o700)
        env = dict(os.environ, PATH=str(root) + ":/usr/bin:/bin", HOME=str(root))
        cmd = [client, runner, state, project]
        path = state / "characters.json"
        path.write_text(json.dumps({"projects": [], "characters": [{
            "id": "lead", "name": "Lead", "provider": "codex", "model": "leader", "orchestrator": True,
            "session": "leader", "project": str(project), "pending": True,
            "messages": [{"from": "You", "text": "old interrupted turn"}]}]}))
        path.chmod(0o600)
        sock = state / "runner.sock"
        calls = project / "calls"
        receipt = root / "start.log"
        with receipt.open("wb") as out, subprocess.Popen(cmd + ["start"], stdout=out,
                env=dict(env, AGENT_WORLD_VERIFY_RUNNER="1")) as original:
            try:
                wait(lambda: (project / "start").exists() or original.poll() is not None)
                assert original.poll() is None, "initial viewer failed"
                assert stat.S_IMODE(sock.stat().st_mode) == 0o600
                before = calls.read_text()
                assert len(before.splitlines()) == 5
                assert len({row.split()[2] for row in before.splitlines()}) == 1
                peers = verify(receipt, client, runner, viewer_pid=original.pid, timeout=2)
                assert peers["runner"]["pid"] == int(before.splitlines()[0].split()[2])
                # A valid receipt from the wrong checkout must fail even
                # while both processes and the socket remain live.
                try:
                    verify(receipt, client, client, viewer_pid=original.pid, timeout=1)
                except RuntimeError as error:
                    assert "Connected runner does not match" in str(error)
                else:
                    raise AssertionError("Accepted a different runner build")
                original.kill()
                original.wait()
                time.sleep(7)  # Longer than the runner's no-viewer idle timeout.
                for row in before.splitlines():
                    if row.split()[0] in ("status", "plan"):
                        continue
                    os.kill(int(row.split()[1]), 0)
                subprocess.run(cmd + ["reconnect"], check=True, env=env, timeout=18)
                assert before == calls.read_text(), "reconnecting launched more provider turns"
                for name in ("One", "Two"):
                    (project / ("release-" + name)).touch()
                    def reviewed():
                        team = json.loads(path.read_text())["characters"]
                        return (team[-1]["pending"] and
                                any(m["text"] == "reviewed " + name and m["reply"] for m in team[0]["messages"]))
                    wait(reviewed)
            finally:
                (project / "release").touch()
                if original.poll() is None:
                    original.kill()
        # Block just the final save. Even a runner with no active turn and no
        # viewer must retain the reply beyond the ordinary six-second idle exit.
        wait(lambda: "summary " in calls.read_text())
        path.rename(state / "pending.backup")
        path.mkdir()
        try:
            (project / "release-summary").touch()
            wait(lambda: (project / "summary-finished").exists())
            time.sleep(7)
            assert sock.exists(), "runner discarded unsaved provider results on idle exit"
        finally:
            path.rmdir()
        wait(lambda: path.is_file() and all(not c["pending"] for c in json.loads(path.read_text())["characters"]))
        rows = [line.split() for line in calls.read_text().splitlines()]
        assert sorted(row[0] for row in rows) == ["One", "Three", "Two", "partial-One", "partial-Two",
                                                   "plan", "status", "summary"]
        assert len({row[2] for row in rows}) == 1
        assert stat.S_IMODE(path.stat().st_mode) == 0o600
        wait(lambda: not sock.exists())
        subprocess.run(cmd + ["finished"], check=True, env=env, timeout=18)
        assert calls.read_text().splitlines() == [" ".join(row) for row in rows]
        wait(lambda: not sock.exists())


if __name__ == "__main__":
    if sys.argv[1] == "fixture":
        provider()
    else:
        test(*sys.argv[1:])
