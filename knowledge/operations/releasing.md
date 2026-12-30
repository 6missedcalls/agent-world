---
type: Playbook
title: Release Agent World
description: Create a verified private preview from the owner Mac and review the requirements for future publication.
tags: [release, security, macos, windows, linux]
generated: { by: "process:codex", at: "2026-12-29T07:42:00Z" }
sources:
  - { id: private, resource: "repo:script/private_release.py" }
  - { id: verify, resource: "repo:script/verify_before_release.py" }
  - { id: native, resource: "repo:script/distribute.py" }
  - { id: installer, resource: "repo:script/agent-world.nsi" }
  - { id: assets, resource: "repo:script/desktop_assets.py" }
  - { id: inventory, resource: "repo:assets/manifest.json" }
  - { id: art, resource: "repo:assets/icons/README.md" }
  - { id: ci, resource: "repo:.github/workflows/desktop.yml" }
  - { id: release, resource: "repo:.github/workflows/release.yml" }
  - { id: mac, resource: "repo:script/release_mac.py" }
  - { id: sparkle, resource: "repo:cmake/Sparkle.cmake" }
  - { id: updater, resource: "repo:src/apple/updater.mm" }
  - { id: sign, resource: "repo:.github/workflows/sign-macos.yml" }
  - { id: version, resource: "repo:CMakeLists.txt" }
  - { id: lock, resource: "repo:.github/workflows/actions.lock" }
  - { id: guards, resource: "repo:tests/test_release_policy.py" }
---

# Release Agent World

For a local build, follow [desktop setup](./setup.md). The owner Mac signs and notarizes the Mac app and disk image. It signs a checksum list covering every download, including the unsigned Windows x64 installer. The Windows job verifies installation, file contents, simulation and removal before retaining the EXE.[^ci][^installer][^native]

## Release a private preview

Start from a clean checkout of the reviewed GitHub `main` commit. Sign in to GitHub CLI as `6missedcalls` on the Mac. Install Xcode, CMake and Python 3. Keep automation tokens out of the environment. Put [the art pack](#provide-the-desktop-assets) beside the checkout or in `~/.local/share/agent-world/` as `agent-world-assets-v1.zip`.[^private][^assets]

```sh
./release 0.0.4 --dry-run
```

This read-only rehearsal requires a Desktop integration run. It checks the exact commit, all four hosted jobs and the Linux and Windows artifact digests, compares the complete source ZIP to Git, then builds and tests a universal Mac app. A disposable test key exercises the disk image, Sparkle feed, ZIP installer and signed manifest. The rehearsal discards its output without using signing credentials, submitting to Apple or writing to GitHub.[^private][^ci]

After [one-time signing setup](#prepare-a-signed-mac-release), run the real command.

```sh
./release 0.0.4
```

The Mac signs the app, sends the signed disk image to Apple for notarization and saves verified files under `~/Library/Application Support/Agent World/Releases/v0.0.4-<commit>-<unique>/dist/`. The command prints the exact path. It can request a new desktop build for missing or expired artifacts. It creates no tag, draft or release. Local staging leaves `v0.0.4` available for first publication.[^private][^mac]

For another private preview, rerun `./release 0.0.4` from the new reviewed commit while the version has no draft, release or tag. Each run saves a separate folder, even for the same commit. Keep each signed set together. After publishing `0.0.4`, use a new version for the next update.[^private]

Match `CMakeLists.txt` and `vcpkg.json`. Fix failed builds and start a fresh run on reviewed main. Partial reruns and skipped jobs are ineligible. Stop if the commit changes.[^version][^guards]

## Prepare a signed Mac release

1. In Xcode Settings, select **Apple Accounts**, the publishing team and **Manage Certificates**. Use a [Developer ID Application](https://developer.apple.com/help/account/certificates/create-developer-id-certificates/) identity for Agent World, or have the Account Holder create one with **+**. Restore an existing private key only from its secure backup. A TestFlight distribution certificate serves a different purpose. Leave other projects’ credentials alone.
2. Run `security find-identity -v -p codesigning` locally. Copy the intended Developer ID Application fingerprint and run `git config --local agentworld.signingIdentity FINGERPRINT` once in this checkout. This stores only the public identifier. The command refuses to select an unconfigured identity, even when only one is present. Use `--identity FINGERPRINT` for an explicit single run.
3. Save a dedicated App Store Connect team API key in the login Keychain with `xcrun notarytool store-credentials agent-world-notary --key /secure/path/AuthKey_KEYID.p8 --key-id KEYID --issuer ISSUER_UUID --validate`. Keep the file outside the checkout and leave Keychain sync off. Confirm `xcrun notarytool history --keychain-profile agent-world-notary` works with the download moved aside before removing the working copy. Alternatively, use `xcrun notarytool store-credentials agent-world-notary --apple-id "YOUR_EMAIL" --team-id "TEAM_ID"` and enter a dedicated app-specific password at the prompt.
4. Keep the original Sparkle key in the login Keychain under `local.agent-world.viewer.sparkle`. Its public half must match `cmake/Sparkle.cmake`. Restore a missing key from secure backup. Replacing the pinned key breaks existing installations. Review Keychain prompts locally.[^mac][^sparkle]

The Mac signs the app and submits it to Apple in a temporary ZIP. It staples the app’s ticket before building the disk image so a copy installed by Homebrew carries its own ticket. It validates a copy from the mounted image, signs and separately notarizes the image, then staples the image before signing the Sparkle feed. It also runs the ZIP installer in a temporary home and validates the installed app’s ticket.[^mac][^native]

Test **Agent World → Check for Updates…** after publication. Daily checks are optional. Verify that pending sends, disconnected runners and active work on hidden projects defer a restart.[^updater]

## Verify the downloads

The detached Ed25519 signature covers `SHA256SUMS` including the source commit, CI run and ten payload hashes. The set includes the Mac DMG, Ubuntu 24.04 amd64 DEB, unsigned Windows x64 EXE, two platform ZIPs, complete source ZIP, art pack, installer script, Homebrew cask and appcast. The DEB uses this signed manifest. There is no apt repository.[^private][^sparkle]

From the directory with all twelve files, verify the manifest with OpenSSL 3 and the public key from a trusted checkout. Check the header against your intended release and commit. Run the checksum command only after signature verification succeeds.[^private]

```sh
(
  set -eu
  tmp=$(mktemp -d)
  trap 'rm -f "$tmp/key.der" "$tmp/sig"; rmdir "$tmp"' EXIT
  printf '%s' MCowBQYDK2VwAyEAEAAZPiyQ7KWWlRva2w4B2gU9fe6XGuCksIEzy5eleSE= | openssl base64 -d -A > "$tmp/key.der"
  tr -d '\r\n' < SHA256SUMS.sig | openssl base64 -d -A > "$tmp/sig"
  openssl pkeyutl -verify -pubin -keyform DER -inkey "$tmp/key.der" -rawin -in SHA256SUMS -sigfile "$tmp/sig"
  shasum -a 256 -c SHA256SUMS
)
```

## Review the candidate again after each fix

Run the [local verification loop](./testing.md#repeat-the-checks-before-release) on each target. Require two consecutive passes on unchanged source. For a failure or a new review finding, preserve the reproducer, add the regression and repeat the full review and test cycle. Recheck the hosted jobs on the exact commit intended for distribution. A local pass has no publishing authority.[^verify]

## Verify the private repository

Check these settings after a permissions change and before accepting any new writer. Stop if any check differs.

- Confirm the repository is private, ID `1498447939`, with one writer, `6missedcalls` (ID `75198764`). Review pending invitations, installed apps and deploy keys. [Write access permits direct releases](https://docs.github.com/en/repositories/releasing-projects-on-github/managing-releases-in-a-repository), even when the workflow is disabled. Keep contributions outside that role.
- In **Settings → Actions**, require full SHA pins, only the exact reviewed revisions of GitHub’s checkout, setup-python and upload-artifact actions, read-only default tokens and no PR approvals by workflows. Keep fork runs, fork secrets, write tokens, external repository access and self-hosted runners off. Keep Dependabot alerts on and review updates manually.
- Check the active [execution policy](https://docs.github.com/en/actions/how-tos/administer/control-workflow-execution) covers all workflows with no exceptions. Allow only the owner ID and the events `push` and `workflow_dispatch`. Require the [Actions lockfile](https://docs.github.com/en/actions/concepts/security/workflow-dependency-lockfiles). Review the commit and repository identity for every change in `.github/workflows/actions.lock` and run `gh actions-lock --verify` before pushing. Retain full SHA references in the YAML too.[^lock][^guards]
- Confirm immutable releases are enabled, `release.yml` and `sign-macos.yml` remain disabled and no signing secrets are present. Require all four jobs below to pass at the exact intended commit. A skipped job provides no evidence.

The remaining steps describe a future distribution repository. The current private setup intentionally cannot satisfy the public release requirements. Only the owner may push reviewed changes to main, approve the release environments and publish from the signing Mac. Keep contributor workflows disabled. Check all installed GitHub Apps, personal tokens and OAuth grants for write access before changing visibility. Repository collaborator checks cannot prove which integrations have write access.

## Before opening the repository

1. Choose a public author address and audit the entire history intended for publication, including commit metadata, all branches, tags, old blobs and large media. Check all binaries, media, editor configuration and agent instructions. Keep screenshots and videos out of source history. Rotate exposed credentials before publishing. Ignore rules and archive exclusions cannot clean old commits. If prior history is private, start the public repository from a reviewed source export with attribution and licenses intact.
2. Confirm ownership and redistribution rights for the code, branding, fonts, icons, libraries and downloadable components. Compare the MIT license in `LICENSE` and notices in `THIRD_PARTY.md` with the candidate ZIP contents.
3. Check the repository identity. Release guards, installer attestation checks, owner rules and download URLs expect `6missedcalls/agent-world` and `main`. Public verification and publication also require repository ID `1516337599`. A fresh repository has a new ID. Review all three workflows, tests, download paths and verification tools together before switching destinations. Keep deployment secrets out of the repository.[^guards]
4. Keep the owner as the sole release operator. Require the owner to approve both protected environments. No other account or integration may write contents or administer this repository. Enable private vulnerability reporting, secret scanning, push protection and dependency alerts where available. Set up the controls below before accepting outside changes. Keep Actions disabled during the visibility transition if required settings become available only after going public.
5. [Make the desktop assets available](#provide-the-desktop-assets) and verify that a clean build can obtain the reviewed ZIP without credentials or private history.
6. Run the four checks from a clean checkout of the intended source. Confirm that outside PRs cannot start project workflows, upload release candidates or merge without review. Keep the public review gates in place even when they block release. Repeat after changes to permissions, events, owners, artifacts or runners.

## Provide the desktop assets

Public desktop builds use the [versioned desktop pack](https://github.com/6missedcalls/agent-world/releases/download/assets-v1/agent-world-assets-v1.zip). Keep each published archive immutable. Set the repository variable `AGENT_WORLD_ASSET_URL` to that URL and document it in `assets/icons/README.md` and the [setup guide](./setup.md#prepare-the-desktop-assets). Keep the original artwork, binary assets and ZIP outside the public Git history.[^ci][^art]

The private staging workflow can rebuild the ZIP from an earlier commit when the URL is unset. It accepts a full 40-character commit SHA in `AGENT_WORLD_ASSET_REF`, retrieves six files from that revision and runs `script/desktop_assets.py --pack` after clearing the read token. This fallback is restricted to private repositories.[^ci][^assets]

Test the public URL from a clean checkout with no local archive or `AGENT_WORLD_ASSET_ARCHIVE` override. Run `python3 -IB script/desktop_assets.py build-check/desktop-assets` with the URL in the environment. Confirm all three desktop jobs and inspect their packages. The resolver verifies the ZIP and every file against `assets/manifest.json`. Review changes to that manifest together with the assets and their licenses. The ZIP is a build input. Users installing the platform packages receive the runtime files inside them.[^assets][^inventory]

## GitHub settings

These are server-side controls. Committing a workflow or an owner file alone does not enforce them.

- Under **Actions**, choose **Allow select actions and reusable workflows**. Allow the GitHub-owned actions used here and reviewed local workflows. Require full commit SHAs, use read-only default workflow permissions, disable workflow approval of PRs and [require approval for all external contributors](https://docs.github.com/en/actions/how-tos/manage-workflow-runs/approve-runs-from-forks). Keep write tokens and secrets away from forks. Use disposable GitHub-hosted runners. Never make a self-hosted runner available to public PRs.
- Create an **active branch ruleset** covering exactly `refs/heads/main` with restricted updates and an **active tag ruleset** covering all tags (`~ALL`) with restricted creation. Each must have no exclusions and exactly one always-allowed bypass, the user `6missedcalls` (ID `75198764`). Keep deletion and force pushes blocked with separate rules without bypasses. Require an up-to-date branch with all checks below, selecting **GitHub Actions** as their source. Check names alone can be imitated by changing workflow files. Review the actual job definitions and run URLs. See [ruleset settings](https://docs.github.com/en/rest/repos/rules).
- Enable [immutable releases](https://docs.github.com/en/code-security/concepts/supply-chain-security/immutable-releases) before the first public download. Limit who has write access and review existing tags and drafts. Treat release notes as editable. Use the guide at the reviewed source commit to obtain install commands.
- Create three [deployment environments](https://docs.github.com/en/actions/reference/workflows-and-actions/deployments-and-environments). Select **Selected branches and tags** with exactly one **branch** rule named `main` and zero tag rules. Disable administrator bypass for all three environments. For `macos-signing` and `release`, set the owner account as the only required reviewer and allow that account to approve its own run. Both approvals are explicit. Audit bypass lists and owner permissions manually.

| Required check | What it exercises |
| --- | --- |
| Repository hygiene and OKF documentation | Redacted Gitleaks scan of the checkout, ignore rules, installer, packaging, workflow policy, verified documentation |
| desktop (macos-15) | Universal macOS 13+ app with runner and relay in Contents/Helpers, signatures, icon, resources, tests |
| desktop (ubuntu-24.04) | Linux x64, staged files, hooks, X11 window, installer |
| desktop (windows-2022) | Windows x64, pinned vcpkg, staged files, hooks, installer |

### Environment approvals

| Environment | Configuration |
| --- | --- |
| `release-policy` | No stored secrets. The workflow checks public branch rules. The owner Mac checks administrative settings, reviewer lists, required checks and immutable releases before signing, before staging the draft and again before publication. |
| `macos-signing` | Owner approval gate for locally signed artifacts. The Mac stores temporary, read-only GitHub download links for just this draft in `AW_DRAFT_LINKS`. The release workflow passes only this environment secret to the verifier, which checks the exact asset IDs and manifest digest. The Mac removes it after review, including on failure. If interrupted, confirm the review has ended before clearing that secret. No Apple, Sparkle or GitHub account credentials are sent. The job needs only read access to the staged draft assets. |
| `release` | No stored token. After owner approval the job can attest verified files. All workflows have read-only contents access. |

Never paste credentials into an issue, a command transcript or a PR. Base64 is an encoding. Treat encoded values as secrets. Check GitHub settings again before approving deployment. The automated preflight checks a subset and can become stale during a run.

## Public distribution

Push the reviewed commit to the owner-protected `release-candidate` branch first. After all four checks pass, fast-forward `main` to that same commit. The candidate run retains the tested Windows and Linux packages and source for seven days. The fast-forward reuses its checks without starting another desktop build. The owner Mac verifies the exact commit, original build, jobs, artifact digests and source before signing. Missing or expired packages can be rebuilt by manual dispatch on `main`.[^ci][^private]

Only after the separate public repository has passed the review above, `./release 0.0.4 --publish` stages a draft there. Enable the reviewed owner-only policy with `push`, `workflow_dispatch` and `workflow_call` and the three locked workflows. Approve the signing review and release in GitHub as the owner. The protected workflow reads the staged files, verifies the signed manifest and Mac installer, then attests the exact artifacts. It never receives signing keys or release write permission. The owner Mac rechecks the draft, commit and build before marking the release stable and checking the immutable tag and latest release. Test draft asset access and the complete approval path before relying on this flow.[^private][^release][^sign]

If interrupted, inspect drafts and tags before retrying. After publication verify downloads and the Sparkle feed on a clean machine. Enable website links only after verifying release metadata. The command leaves the website and tap untouched.[^private]

### Update Homebrew

After verifying the public downloads, copy that release’s verified `agent-world.rb` unchanged to `Casks/agent-world.rb` in `6missedcalls/homebrew-tap`. Review both SHA-256 values against the signed manifest. The same cask installs the notarized DMG on macOS and the matching x64 ZIP on Linux. Publish the tap change separately, then test `brew install --cask 6missedcalls/tap/agent-world` on a clean Mac and Ubuntu 24.04 x64 desktop.[^native][^private]

[^native]: Native package layout, versioned source export and cask in `script/distribute.py`.
[^installer]: Per-user Windows installation and removal in `script/agent-world.nsi`.
[^assets]: Desktop ZIP lookup, verification and extraction in `script/desktop_assets.py`.
[^inventory]: Archive name and SHA-256 digests for the ZIP and each file in `assets/manifest.json`.
[^art]: Artwork distribution and maintenance in `assets/icons/README.md`.
[^ci]: Build and test matrix in `.github/workflows/desktop.yml`.
[^release]: Release and provenance gates in `.github/workflows/release.yml`.
[^mac]: Owner-only build, signing and notarization in `script/release_mac.py`. Public signature verification uses `script/verify_mac.swift`.
[^sparkle]: Pinned SDK and release update policy in `cmake/Sparkle.cmake`.
[^updater]: Native menu and deferred installation in `src/apple/updater.mm`.
[^sign]: Keyless release handoff in `.github/workflows/sign-macos.yml`.
[^version]: Project version in `CMakeLists.txt`.
[^lock]: GitHub-generated action sources and pinned revisions in `.github/workflows/actions.lock`.
[^guards]: Repository and workflow invariants in `tests/test_release_policy.py`.
[^private]: Owner checks, artifact verification and local staging in `script/private_release.py`.
[^verify]: Local verification without publishing in `script/verify_before_release.py`.
