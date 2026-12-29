"""Guard the boundary between local developer state and publishable source."""
from pathlib import Path
import os
import subprocess
import unittest


ROOT = Path(__file__).resolve().parents[1]


def git(*args, stdin=None):
    return subprocess.run(
        ["git", "-c", f"core.excludesFile={os.devnull}", *args],
        cwd=ROOT, input=stdin, stdout=subprocess.PIPE, check=True
    ).stdout


@unittest.skipUnless((ROOT / ".git").exists(), "needs a Git checkout")
class RepositoryTests(unittest.TestCase):
    def test_private_files_and_source_files(self):
        private = {
            "website/src/App.tsx", "build-window/CMakeCache.txt", "build-ci/app", "stage/bin/agent-world", "dist/quick-install.sh",
            "AgentWorld.sln", "Release/agent-world.exe", "AgentWorld.xcodeproj/project.pbxproj",
            "agent-world-0.1.0-linux-x64.zip", "SHA256SUMS", "voice/partial-123/model.bin",
            ".venv/bin/python", ".env.local", ".codex/auth.json", ".claude/settings.local.json",
            ".codex/.codex-global-state.json.bak", ".codex/session_index.jsonl", ".codex/memories/notes.md",
            ".claude/file-history/snapshot", ".claude/session-env/session", ".claude/todos/task.json",
            "local/island-visibility.lock", "local/island-visibility.tmp.123",
            "local/setup-seen-v1/marker", "local/world.sqlite3-wal", "local/characters.json", "local/runner.sock",
            "local/followup-1.plist.sending", "local/followup-2.plist.draft", "local/island-42.collection",
            "local/island-42.companion", "local/codex-project-links.tsv", "local/adult-mode",
            "ORCHESTRATOR-HANDOFF.md", "voice/ggml-tiny.bin",
            ".codex/environments/environment.toml", "NOTES.md", "review.md", "docs/draft.md",
            "probe.py", "debug.sh", "helper.ps1", "trial.command", "reports/summary.md",
            "scratch/demo.cpp", "tmp/repro.py", "script/profile.local.py", "tests/debug.local.sh",
            "assets/icons/source.png", "assets/icons/agent-world.ico", "assets/icons/AgentWorld.icns",
            "assets/Jersey10-Regular.ttf", "assets/icons/agent-world.png", "agent-world-assets-v1.zip",
            "clips/demo.mp4", "screen.MOV", "tests/capture.webm", "AuthKey_EXAMPLE.p8", "release.keychain-db", "profiles/test.provisionprofile",
        }
        public = {
            "LICENSE", ".env.example", ".github/workflows/desktop.yml", "CMakeLists.txt",
            "release", "script/private_release.py", "README.md", "SECURITY.md", "THIRD_PARTY.md", "CONTRIBUTING.md", "Install Agent World.command",
            ".github/pull_request_template.md", "knowledge/guide/chat.md", "assets/icons/README.md",
            ".agents/skills/example/SKILL.md", ".claude/skills/example/SKILL.md", ".codex/agents/example.toml",
            ".github/workflows/release.yml", ".github/workflows/sign-macos.yml", "QUICKSTART.md",
            "script/quick-install.sh", "script/package_release.py", "tests/test_release_policy.py",
            "assets/manifest.json", "script/desktop_assets.py", "script/hooks",
            "script/build_and_run.sh", "src/apple/Info.plist.in", "src/pets/companion.cpp",
            "src/references/references.cpp", "third_party/md4c/LICENSE.md", "knowledge/index.md",
        }
        data = b"".join(path.encode() + b"\0" for path in private | public)
        ignored = git("check-ignore", "--no-index", "-z", "--stdin", stdin=data)
        self.assertEqual(set(ignored.decode().rstrip("\0").split("\0")), private)

    def test_script_entry_points(self):
        """Keep one-off scripts out of the tool directory, including after a rename."""
        paths = [Path(os.fsdecode(p)) for p in git("ls-files", "-z").split(b"\0") if p]
        entry_points = [p for p in paths if p.parts[0] in {"script", "cmake", ".github"}
                        or p.suffix == ".md" or p.name in {"CMakeLists.txt", "install", "release", "Install Agent World.command"}]
        references = {p: (ROOT / p).read_text(encoding="utf-8") for p in entry_points
                      if (ROOT / p).is_file() and not (ROOT / p).is_symlink()}
        for path in paths:
            if path.parts[0] != "script" or not (ROOT / path).is_file():
                continue
            with self.subTest(tool=path):
                self.assertTrue(any(path.as_posix() in text.replace("\\", "/")
                                    for other, text in references.items() if other != path),
                                f"Document or reference {path} from a maintained entry point")

    def test_packaged_licenses_use_consistent_line_endings(self):
        files = ("LICENSE", "assets/OFL.txt", "third_party/md4c/LICENSE.md",
                 "third_party/boost/NOTICE.txt", "third_party/raylib/NOTICE.txt",
                 "third_party/whisper.cpp/NOTICE.txt")
        for name in files:
            with self.subTest(name=name):
                self.assertEqual(git("check-attr", "eol", "--", name), f"{name}: eol: lf\n".encode())

    def test_no_tracked_files_match_repository_ignores(self):
        tracked = git("ls-files", "--cached", "--ignored", "-z", "--exclude-per-directory=.gitignore")
        present = [os.fsdecode(raw) for raw in tracked.split(b"\0") if raw and (ROOT / os.fsdecode(raw)).exists()]
        self.assertEqual(present, [], "Check tracked files against the repository's ignore rules")

    def test_source_is_text_only(self):
        for raw in git("ls-files", "--cached", "-z").split(b"\0"):
            if not raw:
                continue
            name = os.fsdecode(raw)
            path = ROOT / name
            with self.subTest(file=name):
                self.assertFalse(path.is_symlink(), "Review source links before distribution")
                if not path.exists():  # Locally removed files awaiting staging.
                    continue
                self.assertFalse(name.startswith("docs/"), "Put documentation in the knowledge bundle")
                self.assertNotIn(path.suffix.lower(), {".mp4", ".mov", ".png", ".gif", ".jpg", ".webp",
                                                        ".ttf", ".ico", ".icns", ".zip", ".exe", ".pdf"})
                data = path.read_bytes()
                self.assertFalse(b"\0" in data, "Unexpected binary file")
                self.assertFalse(data.startswith(b"version https://git-lfs.github.com/spec/"))
                data.decode("utf-8")


if __name__ == "__main__":
    unittest.main()
