---
type: Architecture
title: Provider sessions and job delivery
description: Trace model discovery, session reuse, in-flight updates, delegation and receipt handling.
tags: [codex, claude, sessions, delivery, delegation]
generated: { by: "process:codex", at: "2026-12-28T21:27:56Z" }
sources:
  - { id: path, resource: "repo:src/provider_path.hpp" }
  - { id: claude-stream, resource: "repo:src/providers/claude.cpp" }
  - { id: codex-stream, resource: "repo:src/providers/codex.cpp" }
  - { id: protocol, resource: "repo:src/character_provider.cpp" }
  - { id: codex-skills, resource: "repo:src/references/codex_skills.hpp" }
  - { id: claude-skills, resource: "repo:src/references/claude_plugin_skills.cpp" }
  - { id: apple, resource: "repo:src/apple/provider_apple.mm" }
  - { id: portable, resource: "repo:src/portable/provider.cpp" }
  - { id: jobs, resource: "repo:src/characters.cpp" }
  - { id: eligibility, resource: "repo:src/delegation.hpp" }
  - { id: fixtures, resource: "repo:tests/test_character_workflows.py" }
  - { id: expansion, resource: "repo:tests/smoke_references.py" }
---

# Provider sessions and job delivery

Agent World launches installed CLIs. Its provider adapter owns model discovery, stream parsing and acknowledgments. The roster decides which character receives each job, whether it can run now and where its final report belongs. The [hook relay](./relay.md) observes events independently.

## Discovery and execution

| Stage | Codex | Claude Code |
| --- | --- | --- |
| Model catalog | Initialize the stdio app server and request pages of `model/list`. | Request stream initialization in safe mode with hooks disabled, no tools and no session persistence. |
| Plugin suggestions | Initialize a separate, short-lived app server and request enabled plugin skills for the project. | Read the registered marketplace installs, enablement settings, component manifests and bounded Markdown headers. |
| First request | `thread/start` with the project as `cwd`, the chosen model, `workspace-write` sandbox and `never` approval policy. | Start a print-mode stream in the project with default permission mode. The `default` alias omits an explicit model argument. |
| Saved session | `thread/resume` must return the expected thread ID. | Pass `--resume` with the saved session ID and read the initialization record. |
| New user turn | `turn/start` with the user input. | Send a user message with a new UUID through the JSON stream. |
| Live update | `turn/steer` includes the ID of the expected active turn. | Write another message UUID to the open input stream. |
| Worker report | `turn/start` carries `agent_world.worker_report` in `toolOutput`. A prior turn may have ended before acceptance. | Send the report text as a distinct message on the stream. |

These are the requests made by this checkout. Installed CLI versions, authentication and project policy determine which requests can run. Catalog discovery runs outside the project, filters hidden or disabled choices and deduplicates IDs. The picker can list a model without proving that a project turn will succeed.[^protocol] The macOS process adapter uses Foundation. The portable adapter uses a separate libuv event loop for each background provider task.[^apple][^portable]

The two adapters own their model queries, stream parsing, live input and completion rules. Codex tracks threads, turn IDs, steering acknowledgements and linked-chat queue results. Claude Code tracks command UUIDs, replay, background tasks and parent answers. Codex distinguishes command execution, file changes, MCP tools and subagent coordination in progress updates. Claude Code shows the count of tracked background agents while waiting for the parent to finish. The shared session layer handles queue callbacks, output limits, progress throttling and uncertain delivery. A rejected resume leaves the original session available for retry.[^codex-stream][^claude-stream][^protocol]

On macOS and Linux, the child process uses the same ordered absolute search paths as the launcher. This lets a wrapper find an interpreter installed alongside it even when a graphical shell supplies a short PATH. Relative and empty entries cannot select a project-local interpreter. The viewer’s own environment stays unchanged.[^path]

## From draft to saved reply

1. The [composer](../guide/chat.md) sends the chosen character ID and prompt. The roster trims surrounding whitespace, rejects blank prompts or more than 24,000 bytes, queues the job and records the user message. A failed initial save rolls back that enqueue.
2. The dispatcher skips a busy character and prevents two jobs from simultaneously owning the same provider and saved session. The worker limit counts running managed characters other than designated team leads. A zero limit means **All**. The dispatcher creates additional worker threads on demand.
3. A running job may absorb a follow-up or report from the same character’s queue. Planning consumes its own answer first. New questions wait for dispatch. New assignments and final synthesis remain separate jobs. A received input can still wait behind a tool call.
4. Stream updates publish transient progress. The adapter checks the relevant session or turn, retains the answer and reports failures to the roster. Successful nonempty replies contribute to the character’s saved reply count. A failed job produces an Agent World notice.[^jobs]

## How explicit references reach a provider

The [picker](../references.md) merges local definitions with a project-specific plugin list. The Codex inventory and the sending adapter share checks on working directory, enabled state and absolute skill path. Only the inventory requires the owning plugin ID. Claude discovery reads the registered marketplace version and never evaluates the command body. The picker inserts the complete qualified name and keeps its display description out of the message.[^codex-skills][^claude-skills] Provider sessions have their own view of which skills are enabled. The dispatcher keeps the user's draft in the conversation and builds the provider input separately. Direct requests, native delegation and user follow-ups are eligible for explicit skill handling. Generated worker assignments, reports, planning and synthesis requests do not receive additional Codex skill inputs.[^jobs]

**Codex.** On the first eligible `$skill` reference in a connection, the adapter asks `skills/list` for the character's working directory. It uses enabled entries from that directory, prefers a repository skill when names collide and sends one structured skill input per matching name alongside the original text. The same lookup serves active follow-ups. An unknown name, unsupported method or three-second timeout leaves the text intact. If the active turn ends while the lookup is pending, the unsent follow-up stays available for normal dispatch.[^protocol]

**Claude Code.** When the prompt begins with a slash command, native delegation sends one user message with two text blocks. The first holds the team instructions. The last holds the original command and arguments, so templates using `$ARGUMENTS`, `$0` or `$1` receive the intended input. This also applies to delegated follow-ups.[^protocol] Ordinary prompts receive the team instructions first. Assigned teams use a planning request, and a generated Claude assignment starting with a slash receives a task label before its text.[^jobs]

**Files and links.** The adapter preserves paths and URLs in the prompt. The installed-CLI [reference test](../operations/testing.md) checks expansion of a disposable skill, retention of two Codex paths, Claude file attachments and acceptance of an in-flight follow-up. It stops before a model reply. A model's file reads, external requests and subagent work require separate evidence.[^expansion]

## What a receipt establishes

- **Codex** checks the acknowledgment against the expected turn. An explicit rejection of a live update leaves it available for the normal dispatcher. A report admitted on a new turn moves tracking to that turn.
- **Claude Code** tracks command lifecycle records and response UUIDs. Older streams can acknowledge through replay. The adapter tracks each accepted input separately. It forwards a single merged answer once and keeps review-only answers local. Older results without IDs are matched in order, so their attribution is less precise. After a background task starts, a provisional result cannot complete the parent. Failed or stopped work and a disconnect before a final parent answer receive no success credit.[^claude-stream]
- **Unknown delivery** after a disconnect can mean the provider already acted. The adapter consumes a pending input with uncertain delivery and warns the user. Check the session and working tree before another send.
- **Linked chat** delivery uses a separate Codex queue request. The CLI can queue a message and fail to resume the destination. Inspect the [linked conversation](./storage.md) before using manual paste.[^protocol]

The [fixture suite](../operations/testing.md) exercises message ordering without granting access to a real account. It cannot establish live service availability or delivery to an existing personal chat.[^fixtures]

## Delegation example

For [native delegation](../guide/delegation.md), the app adds instructions asking the selected provider to divide independent work and combine results. A provider can answer alone. For an assigned team, the lead instead receives a planning turn with a roster of eligible IDs.[^eligibility]

For example, a lead with workers named by the illustrative IDs `worker-a` and `worker-b` could return this plan.

```json
{
  "tasks": [
    {"character": "worker-a", "prompt": "Review hook mapping without editing."},
    {"character": "worker-b", "prompt": "Review the project filter without editing."}
  ]
}
```

The entire plan must contain at least one task, with no duplicate or unknown IDs and no blank or oversized prompts. Before dispatch, the roster checks that recipients still report to this lead on the same project. Earlier results can generate review jobs. The last result schedules synthesis with a bounded excerpt from each worker, including any errors. Inspect each worker’s own chat when excerpts omit details. The lead can save a successful summary of partially failed assignments.[^jobs]

[^codex-skills]: Shared Codex initialization, inventory request and skill checks in `src/references/codex_skills.hpp`.
[^claude-skills]: Claude plugin enablement and component metadata in `src/references/claude_plugin_skills.cpp`.
[^protocol]: Shared session callbacks, catalog filtering and provider selection in `src/character_provider.cpp`.
[^apple]: Process launch, pipes and timeouts in `src/apple/provider_apple.mm`.
[^portable]: Executable search and background process I/O in `src/portable/provider.cpp`.
[^jobs]: Roster synchronization, dispatch, assignment validation and synthesis in `src/characters.cpp`.
[^eligibility]: Same-project lead and direct-report eligibility in `src/delegation.hpp`.
[^fixtures]: Local and installed-CLI test paths in `tests/test_character_workflows.py`.
[^expansion]: Isolated session-record assertions in `tests/smoke_references.py`.
[^codex-stream]: Codex app-server turns and linked reports in `src/providers/codex.cpp`.
[^claude-stream]: Claude Code stream, receipts and worker completion in `src/providers/claude.cpp`.
[^path]: POSIX provider and interpreter search paths in `src/provider_path.hpp`.
