---
type: Guide
title: Mac setup and desktop controls
description: Install the app, decide whether to register hooks and learn the map and chat controls.
tags: [macos, hooks, controls, runner]
generated: { by: "process:codex", at: "2026-12-29T00:25:00Z" }
sources:
  - { id: client, resource: "repo:src/apple/character_client.mm" }
  - { id: assets, resource: "repo:script/desktop_assets.py" }
  - { id: art, resource: "repo:assets/icons/README.md" }
  - { id: navigation, resource: "repo:src/window/navigation.cpp" }
  - { id: hud, resource: "repo:src/window/hud.cpp" }
  - { id: feed, resource: "repo:src/window/feed.cpp" }
  - { id: quick, resource: "repo:script/quick-install.sh" }
  - { id: launcher, resource: "repo:Install%20Agent%20World.command" }
  - { id: hooks, resource: "repo:script/hooks" }
  - { id: window, resource: "repo:src/window.cpp" }
  - { id: runner, resource: "repo:src/apple/character_runner.mm" }
---

# Mac setup and desktop controls

Use the [setup guide](../operations/setup.md) to try a sample world or install a per-user build. For other platforms see [Windows and Linux](../operations/desktop.md).

## Install on your Mac

Packaged apps include the font and icons. For a source build, [prepare the desktop assets](../operations/setup.md#prepare-the-desktop-assets) first. Put `agent-world-assets-v1.zip` beside the checkout or set `AGENT_WORLD_ASSET_ARCHIVE` to its full path. See `assets/icons/README.md` for availability.[^assets][^art]

With Apple Command Line Tools, CMake 3.20+ and Python 3.9+ installed, run `./script/quick-install.sh --from-source` in a trusted checkout. The command prints a launch path and leaves provider settings alone. You can [create a character](./characters.md) and [send it work](./chat.md) without installing any hooks.[^quick]

### Optional activity hooks

Use the [in-game wizard](../operations/setup.md#connect-your-tools) to connect installed tools on first launch. Open **Settings → Connections** later to check activity, get approval help or remove hooks. Use **Sample island** to explore without an account.

### Terminal-only setup

To watch sessions without installing the desktop app, the optional source installer uses Python 3.9+ and Apple Command Line Tools to build a separate relay. It needs no desktop assets, CMake or administrator access.

In Finder, **Install Agent World.command** only sets up these hooks. It asks for confirmation and defaults to **No**. In Terminal, check which providers would be configured first.

```sh
./install doctor
```

To register hooks for all compatible providers, run the following command. It applies changes immediately.

```sh
./install
```

Start a new Claude Code or Codex session after setup. In Codex, run `/hooks` and approve the Agent World entries once. The installer prints a command to watch activity in Terminal. Activity queues even while the app is closed.

To remove the registrations, run the following command.

```sh
./install uninstall
```

Use `--provider codex` or `--provider claude` to target one CLI. Use `--binary /absolute/path/to/agent-world` to install from a prebuilt executable. The installer defaults to `$CODEX_HOME/hooks.json` (usually `~/.codex/hooks.json`) and `$CLAUDE_CONFIG_DIR/settings.json` (usually `~/.claude/settings.json`). Use `--codex-home`, `--claude-home`, and `--state-dir` to isolate a test.

The installer appends dedicated wildcard registrations, preserves other JSON settings and hooks, and atomically replaces changed files while keeping their mode. It accepts strict JSON and rejects duplicate keys, malformed configuration, and symlinked config files. Changed JSON files are reformatted. Repeating the same installation leaves the files intact. Uninstall removes matching Agent World handlers, retains other handlers and settings, and keeps the local database and runtime. Restart open provider sessions to reload their registration lists.

| Provider | Validated event set and coverage |
| --- | --- |
| Codex CLI | Stable 0.169.0 or newer with `codex features list` reporting `hooks … true`. Registers `SessionStart`, `UserPromptSubmit`, `Stop`, `SessionEnd`, `SubagentStart`, `SubagentStop`, and `Interrupt`. Review and trust the new hooks via `/hooks` in Codex. An existing inline `[hooks]` declaration can coexist with the new sidecar and Codex may log a mixed-source warning. The installer leaves `config.toml` untouched. |
| Claude Code | Stable 2.1.326 or newer. Registers the same six session, turn, and subagent hooks, plus `StopFailure`. Restart Claude Code to pick up additions. Effective managed policy or project configuration can prevent hooks from running. |

The default install skips CLI versions below these floors. With `--provider`, an unavailable or unsupported CLI is an error. A configuration update can fail after the other provider has been registered. Check the output for each provider and run `./install doctor` again to confirm.

[OpenAI hook reference](https://learn.chatgpt.com/docs/hooks) · [Codex 0.169.0 event declarations](https://github.com/openai/codex/blob/rust-v0.169.0/codex-rs/hooks/src/lib.rs) · [Codex 0.169.0 runtime metadata](https://github.com/openai/codex/blob/rust-v0.169.0/codex-rs/core/src/hook_runtime.rs) · [Claude Code hook reference](https://code.claude.com/docs/en/hooks)

The optional installer checks compatible provider versions, writes the selected settings and preserves unrelated hooks.[^launcher][^hooks]

## Open the world on macOS

To build and launch directly from a trusted checkout, follow the [source prerequisites](#install-on-your-mac), then run this from the repository root.

```sh
./script/build_and_run.sh
```

The script builds and opens `build-window/Agent World.app`. Its first build downloads the pinned 3.5 MB macOS raylib archive into the build folder. The hook installer remains independent of raylib and CMake. Once built, the world also opens directly from Finder. [raylib 6.2 release](https://github.com/raysan5/raylib/releases/tag/6.2)

Each project gets an island. The world hides activity attributed directly to your home directory, the disk root, or a generated Codex chat workspace. Git repositories inside the workspace directory still appear. Open the project selector in the top left or press **Tab** to browse islands and see all live agents. Select an island to focus it. Drag the map to pan, scroll or press **+** and **−** in the top right to zoom, and use the corner frame button or **Home** for the overview. Click a portrait in the bottom bar or a character on the map to inspect a session or open a conversation. **Esc** goes back. A crowded island uses smaller characters and additional rows. The party bar prioritizes native leads and active work. Ended and stale sessions disappear.[^navigation][^hud]

With the chat and roster closed, select a project and click the planet beside the zoom controls or press **T** to change its island style. The choice is saved per project in the local state directory. The selected project sets the sky. Each island keeps its own terrain, traffic, props and character animations. Switching during a handoff preserves the participants and the progress of the exchange.

**Three pulsing bars** mark a working character overhead, on their portrait and beside the island’s working count. Hover a character to see their name, role and current activity.[^hud] Characters who are idle can read or socialize. Once the three fixed workstations fill up, other workers use portable equipment. The Neon 2099 cargo shuttle is ambient traffic and runs independently of tasks.

| Activity | Meadow (default) | Neon 2099 |
| --- | --- | --- |
| Working | Hammer at a bench, plan at the map table, study a crystal | Scan a module, adjust a hologram, tune an energy core |
| Additional workers | Sketch at a drafting board | Operate a holographic console |
| Native subagent arrives | Golden fireflies | Cyan teleport beam |
| Idle reading | Open a book | Use a handheld display |
| Moving and resting | Walk, wave, greet a butterfly | Glide on jets, wave, greet a drone |
| Assigning work | Pass a letter with an amber seal | Send a pink data packet |
| Reporting back | Return a mint-sealed letter | Transmit a cyan data packet |
| Saved replies | Light flowers in the garden | Power cells along the platform edge |

The camera starts on an occupied island. A native child disappears when it stops, and a return animation travels to its parent. A stop alone does not establish success. Idle greetings never send messages. The eight flowers or cells count saved replies from visible characters and do not estimate task progress.

Use the [island guide](./islands.md) to hide projects, adjust idle visibility, change Adult mode and [follow the pet milestones](./islands.md#evolution). The [team guide](./delegation.md) explains which handoffs can start other agents.

### Characters and activity

Hook sessions and subagents get a consistent look based on their IDs. Existing characters without a saved appearance also get a stable starting look. An orchestrator carries a gold pennant. Portraits and the island share the same voxel geometry. The interface uses Jersey 10 (`assets/OFL.txt`) under the SIL Open Font License.

The window reads live activity on a background thread and reloads saved projects when reopened. Rendering targets 60 FPS during focused interaction, active work or dictation and 30 FPS when idle or unfocused. A minimized window pauses drawing. The window keeps redrawing during a macOS resize drag.[^window]

An existing Codex chat can keep its recorded working folder when it is moved into a project. Agent World can link that specific chat to its local project in its private `codex-project-links.tsv` file. Each line stores the Codex session ID, original project root, and destination folder separated by tabs. The window loads those links at startup and groups the chat and its subagents under the linked project.[^feed]

Codex reports the active model for its subagents. Claude Code can report the main session's model at startup and leaves child model IDs out of its subagent hooks, so Agent World shows **Model unavailable** for those children. [Codex hooks](https://learn.chatgpt.com/docs/hooks) · [Claude Code hooks](https://code.claude.com/docs/en/hooks) · [Codex subagents](https://learn.chatgpt.com/docs/agent-configuration/subagents)

## Chat shortcuts

| Action | Controls |
| --- | --- |
| Create and place a character | Open **Characters**, select **+** and drag the new character onto an island. Before sending, [check the folder and trust prompt](./characters.md#first-turn). |
| Dictate | Hover over a portrait and press **Cmd+D**. Wait for **Listening**. Press **Enter** to finish, then review the draft. [Voice setup](./voice.md) |
| Insert a reference | Type `@` for a file, `$` for a Codex skill or `/` for a Claude Code skill. Select a match with **Tab** or **Enter**. [Search and previews](../references.md) |
| Inspect a reply | Choose **Expand** for a wider view. **Cmd+C** copies selected text. **Cmd+A** in the transcript selects retained messages. [Formatting](../architecture/chat-markdown.md) |

## Closing and restarting the window

**Windows and Linux** run turns in the owner window. Keep it open until the turn finishes. Another window can read saved history and take over after the owner closes. A closed or interrupted turn is never automatically repeated.

**On macOS**, you can close the window or run `./script/build_and_run.sh` during a turn. The bundled `agent-world-runner` keeps working in the background. Reopen Agent World to see the same sessions, queued turns, reports and replies. **Working** means a turn is running. **Waiting** means the character is queued or waiting for teammates. Each provider session runs one turn at a time. Characters sharing a project also share its files.

An older Mac runner can finish active jobs. For a busy character with an established session, the new viewer can save a follow-up locally as **You (queued during upgrade)**. It waits for the upgraded runner to check the project, placement, recipient and session before delivery. A linked Codex destination must wait for the upgrade. Keep or reopen the viewer to resume delivery. Other edits may need to wait until the old runner goes idle.

If you see **Not sent**, copy the **Unsent draft** from the conversation, review the reason and destination, then edit and send it. For **Delivery unconfirmed**, check the session and project first. The earlier request may already have run.[^client]

The first upgrade from a version that ran turns inside the viewer must let those turns finish. The launcher waits for the old viewer’s provider processes before replacing it. Avoid manually quitting that older viewer mid-turn.

Mac windows for the same state directory share one runner through a local Unix socket. Both sides check the user ID. The socket is restricted to its owner, and no network port or login service is installed. The runner exits after the last window has been gone for six seconds and all work is complete. No window needs to stay open to receive a report.

A system shutdown, force-quitting the **runner**, or a provider timeout can still interrupt work. If the runner itself is lost, the next owner clears stale pending flags and records the interruption in the conversation. Check the project before sending a follow-up. Agent World does not automatically repeat a prompt that might already have changed files.

For a missing reply, check [what the runner saved](../architecture/storage.md) and [diagnose the interrupted turn](../operations/diagnostics.md) before trying again.[^runner]

[^assets]: Desktop ZIP lookup, verification and extraction in `script/desktop_assets.py`.
[^art]: Artwork distribution and maintenance in `assets/icons/README.md`.
[^navigation]: Map controls, selection and keyboard shortcuts in `src/window/navigation.cpp`.
[^hud]: Party portraits, activity indicators and project list in `src/window/hud.cpp`.
[^feed]: Background snapshots and project links in `src/window/feed.cpp`.
[^quick]: Local source installation in `script/quick-install.sh`.
[^launcher]: Finder consent prompt in `Install Agent World.command`.
[^hooks]: Provider version and configuration checks in `script/hooks`.
[^window]: Frame rate, minimization and resizing in `src/window.cpp`.
[^runner]: Shared macOS runner lifecycle in `src/apple/character_runner.mm`.
[^client]: Private upgrade spool and delivery receipts in `src/apple/character_client.mm`.
