"""GUI launch with an isolated HOME, native executable and env-based CLI wrappers."""
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile


def executable(path, contents):
    path.write_text(contents)
    path.chmod(0o700)


def exercise(binary):
    with tempfile.TemporaryDirectory(prefix="aw gui ") as tmp:
        home = Path(tmp).resolve()
        tools = home / ".local/bin"
        tools.mkdir(parents=True)
        project = home / "project"
        project.mkdir()
        (project / "AGENTS.md").touch()
        env = dict(HOME=str(home), PATH=".:/usr/bin:/bin:", PYTHONDONTWRITEBYTECODE="1")

        def probe(mode):
            subprocess.run([binary, "--probe-launch", mode, project], cwd=project, env=env,
                           check=True, timeout=8)

        (tools / "codex").symlink_to(binary)
        probe("native")
        (tools / "codex").unlink()
        for tool in ("codex", "claude"):
            executable(tools / tool, "#!/usr/bin/env aw-test-interpreter\n")
        # Neither a relative directory nor an empty PATH entry should select
        # an interpreter from the project.
        executable(project / "aw-test-interpreter", "#!/bin/sh\ntouch picked-project\nexit 1\n")
        probe("missing")
        fixture = Path(__file__).resolve().with_name("test_character_workflows.py")
        command = shlex.join([sys.executable, str(fixture), "--fixture"])
        executable(tools / "aw-test-interpreter",
                   '#!/bin/sh\ntool=${1##*/}\nshift\n' + f'exec {command} "$tool" "$@"\n')
        probe("wrapper")
        assert not (project / "picked-project").exists()


if __name__ == "__main__":
    exercise(Path(sys.argv[1]).resolve())
