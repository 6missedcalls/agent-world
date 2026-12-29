"""Run the real viewer client against a busy, pre-live-input runner."""
import json
import os
from pathlib import Path
import plistlib
import socket
import struct
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "script"))
from verify_desktop import verify
from test_runner_protocol import packet, read


def test(client, runner):
    with tempfile.TemporaryDirectory(dir="/tmp") as tmp, socket.socket(socket.AF_UNIX) as server:
        root = Path(tmp).resolve()
        server.bind(str(root / "runner.sock"))
        server.listen()
        server.settimeout(5)
        lead = dict(name="Lead", id="lead", provider="codex", project=str(root), session="thread",
                    model="test", running=False, queued=True, messages=[])
        sends = 0
        env = dict(os.environ, AGENT_WORLD_VERIFY_RUNNER="1")
        with subprocess.Popen([client, runner, root, root, "upgrade"], stdout=subprocess.PIPE, env=env) as viewer:
            try:
                for n in range(35):
                    conn, _ = server.accept()
                    with conn, conn.makefile("rb") as stream:
                        body = json.loads(stream.read(struct.unpack("!I", stream.read(4))[0]))
                        if n == 0:
                            assert body["op"] == "snapshot" and body["verifyReferenceViewer"]
                        response = dict(result="", version=str(n), state=dict(projects=[], characters=[lead]))
                        assert body["op"] != "send", "Sent unchecked work to a legacy runner"
                        if (root / "accepted").exists():
                            lead["queued"] = False
                            response.update(protocol=2, liveWorkerReports=True, referenceInputs=True, routingChecks=True)
                        if body["op"] == "reviewed":
                            assert not lead["queued"] and "protocol" in response
                            action = body["action"]
                            assert action["op"] == "send" and action["prompt"] == "Keep the first phrase"
                            assert action["project"] == str(root) and action["placementRevision"] == 0
                            assert action["expectedRecipient"] == ""
                            sends += 1
                            lead["messages"].append({"from": "You", "text": action["prompt"]})
                            response = dict(protocol=2, requestID=body["requestID"], known=True, result="")
                        data = json.dumps(response).encode()
                        conn.sendall(struct.pack("!I", len(data)) + data)
                        if lead["messages"] and body["op"] == "snapshot":
                            break
                assert viewer.wait(timeout=5) == 0 and sends == 1
                assert b"AgentWorldConnected " not in viewer.stdout.read(), "Verified an old runner"
                assert not list(root.glob("followup-*"))
                print("Only the upgraded runner received the saved follow-up, exactly once.")
            finally:
                if viewer.poll() is None:
                    viewer.terminate()


def recover_followup(client, runner, mode):
    """A second window must recover the same text without sending it a second time."""
    with tempfile.TemporaryDirectory(dir="/tmp") as tmp, socket.socket(socket.AF_UNIX) as server:
        root = Path(tmp).resolve()
        server.bind(str(root / "runner.sock"))
        server.listen()
        server.settimeout(.2)
        lead = dict(name="Lead", id="lead", provider="codex", project=str(root), session="thread",
                    model="test", messages=[])
        action = dict(op="send", id="lead", project=str(root), session="thread", placementRevision=0,
                      prompt="Keep my text", delegate=False, roster=False)
        if mode != "unreviewed":
            action["expectedRecipient"] = ""
        record = root / "followup-1.plist"
        record.write_bytes(plistlib.dumps(action))
        record.chmod(0o600)
        requests, receipts = [], []
        for _ in range(2):
            with subprocess.Popen([client, runner, root, root, mode], env=dict(os.environ, HOME=tmp)) as viewer:
                try:
                    deadline = time.monotonic() + 5
                    while viewer.poll() is None:
                        assert time.monotonic() < deadline, "Recovery notice missing"
                        try:
                            conn, _ = server.accept()
                        except socket.timeout:
                            continue
                        with conn, conn.makefile("rb") as stream:
                            body = read(stream)
                            if body["op"] == "reviewed":
                                requests.append(body["requestID"])
                                assert len(requests) == 1 and body["action"] == action
                                continue  # Lose the first acknowledgement, then reconcile by ID.
                            if body["op"] == "receipt":
                                receipts.append(body["requestID"])
                                reply = dict(protocol=2, requestID=body["requestID"], known=mode == "rejected",
                                             result="Could not save the character roster.")
                            else:
                                assert body["op"] == "snapshot"
                                messages = [{"from": "You", "text": "Original conversation"}] if body["history"] else []
                                reply = dict(protocol=2, result="", version="fixed", liveWorkerReports=True,
                                             referenceInputs=True, routingChecks=True,
                                             state=dict(projects=[], characters=[dict(lead, revision=1, messages=messages)],
                                                        worker_limit=0))
                            conn.sendall(packet(reply))
                    assert viewer.returncode == 0
                finally:
                    if viewer.poll() is None:
                        viewer.terminate()
        assert requests == receipts and len(requests) == (0 if mode == "unreviewed" else 1)
        suffix = ".sending" if mode == "unconfirmed" else ".draft"
        assert not record.exists() and Path(str(record) + suffix).is_file()


def reference_upgrade(client, runner):
    """Keep a live-report runner until both running and queued work are finished."""
    with tempfile.TemporaryDirectory(prefix="aw-up-", dir="/tmp") as tmp:
        root = Path(tmp).resolve()
        sock, receipt = root / "runner.sock", root / "viewer.log"
        lead = dict(name="Lead", id="lead", provider="codex", project=str(root), session="resumed",
                    model="test", messages=[])
        roster = root / "characters.json"
        roster.write_text(json.dumps(dict(projects=[], characters=[lead], worker_limit=0)))
        roster.chmod(0o600)
        env = dict(os.environ, AGENT_WORLD_VERIFY_RUNNER="1", HOME=str(root))
        with socket.socket(socket.AF_UNIX) as server, receipt.open("wb") as output:
            server.bind(str(sock))
            server.listen()
            server.settimeout(3)
            with subprocess.Popen([client, runner, root, root, "references"], env=env, stdout=output) as viewer:
                try:
                    # If either busy state were treated as idle, the next snapshot
                    # would miss the three-second deadline.
                    for n, (running, queued) in enumerate([(True, False), (False, True), (False, False)]):
                        conn, _ = server.accept()
                        with conn, conn.makefile("rb") as stream:
                            body = json.loads(stream.read(struct.unpack("!I", stream.read(4))[0]))
                            assert body["op"] == "snapshot" and body["verifyReferenceViewer"]
                            active = dict(lead, session="busy", running=running, queued=queued)
                            reply = dict(result="", version=str(n), liveWorkerReports=True,
                                         state=dict(projects=[], characters=[active], worker_limit=0))
                            data = json.dumps(reply).encode()
                            conn.sendall(struct.pack("!I", len(data)) + data)
                    # The old helper can now finish its six-second idle lease.
                    server.settimeout(6)
                    try:
                        conn, _ = server.accept()
                    except socket.timeout:
                        pass
                    else:
                        conn.close()
                        raise AssertionError("Viewer kept the idle pre-reference runner alive")
                    server.close()
                    assert b"AgentWorldConnected " not in receipt.read_bytes()
                    verify(receipt, client, runner, viewer_pid=viewer.pid, timeout=8)
                    (root / "verified").touch()
                    assert viewer.wait(timeout=5) == 0
                finally:
                    if viewer.poll() is None:
                        viewer.terminate()
        deadline = time.monotonic() + 10
        while sock.exists() and time.monotonic() < deadline:
            time.sleep(0.1)
        assert not sock.exists(), "Replacement runner did not retire"
        print("Held the busy runner, then verified the bundled reference-capable replacement.")


if __name__ == "__main__":
    if sys.argv[3:] == ["references"]:
        reference_upgrade(*sys.argv[1:3])
    else:
        test(*sys.argv[1:])
        for mode in ("rejected", "unconfirmed", "unreviewed"):
            recover_followup(*sys.argv[1:], mode)
