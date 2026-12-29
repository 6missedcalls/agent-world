---
type: Playbook
title: Diagnose missing activity and interrupted turns
description: Check the relay, map, provider and roster independently before retrying a request.
tags: [troubleshooting, hooks, recovery, provider, privacy]
generated: { by: "process:codex", at: "2026-12-28T21:27:56Z" }
sources:
  - { id: store, resource: "repo:src/roster_store.cpp" }
  - { id: cli, resource: "repo:src/main.cpp" }
  - { id: world, resource: "repo:src/world.cpp" }
  - { id: install, resource: "repo:script/hooks" }
  - { id: filters, resource: "repo:src/island_settings.cpp" }
  - { id: visibility, resource: "repo:src/island_visibility.hpp" }
  - { id: apple, resource: "repo:src/apple/provider_apple.mm" }
  - { id: portable, resource: "repo:src/portable/provider.cpp" }
  - { id: roster, resource: "repo:src/characters.cpp" }
  - { id: client, resource: "repo:src/apple/character_client.mm" }
  - { id: provider, resource: "repo:src/character_provider.cpp" }
---

# Diagnose missing activity and interrupted turns

Start with the symptom that is closest to the missing evidence. If a real turn may already have edited files or forwarded a report, preserve the conversation and inspect the project before trying again.

## No activity in the terminal

Use the [terminal build](./setup.md) in a new private directory. This example feeds one synthetic Codex event through the same JSON adapter the installed hook uses. It runs no provider.

```sh
bin="$PWD/build-cli/agent-world"
scratch="$(mktemp -d)"
mkdir "$scratch/project"
"$bin" init --state-dir "$scratch/state"
python3 - "$scratch/project" <<'PY' | "$bin" hook codex --state-dir "$scratch/state"
import json, sys
print(json.dumps({"hook_event_name": "UserPromptSubmit",
                  "session_id": "relay-check", "cwd": sys.argv[1]}))
PY
"$bin" snapshot --state-dir "$scratch/state"
```

Expect a Codex agent with session `relay-check`, null child ID, `status` of `working` and `last_event` of `turn_start`. An empty snapshot after a successful hook exit can indicate a dropped event. The [relay](../architecture/relay.md) deliberately lets provider execution continue if parsing or writing fails.[^cli][^world]

If the replay works but a new real session produces no rows, check the registration and viewer path in this order.

1. Compare the absolute state path in the registered command with the one passed to the viewer. Check that the hook executable still exists.
2. On macOS run `./install doctor` with the original profile and state options. **Ready to install** means registrations would change. **Already registered** means matching commands were found. For an existing registration, the check also requires a private executable owned by your user. It never launches the relay. Confirm delivery with a fresh session and a snapshot.[^install]
3. Restart the provider session after a configuration change. Check Codex hook approval or Claude hook policy. A session opened before registration may produce no usable activity until another supported event occurs.
4. Use `watch` and look for a new event from a project with a distinct root. A long quiet turn can appear stale after 30 minutes. A busy or full inbox can lose individual events even when others arrive.

## Activity exists but the map is empty

Check the [island visibility controls](../guide/islands.md#choose-which-projects-appear) before changing the database. **Solo** can leave a blank map when its selected project is unavailable. Stop recording and screen sharing before you reveal hidden names or change visibility. To check which projects are hidden, choose **Hidden → Reveal names**.[^filters]

If you see **Islands covered**, read the message below it before continuing.[^filters][^visibility]

- **Visibility changed outside this window.** Another window or an edit to the settings file may have made more projects visible. Choose **Review change → Apply** to accept the new visibility settings in this window.
- **Saved visibility settings could not be read.** Choose **Reset settings → Show all** only if you are ready to discard your visibility choices and show every project.

Compare the snapshot’s full `project` field with the folder you expected. Git worktrees can have different roots. The map also filters home, root and generated chat locations and can reassign a [linked Codex session](../architecture/storage.md). A missing child can have started and stopped between samples. A stopped child does not guarantee a successful result.

## An island is visible but a character is missing

Open **Characters** and look for **Show** beside the character’s name. You can still open its conversation from that row. The default [idle delay](../guide/islands.md) hides portraits after five minutes. For a session observed through hooks, select **Gear → Idle 5 min → Always show**. A session marked `stale` or `ended` stays off the map until another relevant event arrives.[^filters][^world]

## The model picker is empty

Check the environment used to launch the window. A shell alias alone is insufficient. The Mac adapter checks executable locations including `~/.local/bin`, `/opt/homebrew/bin`, `/usr/local/bin` and `/usr/bin`. The portable adapter considers absolute PATH entries and the user’s `.local/bin`. On Windows it recognizes provider executables and standard global npm script locations with `node.exe` available. Relaunch after a PATH change and use **Model → Refresh**.[^apple][^portable]

If a model appears but a request fails, inspect the selected project, account access, session and model availability. [Catalog initialization](../architecture/providers.md) does not submit a turn. Voice setup and [local reference discovery](../references.md) are separate from the model catalog.

## A reply, assignment or report is missing

| Observation | Next check |
| --- | --- |
| **Read only while the other window is open** | Another roster owner holds the writer lock. Let it finish. The observer reloads saved history and can acquire ownership after release. |
| **Waiting for reports** | Inspect the assigned characters and worker limit. A worker with another active job may still be queued. |
| Invalid assignment plan or changed roster | Confirm the lead role, same-project membership and **Report to** values. Review the [delegation rules](../guide/delegation.md) before restarting. |
| **Reconnecting to the character runner…** | On macOS let the window reconnect. Confirm that the selected bundle contains its helper and that the private state folder is accessible. |
| **You (queued during upgrade)** | Keep or reopen a window to deliver the deferred request after a compatible runner takes over. |
| **Follow-up delivery uncertain** or **Delivery unconfirmed** | Check the session, working tree and any external side effects. Resend only the missing instruction after establishing what ran. |
| **Character moved** | Reopen the intended island. A stale selection cannot start work on a different placement. |
| **Unfinished background work** | Check the Claude session. The partial reply is retained and the turn is marked failed. |
| **Provider response exceeded the 2 MiB line limit** | Check the provider session before retrying. The prompt remains in the conversation. |
| Report queued but no linked reply | Check the exact destination thread and server before pasting another copy. A queue acknowledgment is not proof of processing. |

If the roster reports a save error, keep the owner running and restore disk space and write access to the state directory. Wait for the warning to clear. The owner retries the save automatically. Resending a prompt may repeat work that already finished.[^roster]

A writer recovering after interruption records a notice and clears stale pending flags. Preserve the [state files](../architecture/storage.md) if they cannot be read. Avoid deleting the database, lock files or pending records as a first diagnostic. Reproduce the problem in a separate state folder and record the platform, build, step, error text and redacted IDs before sharing a report.[^store][^client][^provider]

[^cli]: Hook parsing and successful exits on dropped input in `src/main.cpp`.
[^world]: Initialization, contention, stale threshold and queue capacity in `src/world.cpp`.
[^install]: Doctor and registration comparison in `script/hooks`.
[^filters]: Hidden names, Solo exit and the two **Islands covered** messages in `src/island_settings.cpp`.
[^visibility]: Visibility changes, local review and reset in `src/island_visibility.hpp`.
[^apple]: macOS executable search in `src/apple/provider_apple.mm`.
[^portable]: Windows and Linux executable resolution in `src/portable/provider.cpp`.
[^roster]: Result retries, observer mode and assignment notices in `src/characters.cpp`.
[^client]: Legacy follow-up deferral and reconnect behavior in `src/apple/character_client.mm`.
[^provider]: Pending message handling in `src/character_provider.cpp`. See the [provider guide](../architecture/providers.md) for linked-chat delivery.
[^store]: Recovery of interrupted pending jobs in `src/roster_store.cpp`.
