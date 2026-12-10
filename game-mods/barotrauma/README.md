# MCDU Companion for Barotrauma

Shows crew health, the sub, sonar, route and missions on the MCDU. The keys give orders, set the autopilot and send chat.

Client only: servers don't ask for it and other players don't need it. Linux, Barotrauma 1.15 or later.

## Install

1. Build it into the game's `LocalMods` folder (needs the .NET SDK 8 or later; set `BAROTRAUMA_DIR` if the game isn't found):

   ```sh
   game-mods/barotrauma/build.sh
   ```

2. Companion: **Settings › Game API › Enable**.
3. Barotrauma: **Mods**, enable **MCDU Companion** and confirm (asked again after each update).
4. Load a game, then allow it on the MCDU (R6 ALLOW) or in the companion. Both show the same 4-digit code as the game.

If you changed the companion's port, type the same one in Barotrauma: **Settings › Mod Settings › MCDU Companion** (default 52200).

To pair again, delete `~/.local/share/Daedalic Entertainment GmbH/Barotrauma/ModData/McduCompanion/config.json`.

## Keys

| Key        | Page     | Shows / does                                                            |
|------------|----------|-------------------------------------------------------------------------|
| 28 (blank) | CREW     | Health of each crew member. L1-L5 open one (← → next, L6 back)          |
| PROG       | SHIP     | Depth, speed, breaches, oxygen, reactor, battery, flooding, fires       |
| DIR        | DIR TO   | L1 autopilot, L2 level end, L3 level start, L4 hold position            |
| PERF       | REACTOR  | Power, temperature, fuel. L4 automatic, R6 power (twice to turn off)    |
| INIT       | MISSIONS | Missions, rewards, balance, reputation where you are                    |
| DATA       | INDEX    | Every page and its key                                                  |
| F-PLN      | ROUTE    | From, biome, progress, destination                                      |
| RAD NAV    | SONAR    | Map of walls and contacts. Press again: CONTACTS list. L6 active / passive, R6 range |
| FUEL PRED  | SUPPLIES | Fuel rods, oxygen, welding fuel, extinguishers, ammo, diving suits      |
| SEC F-PLN  | SECURITY | Fires, leaks, intruders, flooded rooms                                  |
| ATC COMM   | COMMS    | Chat and orders. Type with the letter keys, R6 sends                    |
| AIRPORT    | OUTPOST  | Next outpost, faction, reputation                                       |

The sonar pages follow the nav terminal's sonar, with the game's rules: active shows everything within its range, passive only
what noise reveals (the walls near your sub, loud creatures and what is around them). Map: `▶` your sub, `*` small creature,
`⬡` large, `Δ` huge, `H` diver, `→` a big creature further away, walls in grey, other subs in cyan. The line below gives the
distance to the walls above, below, left and right.

Key 18 (the companion's switch key) cycles MSFS, the game and the desktop pages.

## FCU

With a WINCTRL FCU, while the game's pages are on the MCDU (a pairing made before this needs **FCU** ticked for Barotrauma in
**Settings › Game API**):

| | Shows | Knob |
|---|---|---|
| SPD | speed forward or back, km/h | target speed forward / back (5 % a click); push: stop |
| HDG | the direction of travel: 000 up, 090 right, 180 down, 270 left (`---` when still); the fission rate, %, for 3 s while it is set | sets the fission rate (automatic off); push: automatic |
| ALT | depth, m | push: hold position |
| V/S | climb (+) or dive (−), km/h | target climb / dive; push: level off |

Turning the SPD or V/S knob takes the helm off autopilot, as dragging on the nav terminal does.

| Button | Press | Lamp |
|---|---|---|
| AP1 | autopilot to the level's end | autopilot on |
| AP2 | hold position | holding position |
| A/THR | reactor automatic | automatic |
| LOC | sonar active / passive | active |
| EXPED | SECURITY page | flashes: breach, fire or flooded room |
| APPR | dock / undock | a docking port in reach, or docked |

In multiplayer, autopilot and reactor keys work only while you're at that terminal (the server's rule). Orders and chat work anywhere.
