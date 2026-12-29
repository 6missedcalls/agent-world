#!/usr/bin/env python3
"""Run consecutive local desktop checks. Never sign, upload or publish a release."""
import argparse
import hashlib
import os
from pathlib import Path
import stat
import subprocess
import sys
from tempfile import TemporaryDirectory
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
SUITES = ("repository", "desktop_assets", "quick_install", "package_release", "distribution",
          "release_policy", "private_release", "knowledge", "verify_before_release")


def fingerprint(root):
    """Include local edits and new source files, even before they are staged."""
    def git(*args):
        return subprocess.check_output(["git", *args], cwd=root)

    digest = hashlib.sha256(git("rev-parse", "HEAD"))
    files = git("ls-files", "--cached", "--others", "--exclude-standard", "-z")
    for name in sorted(set(files.split(b"\0")) - {b""}):
        path = root / os.fsdecode(name)
        digest.update(name + b"\0")
        try:
            mode = path.lstat().st_mode
        except FileNotFoundError:
            digest.update(b"deleted\0")
            continue
        digest.update(str(mode).encode() + b"\0")
        if stat.S_ISLNK(mode):
            digest.update(os.fsencode(os.readlink(path)) + b"\0")
        elif stat.S_ISREG(mode):
            digest.update(hashlib.sha256(path.read_bytes()).digest())
        else:
            raise ValueError(f"Unexpected non-file in source inventory: {path}")
    return digest.hexdigest()


def check_build(build, portable):
    entries = {}
    for line in (build / "CMakeCache.txt").read_text(encoding="utf-8").splitlines():
        key, _, value = line.partition("=")
        entries[key.split(":")[0]] = value
    if (Path(entries["CMAKE_HOME_DIRECTORY"]).resolve() != ROOT or
            entries.get("AGENT_WORLD_BUILD_WINDOW") != "ON" or entries.get("BUILD_TESTING") != "ON" or
            (entries.get("AGENT_WORLD_PORTABLE_HOST_TEST") == "ON") != portable or
            (entries.get("CMAKE_BUILD_TYPE") != "Release" and
             "Release" not in entries.get("CMAKE_CONFIGURATION_TYPES", "").split(";"))):
        raise ValueError(f"Expected a configured Release desktop test build for this checkout at {build}")


def check_results(report, apple, windows):
    required = {"integration", "island-visibility", "character-workflows", "plugin-skills", "prompt-composer",
                "setup-profiles", "setup-wizard", "setup-delivery"}
    if not windows:
        required.add("provider-path")
    if apple:
        required.update(("update-guard", "chat-view", "runner-stale", "runner-restart", "legacy-upgrade", "reference-upgrade"))
    else:
        required.update(("portable-chat", "voice-workflow"))
    cases = ET.parse(report).findall(".//testcase")
    for case in cases:
        if case.get("status") != "run" or any(case.find(tag) is not None for tag in ("skipped", "error", "failure")):
            raise ValueError(f"Test did not pass: {case.get('name')}")
    missing = {"agent-world-" + name for name in required} - {case.get("name") for case in cases}
    if missing:
        raise ValueError("Missing desktop tests: " + ", ".join(sorted(missing)))


def verify(builds, validator):
    def run(*args):
        subprocess.run(args, check=True, cwd=ROOT)

    run("git", "diff", "--check", "HEAD")
    for suite in SUITES:
        if os.name == "nt" and suite == "release_policy":
            print("Windows local run excludes POSIX shell policy tests. Require the Linux policy job.", flush=True)
            continue
        filename = f"test_{suite}.py"
        if not (ROOT / "tests" / filename).is_file():
            raise ValueError(f"Missing test file: {filename}")
        run(sys.executable, "-B", "-m", "unittest", "discover", "-s", "tests", "-p", filename)
    run(sys.executable, "-B", "script/check_knowledge.py", *(["--validator", validator] if validator else []))
    for index, build in enumerate(builds):
        check_build(build, portable=index == 1)
        run("cmake", "--build", build, "--config", "Release", "--parallel", "4")
        with TemporaryDirectory() as folder:
            report = Path(folder) / "tests.xml"
            run("ctest", "--test-dir", build, "-C", "Release", "--no-tests=error", "--output-on-failure",
                "--stop-on-failure", "--parallel", "2", "--output-junit", report)
            check_results(report, sys.platform == "darwin" and index == 0, os.name == "nt")
        if sys.platform == "darwin" and index == 0:
            run("codesign", "--verify", "--deep", "--strict", build / "Agent World.app")


def repeat(passes, run, identity):
    if passes < 2:
        raise ValueError("At least two consecutive passes are required")
    source = identity()
    for number in range(1, passes + 1):
        print(f"Local pass {number}/{passes} on {source}", flush=True)
        run()
        if identity() != source:
            raise ValueError("Source changed during verification. Restart from pass one.")
    print(f"{passes} consecutive local passes on {source}. Hosted and release checks remain separate.")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument("--check-report", type=Path, metavar="JUNIT",
                        help="Only validate a native desktop CTest report, as in the hosted matrix")
    parser.add_argument("build", type=Path, nargs="?", help="Configured native Release desktop build")
    if sys.platform == "darwin":
        parser.add_argument("portable", type=Path, nargs="?", help="Configured portable-host Release desktop build")
    parser.add_argument("--passes", type=int, help="Consecutive local passes (default 2)")
    parser.add_argument("--validator", type=Path, help="Offline copy of the pinned OKF validator")
    args = parser.parse_args(argv)
    if args.check_report is not None:
        if args.build is not None or args.passes is not None or args.validator is not None:
            parser.error("--check-report cannot be combined with local verification arguments")
        try:
            check_results(args.check_report, sys.platform == "darwin", os.name == "nt")
        except (ValueError, OSError, ET.ParseError) as error:
            sys.exit(f"Desktop test report rejected. {error}")
        return
    if not args.build or (sys.platform == "darwin" and not args.portable):
        parser.error("Provide the configured desktop build directories for local verification")
    builds = [args.build.resolve()]
    if sys.platform == "darwin":
        builds.append(args.portable.resolve())
    validator = args.validator.resolve() if args.validator else None
    passes = 2 if args.passes is None else args.passes
    try:
        repeat(passes, lambda: verify(builds, validator), lambda: fingerprint(ROOT))
    except (ValueError, OSError, KeyError, ET.ParseError, subprocess.CalledProcessError) as error:
        sys.exit(f"Local checks stopped. Fix the failure and restart from pass one. {error}")


if __name__ == "__main__":
    main()
