"""Exercise the desktop connection service and the real relay under private test homes."""

import json
import os
from pathlib import Path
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
        for key in ("AW_CODEX", "AW_CLAUDE", "AW_FEATURES"):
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

    def deliver(self, profile, event):
        hook = json.loads(profile.read_text(encoding="utf-8"))["hooks"][event][-1]["hooks"][0]
        self.assertEqual(hook["timeout"], 1)
        if WINDOWS:
            if profile == self.claude:
                self.assertEqual(hook["shell"], "powershell")
            shell = Path(os.environ["SystemRoot"]) / "System32/WindowsPowerShell/v1.0/powershell.exe"
            args = [shell, "-NoProfile", "-NonInteractive", "-Command"]
        else:
            args = ["/bin/sh", "-c"]
        data = dict(hook_event_name=event, session_id="session", cwd=str(self.home / "project"),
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
