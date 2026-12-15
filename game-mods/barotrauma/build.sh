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
# The client refers to the game's graphics library, named for each OS: the Windows and Mac copies have that reference renamed
# (the game refuses a client DLL that names another OS's library, before the mod's code ever runs).
nice -n 19 ionice -c3 dotnet build "$here/tools/retarget/Retarget.csproj" -c Release -nologo -v q -m:1 -p:BarotraumaDir="$game" -o "$out/retarget"
mkdir -p "$out/client-windows" "$out/client-mac"
for os in Windows:windows MacOS:mac; do
  nice -n 19 dotnet "$out/retarget/Retarget.dll" "$out/client/McduCompanionClient.dll" "$out/client-${os#*:}/McduCompanionClient.dll" \
    MonoGame.Framework.Linux.NetStandard "MonoGame.Framework.${os%%:*}.NetStandard"
done

mod="$game/LocalMods/McduCompanion"
mkdir -p "$mod/Client/Linux" "$mod/Client/Windows" "$mod/Client/Mac" "$mod/Server" "$mod/Items" "$mod/Texts" "$mod/Sounds"
# a new file put in place, never written over: a running game keeps the copy it loaded (and is not disturbed)
put() { cp "$1" "$2.new" && mv -f "$2.new" "$2"; }
for f in McduCompanionClient.dll McduCompanionClient.pdb; do put "$out/client/$f" "$mod/Client/Linux/$f"; done
put "$out/client-windows/McduCompanionClient.dll" "$mod/Client/Windows/McduCompanionClient.dll"
put "$out/client-mac/McduCompanionClient.dll" "$mod/Client/Mac/McduCompanionClient.dll"
for f in McduCompanionServer.dll McduCompanionServer.pdb; do put "$out/server/$f" "$mod/Server/$f"; done
for f in PluginInfo.xml Items/Links.xml Items/links.png Items/ecam.png Items/Apu.xml Items/apu.png Texts/English.xml Sounds/ecam_warning.ogg Sounds/ecam_caution.ogg \
         Sounds/apu_run.ogg Sounds/apu_start.ogg Sounds/apu_stop.ogg Sounds/apu_run_low.ogg Sounds/apu_start_low.ogg Sounds/apu_stop_low.ogg; do put "$here/Content/$f" "$mod/$f"; done
# Publishing to the Steam Workshop writes the item's id into the installed filelist.xml (steamworkshopid): kept, so the game's
# Publish tab offers to UPDATE that item, not to publish a new one.
wsid=""
[[ -f "$mod/filelist.xml" ]] && wsid="$(sed -n 's/.*steamworkshopid="\([0-9]*\)".*/\1/p' "$mod/filelist.xml" | head -n1)"
if [[ -n "$wsid" ]]; then
  sed "s/<contentpackage /<contentpackage steamworkshopid=\"$wsid\" /" "$here/Content/filelist.xml" > "$mod/filelist.xml.new"
  mv -f "$mod/filelist.xml.new" "$mod/filelist.xml"
  echo "Workshop item $wsid kept: Mods > Publish > Sub Avionics updates it"
else
  put "$here/Content/filelist.xml" "$mod/filelist.xml"
fi
# 0.1 kept its client in Linux/Client, up to 0.2.10 in Client: no longer listed, taken away
rm -rf "$mod/Linux"
rm -f "$mod/Client/McduCompanionClient.dll" "$mod/Client/McduCompanionClient.pdb"
echo "Installed: $mod"
echo "Enable \"Sub Avionics\" in the game's Mods menu (the game asks you to confirm a mod with code the first time)."
