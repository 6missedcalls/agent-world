---
type: Architecture
title: Chat Markdown
description: Trace formatting from the shared parser to the native and portable chat views.
tags: [chat, markdown, rendering, testing]
generated: { by: "process:codex", at: "2026-12-21T19:15:17Z" }
sources:
  - { id: build, resource: "repo:cmake/ChatMarkdown.cmake" }
  - { id: parser, resource: "repo:src/chat_markdown.cpp" }
  - { id: api, resource: "repo:src/chat_markdown.hpp" }
  - { id: references, resource: "repo:src/references/references.cpp" }
  - { id: apple, resource: "repo:src/apple/chat_format.mm" }
  - { id: view, resource: "repo:src/apple/chat_view.mm" }
  - { id: portable, resource: "repo:src/portable/chat_view.cpp" }
  - { id: files, resource: "repo:src/portable/chat_files.cpp" }
  - { id: fixtures, resource: "repo:tests/chat_markdown_fixtures.hpp" }
  - { id: tests, resource: "repo:tests/chat_markdown.cpp" }
  - { id: previews, resource: "repo:tests/chat_format.mm" }
  - { id: native, resource: "repo:tests/chat_view.mm" }
  - { id: portableTests, resource: "repo:tests/portable_chat.cpp" }
  - { id: window, resource: "repo:cmake/PortableWindow.cmake" }
---

# Chat Markdown

Both desktop renderers consume the same UTF-8 document. To trace a display issue, check the parsed text, then the platform’s layout and finally the interaction. See [reading and copying replies](../guide/chat.md) for user controls.[^api]

## Behavior

- Replies, progress and Markdown previews use rich formatting. Your own messages stay literal. Both paths recognize [skills, files and web addresses](../references.md) without rewriting the copied prompt. Fenced code stays literal and explicit Markdown links retain their destinations.[^parser][^references]
- The first row of a table supplies headings. The delimiter row controls column alignment. Use `\|` for a literal pipe, including inside inline code. A mismatched delimiter remains visible until the column counts agree. Short rows receive empty cells. Extra cells beyond the header width are ignored.[^tests]
- Text wraps in long cells. On macOS a wide table can scroll the transcript sideways. On Windows and Linux each wide table scrolls independently. Copied columns use tabs and copied rows use newlines. AppKit also provides rich text.[^view][^portable]
- Headings, nested lists, quotes, separators and code blocks are selectable. Task boxes show completion and cannot be toggled. Fenced code can carry a language label. The viewer does not execute HTML or provide syntax highlighting.[^api][^parser]
- A click on a web link opens the browser. Remote images never load automatically. Both platforms check project boundaries for local previews. On macOS, thumbnails linked from tables appear below the grid once the reply finishes.[^apple][^files]

## Renderer interface

The `agent-world-markdown` target links the bundled MD4C parser with the C++ adapter. Parsing reads only the submitted text. The view validates each destination before making it interactive.[^build][^apple][^files]

```cpp
auto history = agent_world::markdown::parse(message.text, message.reply || message.from != "You");
auto live = agent_world::markdown::parse(progress);
```

Each block owns styled runs or a rectangular table with the header at row zero. `plain(cell)` returns the visible text before decoration. List and quote depth start at one. Only the first block of a list item carries its marker. The reference scanner marks spans after text assembly, including table cells.[^api][^references]

Streaming updates replace the current reply. The AppKit view keeps committed text, attachments and tables until the history or layout changes.[^view] The portable renderer uses the same parser and its own layout and drawing code.[^portable]

## Verification

Use a [desktop test build](../operations/testing.md) with `AGENT_WORLD_BUILD_WINDOW=ON` and `BUILD_TESTING=ON`. From the repository root on macOS, run the following commands for a build in `build-window`.

```sh
cmake --build build-window --target agent-world-markdown-test agent-world-chat-test agent-world-chat-view-test
ctest --test-dir build-window -R 'markdown|chat' --output-on-failure --no-tests=error
```

The shared fixtures cover tables, nested blocks, a wide grid and each prefix of a streaming reply. Parser checks include malformed input, escapes, links and UTF-8.[^fixtures][^tests] AppKit tests use temporary projects, a window host and a clipboard to check painted pixels, selection, plain and rich copying, previews, resizing and streaming. They need no provider or external browser.[^previews][^native]

For a local visual comparison, set `AW_CHAT_SNAPSHOTS` to an existing directory under the build tree. The test checks that a selection survives resizing from the 354-point dock to the 840-point panel.[^native]

```sh
mkdir -p build-window/chat-review
AW_CHAT_SNAPSHOTS="$PWD/build-window/chat-review" ./build-window/agent-world-chat-view-test
```

After a [Windows or Linux build](../operations/desktop.md), the portable test can export 2× views without a display. Run the command for your platform from the repository root.[^portableTests]

- Linux uses `./build-linux/agent-world-portable-chat-test build-linux/chat-review`.
- Windows uses `.\build-win\Release\agent-world-portable-chat-test.exe build-win\chat-review`.

Insert `--window` before the output directory to test a graphical window and capture its framebuffer. On Linux, CTest registers this additional test if `xvfb-run` is available during configuration.[^window]

[^build]: Shared targets and MD4C integration in `cmake/ChatMarkdown.cmake`.
[^parser]: Parser callbacks and block construction in `src/chat_markdown.cpp`.
[^api]: UTF-8 document structure and parsing interface in `src/chat_markdown.hpp`.
[^references]: Detection of skill names, paths and web addresses in `src/references/references.cpp`.
[^apple]: Local previews and formatting on macOS in `src/apple/chat_format.mm`.
[^view]: AppKit rendering, attachments and incremental updates in `src/apple/chat_view.mm`.
[^portable]: Portable history and streaming updates in `src/portable/chat_view.cpp`.
[^files]: Project file resolution and text preview limits in `src/portable/chat_files.cpp`.
[^fixtures]: Shared examples in `tests/chat_markdown_fixtures.hpp`.
[^tests]: Parser assertions in `tests/chat_markdown.cpp`.
[^previews]: Temporary project and preview checks in `tests/chat_format.mm`.
[^native]: AppKit layout, selection and capture checks in `tests/chat_view.mm`.
[^portableTests]: Portable drawing and window checks in `tests/portable_chat.cpp`.
[^window]: Portable chat target and Linux window test in `cmake/PortableWindow.cmake`.
