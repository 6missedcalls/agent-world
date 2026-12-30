"""Exercise the actual release gates offline with forged settings and assets."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import yaml


ROOT = Path(__file__).resolve().parents[1]
WORKFLOWS = ROOT / ".github/workflows"
REPO = "6missedcalls/agent-world"
SHA = "f" * 40
TARGETS = {"macos-15": "macos-universal", "ubuntu-24.04": "linux-x64", "windows-2022": "windows-x64"}
CHECKS = ["Repository hygiene and OKF documentation"] + [f"desktop ({os_name})" for os_name in TARGETS]


def workflow(name):
    # BaseLoader keeps the GitHub key "on" and string-valued inputs intact.
    return yaml.load((WORKFLOWS / (name + ".yml")).read_text(), Loader=yaml.BaseLoader)


def snippet(step):
    return step["run"].split("python3 -I - <<'PY'\n", 1)[1].split("\nPY\n", 1)[0]


def protected_settings():
    settings = {
        "immutable-releases": {"enabled": True},
        "actions/permissions": {"enabled": True, "sha_pinning_required": True, "allowed_actions": "selected"},
        "actions/permissions/selected-actions": {"github_owned_allowed": True, "verified_allowed": False,
                                                 "patterns_allowed": []},
        "actions/policies": {"policies": [{"id": 7, "source_type": "Repository", "enforcement": "active"}]},
        "actions/runners": {"total_count": 0},
        "actions/workflows?per_page=100": {"total_count": 3, "workflows": [
            {"path": ".github/workflows/" + name + ".yml", "id": i, "state": "active"}
            for i, name in enumerate(("release", "sign-macos", "desktop"), 1)]},
        "actions/policies/7": {
            "enforcement": "active",
            "conditions": {"workflow_path": {"include": ["~ALL"], "exclude": []}},
            "rules": [
                {"type": "restrict_actions_actors", "parameters": {
                    "allowed_actors": [{"id": 75198764, "type": "User"}]}},
                {"type": "restrict_action_events", "parameters": {
                    "allowed_events": ["push", "workflow_dispatch", "workflow_call"]}},
                {"type": "require_lockfile"},
            ],
        },
        "actions/permissions/workflow": {"default_workflow_permissions": "read",
                                         "can_approve_pull_request_reviews": False},
        "actions/permissions/fork-pr-contributor-approval": {"approval_policy": "all_external_contributors"},
        "rules/branches/main": [
            {"type": "deletion"}, {"type": "non_fast_forward"}, {"type": "update"},
            {"type": "required_status_checks", "parameters": {
                "strict_required_status_checks_policy": True,
                "required_status_checks": [{"context": key, "integration_id": 15368} for key in CHECKS]}},
        ],
    }
    for name in ("release-policy", "macos-signing", "release"):
        key = "environments/" + name
        settings[key] = {"can_admins_bypass": False, "deployment_branch_policy": {"custom_branch_policies": True},
                         "protection_rules": [{"type": "required_reviewers", "prevent_self_review": False,
                                               "reviewers": [{"type": "User", "reviewer": {"id": 75198764}}]}]}
        settings[key + "/deployment-branch-policies"] = {
            "total_count": 1, "branch_policies": [{"name": "main", "type": "branch"}]}
    return settings


class PolicyTests(unittest.TestCase):
    def test_pins_and_triggers(self):
        triggers = {"desktop": {"push", "workflow_call", "workflow_dispatch"},
                    "release": {"workflow_dispatch"}, "sign-macos": {"workflow_call"}}
        self.assertEqual({p.stem for p in WORKFLOWS.glob("*.y*ml")}, set(triggers))
        for name, events in triggers.items():
            data = workflow(name)
            self.assertEqual(set(data["on"]), events)
            for job in data["jobs"].values():
                if job.get("uses") != "./.github/workflows/sign-macos.yml":
                    self.assertNotIn("secrets", job)
                if "uses" in job:
                    self.assertIn(job["uses"], {"./.github/workflows/desktop.yml", "./.github/workflows/sign-macos.yml"})
                    continue
                self.assertIn(job["runs-on"], {*TARGETS, "${{ matrix.os }}"})
                for step in job["steps"]:
                    script = step.get("run", "")
                    self.assertNotIn("${{", script, "Pass dynamic input via the environment")
                    if script and step.get("shell") != "pwsh":
                        subprocess.run(["bash", "-n"], text=True, input=script, check=True)
                    if "uses" not in step:
                        continue
                    action = step["uses"]
                    self.assertRegex(action, r"^actions/(checkout|setup-python|upload-artifact|download-artifact|attest)@[a-f0-9]{40}$")
                    args = step["with"]
                    if action.startswith("actions/checkout@"):
                        self.assertEqual(args["persist-credentials"], "false")
                        if "ref" in args:
                            self.assertRegex(args["ref"], r"^[0-9a-f]{40}$")
                    if action.startswith("actions/download-artifact@"):
                        self.assertEqual(args["digest-mismatch"], "error")
                        self.assertFalse({"run-id", "github-token", "pattern", "repository"} & args.keys())
                        self.assertTrue("artifact-ids" in args or "name" in args)

    def test_only_desktop_checks_can_run_on_the_protected_candidate_branch(self):
        for name in ("desktop", "release", "sign-macos"):
            for key, job in workflow(name)["jobs"].items():
                with self.subTest(workflow=name, job=key):
                    gate = job["if"]
                    terms = {term.strip() for term in gate.split("&&")}
                    self.assertTrue({"github.repository_owner_id == '75198764'",
                                     "github.actor_id == '75198764'", "github.triggering_actor == '6missedcalls'"} <= terms)
                    if name == "desktop":
                        self.assertIn(f"github.repository == '{REPO}-private' && github.repository_id == '1498447939'", gate)
                        self.assertIn(f"github.repository == '{REPO}' && github.repository_id == '1516337599'", gate)
                        self.assertIn("(github.event_name == 'push' || github.event_name == 'workflow_dispatch')", terms)
                        self.assertIn("github.repository_id == '1498447939' && github.event.repository.private", gate)
                        self.assertIn("github.repository_id == '1516337599' && !github.event.repository.private && github.ref_protected", gate)
                        self.assertEqual(gate.count("||"), 3)
                        self.assertIn("(github.ref == 'refs/heads/main' || (github.ref == 'refs/heads/release-candidate' && !github.event.repository.private && github.ref_protected))", gate)
                    else:
                        self.assertIn(f"github.repository == '{REPO}'", terms)
                        self.assertIn("github.ref == 'refs/heads/main'", terms)
                        self.assertNotIn("||", gate)
                        self.assertTrue({"github.event_name == 'workflow_dispatch'", "github.run_attempt == 1",
                                         "!github.event.repository.private", "github.ref_protected",
                                         "github.repository_id == '1516337599'"} <= terms)

    def test_lockfile_matches_every_action_and_upstream_identity(self):
        ids = {"actions/attest": 760701061, "actions/checkout": 197814629,
               "actions/download-artifact": 192626254, "actions/setup-python": 192625525,
               "actions/upload-artifact": 192625955}
        lock = yaml.safe_load((WORKFLOWS / "actions.lock").read_text())
        refs = {}
        for path in WORKFLOWS.glob("*.y*ml"):
            refs[path.relative_to(ROOT).as_posix()] = sorted({
                step["uses"] for job in workflow(path.stem)["jobs"].values()
                for step in job.get("steps", []) if "uses" in step})
        self.assertEqual(lock["workflows"], refs)
        self.assertEqual(set(lock["dependencies"]), set().union(*refs.values()))
        for name, pin in lock["dependencies"].items():
            action, sha = name.split("@")
            self.assertEqual(pin["commit"], "sha1-" + sha)
            self.assertEqual(pin["repo_id"], ids[action])
            self.assertEqual(pin["owner_id"], 44036562)
            self.assertRegex(pin["ref"], r"^v\d+\.\d+\.\d+$")

    def test_hygiene_passes_before_any_desktop_build(self):
        jobs = workflow("desktop")["jobs"]
        self.assertEqual(jobs["desktop"]["needs"], "knowledge")
        scan = next(step["run"] for step in jobs["knowledge"]["steps"] if "Gitleaks" in step.get("name", ""))
        self.assertNotIn("api.github.com", scan)
        self.assertIn("github.com/gitleaks/gitleaks/releases/download/v8.30.1/gitleaks_8.30.1_linux_x64.tar.gz", scan)
        self.assertLess(scan.index("sha256sum -c -"), scan.index("tar xzf"))
        self.assertIn("551f6fc83ea457d62a0d98237cbad105af8d557003051f41f3e7ca7b3f2470eb", scan)

    def test_depot_runs_development_tests_without_release_authority(self):
        path = ROOT / ".depot/workflows/desktop.yml"
        data = yaml.load(path.read_text(), Loader=yaml.BaseLoader)
        self.assertEqual(set(data["on"]), {"push", "workflow_dispatch"})
        self.assertEqual(data["on"]["push"], {"branches": ["release-candidate"]})
        self.assertEqual(data["permissions"], {"contents": "read"})
        self.assertEqual(set(data["jobs"]), {"desktop"})
        job = data["jobs"]["desktop"]
        self.assertEqual(job["if"], f"github.repository == '{REPO}' && github.actor == '6missedcalls'")
        for field in ("environment", "permissions", "secrets", "uses"):
            self.assertNotIn(field, job)
        self.assertNotIn("secrets.", str(data))
        self.assertEqual(job["runs-on"], "${{ matrix.runner }}")
        self.assertEqual(job["strategy"]["matrix"]["include"], [
            {"runner": "depot-ubuntu-24.04-8", "system": "Linux/x86_64"},
            {"runner": "depot-macos-15", "system": "Darwin/arm64"},
        ])
        expected = workflow("desktop")["jobs"]["desktop"]["steps"][:2]
        self.assertEqual(job["steps"][:2], expected)
        for step in job["steps"][2:]:
            self.assertNotIn("uses", step)
            self.assertNotIn("${{", step["run"])
            subprocess.run(["bash", "-n"], input=step["run"], text=True, check=True)

    def test_desktop_jobs_are_read_only(self):
        data = workflow("desktop")
        self.assertEqual(data["on"]["push"], {"branches": ["release-candidate"]})
        self.assertEqual(data["permissions"], {"contents": "read"})
        self.assertNotIn("secrets.", str(data))
        for job in data["jobs"].values():
            self.assertNotIn("environment", job)
            self.assertNotIn("permissions", job)
        job = data["jobs"]["desktop"]
        self.assertEqual({v["os"]: v["target"] for v in job["strategy"]["matrix"]["include"]}, TARGETS)
        for step in job["steps"]:
            if step.get("uses", "").startswith("actions/upload-artifact@"):
                self.assertIn("github.ref == 'refs/heads/release-candidate'", job["if"])
                self.assertNotIn("pull_request", step["if"])
            if step.get("with", {}).get("repository") == "microsoft/vcpkg":
                self.assertEqual(step["with"]["ref"], json.loads((ROOT / "vcpkg.json").read_text())["builtin-baseline"])

    def test_private_installer_downloads_are_separate_from_signing_inputs(self):
        steps = workflow("desktop")["jobs"]["desktop"]["steps"]
        uploads = [s for s in steps if s.get("uses", "").startswith("actions/upload-artifact@")]
        assets = next(step for step in steps if "Read the private staging copy" in step.get("name", ""))
        self.assertNotIn("runner.os", assets["if"])
        windows, candidate, private = uploads
        # The job enforces the protected ref. A second main-only filter here
        # used to discard both installers and force a duplicate desktop build.
        self.assertEqual(windows["if"], "runner.os == 'Windows' && github.run_attempt == 1")
        self.assertEqual(candidate["if"], "runner.os == 'Linux' && github.run_attempt == 1")
        self.assertIn("github.ref == 'refs/heads/main'", private["if"])
        installer = next(s for s in steps if "test_windows_install.ps1" in s.get("run", ""))
        self.assertLess(steps.index(installer), steps.index(windows))
        self.assertIn("NotSigned", installer["run"])
        self.assertIn("runner.os == 'Windows'", windows["if"])
        self.assertIn("github.run_attempt == 1", windows["if"])
        self.assertEqual(windows["with"]["name"], "candidate-windows-x64-1")
        self.assertEqual(windows["with"]["path"], "dist/AgentWorld-Setup.exe")
        self.assertEqual(windows["with"]["if-no-files-found"], "error")
        self.assertEqual(candidate["with"]["path"].splitlines(), ["dist/*.zip", "dist/*.deb"])
        self.assertEqual(private["with"]["path"].splitlines(),
                         ["dist/AgentWorld.dmg", "dist/AgentWorld-amd64.deb"])
        self.assertIn("runner.os != 'Windows'", private["if"])
        self.assertIn("runner.os == 'Linux'", candidate["if"])
        self.assertIn("github.event.repository.private &&", private["if"])
        self.assertTrue(private["with"]["name"].startswith("private-test-"))
        for name in ("release", "sign-macos"):
            self.assertNotIn("private-test-", str(workflow(name)))

    def test_all_desktops_validate_the_full_test_report_before_staging(self):
        steps = workflow("desktop")["jobs"]["desktop"]["steps"]
        runs = [step.get("run", "") for step in steps]
        report = next(i for i, run in enumerate(runs) if "--output-junit tests.xml" in run)
        check = runs.index("python script/verify_before_release.py --check-report build-ci/tests.xml")
        stage = next(i for i, run in enumerate(runs) if run.startswith("cmake --install"))
        self.assertIn("ctest --test-dir build-ci", runs[report])
        self.assertLess(report, check)
        self.assertLess(check, stage)
        for i in (report, check):
            self.assertNotIn("if", steps[i])
            self.assertNotIn("continue-on-error", steps[i])

    def test_draft_links_are_explicitly_passed_across_the_workflow_boundary(self):
        caller = workflow("release")["jobs"]["sign"]
        callee = workflow("sign-macos")
        name = "AW_DRAFT_LINKS"
        reference = "${{ secrets.AW_DRAFT_LINKS }}"
        self.assertEqual(caller["secrets"], {name: reference})
        self.assertEqual(callee["on"]["workflow_call"]["secrets"], {name: {"required": "true"}})
        signer = callee["jobs"]["sign"]
        self.assertEqual(signer["environment"], "macos-signing")
        self.assertEqual(signer["steps"][0]["env"]["DRAFT_LINKS"], reference)

    def test_only_the_owner_mac_can_publish(self):
        jobs = workflow("release")["jobs"]
        self.assertEqual(set(jobs), {"policy", "sign", "verify-mac", "provenance"})
        self.assertEqual(jobs["sign"]["needs"], "policy")
        self.assertEqual(jobs["sign"]["uses"], "./.github/workflows/sign-macos.yml")
        self.assertEqual(jobs["verify-mac"]["needs"], "sign")
        self.assertEqual(jobs["provenance"]["needs"], "verify-mac")
        self.assertEqual(jobs["provenance"]["environment"], "release")
        self.assertEqual(jobs["provenance"]["permissions"],
                         {"contents": "read", "attestations": "write", "id-token": "write"})
        self.assertIn("needs.verify-mac.outputs.artifact", str(jobs["provenance"]))
        self.assertNotIn("actions/checkout", str(jobs["provenance"]))
        self.assertNotIn("secrets.", str(jobs["policy"]))
        self.assertNotIn("actions/checkout", str(jobs["policy"]))
        sign = workflow("sign-macos")["jobs"]["sign"]
        self.assertEqual(sign["environment"], "macos-signing")
        self.assertIn("github.workflow_ref == '" + REPO + "/.github/workflows/release.yml@refs/heads/main'", sign["if"])
        self.assertNotIn("actions/checkout", str(sign))
        for job in [*jobs.values(), sign]:
            self.assertEqual(job["permissions"]["contents"], "read")
            for name in ("windows-signing", "gh release", "codesign --sign"):
                self.assertNotIn(name, str(job))
            self.assertNotIn("secrets[", str(job))
            if job is sign or job is jobs["sign"]:
                self.assertEqual(str(job).count("secrets."), 1)
                self.assertNotIn("GH_TOKEN", str(job))
            else:
                self.assertNotIn("secrets.", str(job))
        steps = str(jobs["verify-mac"]["steps"])
        self.assertLess(steps.index("owner.verify_bundle"), steps.index("sh script/quick-install.sh"))
        for guard in ('stapler validate "$dmg"', 'stapler validate "$app"',
                      'stapler validate "$RUNNER_TEMP/installer/Applications/Agent World/$VERSION/Agent World.app"',
                      "spctl --assess", "codesign --verify", "release_mac.py --verify"):
            self.assertIn(guard, steps)

    def test_staged_assets_are_bound_to_commit_and_owner_digest(self):
        import sys
        with patch.object(sys, "path", [str(ROOT), *sys.path]):
            from script import private_release as owner
        script = snippet(workflow("sign-macos")["jobs"]["sign"]["steps"][0])
        files = {n: n.encode() for n in owner.payloads("0.0.1")}
        digests = {n: "sha256:" + owner.digest(data) for n, data in files.items()}
        files["SHA256SUMS"] = owner.checksums(digests, "0.0.1", {"head_sha": SHA, "id": 5})
        files["SHA256SUMS.sig"] = b"verified separately"
        ids = {name: i for i, name in enumerate(files, 1)}
        env = dict(ASSETS=json.dumps(ids), MANIFEST=owner.digest(files["SHA256SUMS"]), GITHUB_SHA=SHA,
                   GITHUB_REPOSITORY=REPO, VERSION="0.0.1")
        host = "https://release-assets.githubusercontent.com/github-production-release-asset/1516337599/"
        links = {str(i): f"{host}{i}?sp=r" for i in ids.values()}
        env["DRAFT_LINKS"] = json.dumps(links)
        def download(args, stdout, input, stderr):
            self.assertEqual(args[:2], ["curl", "-qfs"])
            self.assertNotIn("-L", args)
            self.assertNotIn(host, str(args))
            self.assertNotIn("DRAFT_LINKS", os.environ)
            url = input.decode().strip().split('"')[1]
            ident = next(key for key, value in links.items() if value == url)
            stdout.write(files[list(files)[int(ident)-1]])
            return subprocess.CompletedProcess(args, 0)
        def verify(**changes):
            with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ, dict(env, **changes)), \
                    patch.object(subprocess, "run", side_effect=download):
                cwd = os.getcwd()
                try:
                    os.chdir(tmp)
                    exec(script, {})
                finally:
                    os.chdir(cwd)
        verify()
        for invalid in ("http://example.org", host+"1?sp=rw", host+'1?sp=r\noutput="oops"',
                        host.replace("1516337599", "3")+"1?sp=r", host.replace(".com", ".com.example")+"1?sp=r"):
            with self.assertRaises(SystemExit):
                verify(DRAFT_LINKS=json.dumps({**links, "1":invalid}))
        with self.assertRaises(SystemExit):
            verify(DRAFT_LINKS="{}")
        for changes in (dict(MANIFEST="a"*64), dict(GITHUB_SHA="b"*40), dict(VERSION="../out"),
                        dict(ASSETS="{}"), dict(ASSETS=json.dumps({**ids, "../out": 33})),
                        dict(ASSETS=json.dumps({**ids, "AgentWorld.dmg": "shell"}))):
            with self.subTest(changes=changes), self.assertRaises(SystemExit):
                verify(**changes)
        files["AgentWorld-amd64.deb"] += b"x"
        with self.assertRaisesRegex(SystemExit, "digest"):
            verify()
        files["AgentWorld-amd64.deb"] = files["AgentWorld-amd64.deb"][:-1]
        files["AgentWorld-Setup.exe"] += b"x"
        with self.assertRaisesRegex(SystemExit, "digest"):
            verify()
        self.assertIn(f"-eq {len(files)}", str(workflow("release")["jobs"]["provenance"]["steps"]))

    def test_protection_gate_rejects_unsafe_settings(self):
        import sys
        with patch.object(sys, "path", [str(ROOT), *sys.path]):
            from script import private_release as owner

        def check(settings):
            with patch.object(owner, "api", side_effect=settings.__getitem__):
                owner.controls(public=True)

        check(protected_settings())
        for path, bad in (
            (("immutable-releases", "enabled"), False),
            (("actions/permissions", "sha_pinning_required"), False),
            (("actions/permissions", "allowed_actions"), "all"),
            (("actions/permissions/selected-actions", "verified_allowed"), True),
            (("actions/permissions/selected-actions", "patterns_allowed"), ["extra/*"]),
            (("actions/policies", "policies", 0, "enforcement"), "disabled"),
            (("actions/policies/7", "conditions", "workflow_path", "exclude"), ["release.yml"]),
            (("actions/policies/7", "rules", 0, "parameters", "allowed_actors", 0, "id"), 1),
            (("actions/policies/7", "rules", 1, "parameters", "allowed_events"), ["pull_request", "push"]),
            (("actions/policies/7", "rules", 2, "type"), "other"),
            (("actions/permissions/workflow", "default_workflow_permissions"), "write"),
            (("actions/permissions/fork-pr-contributor-approval", "approval_policy"), "first_time_contributors"),
            (("rules/branches/main", 1, "type"), "other"),
            (("rules/branches/main", 3, "parameters", "strict_required_status_checks_policy"), False),
            (("rules/branches/main", 3, "parameters", "required_status_checks", 0, "integration_id"), 999),
            (("rules/branches/main", 2, "type"), "other"),
            (("environments/release-policy/deployment-branch-policies", "total_count"), 2),
            (("environments/release", "can_admins_bypass"), True),
            (("environments/macos-signing", "can_admins_bypass"), True),
            (("environments/release/deployment-branch-policies", "branch_policies", 0, "type"), "tag"),
            (("environments/macos-signing", "protection_rules", 0, "prevent_self_review"), True),
            (("environments/release", "protection_rules", 0, "reviewers", 0, "reviewer", "id"), 42),
            (("environments/release", "protection_rules", 0, "reviewers", 0, "type"), "Team"),
            (("environments/release", "protection_rules", 0, "reviewers"), []),
        ):
            settings = protected_settings()
            item = settings
            for key in path[:-1]:
                item = item[key]
            item[path[-1]] = bad
            with self.subTest(path=path), self.assertRaises(ValueError):
                check(settings)

    def test_workflow_checks_public_rules_without_secrets(self):
        code = snippet(workflow("release")["jobs"]["policy"]["steps"][0])
        rules = protected_settings()["rules/branches/main"]
        for count in range(len(rules) + 1):
            with patch.dict(os.environ, GITHUB_REPOSITORY=REPO, clear=True), \
                    patch.object(subprocess, "check_output", return_value=json.dumps(rules[:count])):
                if count == len(rules):
                    exec(code, {})
                else:
                    with self.assertRaises(SystemExit):
                        exec(code, {})

    def test_version_gate_rejects_stale_commits_existing_labels_and_failed_lookups(self):
        script = workflow("release")["jobs"]["policy"]["steps"][1]["run"]
        with tempfile.TemporaryDirectory() as folder:
            gh = Path(folder, "gh")
            gh.write_text("""#!/bin/sh
case "$2" in
  */branches/main) echo "$HEAD" ;;
  */contents/*) echo 'project(AgentWorld VERSION 1.2.3 LANGUAGES CXX)' ;;
  */git/matching-refs/*) echo "$REF"; exit "$STATUS" ;;
  *) exit 1 ;;
esac
""")
            gh.chmod(0o755)
            env = dict(PATH=folder + os.pathsep + os.defpath, GITHUB_SHA=SHA, HEAD=SHA,
                       VERSION="1.2.3", GITHUB_REPOSITORY=REPO, REF="refs/tags/v1.2.30", STATUS="0")
            for changes in ({}, {"HEAD": "stale"}, {"VERSION": "1.2.4"}, {"STATUS": "1"},
                            {"VERSION": "1.2.3$(false)"}, {"REF": "refs/tags/v1.2.3"}):
                result = subprocess.run(["bash", "-c", script], cwd=folder, env={**env, **changes},
                                        capture_output=True)
                self.assertEqual(result.returncode == 0, not changes, (changes, result.stderr))

    def test_release_version_matches_the_guide_and_manifest(self):
        version = json.loads((ROOT / "vcpkg.json").read_text())["version-string"]
        cmake = (ROOT / "CMakeLists.txt").read_text()
        self.assertIn(f"project(AgentWorld VERSION {version} LANGUAGES CXX)",
                      cmake.splitlines())
        self.assertIn('AGENT_WORLD_VERSION="${PROJECT_VERSION}"', cmake)
        handshake = (ROOT / "src/references/codex_skills.hpp").read_text()
        self.assertIn("AGENT_WORLD_VERSION", handshake)
        self.assertNotRegex(handshake, r'"version":\s*"\d+\.\d+\.\d+"')
        guide = (ROOT / "QUICKSTART.md").read_text()
        for target in ("linux-x64", "macos-universal", "source"):
            self.assertIn(f"agent-world-{version}-{target}.zip", guide)
        self.assertNotIn("windows-x64.zip", guide)
        self.assertIn("AgentWorld-Setup.exe", guide)
        self.assertIn("SmartScreen", guide)
        self.assertIn(f"gh release download v{version} ", guide)

    def test_python_wheels_have_hashes(self):
        def lines(name):
            return [line for line in (ROOT / "script" / name).read_text().splitlines()
                    if line and not line.startswith("#")]
        locked = lines("knowledge-ci.txt")
        self.assertEqual([line.split()[0] for line in locked], lines("knowledge-requirements.txt"))
        for line in locked:
            self.assertRegex(line, r"^\S+==\S+ --hash=sha256:[a-f0-9]{64}$")


if __name__ == "__main__":
    unittest.main()
