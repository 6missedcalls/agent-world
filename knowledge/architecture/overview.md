---
type: Architecture
title: Follow an event or a character turn
description: Trace the two ways activity reaches the window and locate the component responsible for a change.
tags: [architecture, window, lifecycle, rendering]
generated: { by: "process:codex", at: "2026-12-21T19:30:14Z" }
sources:
  - { id: window, resource: "repo:src/window.cpp" }
  - { id: feed, resource: "repo:src/window/feed.cpp" }
  - { id: panel, resource: "repo:src/character_panel.cpp" }
  - { id: send, resource: "repo:src/panel/delegation.cpp" }
  - { id: roster, resource: "repo:src/characters.cpp" }
  - { id: bridge, resource: "repo:src/character_client.hpp" }
  - { id: scene, resource: "repo:src/world_scene.cpp" }
  - { id: visibility, resource: "repo:src/island_visibility.hpp" }
  - { id: motion, resource: "repo:src/plot_motion.hpp" }
  - { id: style, resource: "repo:src/island_style.hpp" }
  - { id: neon, resource: "repo:src/neon_island.cpp" }
  - { id: handoff, resource: "repo:tests/plot_motion.cpp" }
  - { id: markdown, resource: "repo:src/chat_markdown.hpp" }
---

# Follow an event or a character turn

Agent World can **observe** a session opened elsewhere and **run** a conversation from a character. Both can appear on the same island. If a terminal snapshot and the game disagree, first determine which path produced the activity.

```text
Provider event → hook CLI → SQLite inbox → World snapshot → Codex project links
                                                                  ↓
Character panel → CharacterClient → roster jobs → provider → character state
                                                                  ↓
                               merge by provider and session → visible islands
```

## Observing a session

A short-lived hook command accepts a provider event. The [relay](./relay.md) stores metadata while the viewer is closed. A background thread in the window drains up to eight batches per pass and publishes a snapshot on a revision change or after four seconds. It normally waits about 220 ms between passes and about 950 ms in background or retry mode. A read error triggers a reopen attempt. The drawing loop can keep the last snapshot while the data source recovers.[^feed]

The feed applies [Codex project links](./storage.md) to its copy. The terminal viewer reads the underlying world projection. It has no record of a character created solely through the game until a hook identifies a session.

## Running a character

The character panel routes input to the active screen. Chat, team requests and reports all pass through `CharacterPanel::submit`, which checks project trust before calling `CharacterClient`.[^panel][^send] On macOS the client contacts a detached runner. On Windows and Linux the client is the in-process `Characters` instance. The roster owns the queue, dispatches [provider jobs](./providers.md) and publishes character snapshots. The window can display a conversation even with no hooks installed.[^bridge][^roster]

A managed avatar has a permanent character ID and, after the provider creates one, a session ID. The merge removes a matching main hook row using **provider plus session ID**. It preserves the character’s appearance and can use a newer hook event to reflect a turn started elsewhere. Active children attach to the matched parent island even when they work in a different worktree. A child’s ID distinguishes it from its siblings. The merge does not infer a complete multi-level delegation tree.[^roster]

## Building the visible scene

The window uses the merged snapshot to group projects and a filtered roster for panels and handoffs. The scene omits filesystem roots, the home folder and recognized generated Codex workspaces. It applies [Hide and Solo](../guide/islands.md) before positioning islands. The window schedules a refresh at the next idle deadline, even when there are no new events. The scene counts companion progress before filtering idle portraits. The roster keeps the characters available for conversation. Active work, queued tasks and leads waiting for a team remain visible. A returning native worker restarts its idle lead’s timer. Stopped children can still supply a return animation. The map prioritizes parents with active children, then working agents, then recent activity.[^window][^scene][^visibility]

A handoff is a visual cue. The job dispatcher handles delivery. Changing theme or watching a letter arrive cannot establish that a recipient processed a report.[^motion]

### Adding an island style

`PlotMotion` tracks the participants and progress of a handoff. `SceneStyle` controls the sky, terrain, props, speed and gestures. Keep the same station positions and paths so the scene can change while a transfer is in flight.[^motion][^style]

Use Neon 2099 as a starting point. Handle a meeting and the return from a departing subagent. Register the style in the scene selector, cycle and saved preferences. Switch styles during a report and check that the same recipient receives exactly one delivery.[^neon][^handoff]

## Where to make a change

| Symptom or feature | Start with | Check next |
| --- | --- | --- |
| A hook never appears | `src/main.cpp` and the platform hook JSON adapter | `src/world.cpp` and an [isolated replay](../operations/diagnostics.md) |
| A click selects the wrong island | `src/window/navigation.cpp` | Hit areas in `src/window_layout.hpp` and the controls drawn in `src/window/hud.cpp` |
| A skill suggestion replaces the wrong text | `src/panel/conversation.cpp` | Draft cursor handling in `src/panel/controls.cpp` and insertion in `src/references/reference_picker.cpp` |
| One session appears twice | `add_characters_to_world` in `src/characters.cpp` | Provider, session, child ID and linked root |
| A turn is missing after restart | `src/apple/character_client.mm` on macOS or the roster owner on portable builds | [Saved flags and recovery](./storage.md) |
| Text differs between platforms | `src/chat_markdown.cpp` and [reference recognition](../references.md) | `src/apple/chat_format.mm` and `src/portable/chat_layout.cpp` |
| A character moves during a theme change | `src/plot_motion.cpp` and `src/world_scene.cpp` | The [motion and visibility suites](../operations/testing.md) |

Both chat renderers consume an owning UTF-8 document. Parsing stays independent of the display and file system. Each renderer must validate destinations before allowing a [preview or browser action](../guide/chat.md).[^markdown]

[^feed]: Polling, project links and snapshot publication in `src/window/feed.cpp`.
[^window]: Frame updates, scene rebuilds and rendering in `src/window.cpp`.
[^panel]: Input routing and active panel selection in `src/character_panel.cpp`.
[^send]: Project trust and submission in `src/panel/delegation.cpp`.
[^roster]: Job dispatch, session reconciliation and native-child matching in `src/characters.cpp`.
[^bridge]: Platform-specific client boundary in `src/character_client.hpp`.
[^scene]: Project exclusions, grouping and portrait order in `src/world_scene.cpp`.
[^visibility]: Roster and exchange filtering in `src/island_visibility.hpp`.
[^motion]: Visual exchanges and animation state in `src/plot_motion.hpp`.
[^markdown]: Shared block and run model in `src/chat_markdown.hpp`.
[^style]: Scene style interface in `src/island_style.hpp`.
[^neon]: Alternate terrain and activity drawing in `src/neon_island.cpp`.
[^handoff]: Delivery during a style change in `tests/plot_motion.cpp`.
