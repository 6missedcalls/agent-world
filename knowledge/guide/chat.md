---
type: Guide
title: Write prompts and inspect replies
description: Edit a draft, send a follow-up, copy tables and open a project preview.
tags: [chat, prompts, markdown, previews]
generated: { by: "process:codex", at: "2026-12-28T20:31:38Z" }
sources:
  - { id: transcript, resource: "repo:src/transcript.hpp" }
  - { id: controls, resource: "repo:src/panel/controls.cpp" }
  - { id: prompt, resource: "repo:src/prompt.hpp" }
  - { id: panel, resource: "repo:src/panel/conversation.cpp" }
  - { id: history, resource: "repo:src/characters.cpp" }
  - { id: markdown, resource: "repo:knowledge/architecture/chat-markdown.md" }
  - { id: mac, resource: "repo:src/apple/chat_format.mm" }
  - { id: portable, resource: "repo:src/portable/chat_files.cpp" }
---

# Write prompts and inspect replies

Open a [placed character](./characters.md). **Explore**, **Review** and **Plan** fill in a draft for you to edit. Later prompts offer follow-up starters. You can type, paste or [dictate](./voice.md) at the cursor. Use [references](../references.md) to point the character to a specific skill, project file or website.

## Send or keep a draft

- To find a plugin skill, type the namespace and colon, such as `$expo:` or `/plugin-dev:`. Look for **Plugin** below the name. Keep a Claude Code slash command at the start of the prompt. See [plugin discovery](../references.md) for examples and limits.
- Type `@` to search the current project. Use `$` for Codex skills or `/` for Claude Code skills and commands. While suggestions are open, use the arrow keys and **Tab** or **Enter** to insert a match, click a result, or press **Esc** to dismiss. Inserting a match leaves the prompt editable.[^panel]
- **Shift+Enter** inserts a line break. **Send** submits the draft after any [first-use project confirmation](./characters.md#first-turn). **Delegate** opens [team selection](./delegation.md).
- Keep the prompt within **24,000 UTF-8 bytes**. Accents and emoji can use multiple bytes each. A paste keeps internal tabs and converts line endings to a single newline. Submission trims leading and trailing whitespace.[^controls][^history]
- If a paste exceeds the limit, the warning shows how many bytes will fit. Oversized or invalid text leaves your draft, cursor and selection intact. **Send** and **Delegate** stay disabled until you edit, paste successfully or press **Esc** to dismiss the warning. Check the draft before sending.[^panel][^prompt][^controls]
- Drafts stay in memory by character ID and project. Switch conversations to return to an unfinished draft. Save important text elsewhere before closing the app.[^prompt]
- You can send a follow-up during work. The [provider adapter](../architecture/providers.md) tries to deliver it on the active connection. A tool already running can delay the response. If delivery is uncertain, inspect the conversation and project before resending.[^history]

## Read and reuse an answer

When space allows, click **Expand** for a wider transcript and **Dock** to restore the side panel. Scroll up for older replies. A character keeps the latest 80 messages, including prompts and notices. Individual saved messages are limited to 32,000 bytes.[^history][^transcript]

Replies support headings, lists, task boxes, quotes, tables, code and links. Task boxes display the author’s status. Fenced code stays literal. Drag to select text, then use **Cmd+C** on macOS or **Ctrl+C** on Windows and Linux. Plain-text copies of tables use tabs between cells and newlines between rows.[^markdown]

## Inspect a linked source

For this checkout, ask the character to include a link such as `[Hook input](src/main.cpp#L30)` in its reply. Click it to preview the file and highlight the requested line. A suffix such as `:30` also works. Use **Finder** on macOS to reveal the file or **Copy path** on Windows and Linux to copy the path. Use **Back** to return to the conversation.

Both viewers check that the target resolves to a regular file within the assigned project. Text previews accept UTF-8 files up to 256 KiB. macOS also supports selected local raster formats up to 12 MiB. HTTP and HTTPS links open in the default browser when clicked. The renderer does not download remote images automatically.[^mac][^portable]

[^prompt]: Draft keys, selection and byte limit in `src/prompt.hpp`.
[^panel]: Starters, suggestions and send controls in `src/panel/conversation.cpp`.
[^history]: Prompt validation, follow-up queue and rolling transcript in `src/characters.cpp`.
[^markdown]: [Shared formatting and copy behavior](../architecture/chat-markdown.md).
[^mac]: Local media, file and link handling in `src/apple/chat_format.mm`.
[^portable]: Portable path resolution and UTF-8 checks in `src/portable/chat_files.cpp`.
[^controls]: Clipboard validation, line endings and selection replacement in `src/panel/controls.cpp`.
[^transcript]: Rolling history limit in `src/transcript.hpp`.
