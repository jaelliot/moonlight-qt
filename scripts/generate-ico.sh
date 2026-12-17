#!/bin/sh

set -eu

# The ImageMagick conversion tool doesn't seem to always generate
# ICO files with background transparency properly. Please validate
# that the output has a transparent background.

app_dir=$(cd "$(dirname "$0")/../app" && pwd)
icon_source="$app_dir/res/renderseat.png"
convert "$icon_source" -define icon:auto-resize=256,128,64,48,32,16 "$app_dir/moonlight.ico"
convert "$icon_source" -resize 64x64 "PNG32:$app_dir/moonlight_wix.png"

printf '%s\n' 'Verify that the icon background is transparent.'
