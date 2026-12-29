#!/bin/sh
# Maintainer tool. Keep the source artwork and exports outside the checkout.
set -eu
if [ "$#" != 2 ] || [ ! -f "$1" ]; then
    echo "Usage: $0 /path/to/source.png /path/to/new-icons-directory" >&2
    exit 2
fi
root=$(cd "$(dirname "$0")/.." && pwd -P)
source_file=$(cd "$(dirname "$1")" && pwd -P)/$(basename "$1")
parent=$(cd "$(dirname "$2")" && pwd -P)
case "$parent/" in "$root/"*) echo "Choose an output directory outside the checkout" >&2; exit 2 ;; esac
destination="$parent/$(basename "$2")"
work=$(mktemp -d "${TMPDIR:-/tmp}/agent-world-icons.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
icons="$work/AgentWorld.iconset"
mkdir "$icons"

# The original artwork fills about 91% of its canvas. Fit the backing
# plate inside the macOS icon grid, keeping the surrounding area clear.
magick "$source_file" -resize 904x904 -gravity center -background none -extent 1024x1024 \
    -strip "PNG32:$work/mac.png"
for size in 16 32 128 256 512; do
    for scale in 1 2; do
        px=$((size * scale))
        suffix=""
        if [ "$scale" = 2 ]; then suffix="@2x"; fi
        magick "$work/mac.png" -resize "${px}x${px}" -strip \
            "PNG32:$icons/icon_${size}x${size}${suffix}.png"
    done
done
iconutil -c icns -o "$work/AgentWorld.icns" "$icons"
magick "$source_file" -resize 256x256 -strip "PNG32:$work/agent-world.png"
magick "$source_file" -strip -define icon:auto-resize=256,128,96,64,48,40,32,24,20,16 \
    "$work/agent-world.ico"
mkdir "$destination"
cp "$work/AgentWorld.icns" "$work/agent-world.ico" "$work/agent-world.png" "$destination/"
