---
type: Playbook
title: Set up the desktop and hooks
description: Choose a desktop build, try an isolated world and register external activity when needed.
tags: [installation, macos, linux, windows, hooks]
generated: { by: "process:codex", at: "2026-12-30T17:08:30Z" }
sources:
  - { id: welcome, resource: "repo:src/setup/wizard.cpp" }
  - { id: flow, resource: "repo:src/setup/wizard_flow.cpp" }
  - { id: service, resource: "repo:src/setup/service.cpp" }
  - { id: discovery, resource: "repo:src/provider_path.hpp" }
  - { id: runtime, resource: "repo:src/setup/runtime.cpp" }
  - { id: profiles, resource: "repo:src/setup/profiles.cpp" }
  - { id: assets, resource: "repo:script/desktop_assets.py" }
  - { id: inventory, resource: "repo:assets/manifest.json" }
  - { id: resources, resource: "repo:cmake/DesktopAssets.cmake" }
  - { id: art, resource: "repo:assets/icons/README.md" }
  - { id: quick, resource: "repo:script/quick-install.sh" }
  - { id: build, resource: "repo:CMakeLists.txt" }
  - { id: unix, resource: "repo:script/build_and_run.sh" }
  - { id: windows, resource: "repo:script/build_and_run.ps1" }
  - { id: desktop, resource: "repo:knowledge/operations/desktop.md" }
  - { id: deps, resource: "repo:cmake/DesktopDependencies.cmake" }
  - { id: installer, resource: "repo:script/hooks" }
  - { id: simulator, resource: "repo:src/main.cpp" }
---

# Set up the desktop and hooks

Choose the smallest setup that supports your task. Run the examples from the repository root.

| Goal | What to prepare |
| --- | --- |
| Inspect sample activity | Build the terminal CLI and use a temporary state folder. No provider account is needed. |
| Chat with a character | Build the window and install a signed-in Codex or Claude Code CLI with an available model. Hooks are optional. |
| Observe external sessions and native children | Register the hook executable with each provider and use the same [state directory](../architecture/storage.md) in the viewer. |

## Install for your account

For a source installation, prepare the [desktop assets](#prepare-the-desktop-assets) and [build tools](#build-the-window), then run `./script/quick-install.sh --from-source` from a trusted checkout. On Windows use Git Bash with the vcpkg environment configured. The installer builds a separate local copy and prints the launch command. It leaves provider configuration alone. A released ZIP and a source build use different folders. See `QUICKSTART.md` at the repository root for removal and the verification process planned for future downloads. Publishing is disabled here.[^quick]

## Try an isolated world first

The terminal build needs no desktop assets. It uses a C++17 toolchain, CMake 3.20 or later and SQLite. macOS uses Foundation. Linux and Windows use Boost.JSON 1.75 or later. Tests are enabled by default and require Python 3.9 or later.[^build] Use a macOS or Linux shell for this example.

```sh
cmake -S . -B build-cli -DCMAKE_BUILD_TYPE=Release
cmake --build build-cli --parallel 4
demo="$(mktemp -d)"
./build-cli/agent-world simulate --state-dir "$demo"
./build-cli/agent-world snapshot --state-dir "$demo"
```

On a fresh state path, expect one project for the current working directory or its enclosing Git root, two main agents and one Codex child. The Codex parent and child are working and the Claude main agent is idle. The simulator queues real sample rows in the chosen directory. Reuse the same path to inspect them, or choose another for a clean run.[^simulator]

## Prepare the desktop assets

**Only desktop builds from source need this step.** Packaged apps include the font and icons. The terminal CLI and hook installer work without them.[^build][^resources]

The source checkout contains the asset manifest. Download the [verified desktop pack](https://github.com/6missedcalls/agent-world/releases/download/assets-v1/agent-world-assets-v1.zip) and keep its name unchanged. See `assets/icons/README.md` for distribution details.[^inventory][^art]

Keep the ZIP intact. Choose one of these locations before running CMake, the source installer or a launcher.[^assets]

- Place `agent-world-assets-v1.zip` beside the checkout. For example, put `~/src/agent-world-assets-v1.zip` next to `~/src/agent-world/`.
- To share it across checkouts, put it at `~/.local/share/agent-world/agent-world-assets-v1.zip`.
- To use a different location, set `AGENT_WORLD_ASSET_ARCHIVE` to the ZIP’s absolute path. This overrides both default locations and disables URL fallback.

Without an explicit archive, the resolver checks the checkout’s parent first, then the shared folder. If neither has the file, it can fetch a direct HTTPS URL set in `AGENT_WORLD_ASSET_URL`. Configuration verifies the ZIP and its contents against `assets/manifest.json` and writes runtime files to `desktop-assets/` inside the build directory. If verification fails, check the selected file and obtain the matching archive before retrying.[^assets][^resources]

## Build the window

**macOS.** Install Apple Command Line Tools, CMake 3.20+ and Python 3.9+. Run `./script/build_and_run.sh` to build and open `build-window/Agent World.app`. The launcher can replace the default viewer from this checkout. To keep a running viewer undisturbed and open the sample state above, use the executable directly after building in a separate directory.[^unix]

```sh
cmake -S . -B build-demo -DCMAKE_BUILD_TYPE=Release -DAGENT_WORLD_BUILD_WINDOW=ON
cmake --build build-demo --target agent-world-window --parallel 4
"build-demo/Agent World.app/Contents/MacOS/Agent World" --state-dir "$demo"
```

**Linux.** For Ubuntu 24.04, use a C++17 compiler, CMake 3.22 or later, Python, pkg-config, Boost.JSON, SQLite, libuv, SDL2, curl, OpenSSL, OpenGL and X11 development libraries. The desktop also needs fonts, CA certificates and a browser opener. See the [Ubuntu package list](./desktop.md#linux). With those prerequisites installed, run `./script/build_and_run.sh` on X11 or XWayland. The script builds in `build-linux` and forwards window arguments such as `--state-dir "$demo"`.[^desktop][^unix]

**Windows.** Use a Visual Studio 2022 x64 developer shell with Desktop development with C++, CMake 3.22 or later, Python and a bootstrapped vcpkg installation. Set `VCPKG_ROOT` or `VCPKG_INSTALLATION_ROOT` to the vcpkg checkout. Run `.\script\build_and_run.ps1`. The launcher configures the `x64-windows-static` triplet and builds under `build-win\Release`.[^windows]

The first desktop build can require network access. The Windows and Linux build defaults to hash-checked raylib and whisper.cpp source archives. Offline builds can supply unpacked source directories with `FETCHCONTENT_SOURCE_DIR_AGENT_WORLD_RAYLIB` and `FETCHCONTENT_SOURCE_DIR_AGENT_WORLD_WHISPER`. [Voice](../guide/voice.md) has a separate first-use model setup.[^deps]

To exercise the game with your own project, [create and place a character](../guide/characters.md). Use an expendable folder for the first turn. A separate world directory keeps application state apart while the provider still works in the chosen project.

## Connect your tools

Setup opens automatically on the first visit to the default world. Closing it or entering **Sample island** saves a `setup-seen-v1` marker in the [state directory](../architecture/storage.md). Reinstalling, updating or switching to Homebrew keeps that marker. Open **Settings → Connections** to run setup again without resetting your world.[^welcome]

Open the desktop app in its default world. Choose Codex, Claude Code or both, then review the account-wide changes and choose **Install hooks**. Until you accept, discovery checks the CLI versions, Codex hook support and existing registrations without editing either profile. You can close setup, try **Sample island** without saving any sample agents or return through **Settings → Connections**. A custom `--state-dir` skips first-run setup and cannot change the account’s connections.[^flow][^service]

The app looks for stable Codex 0.169.0 or newer with hooks enabled and stable Claude Code 2.1.326 or newer with hooks allowed. You supply the CLIs and sign in separately. A packaged app needs no compiler or Python for setup. On macOS the relay is inside `Agent World.app/Contents/Helpers/agent-world`. On Linux and Windows it sits beside the window executable. Keep the full desktop package together.[^service][^runtime]

The wizard checks all supported events for both providers in disposable storage, including the replies required by Codex. It uses an owner-private copy of the relay in the [state directory](../architecture/storage.md) so hooks can queue events while the app is closed. Hooks record activity metadata including project paths, session IDs, models and times. They discard prompt and file contents. Disconnect removes matching handlers for the chosen tool and retains the runtime, history and other settings. Changes are checked against the original file and saved separately for each provider. If a profile changed during setup, check each result before retrying.[^runtime][^profiles]

After connecting, start a **new session in a project folder** and send a prompt. In Codex, review Agent World in `/hooks` first and trust only commands you recognize. Open a fresh Claude Code session to pick up the changes. The check updates automatically for each tool. **Check again** rereads settings without reinstalling. After 30 seconds the wizard suggests troubleshooting steps. **Enter world anyway** and Esc work throughout the wait.[^flow]

| What you see | What it tells you |
| --- | --- |
| Hooks installed | All expected registrations and the local helper are present. The disposable relay check alone cannot confirm a provider loaded them. |
| Waiting for a hook | The selected tool has yet to send fresh activity. Review approval and check that your terminal uses the same profile as the app. |
| Hook received | A real event reached the world. Home folders, filesystem roots and temporary Codex workspaces stay off the map. Open a local project and start a task there. |
| Your island is ready | At least one selected tool sent activity from a project eligible for display. Each tool has its own result. |

For Hermes Agent and OpenClaw, choose **Hermes + OpenClaw** to open [local activity setup](../architecture/observer-integrations.md). You can use these tools without installing either Codex or Claude Code. Copy and review the local provider setup, then start a task. Each observer reports its own activity. Gateway pairing is optional.

### Check a missing connection

In **Settings → Connections**, select a tool. **Activity received** covers the last 15 minutes. **Paths** shows the last hook time, the project result and the relay destination. Select **Executable** or **Profile** to see the path. Path details are hidden while islands are hidden, Solo is active or visibility settings are locked. **Test connection** waits for a new event without editing the profile or sending a prompt. **Repair** restores matching handlers and **Update** replaces an older shared relay after verification.[^flow][^service]

Delivery is tracked per provider. A different active session of the same provider can satisfy a test. If you have several profiles, pause work in the other sessions while you check one. Earlier versions recorded only the event time. A missing or ambiguous folder stays unknown until new activity arrives.[^flow][^service]

| Platform | Default Codex file | Default Claude Code file |
| --- | --- | --- |
| macOS and Linux | `~/.codex/hooks.json` | `~/.claude/settings.json` |
| Windows | `%USERPROFILE%\.codex\hooks.json` | `%USERPROFILE%\.claude\settings.json` |

The desktop app uses `CODEX_HOME` and `CLAUDE_CONFIG_DIR` when set, then a previously selected folder, then `.codex` and `.claude` under your account home. A desktop shortcut can inherit different variables than a terminal. If asked to choose, open **Profile** and confirm the folder your CLI uses. **Other profile** previews the alternative. You can also drop the settings folder or its `hooks.json` or `settings.json` file, or paste its absolute path. **Use & check** runs discovery. Connecting saves an explicit folder choice in the private state directory. Each change affects only the selected profile. Disconnect old profiles separately if you switch.[^service][^profiles]

Executable discovery checks absolute `PATH` entries, common installation folders and user tool managers. These include Homebrew on Mac, npm, Bun, Volta, pnpm, NVM and mise on Unix, and Roaming npm, WinGet links, Scoop, Volta and Node installations on Windows. It does not source shell startup files or scan project directories. If discovery fails, drop a trusted `codex` or `claude` executable (`.exe` on Windows) or paste its full path. **Use & check** runs the selected CLI to check support. This executable choice lasts for setup in the current app session only. **Auto detect** clears the current override. These choices do not change your shell or character launch settings.[^discovery][^service]

## Add external activity on macOS

The Finder shortcut `Install Agent World.command` asks before changing your provider settings. Press Return to cancel. Running `./install` directly applies those changes immediately. See the [Mac guide](../guide/manual.md#install-on-your-mac) for supported versions.

The hook installer builds a separate terminal runtime using Apple Command Line Tools and Python. It does not require the game build. Use the first check to identify supported providers and the last one to confirm what changed.

```sh
./install doctor
./install
./install doctor
```

The installer checks for a stable Codex CLI at least `0.169.0` with hooks enabled or a stable Claude Code at least `2.1.326` with hooks allowed by the inspected settings. These are this installer’s checks. The default install skips an unsupported CLI if another is available. Use `--provider codex` or `--provider claude` to require one provider. A configuration error can leave the other provider registered, so read each result.[^installer]

| Provider | Profile file | After registration |
| --- | --- | --- |
| Codex | `$CODEX_HOME/hooks.json`, normally `~/.codex/hooks.json` | Open a new session and approve Agent World entries with `/hooks`. |
| Claude Code | `$CLAUDE_CONFIG_DIR/settings.json`, normally `~/.claude/settings.json` | Open a new session to reload the settings. |

Before registering hooks, the installer sends test events through the candidate relay in disposable storage and checks the snapshot. A first install tests the selected providers. Every upgrade tests all seven registered events for each provider, including the expected stop acknowledgements, because both providers share one executable. These checks run in disposable storage with an eight-second total budget. A failed probe leaves the previous executable and both profiles alone. With `--provider codex` or `--provider claude`, only the selected profile is edited. The installer then initializes the candidate in the chosen state directory. If initialization fails, the previous executable and profiles stay in place. On an upgrade, the installer keeps the existing executable active until registration succeeds. If another program edits a profile during initialization, review the reported change and rerun the installer. Each profile is saved independently.[^installer]

The installer preserves other handlers, rewrites changed JSON atomically and rejects invalid JSON, duplicate keys and symlinked configuration files. Use `--codex-home`, `--claude-home` and `--state-dir` for custom locations. `--binary` selects an existing executable. Run `./install uninstall` with the same provider, profile and state options to remove matching handlers. The runtime and history remain. Restart affected sessions.[^installer]

## Connect a manually managed relay

On Windows or Linux, run the built `agent-world init` with your chosen absolute state path. In the provider’s hook settings, pass the event JSON on standard input to the absolute executable path followed by `hook codex` or `hook claude` and `--state-dir` with that same path. Quote each path for its command environment. Register only the [events handled for that provider](../architecture/relay.md).

Check a new session with `agent-world watch` using that directory. If an event is missing, [test the relay separately](./diagnostics.md) before changing credentials or permissions.

[^assets]: Desktop ZIP lookup, verification and extraction in `script/desktop_assets.py`.
[^inventory]: Archive name and SHA-256 digests for the ZIP and each file in `assets/manifest.json`.
[^resources]: Resource preparation during window configuration in `cmake/DesktopAssets.cmake`.
[^art]: Artwork distribution and maintenance in `assets/icons/README.md`.
[^quick]: Per-user source installation, attestation checks and version selection in `script/quick-install.sh`.
[^build]: Core, window and test requirements in `CMakeLists.txt`.
[^unix]: Launch behavior on macOS and Linux in `script/build_and_run.sh`.
[^windows]: Windows build, triplet and launch options in `script/build_and_run.ps1`.
[^desktop]: Platform packages and manual hook setup in `knowledge/operations/desktop.md`.
[^deps]: Pinned portable dependency sources in `cmake/DesktopDependencies.cmake`.
[^installer]: Profile discovery, version checks and handler updates in `script/hooks`.
[^simulator]: Sample event sequence and snapshot commands in `src/main.cpp`.
[^welcome]: First-launch behavior and dismissal in `src/setup/wizard.cpp`.
[^flow]: Setup steps and receipt freshness in `src/setup/wizard_flow.cpp`.
[^service]: Provider discovery and registration in `src/setup/service.cpp`.
[^discovery]: Executable search order and managed Node directories in `src/provider_path.hpp`.
[^runtime]: Bundle paths and disposable delivery checks in `src/setup/runtime.cpp`.
[^profiles]: Independent profile updates in `src/setup/profiles.cpp`.
