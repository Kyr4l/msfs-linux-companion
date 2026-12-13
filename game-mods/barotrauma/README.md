# MCDU Companion for Barotrauma

Shows crew health, the sub, sonar and missions on the MCDU. The keys give orders and send chat. Three new devices (MCDU Link,
FCU Link, TCAS unit) and a Link remote let you fly the sub with the MCDU and FCU: a heading / speed / depth autopilot and a
flight plan of objectives with pathfinding and docking.

Barotrauma 1.15 or later, on Linux, Windows and Mac. The companion connection works on Linux only. Without it (any OS, no hardware), the Link remote shows
an in-game MCDU, FCU and TCAS panel instead.

The mod adds items, so everyone on a server needs it. The server sends it like any item mod, and the flight logic runs on the
server (or in your game in single player).

## Install

1. Build it into the game's `LocalMods` folder (needs the .NET SDK 8 or later; set `BAROTRAUMA_DIR` if the game isn't found):

   ```sh
   game-mods/barotrauma/build.sh
   ```

2. Companion: **Settings › Game API › Enable**.
3. Barotrauma: **Mods**, enable **MCDU Companion** and confirm (asked again after each update).
4. Load a game, then allow it on the MCDU (R6 ALLOW) or in the companion. Both show the same 4-digit code as the game.

To pair again, delete `~/.local/share/Daedalic Entertainment GmbH/Barotrauma/ModData/McduCompanion/config.json`.

**Steam Workshop:** publish from the game (**Mods › Publish › MCDU Companion**). The game writes the item's id into the installed
`filelist.xml`; `build.sh` keeps it, so after the next build the same place offers to update that item.

### Settings

**Settings › Mod Settings › MCDU Companion**:

| Setting | Default | |
|---|---|---|
| Port | 52200 | the companion's Game API port |
| Reconnect attempts | 5 (0–20) | tries after the first one at round start; a connection lost mid-round starts the count again |
| Retry every (s) | 30 (10–300) | time between tries |
| Reconnect now | | tries again at once (unticks itself); console: `mcdu_reconnect` |
| Panels with companion | off | shows the in-game panels while the companion is connected too (to debug) |
| Dashed path grey | off | the nav terminal's dashed F-PLN path in grey instead of green (your game only) |
| Remote range (m) | 100 (100–1000) | how far from the MCDU Link a Link remote keeps its link; the server's value, changed by players allowed to manage its settings |

When the tries run out, the MCDU shows **off · Reconnect now in settings**.

## Keys

| Key        | Page      | Shows / does                                                            |
|------------|-----------|-------------------------------------------------------------------------|
| 28 (blank) | CREW      | Health of each crew member. L1-L5 open one (← → next, L6 back)          |
| PROG       | SHIP      | Depth, speed, breaches, oxygen, reactor, battery, flooding, fires       |
| DIR        | DIR TO    | Link: fly straight to a waypoint                                        |
| PERF       | REACTOR   | Link: reactor control                                                   |
| INIT       | MISSIONS  | Missions, rewards, balance, reputation where you are                    |
| DATA       | INDEX     | Every page and its key. L6: SURV. Press DATA again: WAYPOINTS           |
| F-PLN      | F-PLN     | Link: the flight plan                                                   |
| RAD NAV    | SONAR     | Map of walls and contacts. Press again: CONTACTS list. L6 active / passive, R6 range |
| FUEL PRED  | SUPPLIES  | Fuel rods, oxygen, welding fuel, extinguishers, ammo (other turrets and DLC too), diving suits |
| SEC F-PLN  | SECURITY  | Fires, leaks, intruders, flooded rooms                                  |
| ATC COMM   | COMMS     | Chat and orders. Type with the letter keys, R6 sends                    |
| AIRPORT    | OUTPOST   | Next outpost, faction, reputation                                       |

The sonar pages follow the nav terminal's sonar, with the game's rules: active shows everything within its range, passive only
what noise reveals (the walls near your sub, loud creatures and what is around them). Map: `▶` your sub, `*` small creature,
`⬡` large, `Δ` huge, `H` diver, `→` a big creature further away, walls in grey, other subs in cyan. The line below gives the
distance to the walls above, below, left and right.

Key 18 (the companion's switch key) cycles MSFS, the game and the desktop pages.

## Link devices

Built at a fabricator or bought at outposts. Attach them to a wall with a wrench and wire them:

| Device | Power | Wiring |
|---|---|---|
| MCDU Link | 40 kW | `helm_out` → nav terminal `velocity_in` · `dock_out` → a docking port's `toggle` (else the nav terminal docks) · `fission_out` → reactor `set_fissionrate` · `turbine_out` → reactor `set_turbineoutput` · `feeding_out` → singularity reactor `set_feedingrate` · `containment_out` → singularity reactor `set_containmentrate` · `fcu_in`, `tcas_in` |
| FCU Link | 20 kW | `data_out` → MCDU Link `fcu_in` |
| TCAS unit | 20 kW | `data_out` → MCDU Link `tcas_in` |

- **Power:** below 90 % voltage the screens glitch and the MCDU shows LINK POWER LOW. Below 50 % the device is off, the
  autopilot disengages and the MCDU shows MCDU LINK NO POWER. When power comes back, a 2 s self test runs, and the autopilot
  stays off.
- **Device windows:** anyone aboard can open them. The MCDU Link and FCU Link windows have Power OFF / ON. The TCAS unit
  window has its mode: OFF, TA or TA/RA.
- **At the device, no remote needed:** clicking the MCDU Link also opens the MCDU panel, the FCU Link the FCU panel, the TCAS
  unit the TCAS panel. While you are at one of them you work the Link as the remote's pilot does. The autopilot keeps flying
  when you walk away (as the nav terminal's own does), until someone turns it off.
- **MCDU Link lamp:** dark means nobody flies it. White means a pilot or a player at a device, autopilot off. Green means the autopilot is
  engaged.

### Link remote

- **Use** turns the remote on or off. It needs a battery cell; a fulgurium cell lasts twice as long. Left on, it stays on
  from one round to the next: it links again as soon as you are aboard.
- **Pilot:** while it's on, you are the sub's pilot and your MCDU and FCU drive the MCDU Link from anywhere in range. One pilot
  per sub; a second remote shows LINK NOT ALLOWED. Turning it off or losing the link leaves the autopilot flying.
- **In-game panels:** while you hold it switched on, an MCDU panel (left), plus FCU and TCAS panels (top) when an FCU Link or
  TCAS unit is wired to the MCDU Link. Click the keys: they do what the real ones do. In-game, DATA opens SURV, and pressing it
  again opens WAYPOINTS. With the companion connected the panels stay hidden (setting: **Panels with companion**).
- **Range:** 100 m by default, up to 1000 m with the mod setting **Remote range (m)**. Its window shows the link, battery, signal and draw.
- **Battery:** no draw within 100 m or while docked to a station. Beyond 100 m it draws like a radio that has to reach that
  far.
- **Link lost:** past the limit, or with an empty battery, the MCDU shows LINK LOST and the autopilot disengages.

Steering by hand or with the game's own autopilot also disengages the Link autopilot (AP OFF).

### Link pages

- **F-PLN:** the objectives in order (missions, then the level's end), each followed by an F-PLN DISCONTINUITY, so the sub
  stops at each one.
  - Lnn opens a waypoint's LAT REV: HOLD, NEXT WPT, NEW DEST, and for a wreck DOCK / STOP NEAR.
  - Type a waypoint, then Lnn: insert it there.
  - CLR, then Lnn: delete a waypoint or clear a discontinuity.
  - The path avoids walls with a 3 m margin, for the sub and anything docked to it, and keeps 10 m off the rock where there is
    room. NAV stays on the line, slows down before turns and near the rock.
  - Stops (caves, ruins, the end of a leg) are moved to open water nearby, 6 m around the hull, so divers can get out.
  - **DIVER NEAR:** one of your crew in the water within 12 m of the hull: the autopilot creeps at 0.3 m/s.
  - A wreck is docked with a port that fits; otherwise the MCDU shows DOCK PATH BLOCKED or WRECK NO DOCK PORT.
- **DIR TO:** pick a waypoint (typed, or from the list), then R6 to fly straight there.
- **WAYPOINTS:** every known point: START, END, BCN1, CAVEn, WRKn, RUINn, MSNn. Lnn copies a name to the scratchpad.
- **SURV:**
  - TCAS mode and hostile handling: AVOID, WARN ONLY or OFF.
  - Wreck docking and the preferred docking port.
  - Speed with a hostile CLOSING (60 %) or NOT CLOSING (50 %).
  - Reverse on / off.
  - Only passive sonar and sight reveal hostiles; active sonar does not. Avoidance passes on the side of the sub's guns.
- **REACTOR:** with two reactors aboard (nuclear and singularity) the page shows one at a time, **1/2** at the top: UP / DOWN
  switch. Each has its own wires and its own LINK / AUTO / MANUAL; A/THR on the FCU switches all of them. L5 LINK (the autopilot sets the reactor), L6 AUTO (the reactor's own automatic control), R6 MANUAL (L2 / R2 set
  fission and turbine). R5 is power, pressed twice to turn the reactor off.
  - **Singularity reactor** (Home & Harbor DLC): the same page with feeding and containment in place of fission and turbine,
    the singularity's strength and instability, and SINGULARITY ESCAPING / REACTOR CRITICAL. Wire `feeding_out` → `set_feedingrate`
    and `containment_out` → `set_containmentrate` (`fission_out` / `turbine_out` work too when it is the only reactor). LINK keeps the instability a quarter under the escape limit with the least
    feeding (fuel) that powers the load, and below the strength that damages the reactor.

Edits need the pilot's remote, or being at one of the Link's devices. Anyone with the mod can look at the pages.

## FCU

With a WINCTRL FCU and an FCU Link wired to the MCDU Link, while you are the pilot (a pairing made before this needs **FCU**
ticked for Barotrauma in **Settings › Game API**). Otherwise the FCU shows dashes.

Airbus style: **PULL** flies the value in the window (selected), **PUSH** hands it to the F-PLN (managed). Turning a knob
changes the target at once when its mode flies; otherwise the window shows the new value for 3 s, and a PULL then takes it.
With the autopilot off the knobs choose the modes AP1 engages in. The in-game FCU panel says under each knob what PUSH and PULL
do now.

| | Shows | Turn | Push | Pull |
|---|---|---|---|---|
| SPD | target speed, km/h (negative is backwards, only with reverse on); dashes when managed | ±1 | managed: cruise speed | the selected speed (in NAV: at most this) |
| HDG | target heading: 360 up, 090 right, 180 down, 270 left; dashes in NAV | 5° | NAV: fly the F-PLN | fly the heading (no value turned: the current track) |
| ALT | target depth, m (negative under water) | 10 m on 100, 100 m on 1000 | go to the depth (in NAV: the F-PLN's path) | go to the depth (leaves NAV for HDG) |
| V/S | target climb (+) or dive (−), km/h | ±1 | level off (V/S 0) | fly the V/S (no value turned: the current one) |

With V/S toward the ALT window, ALT is armed and caught there. NAV follows a path that keeps clear of the rock, so a selected
depth or V/S leaves NAV for HDG on the current track.

**Modes on the nav terminal** (top of its display, Airbus FMA style): speed (SPD SEL / SPD MAN), vertical (ALT, OP CLB, OP DES,
V/S, PATH, EXPED), lateral (HDG, NAV, HOLD, APPR, TCAS) and AP1 / AP2, green; armed modes cyan below (NAV while the path is
planned or the AP is off, ALT, APPR on a leg that ends at a port); grey while the AP is off.

**F-PLN path on the nav terminal:** solid green while NAV flies it. While it does not (AP off, HDG or TCAS), the path NAV would
fly from where the sub is to the TO waypoint is dashed, as on an Airbus ND: green, or grey with the setting **Dashed path grey**.
It is planned again after the sub moves 10 m (at most every 4 s), and not while docked to a station.

| Button | Press | Lamp |
|---|---|---|
| AP1 | Link autopilot on / off (no knob touched since AP OFF: keeps the current depth and course) | engaged |
| AP2 | the nav terminal holds position | holding |
| A/THR | reactor automatic | automatic or Link |
| LOC | sonar active / passive | active |
| EXPED | escape: top speed, hostiles warn only | on |
| APPR | dock / undock | flashes: a port in reach; lit: docked |

The TCAS unit warns (TA) at 40 m and climbs or dives away (RA) at 20 m, measured hull to hull.

## Sprites

`tools/sprites/gen_game_sprites.py` renders the devices from `sprites3.py` with headless Firefox (each drawn on black and on
white, the alpha from the difference). `tools/sprites/sheet.py` puts them on `Content/Items/links.png`.
