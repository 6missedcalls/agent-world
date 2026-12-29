"""Prepare a signed manifest for all three desktops on the owner Mac. Publication has a separate gate."""
import argparse
from contextlib import contextmanager
from datetime import datetime, timezone, timedelta
import http.client
import hashlib
import io
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import time
import zipfile
from urllib.parse import parse_qs, urlsplit

sys.path.insert(0, str(Path(__file__).resolve().parent))
import release_mac as mac

ROOT = mac.dist.ROOT
OWNER = 75198764
REPO = "6missedcalls/agent-world"
PRIVATE_REPO = REPO + "-private"
# Only the CLI selects the private API destination. Public download URLs never change.
API_REPO = REPO
REPO_ID = 1498447939
PUBLIC_ID = 1516337599
WORKFLOW = 455765073
PUBLIC_WORKFLOW = ".github/workflows/release.yml"
DESKTOP = ".github/workflows/desktop.yml"
CHECKS = {"Repository hygiene and OKF documentation": "ubuntu-24.04",
          **{f"desktop ({os})": os for os in ("macos-15", "ubuntu-24.04", "windows-2022")}}
MAX = 256 * 1024 * 1024
LINUX = "candidate-linux-x64-1"
WINDOWS = "candidate-windows-x64-1"


def require(ok, message):
    if not ok:
        raise ValueError(message)


def gh(*args, data=None):
    return subprocess.check_output(["gh", *args], cwd=ROOT, input=data, timeout=180,
                                   env={**os.environ, "GH_HOST": "github.com", "GH_PROMPT_DISABLED": "1"})


def api(path="", method="GET", **fields):
    target = "user" if path == "/user" else f"repos/{API_REPO}" + ("/" + path if path else "")
    args = ["api", "--hostname", "github.com", "--method", method, target]
    if path.endswith("/dispatches") or path.startswith("rulesets"):
        args.extend(("-H", "X-GitHub-Api-Version: 2026-03-10"))
    body = None
    if fields:
        args.extend(("--input", "-"))
        body = json.dumps(fields).encode()
    return json.loads(gh(*args, data=body) or b"null")


def local_commit(version):
    require(sys.platform == "darwin" and not any(k in os.environ for k in (
        "CI", "GITHUB_ACTIONS", "RUNNER_ENVIRONMENT", "GH_TOKEN", "GITHUB_TOKEN")),
        "Run on your Mac with your own GitHub CLI login, outside automation.")
    require(re.fullmatch(mac.dist.release.VERSION, version) and
            version == mac.dist.release.project_version() == json.loads((ROOT/"vcpkg.json").read_bytes())["version-string"],
            "Use the exact three-part version from CMakeLists.txt and vcpkg.json, without v.")
    require(mac.output("git", "branch", "--show-current") == "main" and
            not mac.output("git", "status", "--porcelain", "--untracked-files=all"),
            "Commit and push the reviewed changes on main first.")
    return mac.output("git", "rev-parse", "--verify", "HEAD")


def access(sha, public=False):
    require(api("/user")["id"] == OWNER, "Only the repository owner may release.")
    repo = api()
    require(repo["id"] == (PUBLIC_ID if public else REPO_ID) and repo["owner"]["id"] == OWNER and
            repo["full_name"] == (REPO if public else PRIVATE_REPO) and
            repo["private"] is (not public) and repo["default_branch"] == "main" and repo["permissions"]["admin"],
            "Wrong repository or visibility. Publication is disabled in the private repository.")
    main = api("branches/main")
    require(main["commit"]["sha"] == sha and (not public or main["protected"]),
            "Your checkout must match the expected GitHub main branch.")
    collaborators = api("collaborators?affiliation=all&per_page=100")
    require(len(collaborators) < 100 and [c["id"] for c in collaborators
             if c.get("permissions", {}).get("push", True)] == [OWNER] and
            not api("invitations") and not api("keys"), "Check collaborators, invitations and deploy keys.")
    require(api("immutable-releases")["enabled"], "Immutable releases must be enabled.")
    if public:
        owner_rules()


def owner_rules():
    # GitHub returns bypass lists only to a ruleset writer. Use the local
    # owner's login, never grant a workflow write access to read this field.
    sets = api("rulesets?includes_parents=false&per_page=100")
    require(len(sets) < 100, "Review the full ruleset inventory.")
    protected = [api(f"rulesets/{int(s['id'])}") for s in sets
                 if s["enforcement"] == "active" and s["target"] in ("branch", "tag")]
    owner = [{"actor_type": "User", "actor_id": OWNER, "bypass_mode": "always"}]
    for target, ref, rule in (("branch", "refs/heads/main", "update"),
                              ("branch", "refs/heads/release-candidate", "update"),
                              ("tag", "~ALL", "creation")):
        require(any(s["target"] == target and s["enforcement"] == "active"
                    and s["conditions"] == {"ref_name": {"include": [ref], "exclude": []}}
                    and s.get("bypass_actors") == owner and rule in {r["type"] for r in s["rules"]}
                    for s in protected), f"Require the owner as the sole bypass for {target} {rule}.")


def publication_policy():
    # The Mac can read administration settings without a PAT stored in Actions.
    # Check before signing, before opening a draft and again just before publishing.
    rules = api("rules/branches/main")
    require({"deletion", "non_fast_forward", "update"} <= {r["type"] for r in rules},
            "Protect main against deletion, force pushes and non-owner updates.")
    contexts = {c["context"] for r in rules if r["type"] == "required_status_checks"
                and r["parameters"]["strict_required_status_checks_policy"]
                for c in r["parameters"]["required_status_checks"] if c.get("integration_id") == 15368}
    require(CHECKS.keys() <= contexts, "Require all four checks from GitHub Actions.")
    for name in ("release-policy", "macos-signing", "release"):
        path = "environments/" + name
        env = api(path)
        require(env.get("can_admins_bypass") is False, "Disable administrator bypass on " + name)
        branches = api(path + "/deployment-branch-policies")
        require((env.get("deployment_branch_policy") or {}).get("custom_branch_policies") and
                branches["total_count"] == 1 and
                [(b["name"], b["type"]) for b in branches["branch_policies"]] == [("main", "branch")],
                "Restrict environment to the main branch only.")
        if name != "release-policy":
            reviews = [r for r in env["protection_rules"] if r["type"] == "required_reviewers"]
            require(len(reviews) == 1 and reviews[0].get("prevent_self_review") is False
                    and [(r["type"], r["reviewer"]["id"]) for r in reviews[0]["reviewers"]] == [("User", OWNER)],
                    "Require only the owner's approval for " + name)


def controls(public=False):
    settings = api("actions/permissions")
    require(settings["enabled"] and settings["sha_pinning_required"] and settings["allowed_actions"] == "selected",
            "Require full SHA pins and selected Actions.")
    actions = api("actions/permissions/selected-actions")
    pins = set(re.findall(r"(?m)^\s*(?:- )?uses: (actions/[\w-]+@[0-9a-f]{40})\b", (ROOT/DESKTOP).read_text()))
    if public:
        require(actions["github_owned_allowed"] and not actions["verified_allowed"] and not actions["patterns_allowed"],
                "Only pinned GitHub-owned actions may run in the distribution repository.")
    else:
        require(len(pins) == 3 and not actions["github_owned_allowed"] and not actions["verified_allowed"]
                and set(actions["patterns_allowed"]) == pins, "Only the reviewed desktop Actions may run.")
    token = api("actions/permissions/workflow")
    require(token["default_workflow_permissions"] == "read" and not token["can_approve_pull_request_reviews"]
            and not api("actions/runners")["total_count"], "Require read-only jobs on hosted runners.")
    if public:
        publication_policy()
        require(api("immutable-releases")["enabled"], "Require immutable releases.")
        require(api("actions/permissions/fork-pr-contributor-approval")["approval_policy"] ==
                "all_external_contributors", "Require approval for external contributors.")
    else:
        require(not api("actions/permissions/fork-pr-workflows-private-repos")["run_workflows_from_fork_pull_requests"]
                and api("actions/permissions/access")["access_level"] == "none", "Disable fork builds and sharing.")
    workflows = api("actions/workflows?per_page=100")
    active = {w["path"]: w["id"] for w in workflows["workflows"]
              if w["path"].startswith(".github/") and w["state"] == "active"}
    expected = {DESKTOP, PUBLIC_WORKFLOW, ".github/workflows/sign-macos.yml"} if public else {DESKTOP}
    require(workflows["total_count"] == len(workflows["workflows"]) and set(active) == expected
            and (public or active[DESKTOP] == WORKFLOW), "Unexpected enabled workflows.")
    policies = api("actions/policies")["policies"]
    policy = next((p for p in policies if p["source_type"] == "Repository" and p["enforcement"] == "active"), None)
    require(policy, "Missing owner-only Actions policy.")
    detail = api(f"actions/policies/{int(policy['id'])}")
    rules = {r["type"]: r.get("parameters", {}) for r in detail["rules"]}
    require(detail["enforcement"] == "active" and
            detail["conditions"] == {"workflow_path": {"include": ["~ALL"], "exclude": []}} and
            rules.get("restrict_actions_actors") == {"allowed_actors": [{"id": OWNER, "type": "User"}]} and
            set(rules["restrict_action_events"]["allowed_events"]) ==
            ({"push", "workflow_dispatch", "workflow_call"} if public else {"push", "workflow_dispatch"}) and
            "require_lockfile" in rules, "Require owner-only pushes and manual runs with locked dependencies.")
    return active


def unused(tag):
    refs = api("git/matching-refs/tags/" + tag)
    require(all(r["ref"] != "refs/tags/" + tag for r in refs), "This tag already exists. Never reuse a version.")
    # Draft releases have no tag yet. Include all pages and fail closed on lookup errors.
    releases = json.loads(gh("api", "--hostname", "github.com", "--paginate", "--slurp",
                             f"repos/{API_REPO}/releases?per_page=100"))
    require(not any(item["tag_name"] == tag for page in releases for item in page),
            "An existing release or draft already uses this version. Inspect it in GitHub Releases.")


def check_run(run, sha, workflow=WORKFLOW, public=False):
    branches = {"main", "release-candidate"} if public else {"main"}
    require(run["workflow_id"] == workflow and run["path"] == DESKTOP and
            run["repository"]["id"] == run["head_repository"]["id"] == (PUBLIC_ID if public else REPO_ID) and
            run["repository"]["private"] is (not public) and run["head_branch"] in branches and run["head_sha"] == sha and
            run["actor"]["id"] == run["triggering_actor"]["id"] == OWNER and
            run["event"] in {"push", "workflow_dispatch"} and run["run_attempt"] == 1,
            "Expected an original owner-run desktop build of this exact commit.")


def checks(run, sha, workflow=WORKFLOW, public=False):
    check_run(run, sha, workflow, public)
    require(run["status"] == "completed" and run["conclusion"] == "success", "Desktop integration did not pass.")
    jobs = api(f"actions/runs/{int(run['id'])}/attempts/1/jobs?per_page=100")
    require(jobs["total_count"] == len(jobs["jobs"]) == len(CHECKS)
            and {j["name"] for j in jobs["jobs"]} == set(CHECKS), "Require the complete desktop matrix.")
    for job in jobs["jobs"]:
        require(job["head_sha"] == sha and job["run_id"] == run["id"] and job["run_attempt"] == 1 and
                job["runner_group_name"] == "GitHub Actions" and job["labels"] == [CHECKS[job["name"]]] and
                job["status"] == "completed" and job["conclusion"] == "success",
                "A required hosted job failed, was skipped or ran on the wrong runner.")


def build_run(sha, dry, workflow=WORKFLOW, public=False):
    deadline = time.monotonic() + 3600
    # access() already bound sha to main. Public builds normally come from
    # the protected candidate push. A manual main build can replace expired files.
    branch = "" if public else "branch=main&"
    previous = waiting = None
    while time.monotonic() < deadline:
        runs = api(f"actions/workflows/{workflow}/runs?{branch}head_sha={sha}&per_page=1")["workflow_runs"]
        run = runs[0] if runs else None
        if run and run["id"] != previous:
            check_run(run, sha, workflow, public)
            if run["status"] != "completed":
                if waiting != run["id"]:
                    waiting = run["id"]
                    print(f"Waiting for https://github.com/{API_REPO}/actions/runs/{waiting}", flush=True)
                time.sleep(20)
                continue
            checks(run, sha, workflow, public)
            files = api(f"actions/runs/{int(run['id'])}/artifacts?per_page=100")
            if {LINUX, WINDOWS} <= {a["name"] for a in files["artifacts"] if not a["expired"]}:
                require(files["total_count"] == len(files["artifacts"]), "Incomplete build inventory.")
                return run, files["artifacts"]
        if previous is None:
            require(not dry, "No current build. Run Desktop integration on main before a dry run.")
            previous = run["id"] if run else 0
            print("Requesting a new desktop build of main…", flush=True)
            api(f"actions/workflows/{workflow}/dispatches", "POST", ref="main")
        time.sleep(10)
    raise ValueError("Timed out waiting for a desktop build. No release was published.")


def digest(data):
    return hashlib.sha256(data).hexdigest()


def collect(folder, run, artifacts, version):
    prefix = "agent-world-" + version
    assets = "agent-world-assets-v1.zip"
    source = prefix + "-source.zip"
    # Neither private previews nor CI Mac builds are signing inputs.
    packages = {LINUX: {prefix + "-linux-x64.zip", mac.dist.DEB, assets, source},
                WINDOWS: {mac.dist.EXE}}
    for name, allowed in packages.items():
        candidates = [a for a in artifacts if a["name"] == name]
        require(len(candidates) == 1, f"Expected exactly one {name} artifact.")
        artifact = candidates[0]
        origin = artifact["workflow_run"]
        require(origin["repository_id"] == origin["head_repository_id"] == run["repository"]["id"] and
                origin["id"] == run["id"] and origin["head_sha"] == run["head_sha"]
                and origin["head_branch"] == run["head_branch"] and not artifact["expired"]
                and 0 < artifact["size_in_bytes"] <= MAX, "Wrong artifact origin, expiry or size.")
        data = gh("api", "--hostname", "github.com", f"repos/{API_REPO}/actions/artifacts/{int(artifact['id'])}/zip")
        require(len(data) == artifact["size_in_bytes"] and "sha256:" + digest(data) == artifact["digest"],
                "GitHub artifact digest mismatch.")
        with zipfile.ZipFile(io.BytesIO(data)) as z:
            require(len(z.infolist()) == len(allowed) and set(z.namelist()) == allowed, "Unexpected package names.")
            for item in z.infolist():
                require(item.filename == item.orig_filename and 0 < item.file_size <= MAX and
                        stat.S_IFMT(item.external_attr >> 16) in (0, stat.S_IFREG), "Invalid artifact member.")
                path = folder / item.filename
                contents = z.read(item)
                with path.open("xb") as output:
                    output.write(contents)
    with zipfile.ZipFile(folder / f"{prefix}-linux-x64.zip") as z:
        require(z.namelist().count("agent-world/VERSION") == 1 and z.getinfo("agent-world/VERSION").file_size < 80
                and z.read("agent-world/VERSION") == (version+"\n").encode(), "Mismatched application version.")
    with (folder / mac.dist.DEB).open("rb") as package:
        require(package.read(8) == b"!<arch>\n", "Invalid Debian archive.")
    # NSIS may use a 32-bit bootstrapper for an x64 payload. The Windows job
    # verifies the installed x64 executables against the tested stage.
    with (folder / mac.dist.EXE).open("rb") as package:
        header = package.read(64)
        offset = int.from_bytes(header[60:64], "little")
        require(header.startswith(b"MZ") and 64 <= offset <= MAX - 4, "Invalid Windows installer.")
        package.seek(offset)
        require(package.read(4) == b"PE\0\0", "Invalid Windows installer signature.")
    require(digest((folder/assets).read_bytes()) == mac.dist.desktop_assets.MANIFEST["sha256"], "Wrong asset pack.")
    files = mac.dist.source_files(run["head_sha"], version)
    exported = {f"{prefix}/{name}": item for name, item in files.items()}
    exported[assets] = ((folder/assets).read_bytes(), 0o644)
    with zipfile.ZipFile(folder/source) as z:
        require(len(z.infolist()) == len(exported) and set(z.namelist()) == set(exported),
                "Unexpected source export inventory.")
        for item in z.infolist():
            data, mode = exported[item.filename]
            require(item.orig_filename == item.filename and item.file_size == len(data)
                    and item.external_attr >> 16 == stat.S_IFREG | mode and z.read(item) == data,
                    "Source export differs from the reviewed Git commit.")


def payloads(version):
    return {f"agent-world-{version}-{target}.zip" for target in ("linux-x64", "macos-universal", "source")} | {
        mac.dist.DMG, mac.dist.DEB, mac.dist.EXE, mac.dist.desktop_assets.NAME,
        "quick-install.sh", "agent-world.rb", "appcast.xml"}


def inventory(folder):
    files = {}
    for path in folder.iterdir():
        info = path.lstat()
        require(stat.S_ISREG(info.st_mode) and info.st_nlink == 1 and 0 < info.st_size <= MAX,
                "Invalid release file.")
        files[path.name] = "sha256:" + digest(path.read_bytes())
    return files


def checksums(files, version, run):
    require(set(files) == payloads(version), "Unexpected release inventory.")
    header = f"# {REPO} v{version} {run['head_sha']} Actions run {run['id']}\n"
    return (header + "".join(f"{files[name][7:]}  {name}\n" for name in sorted(files))).encode("ascii")


def add_support_files(folder, version, run):
    (folder / "agent-world.rb").write_text(mac.dist.cask(folder / mac.dist.DMG, version))
    mac.dist.run("/usr/bin/ruby", "-c", folder / "agent-world.rb")
    installer = subprocess.check_output(
        ["git", "--no-replace-objects", "show", run["head_sha"] + ":script/quick-install.sh"], cwd=ROOT)
    (folder / "quick-install.sh").write_bytes(installer)
    (folder / "SHA256SUMS").write_bytes(checksums(inventory(folder), version, run))


def verify_bundle(folder, version, run, key):
    files = inventory(folder)
    require(set(files) == payloads(version) | {"SHA256SUMS", "SHA256SUMS.sig"}, "Incomplete signed release.")
    expected = checksums({name: files[name] for name in payloads(version)}, version, run)
    manifest = folder / "SHA256SUMS"
    require(manifest.read_bytes() == expected, "Release contents changed after signing.")
    signature = (folder / "SHA256SUMS.sig").read_text(encoding="ascii").strip()
    require(re.fullmatch("[A-Za-z0-9+/]{86}==", signature), "Invalid checksum signature.")
    mac.dist.run(mac.XCRUN, "swift", ROOT / "script/verify_mac.swift", key, signature, manifest)
    mac.verify_signatures(folder, version, key)
    require((folder / "quick-install.sh").read_bytes() == (ROOT / "script/quick-install.sh").read_bytes()
            and (folder / "agent-world.rb").read_text() == mac.dist.cask(folder / mac.dist.DMG, version),
            "Installer or cask differs from the reviewed source.")
    return files


def sign_manifest(folder, tools):
    signature = mac.output(tools / "sign_update", "--account", mac.ACCOUNT, "-p", folder / "SHA256SUMS")
    require(re.fullmatch("[A-Za-z0-9+/]{86}==", signature), "Missing checksum signature.")
    (folder / "SHA256SUMS.sig").write_text(signature + "\n", encoding="ascii")


def rehearse(stage, tools, folder, version, run):
    # The test fixture uses a disposable key and an ad hoc app. This path cannot upload or retain assets.
    import runpy
    fixture = runpy.run_path(str(ROOT / "tests/sparkle_feed.py"))
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        key, sign = fixture["verify"](stage / mac.dist.APP, tools, work)
        for name in (mac.dist.DMG, "appcast.xml"):
            shutil.copyfile(work / "feed" / name, folder / name)
        shutil.copyfile(work / "mac.zip", folder / f"agent-world-{version}-macos-universal.zip")
        add_support_files(folder, version, run)
        sign(folder / "SHA256SUMS")
        verify_bundle(folder, version, run, key)


def verify_release(record, expected, files, draft):
    require(record["author"]["id"] == OWNER and record["draft"] is draft and
            all(record.get(k) == v for k, v in expected.items()), "Release metadata changed. Inspect it in GitHub.")
    actual = {a["name"]: a["digest"] for a in record["assets"]
              if a["state"] == "uploaded" and (a.get("uploader") or {}).get("id") == OWNER}
    require(len(record["assets"]) == len(files) and actual == files, "Release asset inventory or digest changed.")


def validate_asset_url(url):
    # Accept only temporary read access to this repository's release storage.
    parsed = urlsplit(url)
    query = parse_qs(parsed.query)
    require(parsed.scheme == "https" and parsed.netloc == "release-assets.githubusercontent.com"
            and not parsed.fragment and not any(ord(c) <= 32 or c in '"\\' for c in url)
            and re.fullmatch(rf"/github-production-release-asset/{PUBLIC_ID}/[a-f0-9-]+", parsed.path)
            and query.get("sp") == ["r"] and query.get("spr") == ["https"]
            and query.get("sr") == ["b"] and query.get("sig") and len(query.get("se", [])) == 1,
            "Expected a read-only GitHub release asset link.")
    expiry = datetime.fromisoformat(query["se"][0].replace("Z", "+00:00"))
    require(timedelta(minutes=5) < expiry - datetime.now(timezone.utc) <= timedelta(hours=2),
            "GitHub returned a link outside the allowed review window.")
    return url


def draft_links(assets):
    # The owner credential is used only for api.github.com. Do not follow the
    # redirect, pass the credential on the command line or send it to Actions.
    auth = gh("auth", "token", "--hostname", "github.com").decode().strip()
    links = {}
    for asset in assets:
        ident = int(asset["id"])
        conn = http.client.HTTPSConnection("api.github.com", timeout=30)
        try:
            conn.request("GET", f"/repos/{REPO}/releases/assets/{ident}", headers={
                "Accept": "application/octet-stream", "User-Agent": "agent-world-release",
                "Authorization": "Bearer " + auth})
            response = conn.getresponse()
            require(response.status == 302, "No short-lived GitHub redirect for this draft asset.")
            links[str(ident)] = validate_asset_url(response.getheader("Location") or "")
        finally:
            conn.close()
    return links


@contextmanager
def draft_access(record, files):
    # Never give the runner a token that can create, edit or publish releases.
    env = "macos-signing"
    name = "AW_DRAFT_LINKS"
    require(re.fullmatch("sha256:[0-9a-f]{64}", files["SHA256SUMS"]), "Expected the signed manifest digest.")
    require(api(f"environments/{env}/secrets")["total_count"] == 0,
            "Review existing signing environment secrets before staging another draft.")
    links = draft_links(record["assets"])
    data = json.dumps(links, separators=(",", ":")).encode()
    require(len(data) < 48 * 1024, "Review links exceed the environment limit.")
    gh("secret", "set", name, "--env", env, "--repo", REPO, data=data)
    try:
        yield
    finally:
        api(f"environments/{env}/secrets/{name}", "DELETE")


def review_run(review):
    # A newly dispatched run can briefly be invisible. Retry its read only.
    for attempt in range(6):
        try:
            return api(f"actions/runs/{review}")
        except subprocess.CalledProcessError as error:
            if attempt == 5 or not error.output:
                raise
            try:
                response = json.loads(error.output)
            except ValueError:
                raise error from None
            if not isinstance(response, dict) or str(response.get("status")) != "404":
                raise
            time.sleep(3)


def approve_draft(record, version, sha, files, workflow):
    # Only the owner Mac publishes. GitHub verifies the exact staged bytes and records provenance.
    inputs = dict(version=version, manifest=files["SHA256SUMS"][7:],
                  assets=json.dumps({a["name"]: a["id"] for a in record["assets"]}))
    result = api(f"actions/workflows/{workflow}/dispatches", "POST", ref="main", inputs=inputs)
    review = int(result["workflow_run_id"])
    print(f"Waiting for protected review https://github.com/{REPO}/actions/runs/{review}", flush=True)
    deadline = time.monotonic() + 7200
    while time.monotonic() < deadline:
        run = review_run(review)
        require(run["id"] == review and run["workflow_id"] == workflow and run["path"] == PUBLIC_WORKFLOW
                and run["event"] == "workflow_dispatch" and run["head_branch"] == "main" and run["head_sha"] == sha
                and run["actor"]["id"] == run["triggering_actor"]["id"] == OWNER and run["run_attempt"] == 1
                and run["repository"]["id"] == run["head_repository"]["id"] == PUBLIC_ID,
                "Unexpected publication review run.")
        if run["status"] == "completed":
            jobs = api(f"actions/runs/{review}/attempts/1/jobs?per_page=100")
            require(run["conclusion"] == "success" and jobs["total_count"] == len(jobs["jobs"]) == 4 and
                    all(j["conclusion"] == "success" and j["head_sha"] == sha and
                        j["runner_group_name"] == "GitHub Actions" for j in jobs["jobs"]),
                    "Publication review failed or a required job was skipped.")
            return
        time.sleep(15)
    raise ValueError("Review timed out. The release remains a draft.")


def publish(folder, version, run, files):
    sha, tag = run["head_sha"], "v" + version
    require(run["repository"]["id"] == PUBLIC_ID and run["repository"]["private"] is False,
            "A private build cannot be published.")
    require(verify_bundle(folder, version, run, mac.public_key()) == files, "Local files changed.")
    url = f"https://github.com/{REPO}/releases/download/{tag}"
    notes = (f"Built from `{sha}`.\n\n[Mac · Apple silicon and Intel]({url}/{mac.dist.DMG}) · "
             f"[Ubuntu 24.04 · x64]({url}/{mac.dist.DEB}) · "
             f"[Windows · x64 unsigned installer]({url}/{mac.dist.EXE}) · "
             f"[Complete source]({url}/agent-world-{version}-source.zip)\n\n"
             "Windows may warn about an unknown publisher or block the unsigned installer. "
             "Check the signed checksums before opening it. Keep Windows protections enabled.\n\n"
             f"[Installation guide](https://github.com/{REPO}/blob/{sha}/QUICKSTART.md) · "
             f"[Checksums]({url}/SHA256SUMS) · [Signature]({url}/SHA256SUMS.sig)")
    expected = dict(tag_name=tag, name=f"Agent World {tag}", target_commitish=sha, prerelease=False, body=notes)
    require(local_commit(version) == sha, "Local checkout changed.")
    access(sha, True)
    active = controls(True)
    checks(api(f"actions/runs/{run['id']}"), sha, active[DESKTOP], True)
    unused(tag)
    record = api("releases", "POST", **expected, draft=True)
    endpoint = f"releases/{int(record['id'])}"
    verify_release(record, expected, {}, True)
    print(f"Draft {record['id']} created. Upload or review failures leave it unpublished.", flush=True)
    gh("release", "upload", tag, "--repo", "github.com/" + REPO, *[folder/name for name in sorted(files)])
    draft = api(endpoint)
    verify_release(draft, expected, files, True)
    with draft_access(draft, files):
        approve_draft(draft, version, sha, files, active[PUBLIC_WORKFLOW])
    require(controls(True) == active, "Release workflows changed.")
    checks(api(f"actions/runs/{run['id']}"), sha, active[DESKTOP], True)
    require(local_commit(version) == sha, "Local checkout changed during review.")
    access(sha, True)
    require(not any(r["ref"] == "refs/tags/"+tag for r in api("git/matching-refs/tags/"+tag)),
            "Release tag appeared during review.")
    verify_release(api(endpoint), expected, files, True)
    api(endpoint, "PATCH", draft=False, prerelease=False, make_latest="true")
    final = api(endpoint)
    verify_release(final, expected, files, False)
    ref = api("git/ref/tags/"+tag)["object"]
    require(final["immutable"] and ref["type"] == "commit" and ref["sha"] == sha
            and api("releases/latest")["id"] == record["id"],
            "Release submitted. Inspect immutable status, latest release and tag immediately.")
    print(f"Verified https://github.com/{REPO}/releases/tag/{tag}")


def release(version, dry=False, public=False, selected=None):
    require(not (dry and public), "Dry runs cannot publish.")
    sha = local_commit(version)
    print(f"Checking {API_REPO} main at {sha} for v{version}…", flush=True)
    access(sha, public)
    active = controls(public)
    unused("v" + version)
    signer = None if dry else mac.signing_preflight(sha, selected)
    run, artifacts = build_run(sha, dry, active[DESKTOP], public)
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        folder = work / "release"
        folder.mkdir()
        print("Verifying the Windows installer, Ubuntu packages and complete source export…", flush=True)
        collect(folder, run, artifacts, version)
        require(local_commit(version) == sha, "Local checkout changed while waiting for builds.")
        print("Building the universal Mac app with Sparkle from the exact commit…", flush=True)
        stage, tools = mac.build(work, sha)
        mac.check_app(stage / mac.dist.APP, version, mac.public_key())
        access(sha, public)
        checks(api(f"actions/runs/{run['id']}"), sha, active[DESKTOP], public)
        require(local_commit(version) == sha, "Local checkout changed during the Mac build.")
        if dry:
            rehearse(stage, tools, folder, version, run)
            print("Dry run passed using a disposable signing key. No Apple submission, GitHub writes or saved release.")
            return
        mac.package(stage, tools, work, version, sha, signer, folder)
        add_support_files(folder, version, run)
        sign_manifest(folder, tools)
        files = verify_bundle(folder, version, run, mac.public_key())
        access(sha, public)
        require(local_commit(version) == sha, "Checkout changed during signing.")
        parent = Path.home() / "Library/Application Support/Agent World/Releases"
        parent.mkdir(mode=0o700, parents=True, exist_ok=True)
        saved = Path(tempfile.mkdtemp(prefix=f"v{version}-{sha[:12]}-", dir=parent))
        shutil.copytree(folder, saved / "dist")
        require(inventory(saved / "dist") == files, "Saved release differs from the signed package.")
        print(f"Signed and verified {len(files)} files in {saved / 'dist'}", flush=True)
        if public:
            publish(folder, version, run, files)
        else:
            print("Private staging complete. No GitHub release or tag was created.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(prog="./release", description=__doc__, allow_abbrev=False)
    parser.add_argument("version", metavar="X.Y.Z")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--dry-run", action="store_true", help="Rehearse with disposable keys and no external writes")
    mode.add_argument("--publish", action="store_true", help="Only on the protected public distribution repository")
    parser.add_argument("--identity", help="Explicit Agent World Developer ID Application fingerprint for this run")
    args = parser.parse_args()
    API_REPO = REPO if args.publish else PRIVATE_REPO
    try:
        release(args.version, args.dry_run, args.publish, args.identity)
    except (ValueError, OSError, KeyError, TypeError, zipfile.BadZipFile, subprocess.SubprocessError) as error:
        sys.exit(f"Release stopped. {error}")
