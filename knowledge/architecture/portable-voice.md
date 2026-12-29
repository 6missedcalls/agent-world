---
type: Architecture
title: Portable voice integration
description: Understand local dictation, model storage and voice tests on Windows and Linux.
tags: [voice, privacy, windows, linux, testing]
generated: { by: "process:codex", at: "2026-12-21T19:15:52Z" }
sources:
  - { id: root, resource: "repo:CMakeLists.txt" }
  - { id: apple, resource: "repo:src/apple/voice_input.mm" }
  - { id: build, resource: "repo:cmake/PortableWindow.cmake" }
  - { id: deps, resource: "repo:cmake/PortableVoice.cmake" }
  - { id: session, resource: "repo:src/voice_input_portable.cpp" }
  - { id: ui, resource: "repo:src/voice_ui.hpp" }
  - { id: capture, resource: "repo:src/voice/sdl_capture.cpp" }
  - { id: decoder, resource: "repo:src/voice/whisper_engine.cpp" }
  - { id: limits, resource: "repo:src/voice/engine.hpp" }
  - { id: pauses, resource: "repo:src/voice/engine.cpp" }
  - { id: model, resource: "repo:src/voice/model.cpp" }
  - { id: standalone, resource: "repo:tests/portable_voice/CMakeLists.txt" }
  - { id: sessions, resource: "repo:tests/portable_voice/sessions.cpp" }
  - { id: backend, resource: "repo:tests/portable_voice/backend.cpp" }
  - { id: replay, resource: "repo:tests/portable_voice/replay.cpp" }
---

# Portable voice integration

Use the [voice guide](../guide/voice.md) to dictate a prompt. This page explains the recording pipeline, offline setup and tests for the portable desktop app.

## Windows and Linux window target

The [Windows and Linux desktop build](../operations/desktop.md) calls `agent_world_add_portable_voice(agent-world-voice)` once for a static library shared by the game and the offline workflow test. The standard Mac app uses Apple Speech. The hook CLI and simulated composer test run independently of both backends.[^root][^build][^apple]

`cmake/PortableVoice.cmake` adds the sources, C++17 and thread support. It uses existing CMake targets or finds installed packages. The parent project manages dependency downloads.[^deps]

| Component | Packaging requirement |
| --- | --- |
| whisper.cpp | `whisper` or `whisper::whisper` with matching ggml headers and CPU backend. Ship the CPU plugin if ggml loads backends dynamically.[^decoder] |
| SDL2 | `SDL2::SDL2` with recording and audio streams. Only audio is initialized.[^capture] |
| libcurl 7.85+ | `CURL::libcurl` with HTTPS and a working platform CA trust store. |
| OpenSSL | `OpenSSL::Crypto` for SHA-256 verification. |
| Threads | `Threads::Threads`. |

Bundle the matching runtime libraries or use static builds. For redistributable CPU builds, turn off host-specific tuning in ggml. Include the third-party notices when distributing the libraries or a model.

## Dictation and privacy

The window calls `VoiceInput::update(focused)` each frame. A worker prepares the model and opens the default microphone. During setup the display shows elapsed time and an animated bar. It identifies a local override separately. **Listening** begins after setup.[^session][^ui]

**Stop** or focus loss closes capture and finishes any pending audio. **Cancel** discards the session and signals the downloader and decoder to abort. A new session cannot receive the previous session’s results.[^session]

SDL converts the device stream to 16 kHz mono floats. The recording buffer holds up to 59 seconds in memory, about 3.6 MiB of converted samples. Whisper runs locally on the CPU with up to four inference threads. It detects the language and transcribes in that language. Audio stays on the device. Submitting the draft sends text to the character’s provider.[^capture][^limits][^decoder]

The engine requests a preview after each 1.2 seconds of new audio. One decode runs at a time. Slow CPUs skip outdated previews. Each result replaces the current phrase. A 720 ms pause can end a short phrase. After four seconds the threshold drops to 360 ms. **Stop** uses the same pause rules for remaining audio. The next phrase begins at the first unconsumed sample, so revising a phrase preserves deliberate repetitions. Long uninterrupted phrases take more work to decode. Quiet speech can fall below the silence threshold. Review the words before sending.[^limits][^pauses][^session]

On Windows, check microphone access for desktop apps. On Linux, check the SDL recording backend and access to the audio service or input device. Failure to open the microphone, loss of the device or a three-second stall ends capture with a notice.[^session][^capture]

## First use and offline installation

A missing or invalid cache entry triggers an HTTPS download of the multilingual Tiny model, `ggml-tiny.bin` (about 77.7 MB), from the `ggerganov/whisper.cpp` repository on Hugging Face. The loader checks the SHA-256 digest before renaming the file into place and rechecks cached bytes before loading. The expected digest is `be07e048e1e599ad46341c8d2a135645097a538221678b7acdd1b1919c6e1b21`. Failed or canceled downloads leave no partial model at the final path.[^model]

For offline use, place the verified Tiny file in the appropriate cache before opening Voice.

- Windows uses `%LOCALAPPDATA%\agent-world\voice\ggml-tiny.bin`.
- Linux uses `$XDG_CACHE_HOME/agent-world/voice/ggml-tiny.bin` or `~/.cache/agent-world/voice/ggml-tiny.bin`.

Alternatively, point `AGENT_WORLD_WHISPER_MODEL` to a trusted local whisper.cpp model file up to 512 MiB. This bypasses the Tiny digest check and download. An invalid override fails without falling back to the network.[^model]

## Standalone verification

The desktop build includes the offline suites. To run the backend separately with installed dependencies, run these commands from the repository root.[^standalone]

```sh
cmake -S tests/portable_voice -B build-portable-voice/native -DCMAKE_BUILD_TYPE=Release
cmake --build build-portable-voice/native --config Release --parallel
ctest --test-dir build-portable-voice/native -C Release --output-on-failure --no-tests=error
```

Session tests use controlled audio and recognition to exercise the worker and composer. They cover stalled inference, focus loss, restart, cancellation, late results, device errors, silence, the recording limit and pause boundaries. Configure with `-DVOICE_CORE_ONLY=ON` to run only these tests without third-party dependencies.[^sessions]

Backend tests exercise the SDL dummy device, 44.1 and 48 kHz stereo conversion, cache reuse, repair, cancellation and checksum rejection.[^backend]

### Interpreting replay results

For a real-time replay, supply a 16 kHz mono 16-bit PCM WAV under 59 seconds. On multi-configuration builds the executable is under `Release`. Replay substitutes recorded samples for the microphone and prints each transcript revision. The normal model loader can download Tiny.[^replay]

```sh
build-portable-voice/native/voice-replay /path/to/whisper.cpp/samples/jfk.wav
```

Compare runs on the same hardware with the same model, language, recording and pauses. Record model preparation, time to first draft and time from **Stop** to the final transcript. A cached Base replay does not establish Tiny download time or microphone latency. Check live capture, recognition accuracy and frame times on each [release target](../operations/releasing.md).

[^root]: Platform and test selection in `CMakeLists.txt`.
[^apple]: Apple Speech integration in `src/apple/voice_input.mm`.
[^build]: Desktop audio targets in `cmake/PortableWindow.cmake`.
[^deps]: Required CMake targets and library versions in `cmake/PortableVoice.cmake`.
[^session]: Worker lifetime, capture, cancellation and pending results in `src/voice_input_portable.cpp`.
[^ui]: Setup and recording indicators in `src/voice_ui.hpp`.
[^capture]: SDL recording and format conversion in `src/voice/sdl_capture.cpp`.
[^decoder]: Local CPU inference and backend discovery in `src/voice/whisper_engine.cpp`.
[^limits]: Sample rate, buffer size and preview threshold in `src/voice/engine.hpp`.
[^pauses]: Silence detection and phrase revision in `src/voice/engine.cpp`.
[^model]: Model URL, digest, cache and local override in `src/voice/model.cpp`.
[^standalone]: Standalone targets and build options in `tests/portable_voice/CMakeLists.txt`.
[^sessions]: Controlled audio and worker tests in `tests/portable_voice/sessions.cpp`.
[^backend]: Offline capture, cache and checksum tests in `tests/portable_voice/backend.cpp`.
[^replay]: Timed WAV input and transcript output in `tests/portable_voice/replay.cpp`.
