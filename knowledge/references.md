---
type: Guide
title: Use references in chat
description: Find local skills and project paths, insert references and follow links safely.
tags: [chat, skills, plugins, commands, files, autocomplete, links]
generated: { by: "process:codex", at: "2026-12-28T21:27:56Z" }
sources:
  - { id: panel, resource: "repo:src/panel/conversation.cpp" }
  - { id: controls, resource: "repo:src/panel/controls.cpp" }
  - { id: picker, resource: "repo:src/references/reference_picker.cpp" }
  - { id: catalog, resource: "repo:src/references/reference_catalog.cpp" }
  - { id: exclusions, resource: "repo:src/references/git_ignores.hpp" }
  - { id: codex-plugins, resource: "repo:src/references/codex_plugin_skills.cpp" }
  - { id: claude-plugins, resource: "repo:src/references/claude_plugin_skills.cpp" }
  - { id: plugin-check, resource: "repo:tests/smoke_plugin_skills.py" }
  - { id: scanner, resource: "repo:src/references/references.cpp" }
  - { id: markdown, resource: "repo:src/chat_markdown.cpp" }
  - { id: native, resource: "repo:src/apple/chat_format.mm" }
  - { id: portable, resource: "repo:src/portable/chat_layout.cpp" }
  - { id: files, resource: "repo:src/portable/chat_files.cpp" }
  - { id: provider, resource: "repo:src/providers/codex.cpp" }
  - { id: jobs, resource: "repo:src/characters.cpp" }
  - { id: fixture, resource: "repo:tests/test_character_workflows.py" }
  - { id: expansion, resource: "repo:tests/smoke_references.py" }
---

# Use references in chat

Open a [character placed on a project](./guide/characters.md). The provider beside the character’s name determines which skills appear. The project shown beneath it determines where file suggestions and previews start.

| Type | What appears | Example |
| --- | --- | --- |
| `$` with Codex | Local skills and enabled plugin skills | `$okf-open-knowledge-format` |
| `/` with Claude Code | Local and plugin skills and commands | `/okf-open-knowledge-format` or `/frontend:component` if installed |
| `@` with either provider | Project files and folders | `@src/main.cpp`, `@knowledge/` or `@"Install Agent World.command"` |
| A web address | A colored address in the draft and a clickable link in the transcript | `https://okf.md/skill/` or `www.example.org` |

## Pick an item

1. Start the reference at the beginning of the prompt or after a space. For example, type `$okf` on Codex. The first lookup scans the local project and skill directories in the background.
2. Keep typing to narrow the list. Exact names and filenames rank ahead of looser matches. You can search by part of a path or by letters in order. The header shows the current selection and match count. You can browse all matching skills and commands. File searches show up to 64 matches.
3. Move with **Up**, **Down** or the wheel over the list. Press **Tab** or **Enter**, or click a row, to insert it. An insertion replaces the token under the cursor, keeps surrounding text and quotes paths containing spaces. A folder ends in `/`. To look inside it, keep typing the path before selecting, for example `@know`.
4. **Esc** dismisses the list and keeps the draft. **Shift+Enter** adds a new line. With the list open, **Enter** never sends a turn. After selecting or dismissing, press **Enter** or click **Send** to submit. The **Send** and **Delegate** buttons always use the text currently in the draft.[^panel][^picker]

Use the [voice controls](./guide/voice.md) to finish dictating before picking a suggestion. A reference that would exceed the 24,000-byte prompt limit leaves the previous text intact.

## Use a plugin skill

Type **`$`** for Codex or **`/`** for Claude Code, then the plugin prefix and a colon. The picker adds **Plugin** to the description of each plugin entry. Searching for just the last part of the name also works. For example, typing `/create-plugin` can find `/plugin-dev:create-plugin`. Select the result to insert the full command. Keep the namespace when editing the draft.[^picker][^catalog]

With the corresponding plugins enabled, these examples illustrate the two prompt formats.

```text
$expo:eas-hosting Review @README.md and identify missing setup steps. Do not deploy.
```

```text
/plugin-dev:create-plugin Help me plan a plugin for this project. Ask before creating files.
```

Discovery runs in the background. You can continue typing and select a local skill while the plugin list loads. File searches do not start plugin discovery. Listing skills does not submit a prompt. Once you send work, the provider can invoke the skill under its usual permissions.[^codex-plugins][^claude-plugins][^plugin-check]

## Inspect a reference before sending

Leave the pointer on a suggestion or a highlighted reference in the draft for a moment. The preview opens above the list or draft. Move the pointer away to close it. Each chip remains editable text. You can put the cursor inside a name to correct it.[^panel]

| Reference | Hover preview |
| --- | --- |
| Skill or command | The description for that provider, or an indication that there is no local match. |
| Project file | Its relative path and up to three nonblank lines from the first 4 KiB. A line suffix sets the starting line. Binary data, missing files and targets outside the suggestions have no text preview. |
| Project folder | Up to five immediate children from the indexed project paths. |
| Website | The destination address. Hovering never contacts the site. |

The picker waits 350 milliseconds before requesting a preview. It rechecks the current ignore rules before reading a file or listing a folder. File excerpts stay on the device and out of your draft. An already displayed preview can remain until the next refresh. Move the pointer away before sharing your screen.[^picker][^catalog]

## Examples

In this repository, with the OKF skill installed, try one of these prompts.

```text
$okf-open-knowledge-format Check @knowledge/ for missing sources and broken links. Report findings only.
```

```text
/okf-open-knowledge-format Compare @knowledge/references.md with @src/references/references.cpp and report any differences.
```

To direct a reviewer to a line or a website, include the location after the path or paste the address into the sentence.

```text
Review @src/main.cpp#L185 and explain how run() handles the command line.
Compare the documentation with https://okf.md/skill/ and cite the sections you used.
```

## What a reference does

Picking an item edits the draft. Once you send it, the roster trims outer whitespace and the [provider adapter](./architecture/providers.md) preserves the markers and quotes. An update during an active turn uses the same reference syntax.[^jobs][^fixture]

**Codex.** For a user request containing `$skill`, Agent World asks the connected Codex server which skills are enabled in that project. It adds the name and path for each matching skill to the request alongside your text. An unavailable skill list or unknown name leaves the original text available to Codex. File references stay in the prompt. If you need a file read, ask explicitly and check the reported evidence.[^provider]

**Claude Code.** Start the prompt with `/skill`. With native [delegation](./guide/delegation.md), Agent World sends team instructions in a separate text block so the command receives your arguments unchanged. Claude Code can expand the skill and attach referenced files, including quoted paths. Review the file names before sending. The **Assigned team** option creates a separate planning request and does not guarantee invocation of a leading slash command.[^jobs][^expansion]

Each provider controls which tools it can use. The [installed CLI check](./operations/testing.md) distinguishes skill expansion and file attachment from a model acting on a request.

In the [transcript](./guide/chat.md), a skill or folder is a visual label. A project file opens a preview when the viewer can resolve it to a regular file inside the project. Bare paths such as `src/main.cpp:30` can work without `@`. Both `:30` and `#L30` request a line highlight. Use **Back** to return. An unavailable file or a symlink outside the project cannot open a preview. The draft colors possible references before any file check.[^controls][^native][^portable][^files]

Click an HTTP or HTTPS link to open the default browser. A `www.` address uses HTTPS. The viewer rejects addresses with embedded login credentials and does not automatically load remote images. Explicit Markdown links in replies keep their destinations. Fenced code stays literal. Copying a prompt keeps the typed markers and quotes.[^scanner][^markdown]

## Where suggestions come from

| Provider | Under the assigned project | Personal directories |
| --- | --- | --- |
| Codex | `.agents/skills`, `.codex/skills` | `~/.agents/skills`, `$CODEX_HOME/skills` and its `.system` directory. The default Codex home is `~/.codex`. |
| Claude Code | `.claude/skills`, `.claude/commands` | `$CLAUDE_CONFIG_DIR/skills` and `$CLAUDE_CONFIG_DIR/commands`. The default configuration directory is `~/.claude`. |

A skill directory supplies a `SKILL.md`. Discovery reads up to 16 KiB for metadata. Codex uses the skill name in the header when available. Claude Code uses the installed directory name, so `.claude/skills/tool.check/SKILL.md` appears as `/tool.check` even if the title contains spaces. A command at `.claude/commands/frontend/component.md` appears as `/frontend:component`. For example, start a prompt with `/frontend:component Button "primary action"` to pass two arguments to that command.

The description begins with **Project**, **Personal** or **Plugin** to identify the source Agent World discovered. Check a project skill’s contents before sending. A familiar name can refer to a different file in another project.

Project definitions take precedence over personal definitions with the same name. Personal skill directories can link to another directory inside your home folder. Project skill links and symlinked `SKILL.md` files are skipped. For identical full names, project and personal entries are displayed ahead of plugin entries. The provider determines what a sent reference resolves to.[^catalog]

Project search visits at most 20,000 directory entries and lists at most 10,000 files and folders. It skips dot-prefixed names, symlinks and common generated directories such as `node_modules`, `build` and `dist`. It reads `.gitignore` from the repository root through the selected project and its subfolders. In a folder without Git metadata, checks start at the selected folder. Rules apply even to tracked files. A later `!` rule can restore a match if its parent folder remains visible.[^exclusions]

The picker also checks `.git/info/exclude` in ordinary repositories and `$XDG_CONFIG_HOME/git/ignore` or its default `~/.config/git/ignore`. It runs no Git commands or project helpers. It does not follow `gitdir:` pointers to worktree metadata or read custom Git configuration such as `core.excludesFile`. It uses ASCII case folding on Windows and macOS. Unreadable or oversized rule files can leave the file list empty. Check for rules larger than 64 KiB per file or 256 KiB and 4,096 lines across the scan.[^exclusions]

These filters apply to `@` suggestions and their hover previews. They cannot restrict a provider’s file access or prevent someone from typing a path. Review the displayed paths before sharing a screen or sending a prompt.

## How the plugin list is built

**Codex** starts a short-lived app server and asks for `skills/list` for the character’s project. It keeps enabled entries with a plugin ID and an absolute skill path. If the CLI is missing, times out or does not report plugin ownership, local suggestions remain available. When you send a prompt, the character’s connection resolves the name independently.[^codex-plugins][^provider]

**Claude Code** reads the installed marketplace registry under the Claude configuration directory. It applies the user’s enabled plugins, project settings, then local project overrides. It checks registered versions and project scope, omits blocked plugins and skips commands marked `user-invocable: false`. A local directory marketplace can point at its live source. A plugin’s manifest name supplies its prefix, which can differ from the marketplace listing. The plugin component can supply a name in its header. A title containing spaces falls back to the component’s directory or filename.[^claude-plugins][^catalog]

A cached folder by itself cannot add a suggestion. Session-only plugins, unregistered Claude plugin directories, remote tools and interactive built-ins can differ from the picker. The [verification playbook](./operations/testing.md) shows how to test installed CLIs without a live model response.

## When an item is missing

- Check the selected project, provider and prefix. For Claude Code, check the installation folder or command path. For Codex, check the name in the skill header. Claude entries marked `user-invocable: false` stay out of the picker.
- Keep the list open for a few seconds after changing files or installing a skill. Local files and skills refresh every five seconds while browsing. An active skill menu or skill preview refreshes Claude plugin metadata every five seconds and Codex plugin metadata every 30 seconds. You can keep browsing during the scan. It preserves a selected item that still matches and discards results from a previous project.
- If search limits exclude a file, type the exact relative path. A typed reference still uses the same preview checks. For command names, check what the receiving provider actually supports.
- For a reproducible failure, record the provider, example text, cursor position and expected item. Use the [reference and chat checks](./operations/testing.md) before investigating [delivery problems](./operations/diagnostics.md).

[^codex-plugins]: Project-scoped app-server inventory in `src/references/codex_plugin_skills.cpp`.
[^claude-plugins]: Registry checks, settings precedence, component discovery and path restrictions in `src/references/claude_plugin_skills.cpp`.
[^plugin-check]: Installed CLI checks with disposable plugin profiles in `tests/smoke_plugin_skills.py`.
[^panel]: Input ordering and menu bounds in `src/panel/conversation.cpp`.
[^controls]: Draft colors in `src/panel/controls.cpp`.
[^picker]: Project selection, background refresh, hover timing, ranking limit and dismissal in `src/references/reference_picker.cpp`.
[^exclusions]: File and folder exclusions, rule precedence and scan limits in `src/references/git_ignores.hpp`.
[^catalog]: Search locations, metadata parsing, excerpt limits and exclusions in `src/references/reference_catalog.cpp`.
[^scanner]: Token boundaries, line suffixes and web address checks in `src/references/references.cpp`.
[^markdown]: Plain prompts, rich runs and code handling in `src/chat_markdown.cpp`.
[^native]: AppKit link decoration and project-file checks in `src/apple/chat_format.mm`.
[^portable]: Portable reference styles and link selection in `src/portable/chat_layout.cpp`.
[^files]: Portable file resolution, containment and preview limits in `src/portable/chat_files.cpp`.
[^provider]: Project-specific skill resolution, delivery and worker reports in `src/providers/codex.cpp`.
[^jobs]: Native delegation, assigned planning and follow-up routing in `src/characters.cpp`.
[^fixture]: Exact direct and in-flight prompt assertions in `tests/test_character_workflows.py`.
[^expansion]: Isolated provider session records and file attachments checked in `tests/smoke_references.py`.
