# Install Agent World

[Explore an island in your browser](https://playagentworld.com/#gameplay) or install the desktop app to work with your own projects. On Windows, use the [Windows installer](#windows-installer) or [build from source](#install-from-source). To connect a provider, install and sign in to Codex or Claude Code separately.

## Homebrew on macOS and Linux

Use a current version of [Homebrew](https://brew.sh/). On Linux, check the [runtime packages and Arch Linux instructions](#linux-runtime-packages) first.

```sh
brew install --cask 6missedcalls/tap/agent-world
```

If Homebrew asks for trust, review the [cask in the tap](https://github.com/6missedcalls/homebrew-tap) before approving it. You can limit trust to Agent World with `brew trust --cask 6missedcalls/tap/agent-world` and repeat the install command.

| System | Launch |
| --- | --- |
| macOS 13+ on Apple silicon or Intel | Open **Agent World** in Applications or run `open -a "Agent World"`. |
| Linux x64 | Run `agent-world-window` from your graphical session. The `agent-world` command runs the terminal tools. |

Follow the [first launch steps](#open-the-app). To update, finish active work, close the app and run `brew upgrade --cask 6missedcalls/tap/agent-world`. For a manual install, see [direct downloads](#install-a-published-build).

## Install from source

Use Python 3.9+ and the build tools for your desktop listed below. A desktop build also needs the [artwork and font pack](assets/icons/README.md). Use the complete source ZIP or look for `agent-world-assets-v1.zip` under the matching [release assets](https://github.com/6missedcalls/agent-world/releases). The terminal simulator works without the pack.

Place the ZIP and your checkout in the same parent directory. For example, use `~/projects/agent-world-assets-v1.zip` alongside `~/projects/agent-world/`. If you keep the ZIP elsewhere, set `AGENT_WORLD_ASSET_ARCHIVE` to its full path. The complete source download (`agent-world-0.0.3-source.zip`) includes both items in that layout. Extract the outer ZIP only.

From the root of a trusted Agent World checkout, run this as your normal user.

```sh
./script/quick-install.sh --from-source
```

The installer builds in a fresh temporary directory, downloads build dependencies and prints a launch command. It leaves the game closed and your hooks, startup settings and shell profile unchanged. Review the code before building a contributor's branch. A source build executes the checkout's build scripts.

| Desktop | Build prerequisites | To build and launch without installing |
| --- | --- | --- |
| macOS | [Apple Command Line Tools, CMake 3.20+ and Python 3.9+](knowledge/guide/manual.md#open-the-world-on-macos) | `./script/build_and_run.sh` |
| Ubuntu 24.04 x64 | [Build dependencies](knowledge/operations/desktop.md#linux) and X11 or XWayland | `./script/build_and_run.sh` |
| Windows x64 | [Visual Studio, CMake, Python and vcpkg](knowledge/operations/desktop.md#windows). Run the installer in Git Bash with `VCPKG_ROOT` or `VCPKG_INSTALLATION_ROOT` set. | `.\script\build_and_run.ps1` in a Visual Studio developer PowerShell |

Local builds have a separate folder, such as `source-0.0.3`, under the install locations below. On a Mac, the installer checks the local app's ad hoc signature. This build is for your own use. Downloads always use the release checks below. A failed download never triggers a source build.

For Hermes Agent or OpenClaw, choose **Hermes + OpenClaw** in setup or press **G** and open **Watch**. [Connect your provider](knowledge/architecture/observer-integrations.md) and start a task. For Hermes Gateway, enter the project folder before copying the hooks so workers appear on the right island.

For a first chat, sign in to Codex or Claude Code, choose **Characters → Add project** and select a disposable folder. Create a character and drag it onto the island. Before choosing **Trust and send**, [review the folder](SECURITY.md#before-sending-agent-work). Sending a prompt can run project hooks and change files. You can also [try the simulator](README.md#try-a-sample-world) without a provider account.

## Open the app

The setup wizard opens once for the default world. Choose **Sample island** to explore without touching your provider profiles. The sample runs entirely in memory. If you already see your islands after reinstalling or updating, open **Settings → Connections** to revisit setup.

1. Choose the tools you want to watch. The wizard checks installed CLIs. You supply the provider apps and sign in separately.
2. Review the account-wide changes and choose **Install hooks**. The packaged app includes its relay, so this step needs no compiler, Python, administrator access or separate installer.

3. Open a fresh session in a project folder and start a task. In Codex, review the Agent World entries in `/hooks` first and approve only commands you recognize. The connection check updates automatically. You can choose **Enter world anyway** at any time.

**Hook received** means activity reached this computer. Your home folder, drive roots and temporary Codex workspaces stay off the map. For a missing island, open **Settings → Connections**, choose the tool and select **Paths** to see the last hook and test again. [Setup and privacy details](knowledge/operations/setup.md#connect-your-tools).

For a Mac without the desktop app, the [terminal installer](knowledge/guide/manual.md#install-on-your-mac) remains available.

## Install a published build

Open [GitHub Releases](https://github.com/6missedcalls/agent-world/releases) and choose a version. Use the steps for the assets listed there. These examples use `0.0.3`. For a source build, use the project’s complete source ZIP, which includes the art pack. GitHub’s automatic source archives contain only tracked files.

| System | Download | Install |
| --- | --- | --- |
| macOS 13+ on Apple silicon or Intel | `AgentWorld.dmg` | Open the disk image, drag Agent World to Applications and open the app there. |
| Arch Linux x64 | `agent-world-0.0.3-linux-x64.zip` | [Check dependencies and launch the game](#linux-runtime-packages). |
| Windows x64 | `AgentWorld-Setup.exe` | [Verify the unsigned installer](#windows-installer), then open Agent World from Start. |
| Ubuntu 24.04 x64 | `AgentWorld-amd64.deb` | In the download folder, run `sudo apt install ./AgentWorld-amd64.deb`. Open Agent World from the application menu. |

Check the release version and [signed checksums](knowledge/operations/releasing.md#verify-the-downloads) before installing. The signed list covers all three platforms. To verify provenance with GitHub CLI, run `gh attestation verify AgentWorld.dmg --repo 6missedcalls/agent-world --signer-workflow 6missedcalls/agent-world/.github/workflows/release.yml --source-ref refs/heads/main --deny-self-hosted-runners` with your downloaded filename. Follow the connection steps above on first launch. To upgrade a native install, quit Agent World and repeat the install with the new package.

### Windows installer

`AgentWorld-Setup.exe` installs for your Windows account. **The installer is unsigned.** Microsoft Defender SmartScreen may show an unknown publisher warning. Smart App Control or an organization policy may block it. Keep those protections enabled. [Microsoft explains how reputation works](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/smartscreen-reputation).

1. Download the installer from the [official release](https://github.com/6missedcalls/agent-world/releases). In PowerShell, run `Get-FileHash .\AgentWorld-Setup.exe -Algorithm SHA256` in the download folder. Compare it with the [verified checksum list](knowledge/operations/releasing.md#verify-the-downloads). Stop if verification fails.
2. If your device permits installation, run the installer and open **Agent World** from Start. Uninstall it through **Settings → Apps → Installed apps**. Your saved world stays on your machine.
3. For a source build, download `agent-world-0.0.3-source.zip`, extract it and follow the [Windows build instructions](knowledge/operations/desktop.md#windows).

### Mac app updates

In a Sparkle-enabled Mac app, choose **Agent World → Check for Updates…**. Turn on **Check Daily for Updates** for optional checks. Installation requires your approval. If an update is waiting, finish your agents’ work, send or clear open drafts and let setup finish. The app waits for five quiet seconds with a connected runner and current activity data, including hidden islands. Update checks require a published Sparkle feed.

### Verified ZIP installs and updates

With Python 3.9+ and a current, signed-in [GitHub CLI](https://cli.github.com/), run this from a trusted checkout on macOS or Linux.

```sh
./script/quick-install.sh
```

The installer takes the exact version from `CMakeLists.txt`, downloads the matching ZIP, checks its [build attestation](https://cli.github.com/manual/gh_attestation_verify) and prints a launch command. It installs under your account without changing hooks, startup settings or your shell profile. Run it as your normal user.

For a ZIP install, run `./script/quick-install.sh --update` to install the latest stable release beside the previous version. This checks the immutable release, tag, commit, ZIP digest and build attestation. It refuses downgrades and existing destination folders. Launch the new copy and check **Settings → Connections** before removing the previous version. The app does not poll for updates in the background.

| Desktop | ZIP asset | Launch after installation |
| --- | --- | --- |
| Apple silicon or Intel Mac | `agent-world-0.0.3-macos-universal.zip` | Open `~/Applications/Agent World/0.0.3/Agent World.app` |
| Linux x64 | `agent-world-0.0.3-linux-x64.zip` | Run `~/.local/opt/agent-world/0.0.3/bin/agent-world-window` |

On **macOS**, the installer also checks Developer ID, notarization and Gatekeeper. Keep network access available for these checks. If a check fails, stop and [report the issue](SECURITY.md). Leave the [Mac security settings](https://support.apple.com/en-us/102445) enabled.

### Linux runtime packages

**Arch Linux x86-64** users can use the Linux ZIP from 0.0.2 onward. Extract the complete archive, then run `./agent-world/bin/agent-world-window` from the directory you extracted it into. The desktop needs OpenGL and X11 or XWayland. The game and relay now include Boost.JSON. If 0.0.1 reports a missing `libboost_json.so.1.83.0`, upgrade Agent World and keep your system Boost packages up to date.

On Arch, the ZIP uses `sdl2-compat`, `sqlite`, `libuv`, `curl`, OpenSSL 3 (`openssl-3` for `libcrypto.so.3` on systems with OpenSSL 4), `libglvnd`, `libx11`, `libxrandr`, `libxi`, `libxcursor`, `libxinerama`, `ttf-dejavu` and `xdg-utils`. Use your existing graphics driver.

On **Ubuntu 24.04 x64**, install the `.deb` with APT or use the following runtime packages for the ZIP and Homebrew builds.

```sh
sudo apt-get update
sudo apt-get install ca-certificates libsqlite3-0 libuv1t64 libsdl2-2.0-0 \
  libcurl4t64 libssl3t64 libgl1 libx11-6 libxrandr2 libxi6 libxcursor1 libxinerama1 \
  fonts-dejavu-core fonts-dejavu-extra xdg-utils
```

### Install without cloning

From a trusted copy of this guide on macOS or Linux, run the following in a **new, empty directory**. This downloads the standalone installer and verifies its provenance before starting it. The installer verifies the ZIP separately. [Release notes can be edited](https://docs.github.com/en/code-security/concepts/supply-chain-security/immutable-releases), so avoid pasting commands or trusting digests from the notes alone.

```sh
gh release download v0.0.3 --repo github.com/6missedcalls/agent-world --pattern quick-install.sh &&
gh attestation verify ./quick-install.sh --hostname github.com --repo 6missedcalls/agent-world \
  --signer-workflow 6missedcalls/agent-world/.github/workflows/release.yml \
  --source-ref refs/heads/main --deny-self-hosted-runners &&
sh ./quick-install.sh --version 0.0.3
```

To use an existing ZIP with a trusted copy of the installer, append `--archive /path/to/file.zip`. To verify a ZIP without GitHub CLI, pass `--sha256` followed by the **exact ZIP digest** from a separately trusted source. This replaces the GitHub attestation check for the ZIP. An unverified checksum beside an untrusted download offers no protection against replacement of both files.

### Update or remove

Install another published version with `./script/quick-install.sh --version X.Y.Z`, replacing `X.Y.Z` with its number. Each version goes into its own directory. An existing version is never overwritten. Finish active turns and close the game before switching versions. Before uninstalling, open **Settings → Connections** and disconnect each tool you no longer want to monitor. Otherwise hooks keep queueing activity while the app is closed. Then remove the installed version folder. Your [private world and chat history](knowledge/architecture/storage.md) are stored separately.
