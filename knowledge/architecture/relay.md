---
type: Reference
title: Hook relay and project discovery
description: Trace local hooks to project islands, agent state and the terminal snapshot.
tags: [codex, claude-code, hermes, openclaw, hooks, sqlite, events, projects, state]
generated: { by: "process:codex", at: "2026-12-30T17:08:30Z" }
sources:
  - { id: claude-hooks, resource: "repo:src/providers/claude_hooks.hpp" }
  - { id: codex-hooks, resource: "repo:src/providers/codex_hooks.hpp" }
  - { id: observers, resource: "repo:src/providers/observer_hooks.hpp" }
  - { id: cli, resource: "repo:src/main.cpp" }
  - { id: apple, resource: "repo:src/apple/hook_json.mm" }
  - { id: portable, resource: "repo:src/portable/hook_json.cpp" }
  - { id: world, resource: "repo:src/world.cpp" }
  - { id: windows, resource: "repo:src/windows.cpp" }
  - { id: tests, resource: "repo:tests/test_agent_world.py" }
---

# Hook relay and project discovery

The `agent-world` executable serves both producers and consumers. A producer runs as `hook codex` or `hook claude` and reads one JSON object from stdin. Initialize the [state directory](./storage.md) first. A hook opens an existing database. It does not initialize one on a provider’s critical path.[^cli][^world]

Codex and Claude Code each have an event table defining accepted names, the permitted target and any immediate response. The shared relay validates field bounds and persists the normalized event. Adding support for a new provider event requires a matching installer entry and a provider-specific test.[^codex-hooks][^claude-hooks][^tests]

The [Hermes Agent and OpenClaw integration](./observer-integrations.md) adds `hook hermes` and `hook openclaw`. Their local adapters use the names from the snapshot column below as `hook_event_name`. Only worker start and stop carry a child ID. Both adapters return silently. Use a separate test state directory while older viewers are installed.[^observers]

The consumer records the latest non-demo event time per provider in `hook_receipts` in the same transaction as the drain. It also records the existing island key for the resolved root and the matching event time. This adds no second path, session identifier or prompt. A late, older event cannot replace the latest result. Equal timestamps follow inbox order. Sessions beginning with `demo-` never prove delivery.[^world]

Older databases retain their receipt times. The viewer reports an unknown folder if the key is absent, ambiguous, missing from the project list or out of date because an older consumer advanced the receipt time. It never infers the folder from unrelated project history. Map visibility is checked separately. The terminal snapshot format stays the same.[^world]

## Schema

The provider comes from the command line. The adapter extracts these fields from the JSON object. It discards prompt text, responses, tool inputs, transcript paths and other unrecognized fields.[^apple][^portable]

| Input field | Rule |
| --- | --- |
| `hook_event_name` | Supported name from the table below, up to 64 bytes. |
| `session_id` | Required, 1–256 bytes. IDs use ASCII letters, digits, underscore, period and hyphen. |
| `cwd` | Required absolute working directory, up to 4,096 bytes. |
| `agent_id` | Required on child start and stop. Turn submission, stop, interruption and failure may target a child. Other session events apply to the main agent. |
| `model` | Optional identifier up to 128 bytes using the ID character set. An unusable model leaves the event without a model value. |

The hook records its own observation time in Unix milliseconds. It reads up to 1 MiB. The input budget is 150 ms on macOS and Linux and 450 ms on Windows. If a pipe stays open after the writer finishes, the hook accepts a single complete JSON object once the buffer is drained and the deadline expires. Malformed or slow input, an incompatible database, persistent writer contention or a full inbox can yield exit status zero without an event. A Codex `Stop` or `SubagentStop` can also return `{}` before the rest of the fields are validated. Check the [resulting snapshot](../operations/diagnostics.md) for evidence of delivery.[^cli]

## Lifecycle

| Provider event | Snapshot `last_event` | Effect |
| --- | --- | --- |
| `SessionStart` | `session_start` | Main agent becomes idle or keeps an unexpired working state. |
| `UserPromptSubmit` | `turn_start` | Target starts working. |
| `Stop` | `turn_stop` | Target becomes idle. |
| `Interrupt` in Codex | `turn_interrupted` | Target becomes idle. |
| `StopFailure` in Claude Code | `turn_failed` | Target becomes idle. |
| `SubagentStart` | `subagent_start` | Child starts working. |
| `SubagentStop` | `subagent_stop` | Child ends. |
| `SessionEnd` | `session_end` | Main agent and children whose records are no newer than this event end. |

Identity is the tuple `(provider, session_id, agent_id)`. The main agent has an empty internal child ID, encoded as JSON `null`. A child arriving first can create an idle parent. Older observations cannot overwrite newer state for the same identity. A later start can reactivate an ended agent. A stop or failure alone cannot do so.[^world]

Consumers record parent prompt times separately from terminal observations. A delayed prompt cannot revive a turn that already finished. A later session start carries working status only while the preceding turn is still active. An older database gains this bookkeeping during consumer initialization.[^world]

The database keeps the latest session end time independently of the parent’s current status. A delayed end still retires earlier workers after the next turn starts. A delayed worker event at or before that end cannot restart the worker. The relay also remembers the latest worker start and its project and working directory. When an earlier session end arrives late, the idle parent uses that newer location. A worker stop takes precedence over a start with the same ID at the same millisecond or earlier, even across separate inbox drains.[^world]

Each viewer queries recent active rows and worker returns since its own previous revision. Opening the window does not replay old returns. The CLI keeps access to the full history of agent rows.[^world]

Working and idle rows appear as **stale** after 30 minutes without an observation. This is calculated when reading a snapshot. A long uninterrupted task can become stale without ending, and the revision can stay unchanged as time passes.

## Ordering and projects

On first launch, consumers retry a busy switch to WAL within a 1.5 second budget. The hook keeps its shorter write budget.[^world]

The inbox holds 4,096 events. Each hook can request up to 250 ms of sleep across SQLite lock conflicts. It retries the lock after each sleep, even if the operating system delayed its wakeup. On macOS and Linux, the hook stops scheduling waits 400 ms after it starts reading input. A fast read leaves time for several writers to take turns after a delay. Persistent contention can still drop an event. Scheduling and filesystem operations can add wall time.[^world][^cli]

On Windows, hooks to the same database take turns opening, writing and closing their connections. Input, writer admission and SQLite share an 850 ms deadline. Lock waits also have a 250 ms deadline after admission. Normal consumers handle final write-ahead log cleanup.[^windows][^world]

A consumer reads up to 32 entries in sequence order and resolves paths before taking the write lock. It deletes each queued sequence and applies it only when that deletion succeeds. A competing consumer can therefore process a batch first. Changes, removals and one revision increment for a nonempty batch commit together.[^world]

Project discovery starts at the normalized working directory and walks upward to the nearest regular file or directory named `.git`. It stops before the account home and filesystem root so a dotfiles repository cannot absorb unrelated projects. It checks the marker without reading its contents. A linked worktree’s marker file gives it its own root. Without a marker the directory itself becomes the project. A manually added character project can use a more specific folder than the enclosing repository.[^world]

## Read a snapshot

- `projects[]` contains `root`, `first_seen_ms` and `last_seen_ms`.
- `agents[]` contains the identity, `model`, `project`, `cwd`, `status`, `last_event` and `last_event_ms`.
- `revision` counts committed nonempty drain batches. A sequence of five hooks could be applied in one batch.

`snapshot` drains pending events before printing JSON. `watch` checks the database revision every 250 ms even when another reader drained the inbox and rechecks elapsed time every five seconds, printing only changed snapshots. Both consume the inbox. The durable rows retain the latest projection, so successive reads cannot reconstruct a complete timeline.[^cli] The [test plan](../operations/testing.md) covers ordering, storage ownership and concurrent delivery.[^tests]

[^cli]: Input bounds, field checks, event mapping and terminal consumer in `src/main.cpp`.
[^apple]: Foundation hook decoder and snapshot encoding in `src/apple/hook_json.mm`.
[^portable]: Portable hook decoder and snapshot encoding in `src/portable/hook_json.cpp`.
[^world]: Queue limits, transactions, discovery, lifecycle and snapshot time in `src/world.cpp`.
[^tests]: Integration cases in `tests/test_agent_world.py`.
[^windows]: Database identity and hook writer coordination in `src/windows.cpp`.
[^codex-hooks]: Codex lifecycle and acknowledgement rules in `src/providers/codex_hooks.hpp`.
[^claude-hooks]: Claude Code lifecycle rules in `src/providers/claude_hooks.hpp`.
[^observers]: Shared adapter contract in `src/providers/observer_hooks.hpp`.
