#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Builds the Barotrauma mod (client and server parts) and puts it in the game's LocalMods folder as "McduCompanion".
#   game-mods/barotrauma/build.sh                 finds the game in your Steam libraries
#   BAROTRAUMA_DIR=/path/to/Barotrauma build.sh
# Needs the .NET SDK 8 or later. The build is light; it still runs at low priority with one job.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"

game="${BAROTRAUMA_DIR:-}"
if [[ -z "$game" ]]; then
  for vdf in "$HOME/.local/share/Steam/steamapps/libraryfolders.vdf" "$HOME/.steam/steam/steamapps/libraryfolders.vdf"; do
    [[ -f "$vdf" ]] || continue
    while read -r lib; do
      if [[ -f "$lib/steamapps/common/Barotrauma/Barotrauma.dll" ]]; then game="$lib/steamapps/common/Barotrauma"; break 2; fi
    done < <(sed -n 's/^[[:space:]]*"path"[[:space:]]*"\(.*\)"/\1/p' "$vdf")
  done
fi
if [[ -z "$game" || ! -f "$game/Barotrauma.dll" ]]; then
  echo "Barotrauma not found: set BAROTRAUMA_DIR to the folder with Barotrauma.dll" >&2
  exit 1
fi
echo "Barotrauma: $game"

out="$here/bin"
nice -n 19 ionice -c3 dotnet build "$here/McduCompanion.csproj" -c Release -nologo -v q -m:1 -p:BarotraumaDir="$game" -o "$out/client"
nice -n 19 ionice -c3 dotnet build "$here/server/McduCompanionServer.csproj" -c Release -nologo -v q -m:1 -p:BarotraumaDir="$game" -o "$out/server"

mod="$game/LocalMods/McduCompanion"
mkdir -p "$mod/Client" "$mod/Server" "$mod/Items" "$mod/Texts"
# a new file put in place, never written over: a running game keeps the copy it loaded (and is not disturbed)
put() { cp "$1" "$2.new" && mv -f "$2.new" "$2"; }
for f in McduCompanionClient.dll McduCompanionClient.pdb; do put "$out/client/$f" "$mod/Client/$f"; done
for f in McduCompanionServer.dll McduCompanionServer.pdb; do put "$out/server/$f" "$mod/Server/$f"; done
for f in filelist.xml PluginInfo.xml Items/Links.xml Items/links.png Texts/English.xml; do put "$here/Content/$f" "$mod/$f"; done
# 0.1 kept its client in Linux/Client: no longer listed, taken away
rm -rf "$mod/Linux"
echo "Installed: $mod"
echo "Enable \"MCDU Companion\" in the game's Mods menu (the game asks you to confirm a mod with code the first time)."
