---
type: Guide
title: Dictate a draft
description: Set up on-device speech, revise a recording and prepare an offline model.
tags: [voice, dictation, privacy, offline]
generated: { by: "process:codex", at: "2026-12-29T00:25:00Z" }
sources:
  - { id: draft, resource: "repo:src/prompt.hpp" }
  - { id: apple, resource: "repo:src/apple/voice_input.mm" }
  - { id: desktop, resource: "repo:knowledge/architecture/portable-voice.md" }
  - { id: model, resource: "repo:src/voice/model.cpp" }
  - { id: controls, resource: "repo:src/voice_ui.hpp" }
  - { id: map, resource: "repo:src/window/navigation.cpp" }
  - { id: chat, resource: "repo:src/panel/conversation.cpp" }
---

# Dictate a draft

Voice transcribes speech locally. Submitting the edited [prompt](./chat.md) sends text through the selected character’s provider. You can practice dictation and cancel without submitting a turn.

1. Point to a placed character or portrait and press **Cmd+D** on macOS or **Ctrl+D** on Windows and Linux. In chat, position the cursor and click **Voice**.[^map][^chat]
2. Wait for **Listening**. Speak in phrases and pause naturally. Recognition can revise the current phrase. One recording lasts up to 59 seconds.
3. Use **Stop**, the shortcut, or **Enter** while listening to finish. Wait for the draft to settle. A separate **Send** submits the reviewed text.[^controls]
4. To discard the recording, use **Cancel** or **Esc**. The previous text, cursor and selection return. Editing during capture keeps the words already visible and cancels pending revisions. Leaving the conversation keeps the visible words in that character’s draft.[^draft]

## Choose the right setup

**macOS.** Allow both Microphone and Speech Recognition in **System Settings → Privacy & Security**. If access is denied, select **Microphone settings** or **Speech Recognition settings** in the conversation. After changing the permission, return and choose **Voice** again. Recording never resumes automatically. You can keep typing instead. The recognizer requires on-device support for the current language. If that is unavailable, continue typing or use a starter.[^apple]

**Windows and Linux.** The desktop build captures the default microphone through SDL and runs Whisper on the CPU. Check desktop-app microphone access on Windows or the audio service, selected source and mute state on Linux. Initial setup can download about 78 MB over HTTPS before recording begins. The moving setup bar indicates activity without estimating bytes remaining.[^desktop]

## Prepare Windows or Linux for offline use

The built-in multilingual Tiny model uses a cache separate from the [world state directory](../architecture/storage.md).

| Platform | Cache file |
| --- | --- |
| Windows | `%LOCALAPPDATA%\agent-world\voice\ggml-tiny.bin` |
| Linux | `$XDG_CACHE_HOME/agent-world/voice/ggml-tiny.bin` with an absolute cache root, otherwise `~/.cache/agent-world/voice/ggml-tiny.bin` |

To prefill this cache, use the file and SHA-256 recorded in `src/voice/model.cpp`. The loader verifies cached bytes before reuse and publishes a replacement only after checking the download. A failed digest check discards the downloaded bytes.[^model]

Alternatively set `AGENT_WORLD_WHISPER_MODEL` in the environment that starts the game to a trusted local whisper.cpp model file up to 512 MiB. The override skips the built-in digest check and download. If that path fails, correct it or clear the variable before relaunching. The app will not fall back to the network while an override is set.

[^map]: Shortcut targeting for a character on the map in `src/window/navigation.cpp`.
[^chat]: Voice controls and editing during capture in `src/panel/conversation.cpp`.
[^controls]: Start, finish, cancel and send actions in `src/voice_ui.hpp`.
[^draft]: The composer’s original draft and revision handling in `src/prompt.hpp`.
[^apple]: Permissions and local speech recognition in `src/apple/voice_input.mm`.
[^desktop]: [Audio capture and recognition behavior](../architecture/portable-voice.md).
[^model]: Download, validation, override and cache handling in `src/voice/model.cpp`.
