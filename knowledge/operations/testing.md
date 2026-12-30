---
type: Playbook
title: Build and verify a change
description: Select local tests and platform checks, then record exactly which behavior they establish.
tags: [testing, build, ci, fixtures, desktop]
generated: { by: "process:codex", at: "2026-12-30T21:41:00Z" }
sources:
  - { id: setup, resource: "repo:tests/test_setup.py" }
  - { id: path-test, resource: "repo:tests/test_provider_path.py" }
  - { id: upgrade, resource: "repo:tests/test_legacy_upgrade.py" }
  - { id: gate-tests, resource: "repo:tests/test_verify_before_release.py" }
  - { id: gate, resource: "repo:script/verify_before_release.py" }
  - { id: runner-retry, resource: "repo:tests/test_runner_restart.py" }
  - { id: characters, resource: "repo:tests/character_workflows.cpp" }
  - { id: labels, resource: "repo:tests/label_layout.cpp" }
  - { id: paste, resource: "repo:tests/prompt_paste.cpp" }
  - { id: assets, resource: "repo:script/desktop_assets.py" }
  - { id: asset-tests, resource: "repo:tests/test_desktop_assets.py" }
  - { id: inventory, resource: "repo:assets/manifest.json" }
  - { id: resources, resource: "repo:cmake/DesktopAssets.cmake" }
  - { id: targets, resource: "repo:CMakeLists.txt" }
  - { id: chat, resource: "repo:cmake/ChatMarkdown.cmake" }
  - { id: portable, resource: "repo:cmake/PortableWindow.cmake" }
  - { id: protocol, resource: "repo:tests/test_runner_protocol.py" }
  - { id: fixtures, resource: "repo:tests/test_character_workflows.py" }
  - { id: visibility, resource: "repo:tests/island_visibility.cpp" }
  - { id: motion, resource: "repo:tests/plot_motion.cpp" }
  - { id: collection, resource: "repo:tests/pet_collection.cpp" }
  - { id: flights, resource: "repo:tests/pet_behavior.cpp" }
  - { id: persistence, resource: "repo:tests/pet_preferences.cpp" }
  - { id: effects, resource: "repo:tests/pet_flourish.cpp" }
  - { id: references, resource: "repo:tests/reference_picker.cpp" }
  - { id: plugins, resource: "repo:tests/test_plugin_skills.py" }
  - { id: installed-plugins, resource: "repo:tests/smoke_plugin_skills.py" }
  - { id: expansion, resource: "repo:tests/smoke_references.py" }
  - { id: relay, resource: "repo:tests/test_agent_world.py" }
  - { id: workflow, resource: "repo:.github/workflows/desktop.yml" }
  - { id: depot-ci, resource: "repo:.depot/workflows/desktop.yml" }
  - { id: depot, resource: "repo:script/check_depot.py" }
  - { id: linux-checks, resource: "repo:script/depot-linux.Dockerfile" }
  - { id: viewer, resource: "repo:script/verify_desktop.py" }
  - { id: knowledge, resource: "repo:script/check_knowledge.py" }
  - { id: regressions, resource: "repo:tests/test_knowledge.py" }
  - { id: live, resource: "repo:tests/smoke_live_input.py" }
  - { id: restart, resource: "repo:tests/smoke_window_restart.py" }
  - { id: providers, resource: "repo:tests/smoke_providers.py" }
---

# Build and verify a change

Run commands from the repository root with the [platform prerequisites](./setup.md) installed. Use separate build directories for the hook-only CLI, native macOS window and portable host tests. Record the commit, any local changes, target platform, build options and actual tests run.

## Check the documentation

The public desktop workflow checks the knowledge bundle, public guides and three desktop builds on owner pushes to `release-candidate` and owner dispatches from `main`. PRs and merge groups do not run these jobs. The release workflow can call the same matrix in a future protected repository. To reproduce it locally, activate a Python 3.12 virtual environment and run these commands from the repository root.[^workflow][^knowledge][^regressions]

```sh
python3 -m pip install -r script/knowledge-requirements.txt
python3 -m unittest discover -s tests -p test_knowledge.py
python3 script/check_knowledge.py
```

The script checks the SHA-256 digest of the [pinned OKF validator](https://github.com/open-knowledge-format/open-knowledge-format/blob/527e81aff55992be21507e97004286789126f88c/skills/okf-generate/scripts/validate.py) before running it in strict mode. If the network is unavailable, provide the same file with `--validator /path/to/validate.py`. An OKF error or warning fails the check.

Agent World also checks that every `repo:` source names a file in this checkout, local links and images resolve, and readers can reach every page by following links from the [bundle index](../index.md). Fix a missing page link in its directory index. For a renamed source, update the corresponding frontmatter and review the claim that cited it. The checker skips external websites and does not verify individual heading fragments.

## Test a commit on Depot

For a quick Linux x64 check, sign in to the [Depot CLI](https://depot.dev/docs/container-builds/quickstart) and use a container build project you control. Replace `PROJECT_ID` with its ID. Omit the last argument to test the current commit.

```sh
python3 -IB script/check_depot.py --project PROJECT_ID origin/release-candidate
```

The command sends a Git archive of the selected commit and the local Dockerfile to Depot. Review the commit before sharing it. Local edits, untracked files, credentials outside the source tree and Git history stay on your machine. No GitHub app installation is needed.[^depot]

The Ubuntu 24.04 build checks the published asset pack against the source manifest, caches compilation and checks the staged relay, Linux dependencies and X11 window on disk. Each invocation runs the full desktop suite with temporary test data on a memory-backed filesystem. This isolates the short SQLite writer deadlines from remote storage delays. Use the regular desktop builds to verify disk behavior. Find the JUnit report in `reports/depot/<commit>/tests.xml`. The four GitHub checks and the [release process](./releasing.md#public-distribution) still govern promotion, signing and distribution.[^linux-checks][^workflow]

### Connected Depot CI

The optional [Depot CI integration](https://depot.dev/docs/ci/quickstart) needs the Depot Code Access app on the public repository. Once connected, the development workflow tests owner pushes to `release-candidate` on Ubuntu x64 and macOS 15 with Apple silicon. Each job verifies its platform before building. The Mac job builds both architectures. The workflow uses the public asset pack and has no signing or publishing steps.[^depot-ci]

To test the workflow with `depot ci run --workflow .depot/workflows/desktop.yml`, use a clean checkout on the branch being tested. The CI command can include a local patch. Confirm that both jobs ran and check the commit in the report. Windows remains part of the GitHub desktop matrix.

## Start with the smallest relevant build

For hook ingestion, project discovery, the SQLite projection and draft editing, use the default build. The CLI and documentation checks need no desktop asset ZIP. The integration suite uses temporary state and mock provider programs. macOS installer cases exercise failed relay initialization, concurrent edits and successful upgrades with isolated profiles. The composer test drives speech revisions without a microphone.[^targets][^relay]

```sh
cmake -S . -B build-cli -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build-cli --parallel 4
ctest --test-dir build-cli --output-on-failure --no-tests=error
```

For changes to the asset verifier, run `python3 -m unittest discover -s tests -p test_desktop_assets.py`. The suite uses small local fixtures to check reproducible packing, archive validation, HTTPS requirements and output paths. It needs no artwork or network access.[^asset-tests]

For chat, references, provider dispatch, voice backends or game changes, [prepare the desktop assets](./setup.md#prepare-the-desktop-assets) and build all window targets. To check the ZIP before compiling, run `python3 -IB script/desktop_assets.py build-check/desktop-assets` from the repository root. This checks the archive digest, file list, size limit and individual SHA-256 values against `assets/manifest.json`. CMake runs the same check when configuring a window build.[^assets][^inventory][^resources]

These commands target macOS or Linux.

```sh
cmake -S . -B build-check -DCMAKE_BUILD_TYPE=Release -DAGENT_WORLD_BUILD_WINDOW=ON -DBUILD_TESTING=ON
cmake --build build-check --parallel 4
ctest --test-dir build-check -N
ctest --test-dir build-check --output-on-failure --no-tests=error
```

On Windows use `.\script\build_and_run.ps1 --verify` from the configured x64 developer shell. For a filtered run use `ctest --test-dir build-win -C Release` with the relevant options.

On macOS, `./script/build_and_run.sh --verify` builds the normal `build-window` app and opens a new viewer. It verifies the app signature, waits for a fresh roster snapshot and checks the viewer and runner process IDs and executable UUIDs against the build. For the separate `build-check` app above, use `python3 script/verify_desktop.py "build-check/Agent World.app"`. Both commands use the normal desktop session. If an older runner still owns the current work, let the jobs finish and check again. A failed identity check does not mean a job was lost.[^viewer]

## Repeat the checks before release

After reviewing a change, run the local loop on the same source twice. Each pass checks the Python suites and documentation, rebuilds the desktop targets, runs CTest and verifies the Mac bundle signature where applicable. Use CMake 3.21 or newer for the JUnit report. Prepare the desktop assets and documentation dependencies first.[^gate][^gate-tests]

On macOS, configure the native desktop build above and a separate portable host build. Use the same Python environment for both passes.

```sh
cmake -S . -B build-portable -DCMAKE_BUILD_TYPE=Release -DAGENT_WORLD_BUILD_WINDOW=ON -DBUILD_TESTING=ON -DAGENT_WORLD_PORTABLE_HOST_TEST=ON
python3 script/verify_before_release.py build-check build-portable
```

On Linux or Windows, supply one native desktop build directory. The Windows run leaves POSIX shell policy tests to the Linux workflow. Use `--validator /path/to/validate.py` for the pinned offline validator. Use `--passes 3` for a longer run.[^gate]

A failing check, a missing required desktop test, a skipped CTest entry or a change in the source fingerprint stops the loop. Inspect the failing case, add a regression, fix the cause and have another reviewer check that path. Restart at pass one. The fingerprint covers HEAD, tracked files and nonignored new files. It excludes ignored build outputs and local assets. A local pass leaves the [hosted and owner release checks](./releasing.md) outstanding.[^gate]

### Phase 1 regression coverage

| Failure | Check |
| --- | --- |
| A second window changes a recipient or swaps teammates | Two real runner clients and a same-size team replacement check that no unreviewed prompt reaches the provider.[^protocol][^characters] |
| A live question replaces a plan or hides a worker report | Exercise planning, separate and merged replies, reversed order, duplicate IDs and review loops.[^fixtures][^characters] |
| A background worker fails or exits without a final answer | Check failed, stopped, mismatched and completed tasks, missing replies, report delivery and XP.[^characters] |
| A resumed session stays busy after stopping | Replay parent and worker events out of order across separate drains, including older databases.[^relay] |
| First launch races another reader | Hold a fresh database lock while four consumers initialize and verify the resulting database.[^relay] |
| A Mac upgrade loses a deferred prompt | Reopen after an explicit rejection or uncertain receipt and check the previous conversation and the unsent text.[^upgrade] |
| A graphical launch finds a CLI but misses its interpreter | Exercise both model catalogs and turns, a native binary, missing runtimes and a decoy in the project.[^path-test] |
| Two projects look identical | Check shared, distinct labels before and after Solo, Hide and Show.[^visibility] |
| Home leaves islands unreachable | Project and pick island centers at different sizes with the team and session controls visible.[^visibility] |
| A second consumer drains an event before watch sees it | Require the terminal reader to notice another reader’s commit within a second.[^relay] |

Each desktop run must include `agent-world-setup-profiles`, `agent-world-setup-wizard` and `agent-world-setup-delivery`. Run them with `ctest --test-dir build-check -C Release -R agent-world-setup- --no-tests=error --output-on-failure`. Fixtures use temporary homes and native provider stand-ins to exercise the real hook commands, upgrades, receipts and disconnects. Check provider trust and native permission dialogs separately on the target system.[^setup]

For a desktop check, use a disposable account with the default world. Launch from Finder, Windows Start or the Linux application menu, then compare a terminal launch. On Arch or CachyOS include Plasma and a shell with a user-managed Node installation. Check both standard and custom provider folders. Confirm that inspection leaves settings intact, that choosing between profiles changes only the chosen one, and that a skipped check can be reopened from Connections.[^setup]

Keep an existing CLI session open during installation. Start a fresh one, review approvals and try tasks from home and then a local project. Verify each provider independently. Check the 30-second advice, read-only retest, hidden and Solo islands, long paths and the minimum window size. See [connection diagnostics](./setup.md#check-a-missing-connection).[^setup]

The installer suite also checks a selective upgrade against a broken shared relay and a candidate that ignores the requested state directory.[^relay]

## Select targeted checks

The expressions below are filters for `ctest --test-dir build-check -R 'expression' --output-on-failure --no-tests=error`. Check the test list first. A build that registers no matching tests gives no coverage.

| Filter | What it exercises |
| --- | --- |
| `integration\|prompt-composer` | Out-of-order worker starts, stops and session ends across projects and inbox drains, schema upgrades, held-open input pipes, Windows writer admission and timeout, competing writers, project roots, draft isolation and delayed acknowledgements. |
| `prompt-paste\|label-layout` | Paste rejection, selection, tab preservation, UTF-8 fitting and the team preview with 5,000 assigned workers.[^paste][^labels] |
| `reference\|markdown\|chat` | Token offsets, catalog boundaries, ranked matches, asynchronous picker changes, Markdown snapshots, the selected chat renderer and Mac thumbnail reuse during resize. |
| `plugin-skills` | Read-only Codex inventory, Claude registration, enablement, aliases, path boundaries, blocklist and stale versions using isolated fixtures.[^plugins] |
| `character-workflows` | Model discovery, fixture prompts, placement checks, failed first launches, UTF-8 diagnostics, save rollback, background task completion, oversized responses, transcript isolation on rollover, writer handoff, result recovery, paused live reports and failed queue submissions.[^characters][^fixtures] |
| `pet-collection` | Early growth, 23 evolution stops, practice progress at every XP boundary, all 1,994 Play effects, variants, badges, legacy saves, overflow, stale windows, project isolation and prestige confirmation.[^collection][^persistence][^effects] |
| `pet-behavior` | Flight paths in both themes with occupied and empty islands, handoffs, changing drills, dives, preview placement and returning stars.[^flights] |
| `motion\|voxel\|visibility` | Handoffs, Solo, manual and timed hiding, per-island XP, every level threshold through 9,999 and Adult mode defaults, persistence and interruption in both themes.[^visibility][^motion] |
| `runner-stale\|runner-large\|runner-slow` | Two Mac clients racing a placement change, a saved roster exceeding 64 MiB, delayed replies and receipt recovery without replay.[^protocol] |
| `runner-restart\|legacy-upgrade\|reference-upgrade` | Native macOS helper continuity, retrying an unsaved reply after all windows close and handoff from runners that predate live updates or structured skill inputs. Requires working local Unix sockets.[^runner-retry] |
| `voice` | Portable workflow and backend tests, including dummy audio. Availability depends on the configured build. |

[Picker tests](../references.md) switch projects and providers, move the selection, reject stale or oversized insertions and exercise quoted paths. Renderer and parsing checks use different targets. On a Mac, a separate testing build with `-DAGENT_WORLD_PORTABLE_HOST_TEST=ON` can select the portable adapters with installed dependencies. It cannot verify native Windows or Linux behavior.[^chat][^references][^portable]

## Measure snapshot and label costs

In a Release window build, run `agent-world-character-test --benchmark` and `agent-world-label-test --benchmark` from the build directory. The first publishes a progress change with up to 64 characters holding 80 messages of 8 KiB each. The second measures a single long label with fixed-width test glyphs and drawing disabled. Compare medians on the same machine. These measurements exclude provider execution, disk writes and GPU rendering. Measure frame time separately in the running game.[^characters][^labels]

## Check interaction before sending a turn

1. Use a disposable project with a small source file and a nested file whose name contains a space. [Place a character](../guide/characters.md#first-turn) and check the project shown in the panel.
2. Type `@` and part of a filename, move the selection and insert the result. Confirm the draft retains surrounding text. Repeat with a local skill and the correct provider prefix. No selection alone should submit a turn.
3. Hover over a skill and a file. Check that the description and local excerpt appear without changing the text. Add a file in the project and keep the menu open through the next five-second refresh. Dismiss with **Esc**, edit the draft and switch between two projects. Check the restored cursor and suggestions. Exercise narrow and expanded panels.
4. In a fixture conversation, verify a project file opens at the requested line and a missing or out-of-project target cannot open a preview. Check literal code, selection and copied text while a reply streams.
5. Use the [delegation guide](../guide/delegation.md) to verify that **Back** retains the draft. Explicitly submit only in a test environment prepared to receive the request.

A fixture receiving the expected string verifies transport. It cannot prove that a real provider interpreted a skill, read a file or opened a website.[^fixtures]

## Check platform packaging and installed CLIs separately

The desktop workflow builds and tests on Ubuntu, Windows and macOS. A CTest run with zero tests fails the job. Linux and Windows stage the `game` component and run `tests/test_install.py` against the staged tree. Linux additionally runs `tests/smoke_linux_window.py` in a virtual display. macOS checks the application signature, linked Speech framework and bundled icon. Check the workflow run for the exact revision before claiming hosted success.[^workflow]

To check skill expansion with installed Codex and Claude Code, use the native build shown above. This check sends fixture prompts through Agent World for both **Send** and native **Delegate**. It uses disposable profiles and an intentionally unavailable local model endpoint.[^expansion]

```sh
python3 tests/smoke_references.py build-check/agent-world-character-test
```

The check reads local session records for the expanded skill body and delegation instructions. It checks that Codex retained both file paths and Claude attached the two fixture files, including one with a space in its name. A second user message must reach the same Codex turn and the same Claude session queue. A pass leaves model responses, Codex file reads and actual subagent activity unverified.

To verify plugin discovery and delivery together, run this additional check with both installed CLIs.

```sh
python3 tests/smoke_plugin_skills.py build-check/agent-world-plugin-test build-check/agent-world-character-test
```

The test prepares disposable marketplace profiles with enabled, disabled and stale plugin copies. It checks the inventory before sending anything, then verifies plugin skill expansion for **Send** and native **Delegate** using the same local endpoint restrictions as the project-skill test. It checks the Codex follow-up and Claude queue and attachments. It does not install a plugin into your regular profile or verify a remote model response.[^installed-plugins]

The following optional macOS checks use installed CLIs, disposable profiles and local test endpoints. The real workflow check exercises a Claude skill and a namespaced command with quoted arguments, including positional substitutions during delegation.[^fixtures] The window restart test opens actual windows.

```sh
python3 tests/smoke_providers.py build-check/agent-world
python3 tests/test_character_workflows.py build-check/agent-world-character-test --real
python3 tests/smoke_live_input.py build-check/agent-world-runner
python3 tests/smoke_window_restart.py "build-check/Agent World.app/Contents/MacOS/Agent World"
```

The hook smoke test checks a subset of real CLI lifecycle events. The other scripts exercise session reuse, live input and window replacement with controlled replies.[^providers][^live][^restart] Record a blocked socket or unavailable desktop as an unexecuted check. Physical microphone capture, an actual model download, remote account access and linked-chat processing each need independent evidence.

[^assets]: Desktop ZIP lookup, verification and extraction in `script/desktop_assets.py`.
[^asset-tests]: Offline archive and output checks in `tests/test_desktop_assets.py`.
[^inventory]: Archive name and SHA-256 digests for the ZIP and each file in `assets/manifest.json`.
[^resources]: Resource preparation during window configuration in `cmake/DesktopAssets.cmake`.
[^targets]: Platform and test selection in `CMakeLists.txt`.
[^relay]: Temporary state, provider fixtures and platform skips in `tests/test_agent_world.py`.
[^chat]: Shared parser, picker and native renderer targets in `cmake/ChatMarkdown.cmake`.
[^collection]: Collection suite and simulated clicks in `tests/pet_collection.cpp`.
[^flights]: Companion behavior and motion tests in `tests/pet_behavior.cpp`.
[^persistence]: Save failures and stale rank claims in `tests/pet_preferences.cpp`.
[^effects]: Effect uniqueness and bounds in `tests/pet_flourish.cpp`.
[^motion]: XP boundaries, reward selection and idle interruptions in `tests/plot_motion.cpp`.
[^visibility]: Simulated deadlines, active roles, manual overrides and persistence in `tests/island_visibility.cpp`.
[^references]: Picker transitions and insertion tests in `tests/reference_picker.cpp`.
[^plugins]: Project-specific inventory fixtures in `tests/test_plugin_skills.py`.
[^installed-plugins]: Disposable marketplaces and installed provider checks in `tests/smoke_plugin_skills.py`.
[^expansion]: Disposable CLI profiles and provider-side evidence in `tests/smoke_references.py`.
[^portable]: Portable chat tests and virtual display registration in `cmake/PortableWindow.cmake`.
[^protocol]: Mac client, helper and delayed peer tests in `tests/test_runner_protocol.py`.
[^fixtures]: Mock and loopback provider workflows in `tests/test_character_workflows.py`.
[^depot-ci]: Development-only platform jobs in `.depot/workflows/desktop.yml`.
[^depot]: Commit selection, upload context and local JUnit output in `script/check_depot.py`.
[^linux-checks]: Compiler cache, test stage and desktop smoke test in `script/depot-linux.Dockerfile`.
[^workflow]: Desktop matrix, packaging and platform checks in `.github/workflows/desktop.yml`.
[^viewer]: Signature, process and executable checks in `script/verify_desktop.py`.
[^knowledge]: Pinned validator, source paths and navigation checks in `script/check_knowledge.py`.
[^regressions]: Offline tests of the documentation checker in `tests/test_knowledge.py`.
[^providers]: Temporary profiles and loopback hook checks in `tests/smoke_providers.py`.
[^live]: In-flight updates in `tests/smoke_live_input.py`.
[^restart]: Window replacement and session checks in `tests/smoke_window_restart.py`.
[^paste]: Headless input and clipboard cases in `tests/prompt_paste.cpp`.
[^labels]: Label bounds, large teams and optional CPU timing in `tests/label_layout.cpp`.
[^characters]: Roster lifetime checks and optional snapshot timing in `tests/character_workflows.cpp`.
[^runner-retry]: Detached runner save recovery in `tests/test_runner_restart.py`.
[^gate]: Local verification and source identity checks in `script/verify_before_release.py`.
[^gate-tests]: Iteration and failure cases in `tests/test_verify_before_release.py`.
[^upgrade]: Restart and receipt recovery in `tests/test_legacy_upgrade.py`.
[^path-test]: Offline launcher probes in `tests/test_provider_path.py`.
[^setup]: Desktop delivery and upgrade checks in `tests/test_setup.py`.
