---
type: Playbook
title: Windows and Linux desktop builds
description: Build, test and stage the desktop app on Ubuntu and Windows.
tags: [desktop, windows, linux, installation, packaging]
generated: { by: "process:codex", at: "2026-12-29T00:25:00Z" }
sources:
  - { id: assets, resource: "repo:script/desktop_assets.py" }
  - { id: art, resource: "repo:assets/icons/README.md" }
  - { id: quick, resource: "repo:QUICKSTART.md" }
  - { id: linux, resource: "repo:script/build_and_run.sh" }
  - { id: win, resource: "repo:script/build_and_run.ps1" }
  - { id: manifest, resource: "repo:vcpkg.json" }
  - { id: native, resource: "repo:cmake/PortableWindow.cmake" }
  - { id: provider, resource: "repo:src/portable/provider.cpp" }
  - { id: creator, resource: "repo:src/panel/creator.cpp" }
  - { id: catalog, resource: "repo:src/character_provider.cpp" }
  - { id: smoke, resource: "repo:tests/smoke_linux_window.py" }
  - { id: roster, resource: "repo:src/characters.cpp" }
  - { id: state, resource: "repo:src/world.cpp" }
  - { id: perms, resource: "repo:src/windows.cpp" }
  - { id: deps, resource: "repo:cmake/DesktopDependencies.cmake" }
  - { id: install, resource: "repo:tests/test_install.py" }
  - { id: ci, resource: "repo:.github/workflows/desktop.yml" }
  - { id: build, resource: "repo:CMakeLists.txt" }
---

# Windows and Linux desktop builds

Run these commands from the root of a trusted checkout. For a per-user installation with the same prerequisites, follow `QUICKSTART.md`.[^quick] The [setup guide](./setup.md) also covers the terminal simulator, macOS and optional hooks.

To [create a character](../guide/characters.md), choose a model that Agent World discovers through an installed Codex or Claude Code CLI.[^creator][^catalog] Once the character is on an island, you can [dictate a draft](../guide/voice.md) locally without sending a turn. Sign in to the selected CLI before sending.

Before either source build, [prepare the desktop assets](./setup.md#prepare-the-desktop-assets). Place `agent-world-assets-v1.zip` beside the checkout or set `AGENT_WORLD_ASSET_ARCHIVE` to its full path. See `assets/icons/README.md` for availability. The packaged game already includes the required files.[^assets][^art]

## Linux

Use a C++17 compiler, CMake 3.22+ and Python 3.9+ with OpenGL and X11 or XWayland. The game and relay link the same static library built from the Boost.JSON headers. Both executables can run without a matching system Boost installation.[^build][^native]

On Arch Linux x86-64, install the build dependencies below, then start at the CMake command in the next block.

```sh
sudo pacman -S --needed base-devel cmake python boost sqlite libuv sdl2-compat curl openssl \
  libglvnd libx11 libxrandr libxi libxcursor libxinerama ttf-dejavu xdg-utils
```

On Ubuntu 24.04 x64, install the development packages with APT. Build, test and stage the game in a fresh directory on either distribution.

```sh
sudo apt-get update
sudo apt-get install build-essential cmake pkg-config python3 ca-certificates \
  libboost-json-dev libsqlite3-dev libuv1-dev libsdl2-dev libcurl4-openssl-dev \
  libssl-dev libgl1-mesa-dev xorg-dev fonts-dejavu-core fonts-dejavu-extra xdg-utils
cmake -S . -B build-linux -DCMAKE_BUILD_TYPE=Release -DAGENT_WORLD_BUILD_WINDOW=ON
cmake --build build-linux --parallel 4
ctest --test-dir build-linux --output-on-failure --no-tests=error
cmake --install build-linux --prefix stage --component game
./stage/bin/agent-world-window
```

For subsequent builds, `./script/build_and_run.sh` launches the window from `build-linux`. Pass `--verify` to run CTest instead.[^linux]

The staged tree includes a desktop entry and a launcher icon. To install the desktop entry into your user profile, change the install prefix to `--prefix "$HOME/.local"`. Ensure the desktop session has `$HOME/.local/bin` on its `PATH` so it can find the game.[^native]

For the optional window smoke test, install `xvfb`, `xauth` and `xdotool`. Run the following command against the staged executable.

```sh
LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a -s "-screen 0 1440x900x24" \
  python3 tests/smoke_linux_window.py stage/bin/agent-world-window
```

The test opens Voice with a missing model, edits the draft and checks skill and file suggestions. It verifies that pressing Enter alone cannot approve the project, confirms the send and checks the fixture reply. It needs no cloud credentials or physical microphone.[^smoke]

## Windows

Install Visual Studio 2022 with the **Desktop development with C++** workload, CMake 3.22+, Python 3.9+ and a bootstrapped vcpkg checkout. Set `VCPKG_ROOT` to that checkout. Use Git Bash for the per-user installer or a Visual Studio x64 developer PowerShell for these build commands.[^quick][^win]

```powershell
cmake -S . -B build-win -A x64 -DAGENT_WORLD_BUILD_WINDOW=ON `
  "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
  -DVCPKG_TARGET_TRIPLET=x64-windows-static
cmake --build build-win --config Release --parallel 4
ctest --test-dir build-win -C Release --output-on-failure --no-tests=error
cmake --install build-win --config Release --prefix stage --component game
.\stage\bin\agent-world-window.exe
```

For subsequent builds, `.\script\build_and_run.ps1` builds and launches the game. Pass `--verify` to run CTest. The launcher also accepts `VCPKG_INSTALLATION_ROOT`.[^win]

The vcpkg manifest selects desktop dependencies when the window is enabled. Start a fresh build directory when changing triplets. The `x64-windows-static` triplet links the dependency libraries and Microsoft C++ runtime statically. The native installer checks that both binaries can run without a separate runtime installer.[^manifest][^native]

The native adapter searches for `codex.exe` and `claude.exe` on `PATH` or in the user’s `.local/bin`. It also recognizes standard global npm script paths when `node.exe` is on `PATH`. Custom shell aliases and arbitrary batch wrappers are unsupported. Restart Agent World after changing `PATH`.[^provider]

## Start playing

1. Open **Characters → Add project** and drop a disposable folder or paste its absolute path. Choose a folder below the drive root and different from your home directory.
2. [Create a character](../guide/characters.md), choose a provider and model, then drag the roster entry onto the island. If discovery fails, check the CLI in the environment that started the game, then click **Refresh**.
3. Type a draft or start [dictation](../guide/voice.md) with **Voice** or **Ctrl+D** over a placed character or its portrait. The initial model download can take about 78 MB. Wait for **Listening** before speaking. **Stop** finishes capture and **Esc** discards it.
4. Review the text before choosing **Send** or [delegating to a team](../guide/delegation.md). On the first send, delegation or manual report, [review the project](../guide/characters.md#first-turn). **Trust and send** applies to all characters in that folder until the window closes. A provider can run hooks and change files. **Back** keeps the draft.

If Voice fails, check **Settings → Privacy & security → Microphone** and desktop-app access on Windows. On Linux, check the default source, mute state and access to the audio service or device. For download issues, check HTTPS and CA certificates or [install a local model](../architecture/portable-voice.md#first-use-and-offline-installation).

### Read formatted replies

Drag to select text. **Ctrl+C** copies the selection and **Ctrl+A** selects the focused history or draft. For wide tables, use a horizontal wheel, hold **Shift** while scrolling or drag the thumb below the table. Copying a table preserves tab-separated columns. **Copy for Codex** places a report on the clipboard for manual pasting.

A click on a web address opens the default browser. Project file links can open a [local preview](../guide/chat.md#inspect-a-linked-source). Use **Copy path** for the location and **Back** or **Esc** to return. See [Chat Markdown](../architecture/chat-markdown.md) for renderer differences and local capture commands.

## State and platform differences

Both the CLI and the desktop window accept `--state-dir` followed by an absolute folder path. Let the app create the directory. Keep the entire [state directory](../architecture/storage.md) private. Voice models use a separate cache.[^state]

| Platform | Default state location |
| --- | --- |
| Windows | `%LOCALAPPDATA%\Agent World` |
| Linux | `$XDG_STATE_HOME/agent-world` or `~/.local/state/agent-world` |
| macOS | `~/Library/Application Support/Agent World` |

Windows uses an owner-specific access control list and rejects reparse points at the state folder and database. Linux and macOS use owner-only POSIX permissions.[^perms][^state]

For [external activity](./setup.md#connect-your-tools), open **Settings → Connections** in the default world. The desktop package contains the relay. If you manage a separate state directory, follow the [manual relay instructions](./setup.md#connect-a-manually-managed-relay) and use the same absolute path for each hook and the window.

On Windows and Linux the owner window runs providers. Keep it open until work finishes. Another window can observe saved history until it acquires the roster lock. Interrupted jobs require review before resubmission. Workers start on demand. **All** is the default worker limit and designated team leads remain available when a limit is set.[^roster] On macOS a detached runner can continue while the window is closed. See [owner recovery](../architecture/storage.md#what-happens-if-the-window-closes).

## Packaging and testing

The default portable build downloads hash-checked source archives for raylib 6.2 and whisper.cpp 1.9.5. It builds a CPU backend with host tuning disabled. The package excludes the speech model.[^deps]

For offline builds, keep a local copy of the asset ZIP and supply unpacked source trees through `FETCHCONTENT_SOURCE_DIR_AGENT_WORLD_RAYLIB` and `FETCHCONTENT_SOURCE_DIR_AGENT_WORLD_WHISPER` or set `AGENT_WORLD_SYSTEM_RAYLIB=ON` and `AGENT_WORLD_SYSTEM_WHISPER=ON` to use installed packages. Supply runtime libraries, any ggml plugins and licenses separately for system packages and custom dynamic builds.[^deps]

Keep the staged directory together, including the adjacent font and licenses. After staging, run `python3 tests/test_install.py stage build-linux/desktop-assets` on Linux or `python tests/test_install.py stage build-win/desktop-assets` on Windows. The second argument points to the verified build resources for comparison. On Linux use `ldd` to inspect dependencies on a trusted local build before moving it between systems.[^install]

The hosted workflow builds all three desktops, runs CTest and validates each package. Linux and Windows also test installation from a local ZIP. Linux exercises a virtual X11 display. Windows repeats the concurrent hook test four times after the full suite. The Mac job checks the universal app, local signature, Apple Speech linkage, icon and bundled notices.[^ci]

On macOS a separate test build with `-DAGENT_WORLD_PORTABLE_HOST_TEST=ON` uses the portable adapters and installed Whisper, SDL2, libuv, Boost.JSON, curl and OpenSSL packages. Use the standard macOS build for Apple Speech.[^build]

Before [publishing a release](./releasing.md), check startup, microphone access, first model download where applicable, provider sign-in and the project prompt on each target desktop. See the [testing guide](./testing.md) for automated and installed-provider checks.

### Measuring voice latency

Use [standalone voice replay](../architecture/portable-voice.md#standalone-verification) to compare recognition with fixed input. Measure recording quality and rendering speed separately on the target device.

[^assets]: Desktop ZIP lookup, verification and extraction in `script/desktop_assets.py`.
[^art]: Artwork distribution and maintenance in `assets/icons/README.md`.
[^quick]: Per-user installation and prerequisites in `QUICKSTART.md`.
[^linux]: Linux launcher in `script/build_and_run.sh`.
[^win]: Windows developer shell and launcher in `script/build_and_run.ps1`.
[^manifest]: Windows feature selection and baseline in `vcpkg.json`.
[^native]: Desktop packaging, platform resources and installed components in `cmake/PortableWindow.cmake`.
[^provider]: Executable discovery in `src/portable/provider.cpp`.
[^creator]: Model selection and the check before creating a character in `src/panel/creator.cpp`.
[^catalog]: Model discovery through the installed CLIs in `src/character_provider.cpp`.
[^smoke]: Isolated X11 interaction test in `tests/smoke_linux_window.py`.
[^roster]: Roster ownership, queue and worker limits in `src/characters.cpp`.
[^state]: Default state directories and storage in `src/world.cpp`.
[^perms]: Windows state path and permissions checks in `src/windows.cpp`.
[^deps]: Pinned desktop dependencies and offline options in `cmake/DesktopDependencies.cmake`.
[^install]: Staged desktop checks in `tests/test_install.py`.
[^ci]: Hosted build, installation and packaging checks in `.github/workflows/desktop.yml`.
[^build]: Desktop target and host-test selection in `CMakeLists.txt`.
