"""Exercise the desktop connection service and the real relay under private test homes."""

from contextlib import closing
import json
import os
from pathlib import Path
import shlex
import shutil
import sqlite3
import subprocess
import sys
import tempfile
import unittest


WINDOWS = os.name == "nt"
EXT = ".exe" if WINDOWS else ""


class Setup(unittest.TestCase):
    def setUp(self):
        area = tempfile.TemporaryDirectory()
        self.addCleanup(area.cleanup)
        root = Path(area.name).resolve()
        self.home = root / "O'Brien & O’Neil Café"
        self.home.mkdir()
        self.bin = root / "Test Tools"
        self.bin.mkdir()
        self.driver = self.bin / ("setup-test" + EXT)
        self.bundle = self.bin / ("agent-world" + EXT)
        for dest in (self.driver, self.bin / ("codex" + EXT), self.bin / ("claude" + EXT)):
            shutil.copy2(DRIVER, dest)
        shutil.copy2(RELAY, self.bundle)
        # A Windows shared-library build needs the same DLLs next to the fixtures.
        if WINDOWS:
            for dll in DRIVER.parent.glob("*.dll"):
                shutil.copy2(dll, self.bin)
        self.codex = self.home / "Codex config" / "hooks.json"
        self.claude = self.home / "Claude config" / "settings.json"
        if WINDOWS:
            self.state = self.home / "Local" / "Agent World"
        elif sys.platform == "darwin":
            self.state = self.home / "Library/Application Support/Agent World"
        else:
            self.state = self.home / "data" / "agent-world"
        self.runtime = self.state / self.bundle.name
        self.env = dict(os.environ, HOME=str(self.home), USERPROFILE=str(self.home),
                        PATH=str(self.bin) + os.pathsep + os.environ["PATH"],
                        LOCALAPPDATA=str(self.home / "Local"), XDG_STATE_HOME=str(self.home / "data"),
                        CODEX_HOME=str(self.codex.parent), CLAUDE_CONFIG_DIR=str(self.claude.parent))
        for key in ("AW_CODEX", "AW_CLAUDE", "AW_FEATURES", "AW_PROFILE_MATCH", "AW_CLAUDE_PROFILE"):
            self.env.pop(key, None)

    def call(self, *args, stdin="", **env):
        return subprocess.run(args, env={**self.env, **env}, cwd=self.home, timeout=35,
                              input=stdin, capture_output=True, check=True, encoding="utf-8").stdout

    def report(self, action, which="both", **env):
        text = self.call(self.driver, action, which, **env)
        self.assertNotIn("private-data", text)
        self.assertEqual([line.split()[0] for line in text.splitlines()], ["codex", "claude"])
        self.last_report = text
        return [line.split()[1] for line in text.splitlines()]  # available, connected, partial, failed

    def assertStatus(self, action, expected, which="both", **env):
        got = self.report(action, which, **env)
        self.assertEqual(got, expected.split(), self.last_report)

    def deliver(self, profile, event, cwd=None):
        hook = json.loads(profile.read_text(encoding="utf-8"))["hooks"][event][-1]["hooks"][0]
        self.assertEqual(hook["timeout"], 1)
        if WINDOWS:
            if profile == self.claude:
                self.assertEqual(hook["shell"], "powershell")
            shell = Path(os.environ["SystemRoot"]) / "System32/WindowsPowerShell/v1.0/powershell.exe"
            args = [shell, "-NoProfile", "-NonInteractive", "-Command"]
        else:
            args = ["/bin/sh", "-c"]
        data = dict(hook_event_name=event, session_id="session", cwd=str(cwd or self.home / "project"),
                    prompt="private-data", tool_input={"content": "private-data"})
        self.assertEqual(self.call(*args, hook["command"], stdin=json.dumps(data)),
                         "{}\n" if profile == self.codex and event == "Stop" else "")

    def receipts(self):
        return list(map(int, self.call(self.driver, "receipts").split()))

    def test_no_writes_without_consent_or_supported_tools(self):
        # Docker Desktop's amd64 translator creates ~/.cache/rosetta even
        # for /bin/true. Establish the runtime baseline before inspecting.
        if sys.platform == "linux":
            self.call("/bin/true")
        before = set(self.home.rglob("*"))
        self.call(self.driver, "sample")
        self.assertStatus("inspect", "1000 1000")
        self.assertStatus("custom", "0001 0001")
        self.assertStatus("connect", "0001 0001", AW_CODEX="codex-cli 0.168.0", AW_CLAUDE="2.1.325")
        self.assertStatus("connect", "0001 0001", AW_CODEX="0.170.0-beta", AW_CLAUDE="private-data")
        self.assertStatus("connect", "0001 1000", "codex", AW_FEATURES="hooks stable false")
        self.assertStatus("connect", "0001 1000", "codex", AW_FEATURES="other stable true")
        self.assertStatus("inspect", "0001 1000", CODEX_HOME="relative")
        self.assertEqual(set(self.home.rglob("*")), before)

    def test_native_home_without_environment(self):
        # Resolve paths only. Never install hooks or inspect the real profile.
        keys = ("HOME", "USERPROFILE", "LOCALAPPDATA", "XDG_STATE_HOME")
        for value in ("", None):
            with self.subTest(value=value):
                env = self.env.copy()
                for key in keys:
                    if value is None:
                        env.pop(key, None)
                    else:
                        env[key] = value
                subprocess.run([self.driver, "home"], cwd=self.home, env=env, timeout=35, check=True)

    def test_gui_search(self):
        clean = {k: "" for k in ("PATH", "NVM_BIN", "NVM_DIR", "VOLTA_HOME", "BUN_INSTALL", "SCOOP",
                                 "NVM_SYMLINK", "PNPM_HOME", "MISE_DATA_DIR", "NPM_CONFIG_PREFIX", "XDG_DATA_HOME")}
        clean["APPDATA"] = str(self.home / "Roaming")
        clean["PATH"] = os.pathsep.join([".", "", "relative"])
        folders = (["Roaming/npm", "Local/Microsoft/WinGet/Links", "scoop/shims", "Local/Volta/bin",
                    "Local/Programs/nodejs"] if WINDOWS else
                   [".npm-global/bin", ".volta/bin", ".bun/bin", ".local/share/pnpm", ".local/share/mise/shims",
                    ".nvm/versions/node/v22.14.0/bin", ".local/share/mise/installs/node/20.9.1/bin"])
        fixture = "aw-location-fixture" + EXT
        shutil.copy2(DRIVER,self.home / fixture)
        self.call(self.driver, "discover", "", **clean)
        for folder in folders:
            path = self.home / folder / fixture
            path.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(DRIVER, path)
            self.call(self.driver, "discover", path, **clean)
            path.unlink()
        if not WINDOWS:
            old = self.home / ".nvm/versions/node/v9.0.0/bin" / fixture
            old.parent.mkdir(parents=True)
            new = self.home / ".nvm/versions/node/v22.14.0/bin" / fixture
            for candidate in (old,new):
                shutil.copy2(DRIVER, candidate)
            self.call(self.driver, "discover", new, **clean)
            new.chmod(0o600)
            self.call(self.driver, "discover", old, **clean)
        path = self.bin / fixture
        shutil.copy2(DRIVER,path)
        clean["PATH"] = str(self.bin)
        self.call(self.driver,"discover",path,**clean)
        if WINDOWS:
            # Resolve package entry points without executing a shell shim or
            # relying on a system Node installation.
            clean["PATH"] = ".;relative"
            npm = self.home / "Roaming/npm"
            node = self.home / "Local/Programs/nodejs/node.exe"
            node.touch()
            for name, script in (("codex", "@openai/codex/bin/codex.js"),
                                 ("claude", "@anthropic-ai/claude-code/cli.js")):
                (npm / (name + ".cmd")).touch()
                entry = npm / "node_modules" / script
                entry.parent.mkdir(parents=True)
                entry.touch()
                self.call(self.driver,"npm",name,node,entry,**clean)
                native = npm / (name + ".exe")
                native.touch()
                self.call(self.driver,"npm",name,native,"",**clean)

    def test_custom_profile_and_executable(self):
        standard = self.home / ".codex"
        standard.mkdir()
        original = b'{"keep": true}'
        (standard / "hooks.json").write_bytes(original)
        self.codex.parent.mkdir()
        # The environment override and an existing standard profile require a choice.
        self.assertStatus("connect","1001 1000","codex")
        self.assertStatus("disconnect","1001 1000","codex")
        self.assertFalse(self.codex.exists())
        exe = self.bin / ("codex"+EXT)
        def choose(action, binary, profile):
            output = self.call(self.driver, action, "codex", binary, profile,
                               AW_PROFILE_MATCH=str(self.codex.parent))
            self.assertNotIn("private-data", output)
            return output.split()[1]
        for binary in ("codex", self.driver, self.bin / "codex.cmd"):
            self.assertEqual(choose("inspect",binary,self.codex.parent),"0000")
        self.assertEqual(choose("connect",exe,"relative"),"0001")
        self.assertEqual(choose("inspect",exe,self.codex.parent),"1000")
        self.assertFalse(self.codex.exists())
        self.assertEqual(choose("connect",exe,self.codex),"1100")
        self.assertTrue(self.codex.exists())
        self.assertFalse(self.claude.exists())
        self.assertEqual(self.receipts(),[0,0])
        self.assertStatus("inspect","1100 1000", CODEX_HOME="")
        self.assertStatus("disconnect","1000 1000","codex", CODEX_HOME="")
        self.assertEqual((standard / "hooks.json").read_bytes(),original)

    def test_manual_claude_profile(self):
        # A GUI session might have inherited a different CLAUDE_CONFIG_DIR.
        manual = self.home / "Other Claude"
        manual.mkdir()
        config = manual / "settings.json"
        binary = self.bin / ("claude"+EXT)
        for action, expected in (("inspect","1000"), ("connect","1100")):
            result = self.call(self.driver, action, "claude", binary, config,
                               AW_CLAUDE_PROFILE=str(manual))
            self.assertEqual(result.splitlines()[1].split()[1], expected)
            self.assertEqual(config.exists(),action=="connect")
        self.assertFalse(self.codex.exists() or self.claude.exists())
        self.assertStatus("inspect","1000 1100",CLAUDE_CONFIG_DIR="",AW_CLAUDE_PROFILE=str(manual))
        self.assertStatus("disconnect","1000 1000","claude",CLAUDE_CONFIG_DIR="")
        self.assertFalse(self.codex.exists() or self.claude.exists())

    def test_hermes_gateway_project(self):
        self.call(self.bundle, "init")
        project = self.home / "Moon Garden"
        project.mkdir()
        adapter = Path(__file__).resolve().parents[1] / "integrations/hermes/observe.py"

        def command(folder):
            line = self.call(self.driver, "hermes-command", adapter, folder)
            # Hermes passes parsed arguments directly to the interpreter.
            args = shlex.split(line, posix=not WINDOWS)
            if WINDOWS:
                args = [arg.strip('"') for arg in args]
            self.assertEqual(args[0], "python" if WINDOWS else "python3")
            return [sys.executable, *args[1:]]

        with self.assertRaises(subprocess.CalledProcessError):
            command("relative")
        # The Gateway can publish its own cwd for both a lead and a worker.
        event = dict(hook_event_name="pre_llm_call", session_id="one", cwd=str(self.home))
        self.call(*command(""), stdin=json.dumps(event))
        self.assertEqual(self.call(self.driver, "targets").split()[2], "home")
        pinned = command(str(project) + os.sep)
        self.call(*pinned, stdin=json.dumps(event))
        event.update(hook_event_name="subagent_start", extra={"child_session_id":"child"})
        self.call(*pinned, stdin=json.dumps(event))
        rows = json.loads(self.call(self.bundle, "snapshot"))["agents"]
        self.assertEqual(len(rows), 2)
        self.assertEqual({r["project"] for r in rows}, {str(project)})
        self.assertEqual(self.call(self.driver, "targets").split()[2], "eligible")

    def test_observer_only_receipts_and_managed_install(self):
        # A player can start with just the two observers. Neither managed
        # registration nor a Codex/Claude receipt should be needed for Watch.
        self.call(self.bundle, "init")
        project = self.home / "Harbor"
        project.mkdir()
        for provider, cwd in (("hermes",project), ("openclaw",self.home)):
            data = dict(hook_event_name="turn_start", session_id="same-id", cwd=str(cwd))
            self.call(self.bundle, "hook", provider, "--state-dir", self.state, stdin=json.dumps(data))
        self.assertEqual(self.call(self.driver,"targets").split(),["unknown","unknown","eligible","home"])
        self.assertEqual(self.receipts(),[0,0])
        self.assertFalse(self.codex.exists() or self.claude.exists())
        self.assertStatus("connect","1100 1100")
        self.deliver(self.codex,"SessionStart",self.home)
        self.deliver(self.claude,"SessionStart",project)
        self.assertEqual(self.call(self.driver,"targets").split(),["home","eligible","eligible","home"])
        self.assertStatus("disconnect","1000 1000")
        self.assertEqual(self.call(self.driver,"targets").split(),["home","eligible","eligible","home"])

    @unittest.skipUnless(sys.platform == "darwin", "macOS folder privacy")
    def test_unrelated_project_does_not_probe_documents(self):
        self.assertStatus("connect", "1100 1100")
        project = self.home / "Projects" / "Cafe"
        project.mkdir(parents=True)
        documents = self.home / "Documents"
        (documents / "Codex").mkdir(parents=True)
        self.deliver(self.codex, "SessionStart", project)
        # Limit only this fixture's viewer process. A denied stat normally
        # falls back silently, so fail the child on even a metadata probe.
        folder = json.dumps(str(documents), ensure_ascii=False)
        profile = (f'(version 1)(allow default)(deny file-read* (subpath {folder}) '
                   '(with send-signal SIGKILL))')
        self.assertEqual(self.call("/usr/bin/sandbox-exec", "-p", profile,
                                   self.driver, "targets").split(),
                         ["eligible", "unknown", "unknown", "unknown"])

    def test_exact_receipt_scope(self):
        self.assertStatus("connect","1100 1100")
        def targets():
            scopes = self.call(self.driver, "targets").split()
            self.assertEqual(scopes[2:], ["unknown","unknown"])
            return scopes[:2]
        project = self.home / "project"
        project.mkdir()
        (self.home / ".git").mkdir()
        self.deliver(self.codex,"SessionStart",self.home)
        self.deliver(self.claude,"SessionStart",project)
        self.assertEqual(targets(),["home","eligible"])
        self.call(self.bundle,"simulate")
        self.assertEqual(targets(),["home","eligible"])
        workspace = self.home / "Documents/Codex/2026-01-17/chat"
        (workspace / "work").mkdir(parents=True)
        (workspace / "outputs").mkdir()
        self.deliver(self.codex,"Stop",workspace / "work")
        self.deliver(self.claude,"SessionEnd",self.home.anchor)
        self.call(self.bundle,"snapshot")
        self.assertEqual(targets(),["workspace","root"])
        (workspace / "work/.git").mkdir()
        self.deliver(self.codex,"SessionStart",workspace / "work")
        self.assertEqual(targets(),["eligible","root"])
        # Offline producers may arrive out of time order. At identical
        # timestamps use the later inbox sequence, even across drains.
        newest = self.receipts()[0]
        # A connection context commits the transaction but leaves the file
        # open. Close each handle before the relay or Windows cleanup runs.
        def enqueue(t, folder):
            with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
                db.execute("INSERT INTO inbox(provider,kind,session_id,agent_id,cwd,observed_ms)"
                           " VALUES(0,0,'replay','',?,?)",(str(folder),t))
        enqueue(newest-1,self.home)
        self.assertEqual(targets(),["eligible","root"])
        enqueue(newest,project)
        enqueue(newest,self.home)
        self.assertEqual(targets(),["home","root"])
        # Simulate a v0.0.2 consumer that can only update the timestamp.
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
            db.execute("UPDATE hook_receipts SET observed_ms=observed_ms+1 WHERE provider=0")
        self.assertEqual(targets(),["unknown","root"])
        # No reverse-guessing the cause from pre-upgrade projects.
        before = self.receipts()
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
            db.execute("ALTER TABLE hook_receipts RENAME TO old")
            db.execute("CREATE TABLE hook_receipts(provider INTEGER PRIMARY KEY, observed_ms INTEGER NOT NULL)")
            db.execute("INSERT INTO hook_receipts SELECT provider,observed_ms FROM old")
            db.execute("DROP TABLE old")
        self.assertEqual(targets(),["unknown","unknown"])
        self.assertEqual(self.receipts(),before)

    def test_connections(self):
        self.codex.parent.mkdir()
        original = {"hooks": {"Stop": [{"hooks": [{"type": "command", "command": "keep-me"}]}]},
                    "other": {"value": "private-data"}}
        self.codex.write_text(json.dumps(original), encoding="utf-8")
        self.assertStatus("connect", "1100 1000", "codex")
        self.assertFalse(self.claude.exists())
        self.assertEqual(self.receipts(), [0, 0])
        if not WINDOWS:
            self.assertEqual(self.runtime.stat().st_mode & 0o777, 0o700)
        self.assertStatus("connect", "1100 1100", "claude")
        files = (self.codex, self.claude, self.runtime)

        def identities():
            return [(f.stat().st_ino, f.stat().st_mtime_ns, f.read_bytes()) for f in files]

        before = identities()
        self.assertStatus("connect", "1100 1100")
        self.assertEqual(before, identities())
        self.assertFalse(list(self.state.glob(".agent-world-setup-*")))
        # Exercise the actual registered commands, including shell quoting, with
        # the window closed. A separate consumer can drain an entire short task.
        (self.home / "project").mkdir()
        self.call(self.bundle, "simulate")
        self.assertEqual(self.receipts(), [0, 0])
        for event in ("SessionStart", "Stop", "SessionEnd"):
            self.deliver(self.codex, event)
        self.assertEqual(self.receipts(), [0, 0])
        self.assertNotIn("private-data", self.call(self.bundle, "snapshot"))
        first = self.receipts()
        self.assertGreater(first[0], 0)
        self.assertEqual(first[1], 0)
        self.deliver(self.claude, "UserPromptSubmit")
        self.call(self.bundle, "snapshot")
        second = self.receipts()
        self.assertEqual(second[0], first[0])
        self.assertGreater(second[1], 0)
        # Upgrade an existing user's world after a previous consumer has
        # already processed both sessions. Neither time should be reset.
        db = sqlite3.connect(self.state / "world.sqlite3")
        try:
            db.execute("DROP TABLE hook_receipts")
            db.commit()
        finally:
            db.close()
        self.assertEqual(self.receipts(), second)
        for file in self.state.glob("*.sqlite*"):
            self.assertNotIn(b"private-data", file.read_bytes())
        # Successful return codes and valid acknowledgements alone do not
        # establish compatibility. A broken update must leave both tools intact.
        self.bundle.unlink()
        shutil.copy2(self.driver, self.bundle)
        self.assertStatus("inspect", "1100 1100")
        self.assertEqual(self.last_report.count(" update "), 2)
        self.assertStatus("connect", "1101 1100", "codex")
        self.assertFalse((self.state / "legacy-probe").exists())
        self.assertEqual(before, identities())
        self.assertFalse(list(self.state.glob(".agent-world-setup-*")))
        self.bundle.unlink()
        self.assertStatus("disconnect", "0000 1100", "codex", AW_CODEX="missing")
        self.assertEqual(json.loads(self.codex.read_text(encoding="utf-8")), original)
        self.assertEqual(self.claude.read_bytes(), before[1][2])
        self.assertEqual(self.receipts(), second)

    def test_conflict_preserves_previous_runtime(self):
        self.call(self.bundle, "init")
        shutil.copy2(self.driver, self.runtime)
        self.runtime.chmod(0o700)
        self.call(self.driver, "conflict")
        self.assertEqual(self.runtime.read_bytes(), self.driver.read_bytes())
        self.assertEqual(json.loads((self.state / "concurrent.json").read_text()), {"keep": True})
        self.assertFalse(list(self.state.glob(".agent-world-setup-*")))

    def test_provider_isolation_and_repair(self):
        self.claude.parent.mkdir()
        self.claude.write_text('{"disableAllHooks":true}', encoding="utf-8")
        self.assertStatus("connect", "1000 0001", "claude")
        self.assertFalse(self.runtime.exists())
        self.claude.write_text('{"private-data":', encoding="utf-8")
        self.assertStatus("connect", "1100 0001")
        self.assertEqual(self.claude.read_text(encoding="utf-8"), '{"private-data":')
        data = json.loads(self.codex.read_text(encoding="utf-8"))
        del data["hooks"]["Stop"]
        self.codex.write_text(json.dumps(data), encoding="utf-8")
        self.assertStatus("inspect", "1010 0001")
        self.runtime.unlink()
        self.assertStatus("connect", "1100 0001", "codex")
        self.assertEqual(self.runtime.read_bytes(), self.bundle.read_bytes())
        self.assertEqual(len(json.loads(self.codex.read_text(encoding="utf-8"))["hooks"]), 7)
        self.assertStatus("disconnect", "1000 0001", "codex")
        self.assertStatus("disconnect", "1000 0001", "codex")


if __name__ == "__main__":
    DRIVER, RELAY = map(lambda value: Path(value).resolve(strict=True), sys.argv[1:3])
    unittest.main(argv=[sys.argv[0]])
