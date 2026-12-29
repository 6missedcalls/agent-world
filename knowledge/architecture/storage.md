---
type: Reference
title: Local state and recovery
description: Locate private data, distinguish saved content from transient work and recover safely after an interruption.
tags: [storage, privacy, recovery, persistence, runner]
generated: { by: "process:codex", at: "2026-12-28T21:27:56Z" }
sources:
  - { id: transcript, resource: "repo:src/transcript.hpp" }
  - { id: store, resource: "repo:src/roster_store.cpp" }
  - { id: db, resource: "repo:src/world.cpp" }
  - { id: acl, resource: "repo:src/windows.cpp" }
  - { id: roster, resource: "repo:src/characters.cpp" }
  - { id: apple, resource: "repo:src/apple/character_data.mm" }
  - { id: portable, resource: "repo:src/portable/character_data.cpp" }
  - { id: socket, resource: "repo:src/apple/character_wire.mm" }
  - { id: runner, resource: "repo:src/apple/character_runner.mm" }
  - { id: client, resource: "repo:src/apple/character_client.mm" }
  - { id: links, resource: "repo:src/project_links.cpp" }
  - { id: settings, resource: "repo:src/island_preferences.hpp" }
  - { id: scene, resource: "repo:src/world_scene.cpp" }
  - { id: levels, resource: "repo:src/pets/companion.hpp" }
  - { id: filters, resource: "repo:src/island_visibility.hpp" }
---

# Local state and recovery

Use the same absolute `--state-dir` for every hook and viewer intended to share a world. For an isolated test, choose a new private location outside the project. The [voice model cache](../guide/voice.md) and the provider’s own profiles are separate. Changing the state directory does not isolate provider credentials or restrict a character’s access to its project.

| Platform | Default location |
| --- | --- |
| macOS | `~/Library/Application Support/Agent World` |
| Linux | `$XDG_STATE_HOME/agent-world` if the variable is absolute, otherwise `~/.local/state/agent-world` |
| Windows | `%LOCALAPPDATA%\Agent World` |

The POSIX initializer creates a directory with mode `0700` and database with mode `0600`. It checks ownership and rejects group or other access at those paths. Windows uses a protected directory ACL and rejects reparse points at the state folder and database.[^db][^acl] These protections do not encrypt stored content. Treat snapshots, copied transcripts and backups as private.

## What is persisted

| Location | Content and lifetime |
| --- | --- |
| `world.sqlite3` | WAL-mode database. The inbox holds undrained hook metadata. Project rows, latest agent records, session end and worker return times, and the revision remain after a drain. Paths and session IDs can identify work. |
| `characters.json` | Manually added projects, worker limit, character IDs, appearance, provider and models, session and reporting IDs, placement revisions, placement and last turn times, pending flags, messages and cumulative reply counts. Can contain prompts, code, replies and errors. |
| `characters.lock` | Exclusive roster writer lock. Ownership depends on the operating-system lock, so the presence of the file alone cannot establish a live owner. |
| `codex-project-links.tsv` | Optional local mapping between a Codex session and a destination project. |
| `island-<key>.style` and `island-<key>.companion` | Theme and unlocked companion stage keyed by the full project root.[^settings] |
| `island-<key>.collection` | Highest observed lifetime reply total, prestige rank, selected variant, Play effect and optional pinned evolution. Uses the same project key as the companion stage.[^settings] |
| `companions.lock` | Coordinates local cosmetic updates between open windows. The file can remain after all windows close.[^settings] |
| `island-visibility.lock` | Serializes the comparison and replacement of shared visibility preferences.[^filters] |
| `island-visibility` | Saved hidden project keys and optional Solo selection. An unreadable or invalid preference can cover all islands.[^filters] |
| `idle-characters` | [Idle delay](../guide/islands.md) in minutes. Zero hides immediately and −1 always shows idle characters. Missing or invalid values default to five minutes. Individual Show and Hide choices live only in the window.[^filters] |
| `adult-mode` | Only the explicit value `on` allows adult animations. A missing, unreadable or malformed preference defaults to off.[^filters] |
| macOS `runner.lock`, `runner.sock` | Local helper ownership and connection. A long state path can move the socket into the private per-user temporary directory.[^socket] |
| macOS `followup-*.plist`, `.sending` claims and `.draft` records | Deferred prompts from a legacy runner upgrade. These records can contain the full prompt, project and session.[^client] |

The roster store owns the writer lock and replaces the saved file atomically. A failed user edit leaves the published roster and job queue unchanged. If a provider has already acted, the owner keeps its result in memory and retries the save after 250 ms, doubling the delay up to five seconds. It pauses new dispatches and new deliveries into live sessions until saving succeeds. Already sent messages can still be acknowledged. A retry writes the latest roster without running the provider again.[^store][^roster]

Each character retains up to 80 messages including user text and notices, each bounded to 32,000 UTF-8 bytes. Progress snapshots and chat layout share unchanged transcripts. Appending a message preserves any older snapshot still in use.[^transcript] Older rosters derive reply counts from retained history when the cumulative count is unavailable. The persisted `pending` bit combines running and queued work. Live progress, animation exchanges, the job queue and unfinished assignment batches are transient.[^roster][^apple][^portable]

The viewer derives [pet XP and level](../guide/islands.md#level-up-your-companion) from the cumulative reply counts of characters placed on each island. It sums them before idle hiding and keeps the larger of this snapshot and the saved lifetime total. Each [prestige rank](../guide/islands.md#prestige) accounts for 999,999 XP. The current run stops at 999,999 XP while the lifetime total keeps growing. Badge unlocks follow from lifetime XP, stage and rank. The `.companion` file still stores only the egg, hatch, wings or crown stage. Preserve both files with the roster when backing up an island.[^scene][^levels][^settings]

The viewer reads older `AW1` collections as **Auto**. Pinning an [evolution](../guide/islands.md#evolution) saves an `AW2` record with its unlock level. Choose **Auto** in a current viewer to return to the earlier format before switching to an older build. Flight lessons are calculated from run XP. They need no separate file.[^settings][^levels]

## How a linked Codex chat is resolved

Each row in the optional TSV contains exactly three fields separated by literal tabs, without a header.

```text
session-id	/absolute/original/project	/absolute/destination/project
```

Use the original project root from the [hook snapshot](./relay.md). Both paths must be absolute, the destination must be an existing directory, and the source and destination must differ. The last accepted mapping for a given session wins. The window remaps only matching Codex rows with that original root, including matching children. The relay database and the provider’s working directory stay unchanged.[^links]

The window feed and roster load links separately at startup. If editing a mapping, let work finish and restart both owners so they read the same file. [Linked reporting](../guide/delegation.md) is available only when exactly one mapped session targets the project.

## What happens if the window closes

**macOS.** Multiple windows can connect to the same runner. Both peers check the user ID on a local Unix socket with owner-only permissions. The runner retains queued and active jobs and exits once there has been no client contact for at least six seconds and no character remains running or queued and all roster changes have been saved.[^socket][^runner]

The viewer queues commands on its connection thread. Protocol 2 returns a small receipt for each command. Snapshots contain roster metadata and at most the selected character’s rolling conversation. The runner remembers the last 256 receipts in memory. If a connection drops, the client can query the request ID without repeating the action. A runner restart or eviction can leave the outcome unknown. Check the session and project before resubmitting.[^client][^runner]

During an upgrade the viewer checks the protocol version, live worker reports, reference inputs and destination checks. It stays connected while characters are running or queued. Once an older runner is idle the viewer waits 7.5 seconds between checks, giving the runner time to exit. Other open viewers can keep that runner alive. The [desktop verification check](../operations/testing.md) compares the connected processes with the selected build.[^client][^runner]

A viewer can save a follow-up for a busy session while an older runner finishes. Only an upgraded runner receives it. The viewer claims the request by renaming it to a `.sending` file and checks the character, project and recorded session. The runner checks placement, recipient and session before accepting it. The viewer shows a known refusal as an unsent draft with the reason. An unknown outcome stays in a separate claim. Neither is automatically sent again. A linked Codex destination needs review after the upgrade. Reopen the window to allow pending unclaimed records to progress.[^client]

**Windows and Linux.** The owner window runs the providers. Keep it open until work completes. Another viewer can read saved history while it waits for the lock. It reloads the roster when ownership changes. Shutdown makes a final save attempt and retries once after 250 ms. If storage is still unavailable, closing the owner can lose unsaved replies.[^roster][^store]

**After loss of the owner.** A new writer clears saved pending flags and records an interruption. It does not rebuild the in-memory queue. Inspect the character’s last reply, the provider session and the actual project changes before resubmitting. A job may have changed files before the connection failed. Use the [recovery checklist](../operations/diagnostics.md) when the state remains unreadable.

[^db]: Default directories, SQLite files and schema in `src/world.cpp`.
[^acl]: Windows owner, ACL and reparse-point checks in `src/windows.cpp`.
[^roster]: Edit rollback, retry scheduling and message limits in `src/characters.cpp`.
[^apple]: Saved and live representations in `src/apple/character_data.mm`.
[^portable]: Portable JSON fields and compatibility in `src/portable/character_data.cpp`.
[^socket]: Address selection and peer checks in `src/apple/character_wire.mm`.
[^runner]: Runner ownership and idle exit in `src/apple/character_runner.mm`.
[^client]: Deferred legacy sends and reconnection in `src/apple/character_client.mm`.
[^links]: Link validation and remapping in `src/project_links.cpp`.
[^settings]: Style and stage files in `src/island_preferences.hpp`.
[^filters]: Visibility and animation preferences in `src/island_visibility.hpp`.
[^scene]: Per-project XP calculation in `src/world_scene.cpp`.
[^levels]: XP cap and level curve in `src/pets/companion.hpp`.
[^store]: Exclusive writing, file replacement and interruption recovery in `src/roster_store.cpp`.
[^transcript]: Shared transcript ownership and rollover in `src/transcript.hpp`.
