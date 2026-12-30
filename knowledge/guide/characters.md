---
type: Guide
title: Create a character
description: Choose a model, place a character and understand which choices follow a session.
tags: [characters, models, projects, sessions]
generated: { by: "process:codex", at: "2026-12-28T18:58:46Z" }
sources:
  - { id: panel, resource: "repo:src/character_panel.cpp" }
  - { id: creator, resource: "repo:src/panel/creator.cpp" }
  - { id: trust, resource: "repo:src/panel/delegation.cpp" }
  - { id: roster, resource: "repo:src/characters.cpp" }
  - { id: providers, resource: "repo:src/character_provider.cpp" }
---

# Create a character

A character you create has a conversation and can run a provider in a project folder. A session discovered through hooks appears on the same [island map](./islands.md) for observation. To start a separate conversation, create a character.

## First turn

1. Open **Characters → Add project** if the folder is missing. On macOS, choose the folder in the system dialog. On Windows and Linux, drop the folder or paste its absolute path. Exit [Solo mode](./islands.md) before adding a project. Choose an existing directory below the drive root and different from your home directory. For a first trial, use a disposable folder.
2. Click the gold **+** beside **Characters**. Pick a starting look or **Reroll**, customize the parts and give the character a name. Under **Style**, click a part label to pin it during rerolls. The hoodie, baker and raincoat include headwear. Changing to another outfit restores your hat selection. Under **Motion**, choose Laid-back, Curious, Bouncy or Proud as a starting point, then adjust walk, idle and finish separately. **Show** previews the movement and both high-five outcomes without sending a task. When restyling, hold the right mouse button on the model to compare the saved look.
3. Open **Model**, choose **Codex** or **Claude Code**, and select a model. The catalog comes from the installed CLI. If the list is empty, check [provider discovery](../operations/diagnostics.md) and use **Refresh**.
4. Leave **Auto** selected for ordinary chat and provider-managed delegation. Choose **Team lead** if you want to [assign your own roster](./delegation.md). Select **Create character**.[^creator]
5. Drag its row from the roster onto the intended project island. Open the character and check the project name and **Report to** destination before sending.[^panel]
6. On the first send, team request or report for a folder in this window, check the path and review its hooks, instructions and skills. Project hooks can run commands. **Back** or **Esc** keeps your draft. **Trust and send** starts work and remembers this folder for all characters until the window closes. It does not check for branch changes. Use a separate environment for untrusted contributions.[^trust]
7. Try a small request such as “Tell me which folder you are working in. Do not edit any files.” Review the response in [chat](./chat.md). Sending a turn can consume provider usage and change files under the provider’s permissions.[^providers]

## What stays with a character

| Action | Effect |
| --- | --- |
| **Style → Save look** | Updates appearance while keeping the character’s ID, model, reports, history and provider session. |
| **Characters → Hide** or **Show** | Changes the [map visibility](./islands.md) of a placed, idle character in this window. Open the same row to chat. Starting work brings the character back. |
| **Characters → Clone** | Copies the look, provider, model, team role, island and reporting destination. The clone gets a new ID, empty history and no session until its first turn. Workers assigned to the original lead remain assigned there. |
| Move a character with no session or history | Reassigning an idle character to another folder clears its reporting destination and detaches its direct reports. Wait for assigned work to finish first. |
| Change projects after a prompt | Use **Clone** and move the copy. Even a failed first turn can leave project details in the conversation. The original stays on its island. |
| **Refresh** the model picker | Re-queries the selected provider’s catalog. Existing characters keep their model selection. |

If another window moves the character, reopen it and confirm the intended project. Sends, assignments and reports check both the folder and the placement revision. Moving away and back also invalidates an older selection. Drafts stay with the character and project where you wrote them.[^roster] Two characters on one island still share a working directory. Give them distinct files when requesting simultaneous edits.

[^panel]: Project selection, roster controls and placement in `src/character_panel.cpp`.
[^creator]: Appearance, team role and model selection in `src/panel/creator.cpp`.
[^trust]: Project confirmation before a send, team request or report in `src/panel/delegation.cpp`.
[^providers]: Discovery and project-scoped provider launches in `src/character_provider.cpp`.
[^roster]: Creation, placement, assignment, duplication and restyling in `src/characters.cpp`.
