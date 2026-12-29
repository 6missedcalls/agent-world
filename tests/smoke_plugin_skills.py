"""Verify plugin discovery and delivery through both installed CLIs.

Pass the inventory test executable and the character workflow test executable.
All marketplace files are disposable local fixtures. The shared reference probe
uses fresh profiles and an unavailable loopback endpoint for each action.
"""
from functools import partial
import json
from pathlib import Path
import shutil
import subprocess
import sys

from smoke_references import probe, records


def write_plugin(profile, name, version, body, skill="aw-check"):
    path = profile / "plugins/cache/aw-local" / name / version
    manifest = path / f".{profile.name}-plugin/plugin.json"
    manifest.parent.mkdir(parents=True)
    manifest.write_text(json.dumps(dict(name=name, version=version, description="Local test fixture")))
    file = path / "skills" / skill / "SKILL.md"
    file.parent.mkdir(parents=True)
    file.write_text(f"---\nname: {skill}\ndescription: Test plugin skills\n---\n{body}\n$ARGUMENTS\n")
    return path


def prepare(inventory, root, project, env):
    codex, claude = root / "codex", root / "claude"
    market = claude / "plugins/marketplaces/aw-local"
    enabled, installed, sources = {}, {}, []
    stamp = "2026-01-01T00:00:00.000Z"
    with (codex / "config.toml").open("a") as config:
        config.write("\n[features]\nplugins = true\n")
        for name, active in (("aw-sample", True), ("aw-disabled", False)):
            key = name + "@aw-local"
            config.write(f'\n[plugins."{key}"]\nenabled = {json.dumps(active)}\n')
            write_plugin(codex, name, "1.0.0", "AW_CODEX_BODY" if active else "DISABLED")
            path = write_plugin(claude, name, "1.0.0", "AW_CLAUDE_BODY" if active else "DISABLED")
            (path / "commands").mkdir()
            (path / "commands/aw-review.md").write_text("Review the files.\n")
            enabled[key] = active
            installed[key] = [dict(scope="user", installPath=str(path), version="1.0.0",
                                   installedAt=stamp, lastUpdated=stamp)]
            # Claude resolves a local marketplace's source folder when loading
            # the plugin, even if a copy already exists in the versioned cache.
            shutil.copytree(path, market / "plugins" / name)
            (path / "commands/aw-review.md").rename(path / "commands/aw-stale-copy.md")
            sources.append(dict(name=name, source=f"./plugins/{name}", version="1.0.0"))

    for profile in (codex, claude):
        write_plugin(profile, "aw-sample", "0.9.0", "STALE", skill="aw-stale")
    (claude / "settings.json").write_text(json.dumps(dict(enabledPlugins=enabled)))
    (claude / "plugins/installed_plugins.json").write_text(json.dumps(dict(version=2, plugins=installed)))
    (market / ".claude-plugin").mkdir()
    (market / ".claude-plugin/marketplace.json").write_text(json.dumps(
        dict(name="aw-local", owner=dict(name="Agent World"), plugins=sources)))
    source = dict(source="directory", path=str(market))
    (claude / "plugins/known_marketplaces.json").write_text(json.dumps({
        "aw-local": dict(source=source, installLocation=str(market), lastUpdated=stamp, autoUpdate=False)}))

    skill = "aw-sample:aw-check"
    for provider in ("codex", "claude"):
        output = subprocess.check_output([inventory, "--list", provider, project], cwd=root, env=env,
                                         timeout=15, text=True)
        actual = sorted(line for line in output.splitlines() if line.startswith("aw-"))
        expected = [skill] if provider == "codex" else [skill, "aw-sample:aw-review"]
        assert actual == expected, f"{provider} plugin suggestions {actual}, expected {expected}"
    assert not any(records(codex / "sessions")), "Codex inventory started a session"
    assert not any(records(claude / "projects")), "Claude inventory started a session"
    return skill, codex / "plugins/cache/aw-local/aw-sample/1.0.0/skills/aw-check/SKILL.md"


if __name__ == "__main__":
    inventory_test, character_test = (Path(name).resolve() for name in sys.argv[1:])
    for action in ("send", "delegate"):
        probe(character_test, action, partial(prepare, inventory_test))
