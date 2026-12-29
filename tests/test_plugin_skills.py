"""Offline inventory checks for both the native and portable platform adapters."""
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile

import provider_fixture as peer


def codex_inventory():
    """A strict read-only app-server. Also used by the installed Linux picker test."""
    project = Path(os.environ["AW_PLUGIN_PROJECT"])
    assert Path.cwd() != project
    peer.receive("initialize")
    peer.emit(id=1, result={"userAgent": "fixture"})
    peer.receive("initialized")
    request = json.loads(sys.stdin.readline())
    assert request["method"] == "skills/list"
    assert request["params"]["cwds"] == [str(project)]
    item = dict(name="aw-tools:check", enabled=True, scope="user", pluginId="aw-tools@fixture",
                path=str(project.parent / "installed plugins/aw-tools/skills/check/SKILL.md"),
                description="Review items.\nDo not edit them.")
    peer.emit(id=request["id"], result={"data": [
        dict(cwd=str(project.parent), skills=[dict(item, name="other:check")]),
        dict(cwd=str(project), skills=[
            item, item, dict(item, name="aw-tools:disabled", enabled=False),
            dict(item, name="aw-tools:nonboolean", enabled=1),
            dict(item, name="aw-tools:no-owner", pluginId=""),
            dict(item, name="aw-tools:no-path", path="relative/SKILL.md"),
            dict(item, name="aw-tools:bad-path", path=str(project / "README.md")),
            dict(item, name="aw-tools:bad\nname"), dict(item, name="aw-tools:one two"),
            dict(item, name="aw-tools:bad-path", path=item["path"]+"\0other"),
        ]),
    ]})
    assert not sys.stdin.read(), "Listing plugins attempted another request"


def write(file, data):
    file.parent.mkdir(parents=True, exist_ok=True)
    file.write_text(data if isinstance(data, str) else json.dumps(data), encoding="utf-8")


def exercise(binary, root):
    config = root / "profile"
    project = root / "workspace folder"
    project.mkdir()
    tools = root / "bin"
    tools.mkdir()
    env = dict(os.environ, HOME=str(root), USERPROFILE=str(root), CLAUDE_CONFIG_DIR=str(config),
               CODEX_HOME=str(root / "codex"), AW_PLUGIN_PROJECT=str(project),
               PATH=str(tools)+os.pathsep+os.environ["PATH"])
    if os.name == "nt":
        env.update(AW_FIXTURE_SCRIPT=str(Path(__file__).resolve()), AW_FIXTURE_PYTHON=sys.executable,
                   PYTHONUTF8="1", LOCALAPPDATA=str(root))
        shutil.copyfile(sys.argv[2], tools / "codex.exe")
    else:
        args = [sys.executable, str(Path(__file__).resolve()), "--fixture", "codex"]
        write(tools / "codex", f'#!/bin/sh\nexec {shlex.join(args)} "$@"\n')
        (tools / "codex").chmod(0o700)

    def check(provider, expected):
        actual = subprocess.check_output([binary, "--list", provider, project], env=env,
                                         text=True, cwd=root, timeout=10).splitlines()
        assert actual == sorted(expected), (provider, actual, expected)

    check("codex", ["aw-tools:check"])
    check("claude", [])
    plugins = config / "plugins"
    cache = plugins / "cache/sample/tools"
    current = cache / "1.2"
    other = cache / "1.3"
    manifest = current / ".claude-plugin/plugin.json"
    write(manifest, dict(name="work", skills=["./extra", "../outside", str(root)]))
    write(current / "skills/inspect/SKILL.md", "---\nname: review\n---\nCheck files.")
    write(current / "skills/hide/SKILL.md", "---\nuser-invocable: false # internal\n---\nHidden.")
    write(current / "extra/tool.check/SKILL.md", "---\nname: Check tool\n---\nOnly a display label.")
    write(current / "commands/group/check.md", "---\nname: lint\n---\nRun checks.")
    write(current / "commands/.hidden.md", "Hidden.")
    write(current / "commands/off.md", "---\nuser-invocable: false\n---\nDisabled.")
    write(other / "skills/skip/SKILL.md", "A newer cache directory is not necessarily active.")
    write(cache / "outside/escape/SKILL.md", "Outside the plugin.")
    if os.name != "nt":
        (current / "skills/linked").symlink_to(cache / "outside/escape", target_is_directory=True)
        (current / "commands/linked.md").symlink_to(cache / "outside/escape/SKILL.md")

    registry = plugins / "installed_plugins.json"
    key = "tools@sample"
    user = dict(scope="user", installPath=str(current), version="1.2")
    scoped = dict(scope="project", projectPath=str(root), installPath=str(other), version="1.3")
    write(registry, dict(version=2, plugins={key: [user, scoped]}))
    write(config / "settings.json", dict(enabledPlugins={key: True}))
    check("claude", [])  # Unregistered marketplace.
    market = plugins / "marketplaces/sample"
    write(plugins / "known_marketplaces.json", dict(sample=dict(
        source=dict(source="github", repo="sample/marketplace"), installLocation=str(market))))
    write(market / ".claude-plugin/marketplace.json", dict(name="sample", plugins=[
        dict(name="tools", source="./plugins/tools")]))
    expected = ["work:review", "work:group:lint", "work:tool.check"]
    check("claude", expected)
    write(project / ".claude/settings.json", dict(enabledPlugins={key: False}))
    check("claude", [])
    local = project / ".claude/settings.local.json"
    write(local, dict(enabledPlugins={key: True}))
    check("claude", expected)
    write(current / "other/notes.md", "From a file.")
    write(manifest, dict(name="work", commands={
        "source": dict(source="./other/notes.md"),
        "inline": dict(content="---\nname: summon\n---\nInline command."),
        "private": dict(content="---\nuser-invocable: false\n---\nHidden."),
        "escape": dict(source="../outside/escape/SKILL.md"),
    }))
    check("claude", ["work:review", "work:source", "work:summon"])
    scoped["projectPath"] = str(project)
    write(registry, dict(version=2, plugins={key: [user, scoped]}))
    check("claude", ["tools:skip"])
    write(plugins / "blocklist.json", dict(plugins=[dict(plugin=key)]))
    check("claude", [])
    write(plugins / "blocklist.json", dict(plugins=[]))
    write(local, '{"enabledPlugins":')
    check("claude", [])
    write(local, dict(enabledPlugins={key: False}))
    check("claude", [])
    print("Read-only, project-scoped plugin skills, commands and exclusions passed")


if __name__ == "__main__":
    if sys.argv[1] == "--fixture":
        codex_inventory()
    else:
        with tempfile.TemporaryDirectory() as temp:
            exercise(Path(sys.argv[1]).resolve(), Path(temp).resolve())
