# Contributing to Agent World

You can build, test and simulate a world without connecting a provider account or installing hooks. Run the commands below from the repository root.

## Find the code

| If you're changing | Start here |
| --- | --- |
| Hook events, project discovery or SQLite state | [Installer](script/hooks), [CLI](src/main.cpp), [world](src/world.cpp), [integration tests](tests/test_agent_world.py) |
| Character sessions, delegation or provider input | [Scheduler](src/characters.cpp), [roster storage](src/roster_store.cpp), [transcripts](src/transcript.hpp), [shared session rules](src/character_provider.cpp), [Codex](src/providers/codex.cpp), [Claude Code](src/providers/claude.cpp), [workflow fixtures](tests/test_character_workflows.py) |
| Character creation, project trust or team controls | [Panel and roster](src/character_panel.cpp), [creator](src/panel/creator.cpp), [trust and delegation](src/panel/delegation.cpp) |
| Chat, files or skill suggestions | [Conversation](src/panel/conversation.cpp), [shared controls](src/panel/controls.cpp), [Markdown](src/chat_markdown.cpp), [reference catalog](src/references/reference_catalog.cpp), [picker](src/references/reference_picker.cpp) |
| Window updates and controls | [Frame loop](src/window.cpp), [snapshot feed](src/window/feed.cpp), [navigation](src/window/navigation.cpp), [status display](src/window/hud.cpp) |
| Islands, characters or pets | [Scene](src/world_scene.cpp), [motion](src/plot_motion.cpp), [companion](src/pets/companion.cpp) |
| Platform integration | [macOS adapters](src/apple/), [macOS build](cmake/AppleWindow.cmake), [portable build](cmake/PortableWindow.cmake), [portable adapters](src/portable/) |

The [architecture overview](knowledge/architecture/overview.md) explains how the pieces fit together. Follow the surrounding C++17 or Objective-C++ style. Keep behavior shared across platforms where possible and put operating system calls in the relevant adapter.

## Build and test

For hook, storage or draft changes, start with the CLI. On macOS or Linux, use CMake 3.20+, a C++17 compiler, SQLite development files and Python 3.9+. macOS uses Apple Command Line Tools. Linux also needs Boost.JSON 1.75+.

```sh
cmake -S . -B build-cli -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build-cli --parallel 4
ctest --test-dir build-cli --output-on-failure --no-tests=error
```

For game, chat, provider or voice changes, install the [desktop prerequisites](knowledge/operations/setup.md#build-the-window). Put the [desktop asset pack](assets/icons/README.md) beside the checkout. The first window build can download dependencies. On macOS or Linux, build all targets so CTest can run the test executables.

```sh
cmake -S . -B build-check -DCMAKE_BUILD_TYPE=Release -DAGENT_WORLD_BUILD_WINDOW=ON -DBUILD_TESTING=ON
cmake --build build-check --parallel 4
ctest --test-dir build-check --output-on-failure --no-tests=error
```

On Windows, follow the [Visual Studio and vcpkg setup](knowledge/operations/desktop.md#windows), then run `.\script\build_and_run.ps1 --verify` in an x64 developer PowerShell.

The [testing guide](knowledge/operations/testing.md) lists focused tests and optional installed-provider checks. On macOS, `./script/build_and_run.sh --verify` opens a viewer using your normal state and checks the connected runner. Use CTest above for automated tests.

## Reproduce a problem in isolation

On macOS or Linux, simulate hook events using the CLI from either build. A clean run gives one project and three agents.

```sh
demo="$(mktemp -d)"
./build-cli/agent-world simulate --state-dir "$demo"
./build-cli/agent-world snapshot --state-dir "$demo"
```

If you built only the window, substitute `build-check` for `build-cli`. To inspect the same state, run `"build-check/Agent World.app/Contents/MacOS/Agent World" --state-dir "$demo"` on macOS or `./build-check/agent-world-window --state-dir "$demo"` on Linux.

`--state-dir` isolates [Agent World's saved data](knowledge/architecture/storage.md). Provider commands still use their own profiles and can change files in the selected project. Use disposable projects and test profiles for live checks. Keep credentials, private prompts, session IDs and personal paths out of issues, screenshots and fixtures.

## Share a change

PRs and merge groups do not start project workflows. Include local test evidence. Only the owner runs hosted checks on `main` after reviewing changes.

- Run `python3 tests/test_repository.py` from a Git checkout to check that local state stays ignored and source files remain visible. Review new files with `git status --short --untracked-files=all` before committing.
- Use `scratch/` for local notes, scripts and experiments. Git ignores one-off Markdown and scripts at the repository root. Put maintained guides in `knowledge/` and reusable tools in `script/`. Reference each tool by its repository path from its caller or a guide.
- Describe how to reproduce the behavior and what changed. For a bug fix, include a regression test in [tests/](tests/) and register new targets in [CMake](CMakeLists.txt) or the relevant [platform module](cmake/).
- Update the [OKF knowledge bundle](knowledge/index.md) when behavior or referenced paths change. Add a page to its directory index, cite the implementation and record meaningful changes in the bundle log. Follow the [documentation checks](knowledge/operations/testing.md#check-the-documentation) to validate pages, links and source paths.
- Keep screenshots, recordings and local captures outside the source tree. Use a disposable project for PR attachments. Tests should create any images they need in a temporary directory. The [repository checks](tests/test_repository.py) list the reviewed font and app icon files.
- Run `git diff --check`. In the pull request, list the platforms and commands you tested, any checks you skipped and whether results came from fixtures or installed providers. For UI changes, include a screenshot from a sample world.

## Changes to distribution or automation

Read the [review checklist](SECURITY.md#reviewing-an-outside-contribution) before running another contributor's branch. Describe any changed trust boundary in the PR. Explain every new executable, dependency, network endpoint or permission. Include reproducible source and license information for packaged assets.

From a reviewed checkout with the [documentation dependencies](knowledge/operations/testing.md#check-the-documentation) installed, exercise the offline packaging and release checks on macOS or Linux.

```sh
python3 tests/test_quick_install.py
python3 -m unittest discover -s tests -p test_package_release.py
python3 tests/test_release_policy.py
```

Use a verified full commit SHA for each GitHub-owned action. After reviewing a change to `uses:`, regenerate `.github/workflows/actions.lock` with [GitHub’s lockfile tool](https://github.com/github/gh-actions-lock) and run `gh actions-lock --verify`. Compare every changed repository ID, action and commit before committing. Review dependency update PRs manually. Keep the Windows toolchain checkout in sync with the baseline in [vcpkg.json](vcpkg.json). Regenerate and verify the hashes for [CI wheels](script/knowledge-ci.txt) when [documentation dependencies](script/knowledge-requirements.txt) change. The [release runbook](knowledge/operations/releasing.md) lists the checks that require GitHub or platform credentials.
