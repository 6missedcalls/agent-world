#!/usr/bin/env python3
from contextlib import closing, contextmanager, ExitStack
import concurrent.futures
import itertools
import json
import os
from pathlib import Path
import shlex
import signal
import sqlite3
import stat
import subprocess
import sys
import tempfile
import threading
import time
import unittest


BINARY = Path(sys.argv.pop(1)).resolve()
PROJECT = Path(__file__).resolve().parents[1]
INSTALLER = PROJECT / "install"

LIFECYCLE = {
    "SessionStart": "session_start", "UserPromptSubmit": "turn_start",
    "Stop": "turn_stop", "SessionEnd": "session_end",
    "SubagentStart": "subagent_start", "SubagentStop": "subagent_stop",
}
EXPECTED_HOOKS = {
    "codex": {**LIFECYCLE, "Interrupt": "turn_interrupted"},
    "claude": {**LIFECYCLE, "StopFailure": "turn_failed"},
}


def protected_windows_dacl(path):
    """Check the directory directly, independently of PowerShell and its modules."""
    import ctypes
    from ctypes import wintypes

    security = ctypes.WinDLL("advapi32", use_last_error=True)
    kernel = ctypes.WinDLL("kernel32")
    pointer = ctypes.POINTER(ctypes.c_void_p)
    security.GetNamedSecurityInfoW.argtypes = (
        wintypes.LPCWSTR, ctypes.c_int, wintypes.DWORD, pointer, pointer, pointer, pointer, pointer)
    security.GetNamedSecurityInfoW.restype = wintypes.DWORD
    security.GetSecurityDescriptorControl.argtypes = (
        ctypes.c_void_p, ctypes.POINTER(wintypes.WORD), ctypes.POINTER(wintypes.DWORD))
    security.GetSecurityDescriptorControl.restype = wintypes.BOOL
    kernel.LocalFree.argtypes = (ctypes.c_void_p,)
    kernel.LocalFree.restype = ctypes.c_void_p

    SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, SE_DACL_PROTECTED = 1, 4, 0x1000
    acl, descriptor = ctypes.c_void_p(), ctypes.c_void_p()
    error = security.GetNamedSecurityInfoW(
        str(path), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
        None, None, ctypes.byref(acl), None, ctypes.byref(descriptor))
    if error:
        raise ctypes.WinError(error)
    try:
        control, revision = wintypes.WORD(), wintypes.DWORD()
        if not security.GetSecurityDescriptorControl(
                descriptor, ctypes.byref(control), ctypes.byref(revision)):
            raise ctypes.WinError(ctypes.get_last_error())
        return bool(acl and control.value & SE_DACL_PROTECTED)
    finally:
        kernel.LocalFree(descriptor)


@contextmanager
def windows_hook_gate(path):
    """Hold the database-specific writer mutex without modifying SQLite."""
    import ctypes
    import msvcrt
    from ctypes import wintypes as w

    class FileInfo(ctypes.Structure):
        _fields_ = [("attributes", w.DWORD), ("times", w.FILETIME * 3), ("volume", w.DWORD),
                    ("size_high", w.DWORD), ("size_low", w.DWORD), ("links", w.DWORD),
                    ("index_high", w.DWORD), ("index_low", w.DWORD)]

    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.GetFileInformationByHandle.argtypes = [w.HANDLE, ctypes.POINTER(FileInfo)]
    kernel.CreateMutexW.argtypes = [w.LPVOID, w.BOOL, w.LPCWSTR]
    kernel.CreateMutexW.restype = w.HANDLE
    kernel.ReleaseMutex.argtypes = kernel.CloseHandle.argtypes = [w.HANDLE]
    info = FileInfo()
    with path.open("rb") as file:
        if not kernel.GetFileInformationByHandle(msvcrt.get_osfhandle(file.fileno()), ctypes.byref(info)):
            raise ctypes.WinError(ctypes.get_last_error())
    name = f"Local\\AgentWorld.Hook.{info.volume}.{info.index_high}.{info.index_low}"
    ctypes.set_last_error(0)
    gate = kernel.CreateMutexW(None, True, name)
    if not gate:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        if ctypes.get_last_error() == 183:  # ERROR_ALREADY_EXISTS ignores initial ownership.
            raise AssertionError("Expected a fresh database mutex")
        try:
            yield
        finally:
            if not kernel.ReleaseMutex(gate):
                raise ctypes.WinError(ctypes.get_last_error())
    finally:
        kernel.CloseHandle(gate)


class IntegrationTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="agent-world-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.state = self.root / "state with 'quotes'"
        self.codex = self.root / "codex-home"
        self.claude = self.root / "claude-home"
        self.tools = self.root / "bin"
        self.tools.mkdir()
        self.env = {**os.environ,
                    "PATH": f"{self.tools}:/usr/bin:/bin",
                    "CLAUDE_CONFIG_DIR": str(self.claude),
                    "CODEX_HOME": str(self.codex)}
        self.mock_clis()

    def mock_clis(self, codex="0.169.0", hooks=True, claude="2.1.326"):
        for provider, body in {
            "codex": f'if [ "$1" = "--version" ]; then echo "codex-cli {codex}"; '
                     f'else echo "hooks stable {str(hooks).lower()}"; fi',
            "claude": f'echo "{claude} (Claude Code)"',
        }.items():
            path = self.tools / provider
            path.write_text(f"#!/bin/sh\n{body}\n")
            path.chmod(0o700)

    def install(self, action="install", *args):
        return subprocess.run([INSTALLER, action, "--binary", BINARY,
                               "--state-dir", self.state, *args], env=self.env,
                              capture_output=True, text=True, timeout=15)

    def cli(self, *args, data=None, executable=BINARY, state=None):
        return subprocess.run([executable, *args, "--state-dir", state or self.state],
                              input=data, capture_output=True, encoding="utf-8", check=True, timeout=5)

    def emit(self, provider, event, cwd, session="session-1", **fields):
        raw = json.dumps({"session_id": session, "cwd": str(cwd), "hook_event_name": event, **fields})
        result = self.cli("hook", provider, data=raw)
        self.assertEqual(result.stderr, "")
        self.assertEqual(result.stdout, "{}\n" if provider == "codex" and event in
                         ("Stop", "SubagentStop") else "")

    def snapshot(self):
        return json.loads(self.cli("snapshot").stdout)

    @unittest.skipUnless(sys.platform == "darwin", "macOS installer")
    def test_one_command_builds_and_installs_available_provider(self):
        (self.tools / "codex").unlink()
        for _ in range(2):
            result = subprocess.run(
                [INSTALLER, "--state-dir", self.state], cwd=self.root, env=self.env,
                stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=30,
            )
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("codex: skipped (CLI unavailable)", result.stderr)
            self.assertFalse(self.codex.exists())
            self.assertIn("Open the live viewer", result.stdout)

        settings = json.loads((self.claude / "settings.json").read_text())
        self.assertEqual(len(settings["hooks"]), 7)
        self.assertTrue(all(len(groups) == 1 for groups in settings["hooks"].values()))
        runtime = self.state / "agent-world"
        self.assertEqual(self.cli("snapshot", executable=runtime).returncode, 0)
        self.assertEqual(self.install("uninstall").returncode, 0)

    @unittest.skipUnless(sys.platform == "darwin", "macOS installer")
    def test_finder_launcher_requires_consent_before_installing_hooks(self):
        launcher = PROJECT / "Install Agent World.command"
        self.claude.mkdir()
        settings = self.claude / "settings.json"
        original = b'{"env": {"EXAMPLE": "unchanged"}}\n'
        settings.write_bytes(original)
        for answer in ("n\n", "\n", "maybe\n", "", "yes"):
            with self.subTest(answer=answer):
                result = subprocess.run(
                    [launcher], cwd=self.root, env={**self.env, "HOME": str(self.root)},
                    input=answer, capture_output=True, text=True, timeout=5,
                )
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn("Install session hooks? [y/N]", result.stdout)
                self.assertIn("./script/quick-install.sh --from-source", result.stdout)
                self.assertIn("No settings changed", result.stdout)
                self.assertEqual(settings.read_bytes(), original)
                self.assertFalse(self.codex.exists())
                self.assertFalse((self.root / "Library" / "Application Support" / "Agent World").exists())

    @unittest.skipUnless(sys.platform == "darwin", "macOS installer")
    def test_finder_launcher_forwards_consent_to_hook_installer(self):
        launcher = self.root / "Install Agent World.command"
        launcher.write_bytes((PROJECT / launcher.name).read_bytes())
        launcher.chmod(0o700)
        installer = self.root / "install"
        installer.write_text('#!/bin/sh\necho "installer called with $# arguments"\n')
        installer.chmod(0o700)
        result = subprocess.run(
            [launcher], cwd=self.tools, env={**self.env, "HOME": str(self.root)},
            input="yes\n", capture_output=True, text=True, timeout=5,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("installer called with 0 arguments", result.stdout)

    @unittest.skipUnless(sys.platform == "darwin", "macOS installer")
    def test_finder_launcher_works_from_another_directory(self):
        launcher = PROJECT / "Install Agent World.command"
        result = subprocess.run(
            [launcher, "--provider", "codex", "--binary", BINARY, "--state-dir", self.state],
            cwd=self.root, env=self.env, stdin=subprocess.DEVNULL, capture_output=True,
            text=True, timeout=15,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("run /hooks", result.stdout)
        self.assertTrue((self.codex / "hooks.json").is_file())
        self.assertFalse(self.claude.exists())

    @unittest.skipUnless(sys.platform == "darwin", "macOS installer")
    def test_install_round_trip_and_command_execution(self):
        self.codex.mkdir()
        self.claude.mkdir()
        inline = self.codex / "config.toml"
        inline.write_text('# preserve exactly\n[hooks]\n')
        paths = {"codex": self.codex / "hooks.json", "claude": self.claude / "settings.json"}
        existing = {
            "codex": {"description": "existing Codex hooks", "hooks": {
                "SessionStart": [{"matcher": "resume", "hooks": [
                    {"type": "command", "command": "existing-codex", "timeout": 9}]}]}},
            "claude": {"env": {"PRIVATE": "unchanged-value"}, "hooks": {
                "Stop": [{"hooks": [{"type": "command", "command": "existing-claude"}]}]}},
        }
        for provider, path in paths.items():
            path.write_text(json.dumps(existing[provider]))
            path.chmod(0o640)
        doctor = self.install("doctor")
        self.assertEqual(doctor.returncode, 0, doctor.stderr)
        self.assertFalse(self.state.exists())
        first = self.install()
        self.assertEqual(first.returncode, 0, first.stderr)
        before = {p: (f.read_bytes(), f.stat().st_ino) for p, f in paths.items()}
        executable = self.state / "agent-world"
        inode = executable.stat().st_ino
        second = self.install()
        self.assertEqual(second.returncode, 0, second.stderr)
        for provider, path in paths.items():
            self.assertEqual(before[provider], (path.read_bytes(), path.stat().st_ino))
            self.assertEqual(stat.S_IMODE(path.stat().st_mode), 0o640)
            payload = json.loads(path.read_text())
            self.assertEqual(set(payload["hooks"]), set(EXPECTED_HOOKS[provider]))
            for event, groups in existing[provider]["hooks"].items():
                self.assertEqual(payload["hooks"][event][:len(groups)], groups)
            command = payload["hooks"]["SessionStart"][-1]["hooks"][0]["command"]
            self.assertEqual(shlex.split(command)[0], str(executable))
            reply = subprocess.run(["/bin/sh", "-c", command], input=json.dumps({
                "hook_event_name": "SessionStart", "session_id": "installed", "cwd": str(self.root),
            }), capture_output=True, text=True, check=True, timeout=5)
            self.assertEqual((reply.stdout, reply.stderr), ("", ""))
        self.assertEqual(executable.stat().st_ino, inode)
        self.assertEqual(len(self.snapshot()["agents"]), 2)
        self.assertEqual(inline.read_text(), '# preserve exactly\n[hooks]\n')

        # Preserve unrelated entries written after installing, including a shared hook group.
        added = {"type": "command", "command": "added-later"}
        claude = json.loads(paths["claude"].read_text())
        claude["hooks"]["Stop"][-1]["hooks"].append(added)
        paths["claude"].write_text(json.dumps(claude))
        existing["claude"]["hooks"]["Stop"].append({"hooks": [added]})
        self.mock_clis(codex="0.100.0")
        removed = self.install("uninstall")
        self.assertEqual(removed.returncode, 0, removed.stderr)
        self.assertEqual(self.install("uninstall").returncode, 0)
        for provider, path in paths.items():
            self.assertEqual(json.loads(path.read_text()), existing[provider])
        self.assertEqual(len(self.snapshot()["agents"]), 2)

    @unittest.skipUnless(sys.platform == "darwin", "macOS installer")
    def test_skips_unsupported_codex_without_changes(self):
        for version, enabled in [("0.100.0", True), ("0.169.0", False), ("0.170.0-beta.1", True)]:
            with self.subTest(version=version, enabled=enabled):
                self.mock_clis(codex=version, hooks=enabled)
                result = self.install("install", "--provider", "codex")
                self.assertEqual(result.returncode, 1)
                self.assertFalse(self.codex.exists())
                self.assertFalse(self.state.exists())

    @unittest.skipUnless(sys.platform == "darwin", "macOS installer")
    def test_relay_upgrade_validates_before_replacing_the_active_binary(self):
        runtime = self.state / "agent-world"
        profiles = [self.codex / "hooks.json", self.claude / "settings.json"]
        candidate = self.root / "candidate"
        candidate.write_text("#!/bin/sh\nexit 1\n")
        candidate.chmod(0o700)

        def upgrade():
            return self.install("install", "--binary", candidate)

        self.assertNotEqual(upgrade().returncode, 0)
        self.assertFalse(runtime.exists())
        self.assertFalse(any(path.exists() for path in profiles))
        self.assertEqual(self.install().returncode, 0)
        before = [(p.stat().st_ino, p.read_bytes()) for p in [runtime, *profiles]]
        # The old relay must remain usable even while the replacement is being checked.
        marker = self.root / "active"
        candidate.write_text('#!/bin/sh\n[ "$1" = "--help" ] && exit 1\n' + shlex.join([str(runtime), "--help"]) +
                             " > " + shlex.quote(str(marker)) + "\nexit 1\n")
        self.assertNotEqual(upgrade().returncode, 0)
        self.assertIn("Usage: agent-world", marker.read_text())
        self.assertEqual([(p.stat().st_ino, p.read_bytes()) for p in [runtime, *profiles]], before)
        self.assertFalse(list(self.state.glob(".agent-world-*")))
        self.cli("hook", "codex", executable=runtime, data=json.dumps(
            {"hook_event_name": "SessionStart", "session_id": "after-failure", "cwd": str(self.root)}))
        self.assertEqual(self.snapshot()["agents"][0]["session_id"], "after-failure")
        self.assertEqual(self.install("doctor").returncode, 0)
        runtime.unlink()
        self.assertNotEqual(self.install("doctor").returncode, 0)
        self.assertFalse(runtime.exists(), "doctor must not repair or create a relay")

    @unittest.skipUnless(sys.platform == "darwin", "macOS installer")
    def test_custom_relay_must_deliver_events_before_install_or_upgrade(self):
        candidate = self.root / "candidate"
        # A hook intentionally exits zero even on a dropped event. A relay
        # claiming to initialize successfully may still be unable to deliver.
        candidate.write_text('#!/bin/sh\nif [ "$1" = hook ] && [ "$2" = claude ]; then exit 0; fi\nexec ' +
                             shlex.quote(str(BINARY)) + ' "$@"\n')
        candidate.chmod(0o700)
        runtime = self.state / "agent-world"
        settings = self.claude / "settings.json"
        failure = self.install("install", "--binary", candidate, "--provider", "claude")
        self.assertNotEqual(failure.returncode, 0)
        self.assertFalse(runtime.exists())
        self.assertFalse(settings.exists())
        self.assertFalse((self.state / "world.sqlite3").exists())

        self.assertEqual(self.install().returncode, 0)
        self.assertEqual(self.snapshot(), {"revision": 0, "agents": [], "projects": []})
        self.emit("codex", "UserPromptSubmit", self.root, session="real")
        paths = [runtime, settings, self.codex / "hooks.json"]
        before = [(p.stat().st_ino, p.read_bytes()) for p in paths]
        self.assertNotEqual(self.install("install", "--binary", candidate).returncode, 0)
        # The executable is shared. Updating only Codex still needs to keep
        # the previously registered Claude hooks working.
        selective = self.install("install", "--provider", "codex", "--binary", candidate)
        self.assertNotEqual(selective.returncode, 0)
        self.assertEqual([(p.stat().st_ino, p.read_bytes()) for p in paths], before)
        self.cli("hook", "claude", executable=runtime, data=json.dumps(
            {"session_id": "after", "hook_event_name": "UserPromptSubmit", "cwd": str(self.root)}))
        self.assertEqual([a["session_id"] for a in self.snapshot()["agents"]], ["real", "after"])
        self.assertFalse(list(self.state.glob(".agent-world-*")))

        # Even a successful targeted replacement must not rewrite Claude's
        # profile. Remove its CLI to prove validation uses the relay alone.
        (self.tools / "claude").unlink()
        candidate.write_text('#!/bin/sh\nexec ' + shlex.quote(str(BINARY)) + ' "$@"\n')
        result = self.install("install", "--provider", "codex", "--binary", candidate)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(runtime.read_bytes(), candidate.read_bytes())
        self.assertEqual([(p.stat().st_ino, p.read_bytes()) for p in paths[1:]], before[1:])

    @unittest.skipUnless(sys.platform == "darwin", "macOS installer")
    def test_claude_upgrade_preserves_codex_interrupt_and_stop_acknowledgements(self):
        self.assertEqual(self.install().returncode, 0)
        paths = [self.state / "agent-world", self.claude / "settings.json", self.codex / "hooks.json"]
        before = [(p.stat().st_ino, p.read_bytes()) for p in paths]
        candidate = self.root / "new-relay"
        for defect in ('input=$(cat)\ncase "$input" in *Interrupt*) exit 0;; esac\n'
                       'printf "%s" "$input" | "$relay" "$@"\nexit $?\n',
                       'exec "$relay" "$@" >/dev/null\n'):
            with self.subTest(defect=defect):
                candidate.write_text('#!/bin/sh\nrelay=' + shlex.quote(str(BINARY)) +
                                     '\nif [ "$1" = hook ] && [ "$2" = codex ]; then\n' + defect +
                                     'fi\nexec "$relay" "$@"\n')
                candidate.chmod(0o700)
                result = self.install("install", "--provider", "claude", "--binary", candidate)
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual([(p.stat().st_ino, p.read_bytes()) for p in paths], before)
                self.assertEqual(self.snapshot(), {"revision": 0, "agents": [], "projects": []})

    @unittest.skipUnless(sys.platform == "darwin", "macOS installer")
    def test_custom_relay_must_honor_the_requested_state_directory(self):
        self.env["HOME"] = str(self.root)
        # Apple's Python may populate Library/Caches when the installer starts.
        library = self.root / "Library"
        cache = library / "Caches" / "unrelated"
        cache.parent.mkdir(parents=True)
        cache.write_bytes(b"existing cache")
        candidate = self.root / "legacy-relay"
        candidate.write_text('#!/bin/sh\nrelay=' + shlex.quote(str(BINARY)) +
                             '\nif [ "$1" = hook ]; then exec "$relay" "$1" "$2"; fi\nexec "$relay" "$1"\n')
        candidate.chmod(0o700)
        result = self.install("install", "--binary", candidate)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("relay did not initialize the requested state directory", result.stderr)
        self.assertFalse((self.state / "agent-world").exists())
        self.assertFalse((library / "Application Support" / "Agent World").exists())
        self.assertEqual(list(self.root.rglob("world.sqlite3*")), [])
        self.assertEqual(cache.read_bytes(), b"existing cache")
        self.assertFalse(self.codex.exists())
        self.assertFalse(self.claude.exists())

    @unittest.skipUnless(sys.platform == "darwin", "macOS installer")
    def test_upgrade_keeps_previous_relay_on_profile_conflict(self):
        self.assertEqual(self.install("install", "--provider", "codex").returncode, 0)
        runtime = self.state / "agent-world"
        previous = runtime.stat().st_ino
        candidate = self.root / "new-relay"
        # Simulate a profile edit while a valid relay is being initialized.
        self.claude.mkdir()
        settings = self.claude / "settings.json"
        forwarding = "exec " + shlex.quote(str(BINARY)) + ' "$@"\n'
        candidate.write_text('#!/bin/sh\necho \'{"other":true}\' > "$CLAUDE_CONFIG_DIR/settings.json"\n' + forwarding)
        candidate.chmod(0o700)
        self.assertNotEqual(self.install("install", "--binary", candidate).returncode, 0)
        self.assertEqual(json.loads(settings.read_text()), {"other": True})
        self.assertEqual(runtime.stat().st_ino, previous)
        candidate.write_text("#!/bin/sh\n" + forwarding)
        self.assertEqual(self.install("install", "--binary", candidate).returncode, 0)
        self.assertEqual(runtime.read_bytes(), candidate.read_bytes())
        self.assertTrue(json.loads(settings.read_text())["other"])
        # An already registered profile can change while the installer validates
        # its candidate, even when there was no configuration write planned.
        previous = runtime.stat().st_ino
        candidate.write_text('#!/bin/sh\necho \'{"edited":true}\' > "$CLAUDE_CONFIG_DIR/settings.json"\n' + forwarding)
        self.assertNotEqual(self.install("install", "--binary", candidate).returncode, 0)
        self.assertEqual(json.loads(settings.read_text()), {"edited": True})
        self.assertEqual(runtime.stat().st_ino, previous)
        self.assertFalse(list(self.state.glob(".agent-world-*")))

    @unittest.skipUnless(sys.platform == "darwin", "macOS installer")
    def test_invalid_config_is_preserved_and_errors_do_not_print_values(self):
        self.claude.mkdir()
        config = self.claude / "settings.json"
        for raw in ['{"hooks": [', '{"hooks": {}, "hooks": {"TEST_SECRET": 1}}',
                    '{"disableAllHooks":true,"test":"TEST_SECRET"}']:
            config.write_text(raw)
            result = self.install("install", "--provider", "claude")
            self.assertEqual(result.returncode, 1)
            self.assertNotIn("TEST_SECRET", result.stderr)
            self.assertEqual(config.read_text(), raw)
            self.assertFalse(self.state.exists())
        target = self.root / "symlink-target"
        target.write_text("{}")
        config.unlink()
        config.symlink_to(target)
        self.assertEqual(self.install("install", "--provider", "claude").returncode, 1)
        self.assertTrue(config.is_symlink())
        self.assertEqual(target.read_text(), "{}")

    def test_observers_are_distinct_and_silent(self):
        self.cli("init")
        for tool in ("codex", "claude"):
            self.emit(tool, "UserPromptSubmit", self.root)
        for tool in ("hermes", "openclaw"):
            self.emit(tool, "turn_start", self.root, model="fixture")
            self.emit(tool, "subagent_start", self.root, agent_id="worker")
            self.emit(tool, "subagent_stop", self.root)  # missing ID
            self.emit(tool, "Stop", self.root)  # wrong protocol
        rows = self.snapshot()["agents"]
        self.assertEqual([r["provider"] for r in rows],
                         ["codex", "claude", "hermes", "hermes", "openclaw", "openclaw"])
        self.assertTrue(all(r["status"] == "working" for r in rows))
        self.emit("hermes", "session_end", self.root)
        self.emit("openclaw", "subagent_stop", self.root, agent_id="worker")
        self.emit("openclaw", "turn_interrupted", self.root)
        rows = self.snapshot()["agents"]
        self.assertEqual([r["status"] for r in rows],
                         ["working", "working", "ended", "ended", "idle", "ended"])
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db:
            self.assertEqual(db.execute("SELECT count(*) FROM hook_receipts WHERE observed_ms>0").fetchone()[0], 4)

    def test_hermes_shell_hook(self):
        self.cli("init")
        adapter = PROJECT / "integrations" / "hermes" / "observe.py"

        def hermes(name, profile="private-profile", session="private:session", **extra):
            raw = {"session_id": session, "profile": profile, "cwd": str(self.tools),
                   "hook_event_name": name, "extra": {"user_message": "private-input", **extra}}
            result = subprocess.run([sys.executable, "-I", adapter, BINARY, self.state, self.root],
                                    input=json.dumps(raw), capture_output=True, text=True, check=True, timeout=4)
            self.assertEqual((result.stdout, result.stderr), ("", ""))

        hermes("pre_llm_call", model="vendor/local-model")
        hermes("pre_llm_call", platform="subagent")
        hermes("subagent_start", child_subagent_id="launch-only", child_session_id="private:worker",
               child_goal="private-goal")
        hermes("subagent_start", parent_subagent_id="other", child_session_id="nested")
        hermes("subagent_start", child_subagent_id="unmatchable")
        main, worker = self.snapshot()["agents"]
        self.assertEqual((main["model"], main["cwd"], main["status"]), ("local-model", str(self.root), "working"))
        self.assertEqual((worker["session_id"], worker["status"]), (main["session_id"], "working"))
        hermes("subagent_stop", child_session_id="private:worker", child_summary="private-result")
        hermes("on_session_end", completed=True)
        main, worker = self.snapshot()["agents"]
        self.assertEqual((main["status"], worker["status"]), ("idle", "ended"))
        hermes("pre_llm_call")
        hermes("on_session_end", interrupted=True, completed=False)
        self.assertEqual(self.snapshot()["agents"][0]["last_event"], "turn_interrupted")
        hermes("on_session_end", failed=True)
        self.assertEqual(self.snapshot()["agents"][0]["last_event"], "turn_failed")
        hermes("on_session_reset", session="replacement", old_session_id="private:session",
               new_session_id="replacement")
        self.assertEqual([r["status"] for r in self.snapshot()["agents"]], ["ended", "ended"])
        hermes("pre_llm_call", profile="second")
        self.assertEqual(sorted(r["status"] for r in self.snapshot()["agents"]), ["ended", "ended", "working"])
        hermes("on_session_finalize", profile="second")
        self.assertTrue(all(r["status"] == "ended" for r in self.snapshot()["agents"]))
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db:
            self.assertNotIn("private:", "".join(db.iterdump()))
            self.assertNotIn("private-", "".join(db.iterdump()))

    def test_lifecycle_project_discovery_and_offline_replay(self):
        self.cli("init")
        repo = self.root / "repo"
        nested = repo / "nested"
        nested.mkdir(parents=True)
        (repo / ".git").mkdir()
        worktree = self.root / "worktree"
        worktree.mkdir()
        (worktree / ".git").write_text("gitdir: unused")
        plain = self.root / "plain"
        plain.mkdir()

        # All hook producers exit while the consumer is closed.
        self.emit("codex", "SessionStart", nested)
        self.emit("codex", "UserPromptSubmit", nested, prompt="TEST_SECRET_PROMPT",
                  transcript_path="/TEST_SECRET_TRANSCRIPT", tool_input={"text": "TEST_SECRET_FILE"})
        self.emit("codex", "SubagentStart", worktree, agent_id="child-1")
        self.emit("claude", "UserPromptSubmit", plain)
        self.emit("claude", "UserPromptSubmit", nested, session="session-2")
        self.emit("claude", "SubagentStart", nested, session="session-2", agent_id="child-2")
        self.emit("claude", "StopFailure", plain, last_assistant_message="TEST_SECRET_ASSISTANT")
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
            self.assertEqual(db.execute("SELECT count(*) FROM inbox").fetchone()[0], 7)
            self.assertEqual(db.execute("SELECT count(*) FROM agents").fetchone()[0], 0)
            self.assertNotIn("TEST_SECRET", "\n".join(db.iterdump()))

        first = self.snapshot()
        self.assertEqual(self.snapshot(), first)
        self.assertEqual({p["root"] for p in first["projects"]}, {str(repo), str(worktree), str(plain)})
        codex, child, claude, claude2, claude_child = first["agents"]
        self.assertEqual((codex["status"], codex["cwd"], codex["project"]), ("working", str(nested), str(repo)))
        self.assertEqual((child["status"], child["project"]), ("working", str(worktree)))
        self.assertEqual((claude["status"], claude["last_event"]), ("idle", "turn_failed"))
        self.assertEqual(claude2["status"], "working")
        self.assertEqual((claude_child["status"], claude_child["session_id"]), ("working", "session-2"))
        if os.name != "nt":
            self.assertEqual(stat.S_IMODE(self.state.stat().st_mode), 0o700)
            self.assertEqual(stat.S_IMODE((self.state / "world.sqlite3").stat().st_mode), 0o600)
        for path in self.state.glob("world.sqlite3*"):
            self.assertNotIn(b"TEST_SECRET", path.read_bytes())

        self.emit("codex", "Interrupt", nested)
        self.emit("codex", "SubagentStop", worktree, agent_id="child-1")
        self.emit("claude", "Stop", nested, session="session-2")
        self.emit("claude", "SessionEnd", nested, session="session-2")
        second = self.snapshot()["agents"]
        self.assertEqual([a["status"] for a in second], ["idle", "ended", "idle", "ended", "ended"])
        self.emit("claude", "UserPromptSubmit", nested, session="session-2")
        self.assertEqual(self.snapshot()["agents"][3]["status"], "working")

    def test_v1_activity_migration_keeps_inbox_and_old_session_end(self):
        self.cli("init")
        base = int(time.time() * 1000) - 1000
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
            # Recreate the pre-upgrade table without requiring SQLite DROP COLUMN.
            db.executescript("""
                DROP TABLE session_activity;
                DROP TABLE agents;
                CREATE TABLE agents (
                    provider INTEGER NOT NULL, session_id TEXT NOT NULL, agent_id TEXT NOT NULL,
                    project TEXT NOT NULL REFERENCES projects(root) DEFERRABLE INITIALLY DEFERRED,
                    cwd TEXT NOT NULL, status INTEGER NOT NULL, last_event INTEGER NOT NULL,
                    last_event_ms INTEGER NOT NULL, model TEXT NOT NULL DEFAULT '',
                    PRIMARY KEY (provider, session_id, agent_id)
                ) WITHOUT ROWID;
            """)
            db.execute("INSERT INTO projects VALUES (?, ?, ?)", (str(self.root), base, base))
            db.execute("INSERT INTO agents VALUES (0, 'existing', '', ?, ?, 2, 3, ?, 'legacy-model')",
                       (str(self.root), str(self.root), base))
            # A newer parent reopens the session before an old worker arrives.
            db.executemany("INSERT INTO inbox(provider, kind, session_id, agent_id, cwd, observed_ms) "
                           "VALUES (0, ?, 'existing', ?, ?, ?)",
                           [(1, "", str(self.root), base + 10), (4, "old", str(self.root), base - 10)])
        # The hook path must keep accepting writes without requiring migration.
        self.emit("claude", "UserPromptSubmit", self.root, session="new")
        state = self.snapshot()
        rows = {(a["session_id"], a["agent_id"]): a for a in state["agents"]}
        self.assertEqual(set(rows), {("existing", None), ("new", None)})
        self.assertEqual(rows[("existing", None)]["model"], "legacy-model")
        self.assertTrue(all(a["status"] == "working" for a in rows.values()))
        self.assertEqual(self.snapshot(), state)
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db:
            self.assertEqual(db.execute("PRAGMA user_version").fetchone()[0], 1)
            self.assertEqual(db.execute("SELECT ended_ms FROM session_activity "
                                        "WHERE session_id='existing'").fetchone(), (base,))

    def test_session_boundaries_survive_out_of_order_worker_delivery(self):
        self.cli("init")
        # Producers timestamp before reading stdin and racing for the writer.
        # Force a deterministic commit order, with separate consumer lifetimes.
        base = int(time.time() * 1000) - 1000

        def deliver(*events):
            with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
                db.executemany(
                    "INSERT INTO inbox(provider, kind, session_id, agent_id, cwd, observed_ms) "
                    "VALUES (?, ?, 'same', ?, ?, ?)",
                    [(provider, kind, child, str(self.root), base + offset)
                     for provider, kind, child, offset in events])
            return {(a["provider"], a["agent_id"]): a["status"] for a in self.snapshot()["agents"]}

        turn, end, start_worker, stop_worker = 1, 3, 4, 5
        deliver((0, turn, "", 10), (0, start_worker, "old", 20), (1, start_worker, "old", 20))
        # The new turn and its worker were committed ahead of the previous end.
        state = deliver((0, turn, "", 40), (0, start_worker, "new", 50), (0, end, "", 30))
        self.assertEqual(state[("codex", None)], "working")
        self.assertEqual(state[("codex", "old")], "ended")
        self.assertEqual(state[("codex", "new")], "working")
        self.assertEqual(state[("claude", "old")], "working")
        state = deliver((0, start_worker, "late", 25))
        self.assertNotIn(("codex", "late"), state)
        self.assertEqual(state[("codex", "new")], "working")

        # A resumed session may first be observed through a worker alone.
        deliver((0, end, "", 60))
        state = deliver((0, start_worker, "resumed", 70))
        self.assertEqual(state[("codex", "resumed")], "working")
        state = deliver((0, stop_worker, "resumed", 80))
        self.assertEqual(state[("codex", "resumed")], "ended")
        self.assertFalse(any(p == "codex" and s == "working" for (p, _), s in state.items()))

    def test_worker_history_upgrade_preserves_session_boundaries(self):
        self.cli("init")
        base = int(time.time() * 1000) - 1000
        resumed = self.root / "resumed"
        worker_cwd = resumed / "src"
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
            # The preceding v1 consumer already kept ends and returns, but
            # the only evidence of a newer start is in the worker row.
            db.executescript("""
                DROP TABLE session_activity;
                CREATE TABLE session_activity (
                    provider INTEGER NOT NULL, session_id TEXT NOT NULL,
                    ended_ms INTEGER NOT NULL DEFAULT 0, returned_ms INTEGER NOT NULL DEFAULT 0,
                    PRIMARY KEY(provider, session_id)
                ) WITHOUT ROWID;
            """)
            db.execute("INSERT INTO session_activity VALUES (0, 'existing', ?, ?)", (base, base + 4))
            db.execute("INSERT INTO session_activity VALUES (0, 'idle', ?, 0)", (base,))
            db.executemany("INSERT INTO projects VALUES (?, ?, ?)",
                           [(str(root), base, base + 20) for root in (self.root, resumed)])
            db.executemany(
                "INSERT INTO agents(provider, session_id, agent_id, project, cwd, status, last_event, last_event_ms) "
                "VALUES (0, 'existing', ?, ?, ?, 1, ?, ?)",
                [("", str(self.root), str(self.root), 1, base + 5),
                 ("worker", str(resumed), str(worker_cwd), 4, base + 20)])
            db.executemany(
                "INSERT INTO inbox(provider, kind, session_id, agent_id, cwd, observed_ms) "
                "VALUES (0, ?, 'existing', ?, ?, ?)",
                [(4, "stale", str(self.root), base - 1), (3, "", str(self.root), base + 10)])
            # A legacy completed turn may have no remaining record of the
            # intervening start. Replaying a known end must not hide it.
            db.execute("INSERT INTO agents(provider, session_id, agent_id, project, cwd, status, last_event, last_event_ms) "
                       "VALUES (0, 'idle', '', ?, ?, 0, 2, ?)", (str(self.root), str(self.root), base + 20))
            db.executemany("INSERT INTO inbox(provider, kind, session_id, agent_id, cwd, observed_ms) "
                           "VALUES (0, ?, 'idle', '', ?, ?)",
                           [(3, str(self.root), base), (1, str(self.root), base - 1)])
        state = self.snapshot()
        self.assertEqual([(a["agent_id"], a["status"]) for a in state["agents"]],
                         [(None, "idle"), ("worker", "working"), (None, "idle")])
        parent = state["agents"][0]
        self.assertEqual((parent["project"], parent["cwd"]), (str(resumed), str(worker_cwd)))
        self.assertEqual(self.snapshot(), state)
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db:
            self.assertEqual(db.execute("SELECT ended_ms, returned_ms, worker_started_ms, parent_started_ms "
                                        "FROM session_activity WHERE session_id='existing'").fetchone(),
                             (base + 10, base + 4, base + 20, base + 5))

    def test_resumed_parent_terminals_survive_early_delivery_and_restart(self):
        self.cli("init")
        base = int(time.time() * 1000) - 1000
        session_start, prompt, end = 0, 1, 3
        cases = {}
        for provider, terminal, expected in ((0, 2, "turn_stop"), (0, 7, "turn_interrupted"),
                                             (1, 2, "turn_stop"), (1, 6, "turn_failed")):
            for with_start in (False, True):
                events = [(end, 10), (prompt, 30), (terminal, 40)]
                if with_start:
                    events.append((session_start, 20))
                for order in itertools.permutations(events):
                    cases[str(len(cases))] = (provider, expected, order)

        def deliver(events):
            with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
                db.executemany(
                    "INSERT INTO inbox(provider, kind, session_id, agent_id, cwd, observed_ms, model) "
                    "VALUES (?, ?, ?, '', ?, ?, ?)",
                    [(provider, kind, session, str(self.root), base + offset,
                      "lead" if kind == prompt else "background" if offset == 40 else "")
                     for session, provider, (kind, offset) in events])
            return {a["session_id"]: (a["status"], a["last_event"], a["last_event_ms"] - base)
                    for a in self.snapshot()["agents"]}

        # Split every observation across process lifetimes. A terminal before
        # the intervening start must survive and must not itself reopen a session.
        for i in range(4):
            rows = deliver((session, provider, order[i]) for session, (provider, _, order) in cases.items()
                           if i < len(order))
            if i == 1:
                for session, (_, _, order) in cases.items():
                    if {offset for _, offset in order[:2]} == {10, 40}:
                        self.assertEqual(rows[session][0], "ended", order)
        for session, (_, expected, order) in cases.items():
            self.assertEqual(rows[session], ("idle", expected, 40), order)
        self.assertEqual({a["model"] for a in self.snapshot()["agents"]}, {"lead"})

        # Legitimate newer work still starts and ignores a replayed terminal.
        rows = deliver((session, provider, event) for session, (provider, _, order) in cases.items()
                       for event in ((prompt, 50), next(e for e in order if e[1] == 40)))
        self.assertEqual(set(rows.values()), {("working", "turn_start", 50)})

    def test_session_start_inherits_only_unfinished_turns_in_any_delivery_order(self):
        self.cli("init")
        base = int(time.time() * 1000) - 1000
        session_start, prompt, stop, end, failure, interrupt = 0, 1, 2, 3, 6, 7
        cases = {}
        for provider, terminals in ((0, (stop, end, interrupt)), (1, (stop, end, failure))):
            for terminal in terminals:
                events = [(prompt, 10), (terminal, 20), (session_start, 30)]
                for resume in (False, True):
                    ordered = events + ([(prompt, 25)] if resume else [])
                    for order in itertools.permutations(ordered):
                        cases[str(len(cases))] = (provider, "working" if resume else "idle", order)

        # Each snapshot drains and closes the database before the next event.
        # No earlier turn event may displace the later session's location.
        newest = self.root / "latest"
        newest.mkdir()
        for i in range(4):
            with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
                db.executemany(
                    "INSERT INTO inbox(provider, kind, session_id, agent_id, cwd, observed_ms) "
                    "VALUES (?, ?, ?, '', ?, ?)",
                    [(provider, kind, session, str(newest if offset == 30 else self.root), base + offset)
                     for session, (provider, _, order) in cases.items() for kind, offset in order[i:i+1]])
            rows = {a["session_id"]: a for a in self.snapshot()["agents"]}
        for session, (_, expected, order) in cases.items():
            row = rows[session]
            self.assertEqual((row["status"], row["last_event"], row["last_event_ms"], row["cwd"]),
                             (expected, "session_start", base + 30, str(newest)), order)

    def test_worker_can_confirm_parent_resumed_without_restarting_its_finished_turn(self):
        self.cli("init")
        base = int(time.time() * 1000) - 1000
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
            db.executemany(
                "INSERT INTO inbox(provider, kind, session_id, agent_id, cwd, observed_ms) "
                "VALUES (0, ?, 'same', ?, ?, ?)",
                [(kind, worker, str(self.root), base + offset) for kind, worker, offset in
                 [(3, "", 10), (7, "", 30), (4, "child", 20), (1, "", 15)]])
        parent, child = self.snapshot()["agents"]
        self.assertEqual((parent["status"], parent["last_event"], parent["last_event_ms"]),
                         ("idle", "turn_interrupted", base + 30))
        self.assertEqual(child["status"], "working")

        # A worker newer than the terminal can also prove resumption. Its
        # placeholder must not erase the stop before the prompt is delivered.
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
            db.executemany(
                "INSERT INTO inbox(provider, kind, session_id, agent_id, cwd, observed_ms) "
                "VALUES (0, ?, 'later', ?, ?, ?)",
                [(kind, worker, str(self.root), base + offset) for kind, worker, offset in
                 [(2, "", 30), (3, "", 10), (4, "child", 40), (1, "", 20), (5, "child", 50)]])
        parent, child = [a for a in self.snapshot()["agents"] if a["session_id"] == "later"]
        self.assertEqual((parent["status"], parent["last_event"], parent["last_event_ms"]),
                         ("idle", "turn_stop", base + 30))
        self.assertEqual(child["status"], "ended")

    def test_resumed_worker_permutations_survive_restarts_and_id_reuse(self):
        self.cli("init")
        for provider_id, provider in enumerate(("codex", "claude")):
            with self.subTest(provider=provider):
                self.check_worker_order(provider_id, provider)

    def check_worker_order(self, provider_id, provider):
        base = int(time.time() * 1000) - 1000
        turn, end, start_worker, stop_worker = 1, 3, 4, 5
        events = ((end, "", 10), (start_worker, "worker", 20), (stop_worker, "worker", 30))
        # Only the resumed start identifies the new project. Neither the old
        # session's end nor the later worker stop has its working directory.
        resumed = self.root / "resumed" / provider
        worker_cwd = resumed / "src"
        worker_cwd.mkdir(parents=True)
        (resumed / ".git").mkdir()

        def deliver(batch):
            with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
                db.executemany(
                    "INSERT INTO inbox(provider, kind, session_id, agent_id, cwd, observed_ms) "
                    "VALUES (?, ?, ?, ?, ?, ?)",
                    [(provider_id, kind, session, worker, str(worker_cwd if offset == 20 else self.root), base + offset)
                     for session, (kind, worker, offset) in batch])
            return {(a["session_id"], a["agent_id"]):
                    (a["status"], a["last_event"], a["last_event_ms"] - base)
                    for a in self.snapshot()["agents"] if a["provider"] == provider}

        # Each snapshot reopens the database. Try every arrival order and
        # every way the consumer can split three events across drains.
        for layout, boundaries in enumerate(((3,), (1, 3), (2, 3), (1, 2, 3))):
            cases = {f"{layout}-{reuse}-{i}": (reuse, order)
                     for reuse in (False, True) for i, order in enumerate(itertools.permutations(events))}
            deliver((session, seed) for session, (reuse, _) in cases.items() if reuse
                    for seed in ((turn, "", 1), (start_worker, "worker", 5)))
            begin = 0
            for finish in boundaries:
                rows = deliver((session, event) for session, (_, order) in cases.items()
                               for event in order[begin:finish])
                begin = finish
            parents = {a["session_id"]: (a["project"], a["cwd"]) for a in self.snapshot()["agents"]
                       if a["provider"] == provider and a["agent_id"] is None}
            for session, (reuse, order) in cases.items():
                with self.subTest(reuse=reuse, order=order, drains=boundaries):
                    self.assertEqual(rows.get((session, "worker")), ("ended", "subagent_stop", 30))
                    self.assertEqual(rows.get((session, None)), ("idle", "subagent_start", 20))
                    self.assertEqual(parents[session], (str(resumed), str(worker_cwd)))
            # A stop only retires starts up to its own time. Reusing this
            # exact ID later must work even if the old stop is replayed.
            rows = deliver((session, event) for session in cases
                           for event in ((start_worker, "worker", 40), events[2]))
            for session in cases:
                self.assertEqual(rows[session, "worker"], ("working", "subagent_start", 40))
                self.assertEqual(rows[session, None], ("idle", "subagent_start", 40))

        # A delayed start from the previous worktree must not replace a newer
        # worker's root. A root cwd needs only one stored path until end.
        rows = deliver([("latest", (turn, "", 1)), ("latest", (start_worker, "new", 40)),
                        ("latest", events[1]), ("latest", events[0])])
        self.assertEqual(rows["latest", None], ("idle", "subagent_start", 40))
        parent = next(a for a in self.snapshot()["agents"]
                      if a["provider"] == provider and a["session_id"] == "latest" and a["agent_id"] is None)
        self.assertEqual((parent["project"], parent["cwd"]), (str(self.root), str(self.root)))
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db:
            location = "SELECT worker_project, worker_cwd FROM session_activity WHERE provider=? AND session_id='latest'"
            self.assertEqual(db.execute(location, (provider_id,)).fetchone(), (str(self.root), None))
            deliver([("latest", (end, "", 50))])
            self.assertEqual(db.execute(location, (provider_id,)).fetchone(), (None, None))

        # A stop by itself does not establish that the parent resumed.
        rows = deliver([("orphan", events[0]), ("orphan", events[2])])
        self.assertEqual(rows["orphan", None], ("ended", "session_end", 10))
        rows = deliver([("orphan", (start_worker, "different", 20))])
        self.assertEqual(rows["orphan", "different"], ("working", "subagent_start", 20))

        # Observations have millisecond resolution. An equal-time stop must
        # win in either arrival order, including after a consumer restart.
        for first, second in ((start_worker, stop_worker), (stop_worker, start_worker)):
            session = f"tie-{first}"
            deliver([(session, (first, "worker", 30))])
            rows = deliver([(session, (second, "worker", 30))])
            self.assertEqual(rows[session, "worker"], ("ended", "subagent_stop", 30))

    def test_interrupt_and_malformed_child_events_cannot_stop_parent(self):
        self.cli("init")
        self.emit("codex", "UserPromptSubmit", self.root)
        self.emit("codex", "SubagentStart", self.root, agent_id="worker")
        self.emit("codex", "Interrupt", self.root, agent_id="worker")
        for malformed in ("x" * 257, "abc\0invisible", 55, {"id": "worker"}):
            self.emit("codex", "Stop", self.root, agent_id=malformed)
        parent, child = self.snapshot()["agents"]
        self.assertEqual((parent["status"], parent["last_event"]), ("working", "turn_start"))
        self.assertEqual((child["status"], child["last_event"]), ("idle", "turn_interrupted"))

    def test_every_hook_dispatches_from_file_input(self):
        # Test the compiled rule tables independently of pipe timing. A hook
        # exits successfully even if it silently drops the event.
        self.cli("init")
        expected = []
        for provider, hooks in EXPECTED_HOOKS.items():
            for event, kind in hooks.items():
                payload = {"hook_event_name": event, "session_id": event, "cwd": str(self.root)}
                if event in ("SubagentStart", "SubagentStop"):
                    payload["agent_id"] = "worker"
                with self.subTest(provider=provider, event=event), tempfile.TemporaryFile() as stream:
                    stream.write(json.dumps(payload).encode())
                    stream.seek(0)
                    result = subprocess.run([BINARY, "hook", provider, "--state-dir", self.state],
                                            stdin=stream, capture_output=True, text=True, check=True, timeout=5)
                    ack = provider == "codex" and event in ("Stop", "SubagentStop")
                    self.assertEqual(result.stdout, "{}\n" if ack else "")
                    self.assertEqual(result.stderr, "")
                expected.append((provider, event, payload.get("agent_id"), kind))
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db:
            self.assertEqual(db.execute("SELECT count(*) FROM inbox").fetchone()[0], len(expected))
        # Replaying a worker start can also create its parent.
        delivered = {(a["provider"], a["session_id"], a["agent_id"], a["last_event"])
                     for a in self.snapshot()["agents"]}
        self.assertEqual(set(expected) - delivered, set())

    def test_codex_hook_policy(self):
        self.cli("init")
        self.emit("codex", "SessionStart", self.root, agent_id="ignored")
        self.emit("codex", "UserPromptSubmit", self.root)
        self.emit("codex", "SubagentStart", self.root, agent_id="astra")
        self.emit("codex", "Interrupt", self.root, agent_id="astra")
        before = self.snapshot()
        self.assertEqual([(a["agent_id"], a["last_event"]) for a in before["agents"]],
                         [(None, "turn_start"), ("astra", "turn_interrupted")])
        for event in ("StopFailure", "SubagentStart", "SubagentStop"):
            self.emit("codex", event, self.root)
        self.assertEqual(self.snapshot(), before)
        # emit also checks that both stop acknowledgements are neutral JSON.
        self.emit("codex", "SubagentStop", self.root, agent_id="astra")
        self.emit("codex", "Stop", self.root)
        self.assertEqual([a["status"] for a in self.snapshot()["agents"]], ["idle", "ended"])
        self.emit("codex", "SessionEnd", self.root, agent_id="ignored")
        self.assertEqual([a["status"] for a in self.snapshot()["agents"]], ["ended", "ended"])

    def test_claude_hook_policy(self):
        self.cli("init")
        self.emit("claude", "SessionStart", self.root, agent_id="ignored")
        self.emit("claude", "UserPromptSubmit", self.root)
        self.emit("claude", "SubagentStart", self.root, agent_id="worker")
        self.emit("claude", "StopFailure", self.root, agent_id="worker", error="TEST_SECRET_ERROR")
        before = self.snapshot()
        self.assertEqual([(a["agent_id"], a["last_event"]) for a in before["agents"]],
                         [(None, "turn_start"), ("worker", "turn_failed")])
        for event in ("Interrupt", "SubagentStart", "SubagentStop"):
            self.emit("claude", event, self.root)
        self.emit("claude", "StopFailure", self.root, agent_id={"id": "worker"})
        self.assertEqual(self.snapshot(), before)
        # Claude's stop hooks must exit quietly, including worker returns.
        self.emit("claude", "SubagentStop", self.root, agent_id="worker")
        self.emit("claude", "Stop", self.root)
        self.assertEqual([a["status"] for a in self.snapshot()["agents"]], ["idle", "ended"])
        self.emit("claude", "SessionEnd", self.root, agent_id="ignored")
        self.assertEqual([a["status"] for a in self.snapshot()["agents"]], ["ended", "ended"])
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db:
            self.assertNotIn("TEST_SECRET_ERROR", "\n".join(db.iterdump()))

    def test_drained_pipe_waits_for_complete_json_without_needing_eof(self):
        self.cli("init")
        payload = json.dumps({"session_id": "held", "hook_event_name": "Stop",
                              "cwd": str(self.root)}).encode()
        for data, expected in ((payload[:-1], b""), (payload + b"{}", b""), (payload, b"{}")):
            with self.subTest(length=len(data)), subprocess.Popen(
                    [BINARY, "hook", "codex", "--state-dir", self.state],
                    stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE) as child:
                child.stdin.write(data)
                child.stdin.flush()
                # Keep the writer open until the hook exits on its own deadline.
                try:
                    self.assertEqual(child.wait(timeout=2), 0)
                finally:
                    if child.poll() is None:
                        child.kill()
                self.assertEqual(child.stdout.read().strip(), expected)
                self.assertEqual(child.stderr.read(), b"")
                with closing(sqlite3.connect(self.state / "world.sqlite3")) as db:
                    rows = list(db.execute("SELECT session_id FROM inbox"))
                    self.assertEqual(rows, [("held",)] if expected else [])

    def test_first_launch_retries_parallel_wal_setup(self):
        # Get the same private file permissions as a real launch (including
        # Windows ACLs), then recreate the very first rollback-journal open.
        self.cli("init")
        database = self.state / "world.sqlite3"
        database.write_bytes(b"")
        with concurrent.futures.ThreadPoolExecutor(max_workers=4) as threads:
            with closing(sqlite3.connect(database)) as db:
                db.execute("PRAGMA user_version=0")
                db.execute("BEGIN IMMEDIATE")
                launches = [threads.submit(self.cli, "init") for _ in range(4)]
                time.sleep(.15)
                db.commit()
            for launch in launches:
                launch.result()
        with closing(sqlite3.connect(database)) as db:
            self.assertEqual(db.execute("PRAGMA journal_mode").fetchone(), ("wal",))
            self.assertEqual(db.execute("PRAGMA user_version").fetchone(), (1,))
            self.assertEqual(db.execute("SELECT revision FROM world").fetchall(), [(0,)])
            self.assertEqual(db.execute("PRAGMA quick_check").fetchone(), ("ok",))

    def test_watch_observes_another_consumers_revision_promptly(self):
        with ExitStack() as stack:
            reader = stack.enter_context(concurrent.futures.ThreadPoolExecutor(max_workers=1))
            watcher = stack.enter_context(subprocess.Popen(
                [BINARY, "watch", "--state-dir", self.state], stdout=subprocess.PIPE, stderr=subprocess.PIPE))
            stack.callback(watcher.kill)
            self.assertEqual(json.loads(reader.submit(watcher.stdout.readline).result(timeout=3))["revision"], 0)
            # Publish a competing drain atomically so the watcher cannot win
            # the inbox race. Waiting for the five-second stale check is too late.
            with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
                db.execute("INSERT INTO projects VALUES (?, 1, 1)", (str(self.root),))
                db.execute("UPDATE world SET revision=1")
            snapshot = json.loads(reader.submit(watcher.stdout.readline).result(timeout=2))
            self.assertEqual(snapshot["revision"], 1)
            self.assertEqual(snapshot["projects"][0]["root"], str(self.root))

    def test_multiple_hook_writers_and_consumers(self):
        self.concurrent_hook_delivery("UserPromptSubmit")

    @unittest.skipUnless(os.name == "nt", "Windows pipe acknowledgments")
    def test_concurrent_stop_acknowledgments_and_storage(self):
        self.concurrent_hook_delivery("Stop")

    @unittest.skipUnless(os.name == "nt", "Windows writer admission")
    def test_windows_writer_borrows_unused_input_time_and_still_times_out(self):
        self.cli("init")
        database = self.state / "world.sqlite3"
        for session in ("released", "held"):
            with self.subTest(session=session), ExitStack() as stack:
                data = stack.enter_context(tempfile.TemporaryFile())
                data.write(json.dumps({"session_id": session, "cwd": str(self.root),
                                       "hook_event_name": "Stop"}).encode())
                data.seek(0)
                reader = stack.enter_context(concurrent.futures.ThreadPoolExecutor(max_workers=1))
                with windows_hook_gate(database):
                    child = stack.enter_context(subprocess.Popen(
                        [BINARY, "hook", "codex", "--state-dir", self.state],
                        stdin=data, stdout=subprocess.PIPE, stderr=subprocess.PIPE))
                    stack.callback(child.kill)
                    # Wait for the parser, so process startup does not count as contention.
                    self.assertEqual(reader.submit(child.stdout.readline).result(timeout=3).strip(), b"{}")
                    if session == "released":
                        with self.assertRaises(subprocess.TimeoutExpired):
                            child.wait(timeout=.50)
                    else:
                        self.assertEqual(child.wait(timeout=1.5), 0)
                self.assertEqual(child.wait(timeout=2), 0)
                self.assertEqual((child.stdout.read(), child.stderr.read()), (b"", b""))
                with closing(sqlite3.connect(database)) as db:
                    self.assertEqual(db.execute("SELECT session_id FROM inbox").fetchall(), [("released",)])

    def concurrent_hook_delivery(self, event):
        self.cli("init")
        expected = [f"parallel-{i}" for i in range(64)]
        ack = "{}\n" if event == "Stop" else ""

        def submit(session):
            payload = json.dumps({"session_id": session, "cwd": str(self.root), "hook_event_name": event})
            start = time.monotonic()
            reply = self.cli("hook", "codex", data=payload)
            return reply, round((time.monotonic() - start) * 1000)

        with concurrent.futures.ThreadPoolExecutor(max_workers=8) as threads:
            replies = dict(zip(expected, threads.map(submit, expected)))
            wrong_reply = {s for s, (r, _) in replies.items() if r.stdout != ack}
            self.assertEqual([s for s, (r, _) in replies.items() if r.stderr], [])
            # Distinguish hooks that failed to enqueue from concurrent drain errors.
            with closing(sqlite3.connect(self.state / "world.sqlite3")) as db:
                queued = [row[0] for row in db.execute("SELECT session_id FROM inbox")]
                missing_ms = {s: replies[s][1] for s in expected if s not in queued}
                self.assertCountEqual(queued, expected,
                                      f"{event} incorrect replies: {sorted(wrong_reply)}, missing event times (ms): {missing_ms}")
                self.assertFalse(wrong_reply)
            snapshots = list(threads.map(lambda _: self.snapshot(), range(3)))
        final = self.snapshot()
        self.assertEqual(len(final["agents"]), 64)
        self.assertTrue(all(len(s["agents"]) <= 64 for s in snapshots))
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
            self.assertEqual(db.execute("SELECT count(*) FROM inbox").fetchone()[0], 0)

    def test_burst_survives_a_brief_writer_lock(self):
        self.cli("init")
        start = threading.Event()

        def submit(session):
            self.assertTrue(start.wait(timeout=3))
            self.emit("codex", "Stop", self.root, session)

        with concurrent.futures.ThreadPoolExecutor(max_workers=8) as threads:
            # Keep pool startup outside the simulated transaction.
            burst = [threads.submit(submit, f"burst-{i}") for i in range(8)]
            with closing(sqlite3.connect(self.state / "world.sqlite3")) as db:
                db.execute("BEGIN IMMEDIATE")
                started = time.monotonic()
                start.set()
                time.sleep(.11)
                db.commit()
                held_ms = round((time.monotonic() - started) * 1000)
            for future in burst:
                future.result()
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db:
            self.assertCountEqual([row[0] for row in db.execute("SELECT session_id FROM inbox")],
                                  [f"burst-{i}" for i in range(8)], f"Writer held for {held_ms} ms")
        self.assertEqual(len(self.snapshot()["agents"]), len(burst))

    @unittest.skipUnless(os.name == "posix", "POSIX process suspension")
    def test_delayed_hook_burst_retries_after_writer_releases(self):
        self.cli("init")
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, ExitStack() as stack:
            sessions = [f"delayed-{i}" for i in range(8)]
            inputs = []
            for session in sessions:
                data = stack.enter_context(tempfile.TemporaryFile())
                data.write(json.dumps({"session_id": session, "cwd": str(self.root),
                                       "hook_event_name": "Stop"}).encode())
                data.seek(0)
                inputs.append(data)

            children = []
            db.execute("BEGIN IMMEDIATE")
            started = time.monotonic()
            for data in inputs:
                child = stack.enter_context(subprocess.Popen(
                    [BINARY, "hook", "codex", "--state-dir", self.state],
                    stdin=data, stdout=subprocess.PIPE, stderr=subprocess.PIPE))
                stack.callback(child.kill)
                children.append(child)
            # Count the controller's own scheduling delays toward the pause.
            # Resume after the 250 ms sleep budget but before the 400 ms deadline.
            launched = time.monotonic()
            resume_at = launched + .27
            time.sleep(.06)
            for child in children:
                child.send_signal(signal.SIGSTOP)
            for child in children:
                _, status = os.waitpid(child.pid, os.WUNTRACED)
                self.assertTrue(os.WIFSTOPPED(status), "Hook exited before the simulated pause")
            db.commit()
            time.sleep(max(0, resume_at - time.monotonic()))
            for child in children:
                child.send_signal(signal.SIGCONT)
            resumed = time.monotonic()
            for child in children:
                self.assertEqual(child.communicate(timeout=2), (b"{}\n", b""))
                self.assertEqual(child.returncode, 0)
            self.assertCountEqual([row[0] for row in db.execute("SELECT session_id FROM inbox")], sessions,
                                  f"Launch {(launched - started)*1000:.0f} ms, "
                                  f"resumed {(resumed - started)*1000:.0f} ms after first launch")

    def test_last_reported_models_remain_scoped_to_each_character(self):
        self.cli("init")
        self.emit("codex", "SessionStart", self.root, model="gpt-6.2-sol")
        self.emit("codex", "SubagentStart", self.root, agent_id="child", model="gpt-6.2-astra")
        self.emit("codex", "Stop", self.root, model="gpt-6-luna")
        self.emit("claude", "SessionStart", self.root, model="claude-opus-5")
        self.emit("claude", "SubagentStart", self.root, agent_id="claude-child")
        self.emit("claude", "UserPromptSubmit", self.root, model="not a model")
        actual = {(a["provider"], a["agent_id"]): a["model"] for a in self.snapshot()["agents"]}
        self.assertEqual(actual, {("codex", None): "gpt-6.2-sol", ("codex", "child"): "gpt-6.2-astra",
                                  ("claude", None): "claude-opus-5", ("claude", "claude-child"): ""})

    def test_stale_agent_recovers_on_activity(self):
        self.cli("init")
        self.emit("codex", "UserPromptSubmit", self.root)
        # Age the event before projection so every stored timestamp agrees.
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
            db.execute("UPDATE inbox SET observed_ms = 1")
        self.assertEqual(self.snapshot()["agents"][0]["status"], "stale")
        self.emit("codex", "SessionStart", self.root)
        self.assertEqual(self.snapshot()["agents"][0]["status"], "idle")
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
            db.execute("UPDATE agents SET last_event_ms = 1")
        self.assertEqual(self.snapshot()["agents"][0]["status"], "stale")
        self.emit("codex", "UserPromptSubmit", self.root)
        self.assertEqual(self.snapshot()["agents"][0]["status"], "working")

    def test_hooks_fail_open_with_invalid_or_busy_storage(self):
        for payload in ["not-json", '{"hook_event_name":"Unknown"}', " " * (1024 * 1024 + 1)]:
            reply = self.cli("hook", "codex", data=payload)
            self.assertEqual((reply.stdout, reply.stderr), ("", ""))
        self.emit("codex", "UserPromptSubmit", self.root)
        self.assertFalse(self.state.exists())

        self.cli("init")
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
            db.execute("BEGIN IMMEDIATE")
            start = time.monotonic()
            self.emit("claude", "UserPromptSubmit", self.root)
            self.assertLess(time.monotonic() - start, 1)
        self.assertEqual(self.snapshot()["agents"], [])
        if os.name == "nt":
            return  # POSIX permission bits do not represent a Windows DACL.
        self.state.chmod(0o755)
        self.emit("claude", "UserPromptSubmit", self.root)
        self.state.chmod(0o700)
        self.assertEqual(self.snapshot()["agents"], [])

    def test_unicode_paths_and_invalid_events(self):
        self.state = self.root / "état 世界"
        project = self.root / "résumé 世界"
        project.mkdir()
        self.cli("init")
        self.emit("codex", "SessionStart", project)
        for invalid in ["relative", "bad\x00path", 42]:
            raw = json.dumps(dict(hook_event_name="SessionStart", cwd=invalid, session_id="bad"))
            self.cli("hook", "codex", data=raw)
        self.assertEqual([a["cwd"] for a in self.snapshot()["agents"]], [str(project)])

    @unittest.skipUnless(sys.platform == "win32" or sys.platform.startswith("linux"), "desktop paths")
    def test_platform_state_location(self):
        base = self.root / "local data"
        env = dict(os.environ, LOCALAPPDATA=str(base), XDG_STATE_HOME=str(base))
        subprocess.run([BINARY, "init"], check=True, env=env, timeout=5)
        state = base / ("Agent World" if os.name == "nt" else "agent-world")
        self.assertTrue((state / "world.sqlite3").is_file())
        if os.name == "nt":
            # A newly created state directory must have a protected (non-inheriting) ACL.
            self.assertTrue(protected_windows_dacl(state), "Expected a non-null protected DACL")
        else:
            env.update(HOME=str(base), XDG_STATE_HOME="relative")
            subprocess.run([BINARY, "init"], check=True, env=env, timeout=5)
            self.assertTrue((base / ".local/state/agent-world/world.sqlite3").is_file())

    def test_early_worker_does_not_mask_its_parent_turn(self):
        self.cli("init")
        self.emit("codex", "UserPromptSubmit", self.root, model="lead")
        self.emit("codex", "SubagentStart", self.root, agent_id="worker", model="worker")
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
            db.execute("UPDATE inbox SET seq=3, observed_ms=observed_ms-100 WHERE agent_id=''")
        parent, worker = self.snapshot()["agents"]
        self.assertEqual((parent["status"], parent["model"]), ("working", "lead"))
        self.assertEqual((worker["status"], worker["model"]), ("working", "worker"))

    def test_bounded_queue(self):
        self.cli("init")
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
            db.executemany("INSERT INTO inbox(provider,kind,session_id,agent_id,cwd,observed_ms)"
                           " VALUES(0,1,?,'',?,0)",
                           [(f"queued-{i}", str(self.root)) for i in range(4096)])
        self.emit("codex", "UserPromptSubmit", self.root, session="overflow")
        with closing(sqlite3.connect(self.state / "world.sqlite3")) as db, db:
            self.assertEqual(db.execute("SELECT count(*) FROM inbox").fetchone()[0], 4096)
            self.assertEqual(db.execute("SELECT count(*) FROM inbox WHERE session_id = 'overflow'").fetchone()[0], 0)


if __name__ == "__main__":
    unittest.main(verbosity=2)
