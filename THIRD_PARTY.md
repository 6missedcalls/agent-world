# Third-party notices

The [project license](LICENSE) covers Agent World’s own code. The following components retain their upstream licenses.

| Component | What ships or builds | Where to find its terms |
| --- | --- | --- |
| Boost.JSON | Compiled into the Linux game and hook relay from the build host's headers | [Boost Software License 1.0](third_party/boost/NOTICE.txt) |
| MD4C | Vendored C parser and entity table with [local changes](third_party/md4c/README.md) | [MIT license](third_party/md4c/LICENSE.md) |
| Jersey 10 | Display font in the separate desktop pack and installed app | [SIL Open Font License 1.1](assets/OFL.txt) |
| raylib | Desktop rendering, pinned by the [Apple](cmake/AppleRaylib.cmake) and [portable](cmake/DesktopDependencies.cmake) builds | [Upstream license](https://github.com/raysan5/raylib/blob/6.2/LICENSE) and [bundled component notices](third_party/raylib/NOTICE.txt) |
| Sparkle | [Pinned macOS updater](cmake/Sparkle.cmake) for distribution builds | [Upstream license](https://github.com/sparkle-project/Sparkle/blob/2.11.1/LICENSE) included in the app |
| whisper.cpp | Local speech backend for the portable build, with [separate model setup](knowledge/architecture/portable-voice.md) | [Upstream license](https://github.com/ggml-org/whisper.cpp/blob/v1.9.5/LICENSE) and [bundled component notices](third_party/whisper.cpp/NOTICE.txt) |

The macOS app stores notices in `Contents/Resources/Licenses`. The Windows and Linux installation tree stores them under `licenses/`. Windows packages also collect dependency copyright files from vcpkg.

Additional libraries depend on the build and platform. Review [vcpkg.json](vcpkg.json), the [portable window build](cmake/PortableWindow.cmake) and the [voice backend](cmake/PortableVoice.cmake) when preparing binaries. Check the notices for the exact libraries you distribute, especially when substituting system packages.

The [icon notes](assets/icons/README.md) describe the source artwork and how to recreate the platform icons. Codex and Claude Code are separate programs installed by the user.
