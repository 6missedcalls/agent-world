"""Xvfb test of the installed game, with no provider credentials, audio or downloads."""
import json
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile
import time


def wait_for(probe, seconds=15):
    until = time.monotonic() + seconds
    while time.monotonic() < until:
        value = probe()
        if value:
            return value
        time.sleep(.1)
    raise AssertionError("Window or provider did not reach the expected state")


def xdo(*args):
    return subprocess.run(["xdotool", *args], capture_output=True, text=True, timeout=5).stdout.strip()


def smoke(binary):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        project = root / "offline project"
        project.mkdir()
        skill = project / ".agents/skills/check/SKILL.md"
        skill.parent.mkdir(parents=True)
        skill.write_text("---\nname: check\ndescription: Test the picker\n---\nRead the project file.\n")
        (project / "source plan.md").write_text("Local preview only\n")
        state = root / "state"
        state.mkdir(mode=0o700)
        marker = project / "submitted"
        roster = state / "characters.json"
        roster.write_text(json.dumps({"projects": [], "characters": [{
            "id": "pip", "name": "Pip", "provider": "codex", "model": "fixture",
            "project": str(project), "messages": []}]}))
        provider = root / "codex"
        provider.write_text("#!/bin/sh\nexec " + shlex.join([sys.executable, str(Path(__file__).resolve()), "--fake"]) + "\n")
        provider.chmod(0o700)
        env = dict(os.environ, HOME=tmp, CODEX_HOME=str(root / ".codex"), AW_PLUGIN_PROJECT=str(project),
                   PATH=tmp + ":/usr/bin:/bin", SDL_AUDIODRIVER="dummy",
                   AGENT_WORLD_WHISPER_MODEL=str(root / "intentionally-missing.bin"))
        with subprocess.Popen([binary, "--state-dir", state], cwd=tmp, env=env) as game:
            try:
                window = wait_for(lambda: xdo("search", "--onlyvisible", "--pid", str(game.pid),
                                              "--name", "^Agent World$")).splitlines()[0]
                xdo("windowfocus", "--sync", window)
                # The sole character's portrait in the centered bottom party bar.
                time.sleep(1.5)
                xdo("mousemove", "--window", window, "496", "726")
                xdo("keydown", "ctrl")
                time.sleep(.15)
                xdo("keydown", "d")
                time.sleep(.2)
                xdo("keyup", "d", "keyup", "ctrl")
                time.sleep(1)  # The missing model must return the composer to typing.
                # Exercise both completion keys through the installed window.
                # Only the final Return, after the menu closes, may submit.
                for prefix, key in (("$chec", "Tab"), ("$aw-tools:ch", "Tab"), ("@sour", "Return")):
                    xdo("type", "--delay", "105", prefix)
                    time.sleep(.5)
                    xdo("keydown", key)
                    time.sleep(.15)
                    xdo("keyup", key)
                    time.sleep(.2)
                    assert not marker.exists(), "Picking a reference sent a prompt"
                xdo("type", "--delay", "105", "check")
                time.sleep(.4)
                assert not marker.exists(), "Model failure or editing sent a prompt"
                xdo("keydown", "Return")
                time.sleep(.2)
                xdo("keyup", "Return")
                # The first send must stop at project trust, even on a second
                # Return. Escape preserves the draft without starting work.
                time.sleep(.4)
                xdo("key", "Return")
                time.sleep(.3)
                assert not marker.exists() and not json.loads(roster.read_text())["characters"][0]["messages"]
                xdo("key", "Escape")
                time.sleep(.4)
                xdo("keydown", "Return")
                time.sleep(.15)
                xdo("keyup", "Return")
                time.sleep(.5)
                assert not marker.exists()
                geometry = dict(line.split("=", 1) for line in
                                xdo("getwindowgeometry", "--shell", window).splitlines())
                xdo("mousemove", "--window", window, str(int(geometry["WIDTH"]) // 2 + 160),
                    str(int(geometry["HEIGHT"]) // 2 + 139))
                xdo("mousedown", "1")
                time.sleep(.15)
                xdo("mouseup", "1")
                wait_for(lambda: json.loads(roster.read_text())["characters"][0]["messages"][-1:]==[
                    {"from": "Pip", "text": "received", "reply": True}])
                assert marker.read_text() == '$check $aw-tools:check @"source plan.md" check', \
                    "Unexpected or duplicate provider call"
                assert game.poll() is None
            finally:
                if game.poll() is None:
                    game.terminate()
                    game.wait(timeout=5)


if __name__ == "__main__":
    if sys.argv[1] == "--fake":
        if Path.cwd() != Path(os.environ["AW_PLUGIN_PROJECT"]):
            from test_plugin_skills import codex_inventory
            codex_inventory()
            sys.exit(0)
        import provider_fixture as peer
        from test_character_workflows import reference_turn
        _, prompt, session = peer.start(reference_turn)
        with Path("submitted").open("a") as marker:
            marker.write(prompt)
        peer.finish(session, "received")
    else:
        smoke(Path(sys.argv[1]).resolve())
