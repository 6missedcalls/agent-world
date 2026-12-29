"""Exercise the owner release command without network, credentials or a real tag."""
from contextlib import ExitStack
from io import BytesIO
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

from script import private_release as ship

SHA = "a" * 40
VERSION = ship.mac.dist.release.project_version()
USER = {"id": ship.OWNER}
REPO = {"id": ship.REPO_ID, "owner": USER, "full_name": ship.PRIVATE_REPO, "private": True,
        "default_branch": "main", "permissions": {"admin": True}}
RUN = {"id": 123, "head_sha": SHA, "repository": REPO, "head_repository": REPO,
       "head_branch": "main", "actor": USER, "triggering_actor": USER, "event": "push",
       "workflow_id": ship.WORKFLOW, "path": ship.DESKTOP, "run_attempt": 1,
       "status": "completed", "conclusion": "success"}


def archive(files):
    buf = BytesIO()
    with zipfile.ZipFile(buf, "w") as z:
        for name, data in files.items():
            ship.mac.dist.entry(z, name, data, 0o644)
    return buf.getvalue()


class OwnerRelease(unittest.TestCase):
    def setUp(self):
        self.stack = ExitStack()
        self.addCleanup(self.stack.close)
        self.stack.enter_context(patch("builtins.print"))
        self.gh = self.stack.enter_context(patch.object(ship, "gh", side_effect=AssertionError("unexpected gh")))
        self.api = self.stack.enter_context(patch.object(ship, "api", side_effect=AssertionError("unexpected API")))
        self.folder = Path(self.stack.enter_context(tempfile.TemporaryDirectory()))

    def test_local_identity(self):
        with patch.object(ship.sys, "platform", "darwin"), patch.object(ship.mac, "output") as git:
            for marker in ("CI", "GITHUB_ACTIONS", "RUNNER_ENVIRONMENT", "GH_TOKEN", "GITHUB_TOKEN"):
                with self.subTest(marker=marker), patch.dict(os.environ, {marker: "1"}, clear=True), self.assertRaises(ValueError):
                    ship.local_commit(VERSION)
            with patch.dict(os.environ, {}, clear=True):
                for version in ("v0.0.1", "../0.0.1", "1.2.3"):
                    with self.assertRaises(ValueError):
                        ship.local_commit(version)
                git.assert_not_called()
                git.side_effect = ["main", " M file", "main", "", SHA]
                with self.assertRaises(ValueError):
                    ship.local_commit(VERSION)
                self.assertEqual(ship.local_commit(VERSION), SHA)

    def test_owner_alone_on_exact_private_main(self):
        good = {"/user": USER, "": REPO, "branches/main": {"commit": {"sha": SHA}},
                "collaborators?affiliation=all&per_page=100": [USER], "invitations": [], "keys": [],
                "immutable-releases": {"enabled": True}}
        for path, forged in [("/user", {"id": 2}), ("", dict(REPO, private=False)), ("", dict(REPO, id=2)),
                             ("", dict(REPO, full_name=ship.REPO)),
                             ("branches/main", {"commit": {"sha": "b"*40}}), ("keys", [1]), ("invitations", [1]),
                             ("collaborators?affiliation=all&per_page=100", [USER, {"id": 2}]),
                             ("immutable-releases", {"enabled": False})]:
            self.api.side_effect = lambda key="": forged if path == key else good[key]
            with self.subTest(path=path), self.assertRaises(ValueError):
                ship.access(SHA)
        self.api.side_effect = lambda key="": good[key]
        ship.access(SHA)

    def test_owner_must_be_the_only_main_and_tag_bypass(self):
        settings = {}
        sets = []
        settings["rulesets?includes_parents=false&per_page=100"] = sets
        for number, target, ref, rule in ((1, "branch", "refs/heads/main", "update"), (2, "tag", "~ALL", "creation"),
                                          (3, "branch", "refs/heads/release-candidate", "update")):
            sets.append(dict(id=number, target=target, enforcement="active"))
            settings[f"rulesets/{number}"] = dict(sets[-1], conditions={"ref_name": {"include": [ref], "exclude": []}},
                                                 bypass_actors=[dict(actor_type="User", actor_id=75198764, bypass_mode="always")],
                                                 rules=[{"type": rule}])
        self.api.side_effect = settings.__getitem__
        ship.owner_rules()
        for path, bad in (
            (("rulesets/3", "bypass_actors", 0, "actor_id"), 123),
            (("rulesets/1", "bypass_actors", 0, "actor_id"), 123),
            (("rulesets/1", "bypass_actors", 0, "actor_type"), "Integration"),
            (("rulesets/1", "conditions", "ref_name", "exclude"), ["refs/heads/main"]),
            (("rulesets/2", "enforcement"), "disabled"),
            (("rulesets/2", "conditions", "ref_name", "include"), ["refs/tags/dev*"]),
            (("rulesets/2", "rules", 0, "type"), "deletion"),
            (("rulesets/2", "bypass_actors"), []),
            (("rulesets/2", "bypass_actors"), settings["rulesets/2"]["bypass_actors"] * 2),
        ):
            item = settings
            for key in path[:-1]:
                item = item[key]
            before = item[path[-1]]
            item[path[-1]] = bad
            with self.subTest(path=path), self.assertRaises(ValueError):
                ship.owner_rules()
            item[path[-1]] = before
        del settings["rulesets/2"]["bypass_actors"]
        with self.assertRaises(ValueError):
            ship.owner_rules()

    def test_draft_or_tag_cannot_be_reused(self):
        self.api.side_effect = [[{"ref": "refs/tags/v0.0.1"}], []]
        self.gh.side_effect = [json.dumps([[], [{"tag_name": "v0.0.1"}]])]
        for _ in range(2):
            with self.assertRaises(ValueError):
                ship.unused("v0.0.1")

    def test_run_provenance_and_matrix(self):
        for fields in (dict(triggering_actor={"id": 2}), dict(actor={"id": 2}), dict(event="pull_request"),
                       dict(head_sha="b"*40), dict(head_branch="dev"), dict(run_attempt=2),
                       dict(head_repository={"id": 1}), dict(workflow_id=2), dict(conclusion="failure")):
            with self.subTest(fields=fields), self.assertRaises(ValueError):
                ship.checks(dict(RUN, **fields), SHA)
        jobs = [dict(name=name, labels=[label], runner_group_name="GitHub Actions", head_sha=SHA,
                     run_id=123, run_attempt=1, status="completed", conclusion="success")
                for name, label in ship.CHECKS.items()]
        self.api.side_effect = None
        self.api.return_value = {"jobs": jobs, "total_count": len(jobs)}
        ship.checks(RUN, SHA)
        for bad in (jobs[:-1], jobs[1:]+[jobs[1]], jobs[1:]+[dict(jobs[0], conclusion="skipped")],
                    jobs[1:]+[dict(jobs[0], runner_group_name="self-hosted")]):
            self.api.return_value = {"jobs": bad, "total_count": len(bad)}
            with self.assertRaises(ValueError):
                ship.checks(RUN, SHA)

    def test_promoted_candidate_uses_one_verified_build_without_dispatch(self):
        repo = dict(REPO, id=ship.PUBLIC_ID, private=False)
        run = dict(RUN, repository=repo, head_repository=repo, head_branch="release-candidate", workflow_id=42)
        jobs = [dict(name=name, labels=[label], runner_group_name="GitHub Actions", head_sha=SHA,
                     run_id=123, run_attempt=1, status="completed", conclusion="success")
                for name, label in ship.CHECKS.items()]
        files = [dict(name=name, expired=False) for name in (ship.WINDOWS, ship.LINUX)]
        self.api.side_effect = [{"workflow_runs": [run]}, {"total_count": 4, "jobs": jobs},
                                {"total_count": 2, "artifacts": files}]
        self.assertEqual(ship.build_run(SHA, False, 42, True), (run, files))
        self.assertEqual(self.api.call_args_list[0].args,
                         (f"actions/workflows/42/runs?head_sha={SHA}&per_page=1",))
        self.assertTrue(all(len(c.args) == 1 for c in self.api.call_args_list))
        for bad in [dict(head_branch="other"), dict(head_sha="b"*40), dict(run_attempt=2),
                    dict(head_repository=REPO), dict(actor={"id": 3}), dict(event="pull_request")]:
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                ship.check_run(dict(run, **bad), SHA, 42, True)
        with self.assertRaises(ValueError):
            ship.check_run(dict(RUN, head_branch="release-candidate"), SHA)
        ship.check_run(dict(run, head_branch="main", event="workflow_dispatch"), SHA, 42, True)

    def test_no_dispatch_on_dry_run(self):
        self.api.side_effect = [{"workflow_runs": []}]
        with self.assertRaisesRegex(ValueError, "No current build"):
            ship.build_run(SHA, True)
        self.assertEqual(self.api.call_count, 1)
        self.assertEqual(len(self.api.call_args.args), 1)

    def test_dry_run_needs_both_live_candidates_from_this_attempt(self):
        for windows in ([], [{"name": "candidate-windows-x64-2", "expired": False}],
                        [{"name": ship.WINDOWS, "expired": True}], [{"name": ship.WINDOWS, "expired": False}]):
            artifacts = [{"name": ship.LINUX, "expired": False}, *windows]
            self.api.side_effect = [{"workflow_runs": [RUN]}, {"total_count": len(artifacts), "artifacts": artifacts}]
            with self.subTest(windows=windows), patch.object(ship, "checks"):
                if windows and windows[0] == {"name": ship.WINDOWS, "expired": False}:
                    self.assertEqual(ship.build_run(SHA, True), (RUN, artifacts))
                else:
                    with self.assertRaisesRegex(ValueError, "No current build"):
                        ship.build_run(SHA, True)

    def test_package_verification(self):
        assets = ship.mac.dist.desktop_assets.NAME
        prefix = "agent-world-" + VERSION
        source = {assets: b"art", prefix+"/CMakeLists.txt": b"reviewed"}
        files = {assets: b"art", prefix+"-source.zip": archive(source), ship.mac.dist.DEB: b"!<arch>\nfixture",
                 prefix+"-linux-x64.zip": archive({"agent-world/VERSION": (VERSION+"\n").encode()})}
        origin = dict(id=123, head_sha=SHA, head_branch="main", repository_id=ship.REPO_ID, head_repository_id=ship.REPO_ID)

        installer = b"MZ" + bytes(58) + (64).to_bytes(4, "little") + b"PE\0\0"
        win_files = {ship.mac.dist.EXE: installer}

        def collect(count=1, windows_count=1, windows_fields=None, **overrides):
            data = archive(files)
            win_data = archive(win_files)
            self.gh.side_effect = [data, win_data]
            artifact = dict(name=ship.LINUX, workflow_run=origin, id=9, expired=False,
                            size_in_bytes=len(data), digest="sha256:"+ship.digest(data))
            windows = dict(artifact, name=ship.WINDOWS, id=10, size_in_bytes=len(win_data),
                           digest="sha256:"+ship.digest(win_data))
            windows.update(windows_fields or {})
            artifact.update(overrides)
            with tempfile.TemporaryDirectory() as tmp:
                ship.collect(Path(tmp), RUN, [windows]*windows_count + [artifact]*count
                             + [{"name": "private-test-macos-universal-1"}], VERSION)
                self.assertEqual(set(files) | {ship.mac.dist.EXE}, {p.name for p in Path(tmp).iterdir()})
                self.assertEqual((Path(tmp) / ship.mac.dist.EXE).read_bytes(), installer)

        with patch.dict(ship.mac.dist.desktop_assets.MANIFEST, sha256=ship.digest(b"art")), \
                patch.object(ship.mac.dist, "source_files", return_value={"CMakeLists.txt": (b"reviewed", 0o644)}):
            collect()
            for count in (0, 2):
                with self.assertRaisesRegex(ValueError, ship.WINDOWS):
                    collect(windows_count=count)
            for changed in (dict(digest="sha256:wrong"), dict(expired=True),
                            dict(workflow_run=dict(origin, head_branch="other")),
                            dict(workflow_run=dict(origin, id=999)), dict(workflow_run=dict(origin, head_sha="f"*40))):
                with self.subTest(windows=changed), self.assertRaises(ValueError):
                    collect(windows_fields=changed)
            for invalid in ({"extra.exe": installer}, {ship.mac.dist.EXE: b"bad"},
                            {ship.mac.dist.EXE: installer[:-4]+b"junk"}):
                with patch.dict(win_files, invalid), self.assertRaises(ValueError):
                    collect()
            for fields in (dict(digest="sha256:wrong"), dict(count=2), dict(count=0), dict(expired=True),
                           dict(workflow_run=dict(origin, head_sha="f"*40))):
                with self.subTest(fields=fields), self.assertRaises(ValueError):
                    collect(**fields)
            for key, value, error in (("AgentWorld-Setup.exe", b"bin", "package names"),
                                      (prefix+"-source.zip", archive(dict(source, extra=b"x")), "source export"),
                                      (prefix+"-source.zip", archive({**source, assets: b"bad"}), "Source export"),
                                      (ship.mac.dist.DEB, b"wrong", "Debian"),
                                      (assets, b"other", "asset pack")):
                with patch.dict(files, {key: value}), self.assertRaisesRegex(ValueError, error):
                    collect()

    def test_signed_inventory_binds_every_payload_version_and_revision(self):
        names = ship.payloads(VERSION)
        self.assertEqual(len(names), 10)
        self.assertEqual({n for n in names if n.endswith(".exe") or "windows" in n}, {"AgentWorld-Setup.exe"})
        for name in names:
            (self.folder / name).write_bytes(name.encode())
        installer = "quick-install.sh"
        (self.folder/installer).write_bytes((ship.ROOT/"script"/installer).read_bytes())
        (self.folder/"agent-world.rb").write_text(ship.mac.dist.cask(self.folder/ship.mac.dist.DMG, VERSION))
        manifest = self.folder/"SHA256SUMS"
        manifest.write_bytes(ship.checksums(ship.inventory(self.folder), VERSION, RUN))
        signature = self.folder/"SHA256SUMS.sig"
        signature.write_text("A"*86+"==")
        def check(run=RUN):
            return ship.verify_bundle(self.folder, VERSION, run, "trusted")
        with patch.object(ship.mac.dist, "run") as swift, patch.object(ship.mac, "verify_signatures") as feed:
            self.assertEqual(len(check()), 12)
            self.assertEqual(swift.call_args.args[-3:], ("trusted", "A"*86+"==", manifest))
            feed.assert_called_once_with(self.folder, VERSION, "trusted")
            for run in (dict(RUN, id=456), dict(RUN, head_sha="b"*40)):
                with self.assertRaisesRegex(ValueError, "changed"):
                    check(run)
            for name in names:
                path = self.folder/name
                before = path.read_bytes()
                path.write_bytes(before+b".")
                with self.subTest(asset=name), self.assertRaisesRegex(ValueError, "changed"):
                    check()
                path.write_bytes(before)
            # A later preview can have the same version but different Linux bytes.
            # Even a matching manifest must not allow the previous preview's cask.
            linux = self.folder / f"agent-world-{VERSION}-linux-x64.zip"
            prior_zip, prior_manifest = linux.read_bytes(), manifest.read_bytes()
            linux.write_bytes(b"new preview")
            files = ship.inventory(self.folder)
            manifest.write_bytes(ship.checksums({name: files[name] for name in names}, VERSION, RUN))
            with self.assertRaisesRegex(ValueError, "cask differs"):
                check()
            linux.write_bytes(prior_zip)
            manifest.write_bytes(prior_manifest)
            signature.write_text("bad")
            with self.assertRaisesRegex(ValueError, "signature"):
                check()
            signature.unlink()
            with self.assertRaisesRegex(ValueError, "Incomplete"):
                check()

    def test_private_repo_refuses_publication_before_any_signing_or_writes(self):
        self.api.side_effect = [USER, REPO]
        with patch.object(ship, "local_commit", return_value=SHA), patch.object(ship.mac, "signing_preflight") as key:
            with self.assertRaisesRegex(ValueError, "Publication is disabled"):
                ship.release(VERSION, public=True)
            key.assert_not_called()
        with self.assertRaisesRegex(ValueError, "private build"):
            ship.publish(self.folder, VERSION, RUN, {})
        with self.assertRaisesRegex(ValueError, "Dry runs"):
            ship.release(VERSION, dry=True, public=True)
        self.gh.assert_not_called()

    def test_private_and_dry_runs_never_publish_or_consume_version(self):
        for dry, saved in ((True, 0), (False, 1), (False, 2)):
            with self.subTest(dry=dry, saved=saved), ExitStack() as stack:
                def stub(module, name, value=None):
                    return stack.enter_context(patch.object(module, name, return_value=value))
                stub(ship, "local_commit", SHA)
                stub(ship, "access")
                stub(ship, "controls", {ship.DESKTOP: ship.WORKFLOW})
                stub(ship, "unused")
                stub(ship, "build_run", (RUN, []))
                stub(ship, "collect")
                stub(ship, "checks")
                stub(ship.mac, "build", (self.folder, self.folder))
                stub(ship.mac, "check_app")
                stub(Path, "home", self.folder)
                preflight = stub(ship.mac, "signing_preflight", "signer")
                package = stub(ship.mac, "package")
                stub(ship, "add_support_files")
                sign = stub(ship, "sign_manifest")
                stub(ship, "verify_bundle", {})
                rehearse = stub(ship, "rehearse")
                self.api.side_effect = [RUN]
                ship.release(VERSION, dry=dry)
                self.api.assert_called_once_with("actions/runs/123")
                self.api.reset_mock()
                self.gh.assert_not_called()
                self.assertEqual(rehearse.called, dry)
                for call in (preflight, package, sign):
                    self.assertEqual(call.called, not dry)
                self.assertEqual(len(list(self.folder.rglob("dist"))), saved)

    def test_protected_review_must_be_bound_to_this_commit_and_all_jobs(self):
        repo = dict(REPO, id=ship.PUBLIC_ID, private=False, full_name=ship.REPO)
        review = dict(RUN, path=ship.PUBLIC_WORKFLOW, workflow_id=4, event="workflow_dispatch",
                      repository=repo, head_repository=repo)
        job = dict(head_sha=SHA, runner_group_name="GitHub Actions", conclusion="success")
        for changes, status, valid in (({}, "success", True), ({"head_sha": "b"*40}, "success", False),
                                       ({"run_attempt": 2}, "success", False), ({}, "skipped", False)):
            self.api.side_effect = [{"workflow_run_id":123}, dict(review, **changes),
                                    dict(total_count=4, jobs=[job]*3+[dict(job, conclusion=status)])]
            def verify():
                ship.approve_draft({"assets": [{"id": 8, "name": "SHA256SUMS"}]}, VERSION, SHA,
                                   {"SHA256SUMS": "sha256:"+"e"*64}, 4)
            if valid:
                verify()
                inputs = self.api.call_args_list[0].kwargs["inputs"]
                self.assertEqual(json.loads(inputs["assets"]), {"SHA256SUMS": 8})
                self.assertEqual(inputs["manifest"], "e"*64)
            else:
                with self.assertRaises(ValueError):
                    verify()

    @patch.object(ship.time, "sleep")
    def test_review_lookup_retries_only_transient_not_found(self, sleep):
        failure = ship.subprocess.CalledProcessError
        missing = failure(1, "gh", output=b'{"status":"404"}')
        self.api.side_effect = [missing, RUN]
        self.assertEqual(ship.review_run(123), RUN)
        sleep.assert_called_once_with(3)
        self.assertEqual([call.args for call in self.api.call_args_list], [("actions/runs/123",)] * 2)
        for body in (b'{"status":403}', b"unexpected", None):
            self.api.side_effect = [failure(1, "gh", output=body)]
            with self.assertRaises(failure):
                ship.review_run(123)
        self.api.side_effect = [missing] * 6
        with self.assertRaises(failure):
            ship.review_run(123)
        self.assertEqual(sleep.call_count, 6)

    def test_only_owner_uploaded_files_are_accepted(self):
        asset = dict(name="AgentWorld-Setup.exe", digest="sha256:ok", state="uploaded")
        for uploader in (None, {"id": 42}, USER):
            record = dict(author=USER, draft=True, assets=[dict(asset, uploader=uploader)])
            with self.subTest(uploader=uploader):
                if uploader == USER:
                    ship.verify_release(record, {}, {asset["name"]: asset["digest"]}, True)
                else:
                    with self.assertRaises(ValueError):
                        ship.verify_release(record, {}, {asset["name"]: asset["digest"]}, True)

    def test_review_link_restrictions_and_secret_cleanup(self):
        from datetime import datetime, timedelta, timezone
        until = (datetime.now(timezone.utc)+timedelta(minutes=30)).strftime("%Y-%m-%dT%H:%M:%SZ")
        url = (f"https://release-assets.githubusercontent.com/github-production-release-asset/{ship.PUBLIC_ID}/abc"
               f"?sp=r&spr=https&sr=b&sig=test&se={until}")
        self.assertEqual(ship.validate_asset_url(url), url)
        for bad in (url.replace("sp=r","sp=rw"), url.replace("https:", "http:"),
                    url.replace(".com/", ".com.invalid/"), url.replace(str(ship.PUBLIC_ID), "42"),
                    url.replace(until, "2020-01-01T00:00:00Z"),url + '\n'):
            with self.assertRaises(ValueError):
                ship.validate_asset_url(bad)
        self.api.side_effect = None
        self.api.return_value = {"total_count": 0}
        files = {"SHA256SUMS": "sha256:" + "a"*64}
        with patch.object(ship,"draft_links",return_value={"1":url}), patch.object(ship,"gh") as cli:
            with self.assertRaisesRegex(ValueError, "rejected"):
                with ship.draft_access({"assets":[]},files):
                    raise ValueError("rejected")
            self.assertNotIn(url, str(cli.call_args.args))
            self.assertEqual(json.loads(cli.call_args.kwargs["data"]), {"1":url})
            self.assertEqual(cli.call_args.args[:3], ("secret", "set", "AW_DRAFT_LINKS"))
            self.api.assert_called_with("environments/macos-signing/secrets/AW_DRAFT_LINKS", "DELETE")
            self.api.return_value = {"total_count": 1}
            cli.reset_mock()
            with self.assertRaisesRegex(ValueError, "existing signing"):
                with ship.draft_access({"assets":[]}, files):
                    self.fail("overwrote an existing handoff")
            cli.assert_not_called()

    @patch.object(ship, "draft_access")
    def test_public_draft_rechecked_after_review(self, transfer):
        repo = dict(REPO, id=ship.PUBLIC_ID, private=False, full_name=ship.REPO)
        run = dict(RUN, repository=repo, head_repository=repo)
        files = {"AgentWorld.dmg": "sha256:ok"}
        for tamper in (True, False):
            record, writes = {}, []
            def api(path="", method="GET", **fields):
                if method != "GET":
                    writes.append((path, method))
                if path == "releases":
                    record.update(**fields, author=USER, assets=[], id=1)
                elif path == "releases/1" and method == "PATCH":
                    record.update(**fields, immutable=True)
                elif path == "releases/1" and not record["assets"]:
                    record["assets"] = [{"id": 3, "name": "AgentWorld.dmg", "state": "uploaded",
                                         "uploader": USER, "digest": "sha256:ok"}]
                elif path.startswith("git/matching-refs/"):
                    return []
                elif path.startswith("git/ref/"):
                    return {"object": {"type": "commit", "sha": SHA}}
                elif path.startswith("actions/"):
                    return run
                return record

            def review(*args):
                if tamper:
                    record["assets"][0]["digest"] = "sha256:wrong"
            self.api.side_effect = api
            self.gh.side_effect = None
            with patch.multiple(ship, local_commit=lambda v: SHA, access=lambda *a: None, verify_bundle=lambda *a: files,
                                controls=lambda p: {ship.DESKTOP: 2, ship.PUBLIC_WORKFLOW: 3}, approve_draft=review,
                                unused=lambda t: None, checks=lambda *a: None):
                if tamper:
                    with self.assertRaisesRegex(ValueError, "digest changed"):
                        ship.publish(self.folder, VERSION, run, files)
                    self.assertEqual(writes, [("releases", "POST")])
                else:
                    ship.publish(self.folder, VERSION, run, files)
                    self.assertEqual(writes, [("releases", "POST"), ("releases/1", "PATCH")])
                    self.assertFalse(record["draft"])
                    self.assertFalse(record["prerelease"])
                    self.assertEqual(record["make_latest"], "true")
