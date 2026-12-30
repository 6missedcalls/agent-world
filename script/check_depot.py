#!/usr/bin/env python3
"""Test one committed revision on Depot Linux without granting access to the repository."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory
import time
import xml.etree.ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parent))
from verify_before_release import check_results

ROOT = Path(__file__).resolve().parents[1]


def check(project, revision):
    start = time.monotonic()
    commit = subprocess.check_output(
        ["git", "rev-parse", "--verify", "--end-of-options", revision + "^{commit}"], cwd=ROOT, text=True
    ).strip()
    print(f"Testing Linux x64 at {commit}. Local edits are excluded.", flush=True)
    # Never send the checkout, its Git metadata, local builds or provider state.
    with TemporaryDirectory() as tmp:
        context = Path(tmp) / "context"
        output = Path(tmp) / "output"
        context.mkdir()
        shutil.copyfile(ROOT / "script/depot-linux.Dockerfile", context / "Dockerfile")
        subprocess.run(["git", "archive", "--format=tar", "-o", context / "source.tar", commit],
                       cwd=ROOT, check=True)
        subprocess.run([
            "depot", "build", "--project", project, "--platform", "linux/amd64",
            "--target", "report", "--no-cache-filter", "verify", "--progress", "plain",
            "--output", "type=local,dest=output", "context",
        ], cwd=tmp, check=True)
        if (output / "commit").read_text().strip() != commit:
            raise ValueError("The Depot report belongs to a different revision")
        report = output / "tests.xml"
        check_results(report, apple=False, windows=False)
        count = len(ET.parse(report).findall(".//testcase"))
        dest = ROOT / "reports/depot" / commit
        dest.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(report, dest / "tests.xml")
        print(f"{count} Linux checks passed in {time.monotonic() - start:.1f}s. Report saved in {dest}.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--project", required=True, help="Depot container build project ID")
    parser.add_argument("revision", nargs="?", default="HEAD", help="Commit or ref to test (default HEAD)")
    args = parser.parse_args()
    check(args.project, args.revision)
