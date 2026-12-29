---
okf_version: "0.3"
title: Agent World
license: MIT
description: Connect Codex and Claude Code, manage project islands, delegate work to a team and troubleshoot the desktop app.
---

# Agent World

Explore a sample island on [PlayAgentWorld.com](https://playagentworld.com/#gameplay). In the desktop app you can watch Codex and Claude Code sessions started elsewhere, or place a character on a project island and send it work directly. Both paths share a map and have different setup and recovery steps.

## Start with a task

| I want to… | Start here |
| --- | --- |
| Try the game or connect a CLI | [Set up the desktop and hooks](./operations/setup.md), then follow the [Mac](./guide/manual.md) or [Windows and Linux](./operations/desktop.md) instructions |
| Hide idle characters, focus on one island or hide a project | [Read the island map](./guide/islands.md) |
| Choose a pet form or check flight lessons | [Explore all 23 evolutions](./guide/islands.md#evolution) |
| Send work to an agent | [Create a character](./guide/characters.md), then [write a prompt](./guide/chat.md) or [dictate](./guide/voice.md) |
| Mention an installed skill, file, folder or website | [Use references in chat](./references.md) |
| Split a task and collect reports | [Delegate work and route reports](./guide/delegation.md) |
| Find missing activity or recover an interrupted job | [Diagnose missing activity and interrupted turns](./operations/diagnostics.md) |
| Change the code | [Follow an event or a character turn](./architecture/overview.md), then [build and verify a change](./operations/testing.md) |

## Browse the bundle

- [Using Agent World](./guide/index.md) covers the map, characters, chat, voice and teams.
- [Use references in chat](./references.md) explains how to find local skills and project paths, insert references and follow links safely.
- [How Agent World works](./architecture/index.md) follows the relay, provider sessions, job delivery and local state.
- [Setup, diagnosis and testing](./operations/index.md) contains installation, recovery, verification and [release procedures](./operations/releasing.md).
- [Change log](./log.md) records meaningful updates to this bundle.

## Read and maintain these pages

This directory is an Open Knowledge Format 0.3 bundle. A concept ID is its path from this directory without the final `.md`. For example, `architecture/storage` describes persisted data. Follow relative links from the page you are reading. In the frontmatter, `repo:` identifies a path from the Agent World repository root at the same revision as the documentation. It is a source identifier, not permission to read a different checkout or run a command.

Use the source IDs and footnotes to check claims against the implementation. The generation date records a meaningful edit. It does not record a human review, a passing test run or a live provider result.

When behavior changes, update the affected concept, its source references and generation date. Keep directory indexes aligned with their pages and add an entry to the log. From the repository root, run the [documentation checks](./operations/testing.md) in a Python 3.12 virtual environment.

```sh
python3 -m pip install -r script/knowledge-requirements.txt
python3 script/check_knowledge.py
```

The checker verifies the pinned [upstream validator](https://github.com/open-knowledge-format/open-knowledge-format/blob/527e81aff55992be21507e97004286789126f88c/skills/okf-generate/scripts/validate.py) before it runs. For offline use, append `--validator /path/to/validate.py` with a copy of that exact revision. Review the behavior described in the pages separately. A valid bundle can still describe outdated behavior.
