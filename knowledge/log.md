# Agent World documentation changes

## 2026-12-30

- Added a [Depot CLI check and optional Linux and Mac workflow](./operations/testing.md#test-a-commit-on-depot) for development.

- Avoided a macOS Documents permission request when classifying [projects](./guide/islands.md) in other folders.

- Split [local activity setup](./architecture/observer-integrations.md) from optional OpenClaw pairing. Hidden islands no longer block blank local setup.

- Added [Cozy Cafe and Tokyo](./guide/islands.md) and [wardrobe and motion controls](./guide/characters.md). Existing projects and saved appearances keep their original defaults.

- Connected [Hermes and OpenClaw](./architecture/observer-integrations.md) to desktop setup and the shared project diagnostics.

- Documented [first-island verification and path selection](./operations/setup.md#check-a-missing-connection), [receipt attribution](./architecture/relay.md) and [desktop setup checks](./operations/testing.md).

## 2026-12-29

- Added the tested unsigned Windows installer to the [signed checksum list](./operations/releasing.md#verify-the-downloads) and documented [owner approval for releases](./operations/releasing.md#github-settings).

- Documented how to [stage another private preview](./operations/releasing.md#release-a-private-preview) and [update one Homebrew cask for macOS and Linux](./operations/releasing.md#update-homebrew).

- Added the [Hermes Agent and OpenClaw integration guide](./architecture/observer-integrations.md) covering local hooks, Gateway pairing, character chat, approval reviews and agent management.

- Linked the interactive island tour from the [guide index](./index.md) and clarified how [hook writers retry](./architecture/relay.md#ordering-and-projects) after a scheduling delay.

- Explained [when setup opens](./operations/setup.md#connect-your-tools) and documented [separate app and disk image tickets](./operations/releasing.md#prepare-a-signed-mac-release) for Mac installs.

- Separated the [private rehearsal and local signing](./operations/releasing.md#release-a-private-preview) from future publication. Windows uses the complete source ZIP.

- Documented [private previews from the owner Mac](./operations/releasing.md#release-a-private-preview) and the owner-only Actions policy.

- Added [Mac signing and Sparkle update checks](./operations/releasing.md#prepare-a-signed-mac-release) for the first release.

- Documented [native packages, signing and the source export](./operations/releasing.md) and verified updates.

- Added [desktop setup](./operations/setup.md#connect-your-tools), [activity receipts](./architecture/relay.md), [permission recovery](./guide/voice.md) and [setup regression checks](./operations/testing.md). Updated the [Mac package checks](./operations/releasing.md) for bundled helpers.

## 2026-12-28

- Added the [two-pass verification loop](./operations/testing.md#repeat-the-checks-before-release), separate [Codex and Claude Code handling](./architecture/providers.md), [shared relay checks](./operations/setup.md), [Mac draft recovery](./guide/manual.md) and [island labels and overview controls](./guide/islands.md). Documented [delivery order](./architecture/relay.md) and [team changes](./guide/delegation.md).

- Added [roster save recovery](./architecture/storage.md), [worker ordering across projects](./architecture/relay.md), [relay upgrades](./operations/setup.md), [paste warnings](./guide/chat.md) and [report delivery outcomes](./guide/delegation.md). The [testing guide](./operations/testing.md) covers regressions and repeatable performance checks.
- Documented how [Windows writers](./architecture/relay.md) can use time saved on input, the [contention checks](./operations/testing.md) and which [packages](./operations/releasing.md) receive release attestations.
- Recorded [owner-only automation](./operations/releasing.md), the Actions lockfile and the requirements for future public downloads. Clarified when [hosted checks](./operations/testing.md) run.
- Updated the [relay](./architecture/relay.md) and [storage](./architecture/storage.md) guides to explain delayed session events, worker returns and saved placement revisions.
- Documented how [characters](./guide/characters.md) and [islands](./guide/islands.md) handle changes from another window. The [diagnostics guide](./operations/diagnostics.md) now distinguishes reviewing a visibility change from resetting unreadable settings.
- Clarified how the [Mac runner](./guide/manual.md) handles follow-ups during upgrades and which [tests](./operations/testing.md) cover recovery. The [Windows and Linux guide](./operations/desktop.md) now explains why creating a character requires an installed CLI and how to dictate locally before sending.

## 2026-12-21

- Added desktop asset setup, verification and release instructions. Updated the panel and window source links and explained how Git ignore rules affect file suggestions.
- Consolidated setup, platform builds, rendering, voice and release procedures under one OKF root. The guides and chat tests no longer depend on screenshots or videos.
- Clarified hook consent and worker limits. Extended link checks to the public entry points.

## 2026-12-18

- Described the Windows hook writer mutex and its shared wait budget with SQLite.

- Added the per-user installer, project trust confirmation and origin labels for skill suggestions.

- Documented all 23 Meadow and Neon 2099 evolutions, flight lessons, form selection, save compatibility and behavior tests.

## 2026-12-17

- Updated source references for the Apple adapters, pets, reference picker and consolidated installer scripts.

- Documented the pet collection, early growth, Play effects, lifetime badges, prestige and save compatibility.
- Added the companion level and reward table, XP storage details and the opt-in Adult mode setting.
- Documented plugin skill suggestions, provider-specific lookup, namespaced prompt examples and installed CLI checks.
- Explained how to change the idle delay, hide one character, reopen its chat and distinguish idle hiding from project visibility.
- Added Claude Code directory names, linked personal skills, namespaced commands and argument handling during delegation.

- Added hover previews, automatic discovery refresh and examples of how Send, native delegation and follow-ups handle references.
- Documented the installed-CLI reference check, viewer and runner identity checks, idle upgrades and automated OKF validation.
- Added the bundle index, reference guide, architecture notes and operational playbooks.
- Documented local skill and file suggestions, provider delivery, preview boundaries and ways to test them.
- Updated the user guides for project visibility, character placement and worker limits.

## 2026-12-15

- Created guides for islands, characters, chat, voice and delegation.
