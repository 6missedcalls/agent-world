"""Mac regression probes. Real clients and isolated helper, no provider accounts."""
import json
import os
from pathlib import Path
import socket
import struct
import subprocess
import sys
import tempfile
import time


def read(stream):
    size, = struct.unpack("!I", stream.read(4))
    return json.loads(stream.read(size))


def packet(body):
    data = json.dumps(body).encode()
    return struct.pack("!I", len(data)) + data


def exchange(sock, request):
    with socket.socket(socket.AF_UNIX) as conn:
        conn.settimeout(5)
        conn.connect(str(sock))
        conn.sendall(packet(request))
        with conn.makefile("rb") as stream:
            return read(stream)


def invoke(client, runner, phase):
    with tempfile.TemporaryDirectory(dir="/tmp", prefix="aw-proto-") as tmp:
        root = Path(tmp).resolve()
        state = root / "state"
        state.mkdir(mode=0o700)
        sock = state / "runner.sock"
        args = [client, runner, state, root, phase]
        env = dict(os.environ, HOME=str(root), PATH=f"{root}:/usr/bin:/bin")
        env.pop("AGENT_WORLD_VERIFY_RUNNER", None)
        if phase == "slow":
            return slow_viewer(args, env, sock, root)
        for name in ("A", "B"):
            (root / name).mkdir()
        fake = root / "codex"
        fake.write_text('#!/bin/sh\ntouch "$HOME/launched"\nexit 1\n')
        fake.chmod(0o700)
        lead = dict(id="lead", name="Lead", project=str(root / "A"),
                    provider="codex", model="fixture", messages=[], orchestrator=True)
        path = state / "characters.json"
        with path.open("w") as out:
            if phase == "large":
                history = [dict(text="p" * 24000, **{"from": "You"}),
                           dict(text="a" * 32000, reply=True, **{"from": "Lead"})] * 40
                json.dump(dict(projects=[], characters=[dict(lead, id=f"agent-{n}", messages=history)
                                                         for n in range(31)]), out)
                assert out.tell() > 64 * 1024 * 1024
            else:
                json.dump(dict(projects=[], characters=[lead]), out)
        path.chmod(0o600)
        with subprocess.Popen([runner, state], env=env) as helper:
            try:
                end = time.monotonic() + 8
                while not sock.is_socket():
                    assert helper.poll() is None and time.monotonic() < end, "Runner did not start"
                    time.sleep(.02)
                subprocess.run(args, check=True, env=env, timeout=20)
                if phase == "large":
                    # Commands stay small even if the on-disk roster exceeds the old IPC limit.
                    ack = exchange(sock, dict(op="command", protocol=2, requestID="first",
                                               action=dict(op="limit", limit=4)))
                    assert ack["known"] and ack["result"] == "" and len(packet(ack)) < 1024
                    assert "state" not in ack and "progress" not in ack
                    roster = json.loads(path.read_bytes())
                    assert roster["worker_limit"] == 4 and len(roster["characters"]) == 31
                    assert all(len(c["messages"]) == 80 for c in roster["characters"])
                else:
                    # Old viewers and incomplete upgraded messages fail closed.
                    unguarded = dict(op="send", id="lead", prompt="missing placement")
                    assert exchange(sock, unguarded)["result"]
                    assert exchange(sock, dict(op="command", protocol=2, action=unguarded,
                                               requestID="invalid"))["result"]
                    unguarded.update(project=str(root / "A"), placementRevision=2)
                    assert "destination" in exchange(sock, dict(op="command", protocol=2, action=unguarded,
                                                               requestID="missing-recipient"))["result"]
                    # Repeat the identical request after a lost reply, then query by ID.
                    cmd = dict(protocol=2, op="command", requestID="clone", action=dict(op="duplicate", id="lead"))
                    for request in (cmd, cmd, dict(protocol=2, op="receipt", requestID="clone")):
                        ack = exchange(sock, request)
                        assert ack["known"] and ack["result"] == "" and ack["requestID"] == "clone"
                    assert not exchange(sock, dict(op="receipt", protocol=2, requestID="missing"))["known"]
                    roster = json.loads(path.read_bytes())
                    assert len(roster["characters"]) == 3 and all(not c["messages"] for c in roster["characters"])
                    assert not (root / "launched").exists(), "Stale command reached a provider"
            finally:
                helper.terminate()
                helper.wait(timeout=5)


def slow_viewer(args, env, sock, root):
    """A held snapshot, a delayed lookup and a lost acknowledgement in one run."""
    lead = dict(id="lead", name="Lead", project=str(root / "A"), messages=[])
    commands = []
    with socket.socket(socket.AF_UNIX) as server:
        server.bind(str(sock))
        server.listen()
        server.settimeout(4)
        with subprocess.Popen(args, env=env) as viewer:
            try:
                held = False
                recovered = False
                for n in range(12):
                    conn, _ = server.accept()
                    with conn, conn.makefile("rb") as stream:
                        request = read(stream)
                        reply = dict(protocol=2, result="", version=str(n), referenceInputs=True, routingChecks=True,
                                     liveWorkerReports=True)
                        if request["op"] == "snapshot":
                            if request["history"] == "lead" and not held:
                                held = True
                                (root / "polling").touch()
                                end = time.monotonic() + .85
                                while not (root / "responsive").exists():
                                    assert time.monotonic() < end, "Game thread blocked on the poll"
                                    time.sleep(.01)
                            reply["state"] = dict(characters=[lead], projects=[], worker_limit=0)
                        elif request["op"] == "command":
                            commands.append(request["action"]["op"])
                            if commands[-1] == "limit":
                                missing = request["requestID"]
                                continue  # Deliberately lose the acknowledgement.
                            time.sleep(.15)
                            reply.update(known=True, requestID=request["requestID"], result="thread")
                        else:
                            assert request["op"] == "receipt" and request["requestID"] == missing
                            recovered = True
                            reply.update(known=True, requestID=missing)
                        conn.sendall(packet(reply))
                        if recovered and request["op"] == "snapshot":
                            break
                assert viewer.wait(timeout=4) == 0 and held and recovered
                assert commands == ["linked", "limit"], "A command was automatically replayed"
            finally:
                if viewer.poll() is None:
                    viewer.terminate()


if __name__ == "__main__":
    invoke(*sys.argv[1:])
