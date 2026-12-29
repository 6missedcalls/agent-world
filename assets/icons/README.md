# Agent World desktop resources

## Build from source

The desktop app uses one versioned pack, `agent-world-assets-v1.zip`. Look for the pack in the complete source ZIP or under [the versioned desktop download](https://github.com/6missedcalls/agent-world/releases/download/assets-v1/agent-world-assets-v1.zip). Keep the ZIP outside the checkout. Installed apps include the resources they use. The CLI, hooks and simulator work without the pack.

CMake calls the [asset verifier](../../script/desktop_assets.py) before compiling the desktop app. Set `AGENT_WORLD_ASSET_ARCHIVE` to choose an exact file. Missing or invalid explicit files stop the build. Otherwise the verifier tries these locations in order.

1. The same directory as the checkout, for example `~/projects/agent-world-assets-v1.zip` beside `~/projects/agent-world/`.
2. The per-user cache at `~/.local/share/agent-world/agent-world-assets-v1.zip`.
3. An HTTPS address supplied in `AGENT_WORLD_ASSET_URL`, when configured.

The verifier checks the archive digest, exact file list and each file's SHA-256 against the [manifest](../manifest.json). It writes only runtime files into the build directory under `desktop-assets/`. The pack includes the Jersey 10 font, its [license](../OFL.txt), the original artwork and three platform icons. Keep the license with the font when distributing either the ZIP or an app.

## Icons

The mint agent and its gold team flag come from the game’s voxel characters. The source artwork in `source.png` was generated using a rendering of that cast as a design reference.

| Asset | Where it appears |
| --- | --- |
| `AgentWorld.icns` | macOS app bundle, Finder and Dock |
| `agent-world.ico` | Windows executable in File Explorer |
| `agent-world.png` | Windows and Linux game windows, Linux launcher |

## Native desktop verification

| Platform | Icon locations | Visual check |
| --- | --- | --- |
| macOS | Finder and Dock | Verified on December 17, 2026 |
| Windows | File Explorer and taskbar | Untested |
| Linux | Application launcher and game window | Untested |

The [desktop workflow](../../.github/workflows/desktop.yml) checks packaging. Confirm the icon visually in both locations on each desktop before marking it verified.

## Rebuilding the icons

On a Mac with ImageMagick and `iconutil`, unpack the verified ZIP outside the repository. Generate the exports in a new directory. For example, with the unpacked files in `../resources/`, run the following from the project root.

```sh
./script/build_icons.sh ../resources/icons/source.png ../new-icons
```

Compare the results with the reviewed icons in `../resources/icons/`. The macOS export allows for the transparent border already present in the source. Inspect both the smallest and largest sizes when replacing the artwork.

To reproduce the exact reviewed archive from its unpacked contents, run `python3 script/desktop_assets.py --pack ../resources ../agent-world-assets-v1.zip`. The destination must be new. This command rejects changed inputs. Review changes to artwork or the font separately and version the distribution and manifest together.

<a id="original-generation-prompt"></a>

## Artwork brief

The original prompt called for a single mint voxel robot on a floating grass island, with a gold team flag, purple ear panels and two glowing eyes. A rounded indigo background with a transparent outer margin keeps the silhouette distinct at 32 px. Keep the artwork free of lettering and interface elements.
