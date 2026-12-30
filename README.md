<div align="center">

# Agent World

**A desktop game for Codex, Claude Code, Hermes Agent and OpenClaw. Each project becomes an island. Your coding agents become the crew.**

**Install with [Homebrew](https://brew.sh/) on macOS or Linux**

```sh
brew install --cask 6missedcalls/tap/agent-world
```

**macOS** · Open **Agent World** in Applications. &nbsp; **Linux x64** · Run `agent-world-window`.

[Homebrew setup](QUICKSTART.md#homebrew-on-macos-and-linux) · [Linux requirements](QUICKSTART.md#linux-runtime-packages) · [Windows installer](QUICKSTART.md#windows-installer) · [Direct downloads](#direct-downloads)

<a href="https://playagentworld.com/"><img src="https://playagentworld.com/og/agent-world.png" width="100%" alt="Agent World — a crew of voxel robots at work on a floating Meadow island at sunset"></a>

[![Codex hooks](https://img.shields.io/badge/OpenAI-Codex-16836d)](knowledge/operations/setup.md#connect-your-tools)
[![Claude Code hooks](https://img.shields.io/badge/Anthropic-Claude_Code-b95532)](knowledge/operations/setup.md#connect-your-tools)
[![C++17](https://img.shields.io/badge/C%2B%2B-17-345c9c)](CONTRIBUTING.md)
[![raylib](https://img.shields.io/badge/graphics-raylib-655198)](knowledge/architecture/overview.md)
[![SQLite](https://img.shields.io/badge/local-SQLite-31678b)](knowledge/architecture/storage.md)
[![MIT license](https://img.shields.io/badge/license-MIT-396646)](LICENSE)

**[PlayAgentWorld.com](https://playagentworld.com/)** · **[Interactive tour](https://playagentworld.com/#gameplay)** · [Quick start](#your-first-island) · [FAQ](#faq) · [Docs](knowledge/index.md)

</div>

## See your coding agents at work

Start a task in your terminal and watch an agent walk to a workstation. Give a teammate a second task, then follow the report back to the lead. When several projects are active, switch islands or focus on just one with Solo.

| [Map your projects](knowledge/guide/islands.md) | [Create your crew](knowledge/guide/characters.md) | [Delegate a mission](knowledge/guide/delegation.md) |
| :---: | :---: | :---: |
| <img src="https://playagentworld.com/media/tour-islands.webp" width="260" alt="Cozy Lo-fi Café and Tokyo Nights side by side"> | <img src="https://playagentworld.com/media/tour-crew.webp" width="260" alt="A baker, a courier and an agent with headphones"> | <img src="https://playagentworld.com/media/tour-mission.webp" width="260" alt="A worker hands a report to the team lead carrying a flag"> |
| Pick a setting for each folder, from Meadow to Tokyo Nights. | Choose a provider and model, then customize each character. | Use native subagents or assign a team and choose who gets the report. |

## Direct downloads

To install manually, choose your platform under **Assets** on [GitHub Releases](https://github.com/6missedcalls/agent-world/releases) or [build from source](#build-from-source).

| Platform | What to look for | Get started |
| --- | --- | --- |
| **macOS 13+** · Apple silicon and Intel | `AgentWorld.dmg` | Open the disk image and drag **Agent World** into Applications. |
| **Ubuntu 24.04** · x64 | `AgentWorld-amd64.deb` | From the download folder, run `sudo apt install ./AgentWorld-amd64.deb`. |
| **Arch Linux** · x64 | `agent-world-0.0.3-linux-x64.zip` | [Extract the ZIP and launch the game](QUICKSTART.md#linux-runtime-packages). |
| **Windows** · x64 | `AgentWorld-Setup.exe` | [Verify the unsigned installer](QUICKSTART.md#windows-installer) or [build from source](knowledge/operations/desktop.md#windows). |

All three installers include the artwork and local hook relay. See the [install guide](QUICKSTART.md) for Homebrew, verified ZIP installs and updates. [Verify a download](knowledge/operations/releasing.md#verify-the-downloads) before opening it.

## Your first island

Choose **Sample island** to explore without signing in. Connect Codex or Claude Code in the setup wizard, or [add Hermes Agent or OpenClaw](#watch-hermes-agent-or-connect-openclaw).

### Watch a project with Codex or Claude Code

1. Open **Settings → Connections**, select a tool and review the [hook changes](knowledge/operations/setup.md#connect-your-tools).
2. For Codex, open a new session, enter `/hooks` and approve only the Agent World entries you recognize. For Claude Code, start a fresh session.
3. Start a task in a local project folder. The connection check shows when a hook arrives and when an island is ready. A task in your home folder can confirm delivery without creating an island.

### Watch Hermes Agent or connect OpenClaw

Choose **Hermes + OpenClaw** during setup, or press **G** on the map. Choose **Hermes** or **OpenClaw** to set up local activity without a login. Start a task and check its status in **Connections**. Each provider shows its last result for 15 minutes. Local setup works with hidden islands. OpenClaw players can also pair a Gateway, click a character to chat and choose whether to review tool requests or manage agents. See the [setup and permission guide](knowledge/architecture/observer-integrations.md).

### Send your crew a mission

Open **Characters → Add project** and choose a folder. [Create a character](knowledge/guide/characters.md), pick a model and drag the character onto the island. Review the folder, instructions and hooks before choosing **Trust and send**.

Try this with a [team lead](knowledge/guide/delegation.md) on a project you trust.

> Find one place where the README disagrees with the code. Ask one teammate to check the setup steps and another to check the tests. Report the file and line for each mismatch. Leave all files unchanged.

## Beyond the first mission

<a href="knowledge/guide/islands.md#evolution"><img align="right" src="https://playagentworld.com/media/tour-pet.webp" width="170" alt="A crowned Meadow fox with nine star-tipped tails"></a>

- [Navigate the map](knowledge/guide/islands.md), cycle through Meadow, Neon 2099, Cozy Lo-fi Café and Tokyo Nights, hide idle characters or focus on one project in Solo.
- [Write a prompt](knowledge/guide/chat.md), [dictate a draft](knowledge/guide/voice.md) or [mention skills, files and links](knowledge/references.md).
- [Hatch a companion](knowledge/guide/islands.md#level-up-your-companion). Saved replies earn XP for the island. Collect variants and badges, preview milestones and keep your cosmetics through prestige.
- [Troubleshoot missing activity](knowledge/operations/diagnostics.md) or [recover an interrupted turn](knowledge/architecture/storage.md).

<br clear="right">

## FAQ

### Can I watch existing Codex and Claude Code sessions?

Connect each tool once in **Settings → Connections**. Start a fresh session after setup. The [local hook relay](knowledge/architecture/relay.md) discovers projects as events arrive. It does not scan your drive or import old conversations.

### What stays on my machine?

Hooks store activity metadata locally, including project paths, session IDs and timestamps. They leave out prompt text and file contents. When you chat inside Agent World, your prompt goes to your chosen provider. The agent can modify files with its existing permissions. [Saved conversations](knowledge/architecture/storage.md) can contain private data.

### Do I need an account to try the game?

The [browser tour](https://playagentworld.com/#gameplay) and the **Sample island** work without signing in. For real work, connect the tool you already use. Watching Hermes or OpenClaw activity requires no Gateway login in Agent World.

## Build from source

Agent World uses C++17, raylib and SQLite. Start with the build instructions for [macOS](knowledge/guide/manual.md#open-the-world-on-macos), [Linux](knowledge/operations/desktop.md#linux) or [Windows](knowledge/operations/desktop.md#windows).

For the desktop app, keep [`agent-world-assets-v1.zip`](assets/icons/README.md) beside the checkout. The complete source package includes the pack alongside the source folder. Run this from the project root on macOS or Linux, or in Git Bash on Windows.

```sh
./script/quick-install.sh --from-source
```

The installer prints the launch command and leaves your provider settings alone. The [terminal hook installer](knowledge/guide/manual.md#install-on-your-mac) and simulator work without the artwork pack.

## Try a sample world

The simulator works without a provider account or changes to your hook settings. On macOS or Linux, start in the repository root with CMake 3.20+, a C++17 compiler, SQLite and Python 3.9+. Linux builds need Boost.JSON 1.75+ headers at compile time. The resulting binaries run without a system Boost installation.

```sh
cmake -S . -B build-cli -DCMAKE_BUILD_TYPE=Release
cmake --build build-cli --parallel 4
demo="$(mktemp -d)"
./build-cli/agent-world simulate --state-dir "$demo"
./build-cli/agent-world snapshot --state-dir "$demo"
```

You should see one project and three agents in the terminal. To see them on the map, open a desktop build with the same `--state-dir "$demo"`. See the [setup guide](knowledge/operations/setup.md) for the executable paths and platform requirements.

## Contributing

Start with the [contributor guide](CONTRIBUTING.md) for a source map, build commands and tests. The [Open Knowledge Format docs](knowledge/index.md) cover architecture, setup and diagnostics. GitHub tests changes on macOS, Linux and Windows. Please follow the [security reporting guide](SECURITY.md) for sensitive issues.

## License

Agent World’s own code is available under the [MIT License](LICENSE). See [third-party notices](THIRD_PARTY.md) for the bundled parser, typeface and desktop dependencies.
