#!/bin/sh
set -eu
if [ "$#" -ne 3 ]; then
    printf 'Usage: %s SKY-PNG MATERIAL-ATLAS-PNG NEW-OUTPUT-DIR\n' "$0" >&2
    exit 2
fi
if [ -e "$3" ]; then
    printf 'Choose a new output directory; existing files were not modified.\n' >&2
    exit 2
fi
mkdir -- "$3"
magick "$1" -colorspace sRGB -alpha off -filter Lanczos -resize '2048x680!' -depth 8 "rgb:$3/sky.rgb"
magick "$2" -colorspace sRGB -alpha off -filter Lanczos -resize '1024x1024!' -depth 8 "rgb:$3/surfaces.rgb"
test "$(wc -c < "$3/sky.rgb" | tr -d ' ')" = 4177920
test "$(wc -c < "$3/surfaces.rgb" | tr -d ' ')" = 3145728
