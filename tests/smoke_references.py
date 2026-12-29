"""Check installed CLI reference expansion through the real Agent World dispatcher.

Only fresh profiles and local fixture data are used. No model server is needed.
Read provider-side evidence before the intentionally unavailable endpoint can
return a reply. This test makes no claim about model behavior or subagent runs.
"""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from test_character_workflows import use_local_endpoint


def records(directory):
    for filename in directory.rglob("*.jsonl"):
        for line in filename.read_bytes().splitlines():
            try:
                yield json.loads(line)
            except (ValueError, UnicodeError):
                continue  # CLI may be partway through appending the final line.


def check_expansion(root, name, skill_path, delegate):
    codex = [event["payload"] for event in records(root / "codex/sessions") if "payload" in event]
    messages = [event for event in codex
                if event.get("type") == "item_completed" and event["item"]["type"] == "UserMessage"]
    assert len(messages) == 2 and messages[0]["turn_id"] == messages[1]["turn_id"], "Missing Codex steer"
    for event, suffix in zip(messages, ("", " again")):
        content = event["item"]["content"]
        assert {"type": "skill", "name": name, "path": str(skill_path)} in content, \
            "Codex did not record the expected skill name and path"
        text = content[0]["text"]
        assert text.endswith(f'${name} Review @source.txt and @"plan doc.txt"' + suffix), "Lost Codex references"
        assert ("Use Codex's native subagents" in text) == delegate, "Wrong Codex team instructions"
    assert any("AW_CODEX_BODY" in block.get("text", "") for message in codex
               if message.get("role") == "user" for block in message["content"]), "Codex skill body missing"

    claude = list(records(root / "claude/projects"))
    queued = [event for event in claude if event.get("type") == "queue-operation" and event["operation"] == "enqueue"]
    assert len(queued) == 2 and queued[0]["sessionId"] == queued[1]["sessionId"], "Missing Claude follow-up"
    # Claude only logs the raw queue content for single-string messages.
    if not delegate:
        assert queued[1]["content"] == f'/{name} Review @source.txt and @"plan doc.txt" again', "Lost Claude references"
    blocks = [block["text"] for event in claude if event.get("type") == "user" and event.get("isMeta")
              for block in event["message"]["content"] if isinstance(block, dict) and block.get("type") == "text"]
    assert any('AW_CLAUDE_BODY\nReview @source.txt and @"plan doc.txt"\n' in text for text in blocks), \
        "Claude skill arguments missing or modified"
    assert any(text.startswith("Use Claude Code's built-in Agent tool") for text in blocks) == delegate, \
        "Wrong Claude team instructions"
    attached = {event["attachment"]["content"]["file"]["content"] for event in claude
                if event.get("type") == "attachment" and event["attachment"].get("type") == "file"}
    assert {"AW_SOURCE_FILE", "AW_QUOTED_FILE"} <= attached, "Missing Claude file attachments"


def project_skills(root, project, env):
    for directory, body in [(".agents", "AW_CODEX_BODY"), (".claude", "AW_CLAUDE_BODY")]:
        skill = project / directory / "skills/aw-check/SKILL.md"
        skill.parent.mkdir(parents=True)
        skill.write_text(f"---\nname: aw-check\ndescription: Test local references\n---\n{body}\n$ARGUMENTS\n")
    return "aw-check", project / ".agents/skills/aw-check/SKILL.md"


def probe(binary, mode, prepare=project_skills):
    with tempfile.TemporaryDirectory(prefix="aw-skills-") as temporary:
        root = Path(temporary).resolve()
        project, state = root / "project with spaces", root / "state"
        for directory in (project, state, root / "codex", root / "claude"):
            directory.mkdir(mode=0o700)
        env = dict(PATH=os.environ["PATH"], HOME=str(root), CODEX_HOME=str(root / "codex"),
                   CLAUDE_CONFIG_DIR=str(root / "claude"), DISABLE_AUTOUPDATER="1", DISABLE_TELEMETRY="1",
                   DISABLE_ERROR_REPORTING="1", CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC="1")
        offline = "http://127.0.0.1:1"
        env.update(HTTP_PROXY=offline, HTTPS_PROXY=offline, ALL_PROXY=offline, NO_PROXY="localhost,127.0.0.1")
        use_local_endpoint(root, offline, env)
        with (root / "codex/config.toml").open("a") as config:
            config.write(f'\n[projects.{json.dumps(str(project))}]\ntrust_level = "trusted"\n')
        (project / "source.txt").write_text("AW_SOURCE_FILE")
        (project / "plan doc.txt").write_text("AW_QUOTED_FILE")
        name, path = prepare(root, project, env)
        with subprocess.Popen([binary, "--probe-references", state, project, mode, name], env=env, cwd=root) as child:
            try:
                deadline = time.monotonic() + 16
                while True:
                    try:
                        check_expansion(root, name, path, mode == "delegate")
                        break
                    except AssertionError:
                        if time.monotonic() >= deadline or child.poll() is not None:
                            raise
                        time.sleep(.1)
            finally:
                (state / "stop").touch()
                assert child.wait(timeout=8) == 0
        print(f"{mode}: both CLIs expanded {name} and accepted follow-ups. "
              "Codex retained paths and Claude attached both files.")


if __name__ == "__main__":
    for action in ("send", "delegate"):
        probe(Path(sys.argv[1]).resolve(), action)
