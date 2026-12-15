#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# The APU's sprite sheet (Content/Items/apu.png): gen_apu3.py writes the part builder's SVG, render_sheet.py fills it with the
# chosen parts (SPR1-001020000011210002-2s3g23190z0z) and headless Firefox renders every layer on black and on white.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
cd "$here"
python3 gen_apu3.py
size="$(python3 render_sheet.py html)"
prof="$(mktemp -d)"
for c in b w; do
  timeout 150 nice -n 19 firefox --headless --no-remote --profile "$prof" --screenshot "$here/sheet_$c.png" --window-size="${size/x/,}" "file://$here/sheet_$c.html" >/dev/null 2>&1
done
rm -rf "$prof"
python3 render_sheet.py pack
cp "$here/apu.png" "$here/../../../Content/Items/apu.png"
rm -f "$here"/sheet_[bw].html "$here"/sheet_[bw].png "$here"/sheet_names.json "$here"/apu3.svg.txt "$here"/apu3_*.json "$here"/apu.png "$here"/apu_check.png
echo "Content/Items/apu.png"
