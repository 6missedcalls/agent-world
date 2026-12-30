"""Translate a Hermes shell hook into a metadata-only Agent World event."""

import hashlib
import json
import os
import re
import subprocess
import sys


EVENTS = {
    "on_session_open": "session_start",
    "on_session_start": "session_start",
    "pre_llm_call": "turn_start",
    "on_session_end": "turn_stop",
    "on_session_finalize": "session_end",
    "on_session_reset": "session_end",
    "subagent_start": "subagent_start",
    "subagent_stop": "subagent_stop",
}


def identifier(*parts):
    if not all(isinstance(part, str) and part.strip() and len(part) <= 4096 for part in parts):
        raise ValueError("Missing identity")
    return hashlib.sha256(json.dumps(parts).encode()).hexdigest()


def translate(row, project=None):
    if not isinstance(row, dict):
        return
    event = row.get("hook_event_name")
    kind = EVENTS.get(event)
    extra = row.get("extra", {})
    if not kind or not isinstance(extra, dict):
        return
    # The parent reports direct children. The child's own turn callbacks
    # must not turn it into a second main character.
    if extra.get("platform") == "subagent" or extra.get("parent_subagent_id"):
        return
    cwd = project if project is not None else row.get("cwd")
    if not isinstance(cwd, str) or not os.path.isabs(cwd) or len(cwd.encode()) > 4096:
        return
    session = row.get("session_id")
    if event == "on_session_reset":
        # The gateway's top-level ID is already the replacement.
        session = extra.get("old_session_id") or (None if extra.get("new_session_id") else session)
    if event == "on_session_end":
        if extra.get("interrupted") is True:
            kind = "turn_interrupted"
        elif extra.get("failed") is True or extra.get("completed") is False:
            kind = "turn_failed"
    result = {"hook_event_name": kind, "cwd": cwd,
              "session_id": identifier(row.get("profile", "default"), session)}
    if event in ("subagent_start", "subagent_stop"):
        # Hermes 1.1.2 supplies child_subagent_id only on launch. A child
        # without the shared session ID cannot be matched on return.
        result["agent_id"] = identifier(extra.get("child_session_id"))
    model = extra.get("model")
    if isinstance(model, str):
        model = model.rsplit("/", 1)[-1]
        if re.fullmatch(r"[a-zA-Z0-9_.-]{1,128}", model):
            result["model"] = model
    return result


def main(args):
    if len(args) not in (2, 3) or not all(os.path.isabs(arg) for arg in args):
        return
    # Hermes can include the entire conversation. Drop oversized payloads.
    limit = 8 * 1024 * 1024
    data = sys.stdin.buffer.read(limit + 1)
    if len(data) > limit:
        return
    payload = translate(json.loads(data), *args[2:])
    if payload:
        subprocess.run([args[0], "hook", "hermes", "--state-dir", args[1]],
                       input=json.dumps(payload).encode(), timeout=1.5,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except (OSError, ValueError, TypeError, RecursionError, subprocess.SubprocessError):
        # No output and no directive, even if the local relay is unavailable.
        pass
