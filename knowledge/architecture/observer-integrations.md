---
type: Architecture
title: Hermes Agent and OpenClaw integration
description: Test local session activity and review the permissions needed to control OpenClaw from an island.
tags: [hermes, openclaw, hooks, gateway, approvals]
generated: { by: "process:codex", at: "2026-12-29T09:42:00Z" }
sources:
  - { id: shell, resource: "https://hermesagent.com/docs/user-guide/features/hooks" }
  - { id: boundaries, resource: "https://hermesagent.com/docs/developer-guide/observer-hooks" }
  - { id: wire, resource: "https://github.com/NousResearch/hermes-agent/blob/v1.1.2/agent/shell_hooks/wire.py" }
  - { id: spawned, resource: "https://github.com/NousResearch/hermes-agent/blob/v1.1.2/agent/subagents/spawn.py" }
  - { id: returned, resource: "https://github.com/NousResearch/hermes-agent/blob/v1.1.2/agent/subagents/results.py" }
  - { id: lifecycle, resource: "https://docs.openclaw.ai/plugins/sdk-runtime" }
  - { id: hooks, resource: "https://docs.openclaw.ai/plugins/hooks/reference" }
  - { id: subscriptions, resource: "https://docs.openclaw.ai/plugins/sdk-overview/host-hooks" }
  - { id: client, resource: "https://docs.openclaw.ai/gateway/clients" }
  - { id: scopes, resource: "https://docs.openclaw.ai/gateway/operator-scopes" }
  - { id: sessions, resource: "https://docs.openclaw.ai/gateway/protocol/rpc-session-control" }
  - { id: approvals, resource: "https://docs.openclaw.ai/gateway/protocol/rpc-devices-nodes-and-approvals" }
  - { id: methods, resource: "https://github.com/openclaw/openclaw/blob/main/src/gateway/methods/core-descriptors.ts" }
  - { id: relay, resource: "repo:src/providers/observer_hooks.hpp" }
  - { id: hermes, resource: "repo:integrations/hermes/observe.py" }
  - { id: openclaw, resource: "repo:integrations/openclaw/index.js" }
  - { id: manifest, resource: "repo:integrations/openclaw/openclaw.plugin.json" }
  - { id: identity, resource: "repo:integrations/openclaw/identity.js" }
  - { id: controls, resource: "repo:integrations/openclaw-client/actions.mjs" }
  - { id: panel, resource: "repo:src/window/gateway_panel.cpp" }
  - { id: pipes, resource: "repo:src/window/gateway_link.cpp" }
  - { id: chat, resource: "repo:src/panel/conversation.cpp" }
  - { id: handshake, resource: "repo:integrations/openclaw-client/gateway.mjs" }
  - { id: bridge, resource: "repo:integrations/openclaw-client/bridge.mjs" }
  - { id: reviews, resource: "repo:integrations/openclaw-client/reviews.mjs" }
  - { id: checks, resource: "repo:tests/openclaw_gateway.mjs" }
  - { id: preview, resource: "repo:script/preview_observers.py" }
  - { id: worlds, resource: "repo:tests/test_agent_world.py" }
  - { id: replay, resource: "repo:tests/openclaw_observer.mjs" }
  - { id: actions, resource: "repo:tests/openclaw_actions.mjs" }
---

# Hermes Agent and OpenClaw integration

Choose **Hermes + OpenClaw** on first launch or in **Settings → Connections**. From the map, press **G** or click **Connections**. Choose **Hermes** or **OpenClaw** for local setup and copy the instructions for that provider. Merge these into the provider profile you want to observe. The game never edits either configuration. The [local relay](./relay.md) shows leads and their direct workers on project islands. Codex and Claude Code still use **Settings → Connections**.[^panel][^relay]

Connections shows the project result from each provider’s most recent hook in the last 15 minutes. A copied command or a paired device alone leaves the status at **No activity yet**. Start a task in a local project to confirm delivery. A home directory, filesystem root or temporary workspace stays off the map. Observer events never satisfy a Codex or Claude Code test. While islands are hidden, Solo is active or visibility is locked, setup starts with blank folders. Choose a folder on Mac or paste its full path. Saved paths, activity, pairing, remote lists and approval counts stay private. Restore full map visibility to use remote controls.[^panel][^relay]

## Choose your access

Watching works without a Gateway login. To control OpenClaw, open **OpenClaw controls** and choose any combination of the three permissions. All start off. Use a current patched Node.js installation for the optional Gateway helpers. The desktop app must be able to find `node`. The local tests used Node.js 24.24.0.[^pipes][^bridge]

| Choice | Game behavior | Access required |
| --- | --- | --- |
| Watch activity | Show a character on the mapped island and attach direct workers. | Local observer, no Gateway login or conversation permission |
| Chats and runs | Pick an existing agent, start or reopen a chat, read history, prompt, queue a follow-up, steer or stop a selected run. | Paired operator with `operator.read` and `operator.write` for the full workflow |
| Approvals | Show who requested what, the affected agent, evidence, expiry and the actual decision. Offer **Allow once** and **Deny** when permitted. | `operator.approvals`, subject to Gateway policy |
| Manage agents | Create, rename and remove an agent after review. Preserve files by requesting `deleteFiles: false` when removing. | Separate privileged helper with `operator.admin` |

**Settings stay in OpenClaw.** The Gateway's write scope includes tool invocation. Its admin scope also permits configuration changes. Management pairs a separate device in a separate local helper. The window can only list, create, rename and remove agents through that helper. Removal asks for the exact agent ID and keeps workspace files. Leave management unchecked if you do not want to grant admin access. Manage policies, permanent grants and device revocation in OpenClaw.[^methods][^scopes][^controls][^pipes]

## How hooks drive the scene

| What the game shows | Hermes shell hook | OpenClaw plugin |
| --- | --- | --- |
| Idle or reopened lead | `on_session_open` or `on_session_start` | `session_start` |
| Working lead | `pre_llm_call` | Lifecycle `start`, enriched by `model_call_started` for the active run |
| Turn finished | `on_session_end`, including interrupted and failed outcomes | Settled `end` or `error` for the active run, or matching `run_stopped` |
| Worker joins and returns | `subagent_start` and `subagent_stop` with `extra.child_session_id` | `subagent_spawned.childSessionKey` and `subagent_ended.targetSessionKey` |
| Retire the conversation | `on_session_finalize` or reset of the old identity | `session_end` or replacement at the same key |

**Hermes.** Shell hooks cover local and gateway runs. The gateway-only hook directory misses CLI work. The shell payload promotes the parent's ID to `session_id` and moves other details under `extra`. Only the start reliably carries `child_subagent_id` in the inspected release. Both sides use `child_session_id`. Skip unmatchable workers and the child's own turn stream. A turn ending leaves the lead available. On a gateway reset the outgoing identity is `extra.old_session_id`. The profile and session together determine the stable game ID.[^shell][^wire][^spawned][^returned][^boundaries][^hermes]

**OpenClaw.** Use a native plugin with a metadata subscription to the lifecycle stream and typed observational hooks. This avoids prompt gates, raw message subscriptions and the conversation access needed for `agent_end`. One agent attempt or model call can finish while the run is still busy. Wait for `executionSettled` and skip a parent that yielded to wait. Attach a worker through `ctx.requesterSessionKey`. Ignore late results for another run. Internal command hooks and inbound HTTP webhooks do not cover this lifecycle.[^lifecycle][^subscriptions][^hooks][^openclaw]

The hook path sends only the event kind, hashed identifiers, absolute folder and optional model. The relay timestamps observations. Local paths and model names remain visible. Hashes are pseudonyms. Hermes can put history and tool inputs into the original stdin payload. OpenClaw metadata can include short strings. The adapters construct a fresh allowlisted object before handing it to Agent World. They never return a directive or authorize work.[^hermes][^openclaw][^identity]

**Limits.** The game models one level of workers. A Hermes child may have no model name. A missing ID, late registration, gateway restart or dropped event can leave a stale or missing actor. Hermes discards payloads over 8 MiB and waits up to 1.5 seconds for the relay. OpenClaw tracks up to 1,024 parents and 1,024 children in memory, with 128 pending writes. A session without a settled result can stay busy until the next observation or the game's 30-minute stale cutoff. A future waiting animation can use Hermes human-input events and OpenClaw approval events. Keep approval details in the paired view.[^boundaries][^openclaw]

## Try the observers in isolation

Use the [desktop build](../operations/testing.md) from this checkout. For a local replay, run `python3 script/preview_observers.py build-check` and open **Projects** in the top left. Two leads delegate, their workers return, and the cycle repeats. This sends simulated events directly to the relay. Closing the window removes the temporary world. No provider installation is needed.[^preview]

For real hooks, initialize a fresh state folder and use that exact absolute path for both adapters and the window. Older viewers cannot interpret the two new provider IDs. Keep test data separate from the normal installation.

```sh
state="$(mktemp -d)"
"$PWD/build-check/agent-world" init --state-dir "$state"
"$PWD/build-check/agent-world" snapshot --state-dir "$state"
```

On macOS, start `"build-check/Agent World.app/Contents/MacOS/Agent World" --state-dir "$state"`. On Linux use `build-check/agent-world-window --state-dir "$state"`. Select **Projects** to inspect the labels. The relay must be able to write that local state directory. A remote gateway needs a paired client or a separate authenticated transport with explicit project mapping. Do not share the live SQLite file across hosts.

### Hermes Agent

For **Hermes Gateway**, choose **Hermes → One fixed folder** and enter an absolute project folder, then choose **Copy fixed hooks**. A Gateway can report its own installation folder even for a CLI task started elsewhere. Fixed hooks append the project path to every command, so the lead and workers from this profile share one island. Use separate profiles for different fixed projects. The OpenClaw folder is independent.[^panel][^wire][^hermes]

When hooks already report the project folder, select **Use task folder** and choose **Copy auto hooks**. The game resolves the nearest Git root and excludes home and filesystem roots. Merge the entries into `hooks` in `config.yaml`. For the manual example below, replace the Python interpreter, adapter, compiled relay and initialized state folder. To pin the profile manually, append a quoted absolute project folder after the state folder.[^wire][^hermes]

```yaml
hooks:
  on_session_open: &observe
    - command: '"/abs/python3" -I "/abs/integrations/hermes/observe.py" "/abs/agent-world" "/abs/state"'
      timeout: 2
  on_session_start: *observe
  pre_llm_call: *observe
  on_session_end: *observe
  on_session_finalize: *observe
  on_session_reset: *observe
  subagent_start: *observe
  subagent_stop: *observe
```

Review each hook in the intended profile with `hermes hooks list` and `hermes hooks doctor`. Use foreground consent for that profile before testing a gateway. Leave automatic acceptance disabled. Restart the test session or gateway after changes. To disconnect, remove only the added entries and restart. Existing lists must keep their other commands.[^shell]

### OpenClaw

Select **OpenClaw** and choose **Copy command**. In a disposable local Gateway, review `integrations/openclaw`, then link that plugin directory with `openclaw plugins install -l ./integrations/openclaw`. Use a trusted copy. Local edits change code that runs inside the Gateway. The plugin declares `activation.onCapabilities` for hooks. Choose a project folder, check the agent and Gateway IDs, then choose **Copy config**. Merge the result under `plugins.entries.agent-world.config` in OpenClaw. Leave conversation access disabled. Each mapped agent uses one explicit project folder. Choose a distinct stable `gatewayId` for every Gateway.[^manifest][^openclaw]

```json
{
  "relay": "/abs/agent-world",
  "stateDir": "/abs/state",
  "gatewayId": "studio",
  "projects": { "writer": "/abs/Observatory" }
}
```

Enable the plugin in the test profile and inspect registration with `openclaw plugins inspect agent-world --runtime --json`. Start an ordinary turn and a delegation. Confirm the lead works, the worker returns and the lead idles before trying reset or stop. Disabling the plugin in OpenClaw stops collection. No credentials belong in this configuration.

## Pair OpenClaw

1. In **Connections → OpenClaw controls**, choose permissions, click **Next** and enter the Gateway URL and the same Gateway ID used in the observer plugin. Use `ws://127.0.0.1:18789` for the default local service, or `wss://` for a remote service. Keep credentials out of the URL. The optional local observer still needs access to the relay and the game state folder.[^handshake][^panel]
2. Enter the Gateway token or password when the server requires one. Leave the **local passphrase** blank for this game session only. To remember a device, enter a separate passphrase of at least 12 characters. The helper uses scrypt and AES-256-GCM to save its private key and device token under `gateway-devices` in the state directory. The original Gateway credential stays out of the file. To reconnect, use the same endpoint, permissions and passphrase with the Gateway token field empty.[^handshake]
3. Click **Pair with OpenClaw**. If the Gateway requires review, use **Copy ID**. Check each request and its scopes on the Gateway host before using `openclaw devices approve <request-id>`. Choose **Retry pairing** in the game. Management may have a second request.[^client][^panel]
4. **Disconnect** ends the connections and clears OpenClaw drafts. **Forget locally** also removes the encrypted devices unlocked for this connection. Revoke device access separately in OpenClaw. The observer keeps working until you remove its hooks.[^bridge][^panel]

## Chat with a character

Click a paired OpenClaw lead on the island. Its existing session opens in the same conversation panel as other characters, with the transcript, voice input, prompt editor and expand control. To start a new conversation, use **OpenClaw controls → Chats**, choose the agent and click **New chat**. OpenClaw owns the history. Local file and skill pickers are unavailable for remote chats.[^chat][^panel]

The observer and the paired helper compute the same session tag from the Gateway ID, agent ID, routing key and physical session ID. The helper checks the selected chat against live history, including sessions beyond the first page. A worker, a replaced chat or a short display ID cannot redirect a prompt. Select the chat again after a disconnect. The relay database receives no Gateway secrets, approval bodies or chat transcripts.[^identity][^bridge][^relay]

**Send** calls `chat.send` with the expected session ID, a submission key, follow-up queueing and `deliver: false`. During a run the button reads **Queue**. Use OpenClaw for slash commands. **Stop** targets only the displayed session and run. **Steer** checks the target again before sending guidance to that run. It requires an identified person and a Gateway that permits active steering. A shared token alone may leave it disabled. If a receipt is missing, check history before retrying.[^sessions][^controls][^chat]

## Review a tool request

Click **Review** on the map or in chat, or open **OpenClaw controls → Approvals**. Select a request to read what will happen, who asked, the destination or command, warnings, supporting evidence and time remaining. The game turns structured evidence into labeled fields and keeps the literal command visible. **Details** shows request IDs, timing and source metadata. Use **Later** to leave a decision pending.[^panel][^reviews]

**Allow once** and **Deny** are available only when the Gateway permits them. Ongoing grants and external confirmations must be approved in OpenClaw. The helper reloads the request with its evidence before deciding. It rejects changed or expired requests and reports the recorded result if someone else answered first.[^approvals][^controls][^bridge]

## What to verify

The CTest integration and character suites exercise provider isolation, profile isolation, child return, reset, missing IDs and metadata filtering. For the additional Node tests, use an isolated copy containing the `integrations` and `tests` directories with OpenClaw 2026.12.17, `@openclaw/gateway-protocol` 2026.12.17 and TypeBox 1.4.5 available for module resolution. Supply the absolute path of this build's relay.[^worlds][^replay][^actions]

```sh
node tests/openclaw_observer.mjs /abs/agent-world
node --test tests/openclaw_actions.mjs tests/openclaw_gateway.mjs
```

The Gateway tests also run under CTest when a compatible Node.js is available. They exercise device proofs, permission checks, encrypted pairing, exact chat selection and review formatting. The SDK replay sends synthetic events through the actual relay.[^checks][^replay]

For a live check, use disposable provider profiles, projects and game state. Run a turn with a delegated worker in each provider and verify the return on the correct island. Pair with an isolated Gateway, send from the island, reopen history, stop a run and test steering with a verified user. Check a one-time approval and a denial against harmless test requests. Create, rename and remove a disposable agent, then check that its workspace is intact. Test remote TLS and each target platform separately.

[^shell]: [Hermes event and shell hooks](https://hermesagent.com/docs/user-guide/features/hooks).
[^boundaries]: [Hermes lifecycle contracts](https://hermesagent.com/docs/developer-guide/observer-hooks).
[^wire]: [Hermes 1.1.2 shell payload](https://github.com/NousResearch/hermes-agent/blob/v1.1.2/agent/shell_hooks/wire.py).
[^spawned]: [Hermes child launch](https://github.com/NousResearch/hermes-agent/blob/v1.1.2/agent/subagents/spawn.py).
[^returned]: [Hermes child result](https://github.com/NousResearch/hermes-agent/blob/v1.1.2/agent/subagents/results.py).
[^lifecycle]: [OpenClaw run settlement](https://docs.openclaw.ai/plugins/sdk-runtime).
[^hooks]: [Typed hook reference](https://docs.openclaw.ai/plugins/hooks/reference).
[^subscriptions]: [Host event subscriptions](https://docs.openclaw.ai/plugins/sdk-overview/host-hooks).
[^client]: [Pairing and reconnects](https://docs.openclaw.ai/gateway/clients).
[^scopes]: [Operator permissions](https://docs.openclaw.ai/gateway/operator-scopes).
[^sessions]: [Session and run control](https://docs.openclaw.ai/gateway/protocol/rpc-session-control).
[^approvals]: [Approval methods](https://docs.openclaw.ai/gateway/protocol/rpc-devices-nodes-and-approvals).
[^methods]: [Gateway method scope assignments](https://github.com/openclaw/openclaw/blob/main/src/gateway/methods/core-descriptors.ts).
[^relay]: `src/providers/observer_hooks.hpp` defines the accepted events.
[^hermes]: `integrations/hermes/observe.py` filters Hermes stdin.
[^openclaw]: `integrations/openclaw/index.js` correlates sessions and workers and queues writes.
[^manifest]: `integrations/openclaw/openclaw.plugin.json` declares activation and local configuration.
[^identity]: `integrations/openclaw/identity.js` defines the shared matching rule.
[^controls]: `integrations/openclaw-client/actions.mjs` defines the restricted action interfaces.
[^panel]: `src/window/gateway_panel.cpp` handles setup, pairing, reviews and roster changes.
[^pipes]: `src/window/gateway_link.cpp` launches the two optional helpers over private pipes.
[^chat]: `src/panel/conversation.cpp` routes the shared composer to the selected chat.
[^handshake]: `integrations/openclaw-client/gateway.mjs` implements the handshake and encrypted device store.
[^bridge]: `integrations/openclaw-client/bridge.mjs` synchronizes live sessions, approvals and the roster.
[^reviews]: `integrations/openclaw-client/reviews.mjs` formats reviewed evidence and decisions.
[^checks]: `tests/openclaw_gateway.mjs` verifies the pairing and review boundaries.
[^preview]: `script/preview_observers.py` replays a round of work in an isolated game window.
[^worlds]: `tests/test_agent_world.py` replays Hermes and shared provider cases.
[^replay]: `tests/openclaw_observer.mjs` exercises SDK registration and the real relay.
[^actions]: `tests/openclaw_actions.mjs` checks request parameters and refusal paths.
