---
type: Guide
title: Delegate work and route reports
description: Choose a provider team or assign characters, then track the result and control who receives it.
tags: [delegation, teams, reports, codex, claude]
generated: { by: "process:codex", at: "2026-12-28T21:27:56Z" }
sources:
  - { id: panel, resource: "repo:src/panel/delegation.cpp" }
  - { id: chat, resource: "repo:src/panel/conversation.cpp" }
  - { id: jobs, resource: "repo:src/characters.cpp" }
  - { id: watch, resource: "repo:src/delegation.hpp" }
  - { id: transport, resource: "repo:src/providers/codex.cpp" }
  - { id: links, resource: "repo:src/project_links.cpp" }
---

# Delegate work and route reports

Start in the [lead’s conversation](./chat.md). Define the outcome, which files each contributor can change, and what evidence to return. For example, “Check the hook parser and the island filter independently. Keep this read-only. Return one table of discrepancies with source locations.” Extra provider turns can consume additional usage.

## Choose who divides the work

| Choice | Who assigns tasks | When to use it |
| --- | --- | --- |
| **Send** | The character receives the request without a team instruction. | A single task or a follow-up. The provider may still use its own tools. |
| **Delegate → Codex subagents** or **Claude Code subagents** | Agent World asks the provider to divide independent parts and combine the results. | Let the provider choose available children. The instruction asks the lead to continue alone if splitting is unsafe or unavailable. |
| **Delegate → Assigned team** | A character created as **Team lead** plans tasks for the same-project characters that report to it. | Use a specific roster and its saved model selections. |

Select **Send & watch** to return to the island. **Back** keeps the draft. **Shift+Delegate** submits directly to the assigned team when available.[^panel][^chat]

When using a [skill](../references.md) with **native delegation**, type `$skill` for Codex or start the Claude Code prompt with `/skill`. Agent World sends the team request separately from the Claude command so the skill receives your original arguments. The **Assigned team** option asks the lead to plan the work. Include any skill requirements in the assignment instructions and check what each worker actually did.[^jobs][^transport]

## Build an assigned team

1. [Create a lead and workers](./characters.md) and place them on the same island. Open each worker and choose **Report to →** the lead’s name. Self-assignment and reporting loops are rejected.
2. Open the idle lead, enter the task and choose **Delegate → Assigned team**. Check the displayed teammates before sending.
3. The lead proposes at most one assignment per selected worker. Agent World validates IDs and prompts, rechecks the roster and dispatches accepted tasks. Early reports can reach the lead while others are working. The last report triggers a separate synthesis turn. An invalid plan stops before worker dispatch.[^jobs]
4. Watch the bar above **Characters**. **Open chat** shows progress. **View reply** opens the response. If you see **Needs attention**, inspect the lead and worker conversations. A saved answer can still describe failed subtasks.[^watch]

**Characters → Worker limit** restricts concurrent managed workers. **All** removes the app limit. Lowering the limit leaves current turns running. Team leads remain available, and providers control their own native children. Use separate edit scopes because teammates on one island share project files.

When you send a question during planning, it waits until the lead has submitted the plan. A background worker returning a status update cannot finish the lead’s turn by itself. Open the conversation to see the final answer or the reason the turn failed.[^jobs]

## Choose the destination before you send

If another window changes the recipient or assigned teammates between viewing and sending, Agent World keeps the draft. Review **Report to** or reopen **Delegate** to confirm the current team, then send again.[^panel][^jobs]

**You in Agent World** keeps the result in the character conversation. Selecting another character on the same island forwards successful direct replies for review. A report can trigger another provider turn. To stop future forwarding, wait for the worker to finish and set the destination back to yourself.

When exactly one [linked Codex chat](../architecture/storage.md) exists for the project, **Linked Codex chat** queues future reports there. Under **Report to**, **Send latest** queues an existing reply and **Copy for Codex** copies it for manual pasting. Check the actual destination before pasting. A queue acknowledgment confirms submission only.[^links][^transport]

If Codex queued a report but could not resume the chat, open the destination to check it before sending again. A rejected submission marks the turn as failed. The original reply remains available for **Send latest**. Delivery notices earn no reply credit.[^jobs][^transport]

[^panel]: Team selection, submission and report destinations in `src/panel/delegation.cpp`.
[^chat]: The Shift+Delegate shortcut in `src/panel/conversation.cpp`.
[^jobs]: Plan validation, report routing, scheduling and synthesis in `src/characters.cpp`.
[^watch]: Status transitions in `src/delegation.hpp`.
[^links]: Session-to-project links in `src/project_links.cpp`.
[^transport]: Linked-chat queue handling in `src/providers/codex.cpp`.
