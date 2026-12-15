# Sub Avionics for Barotrauma

Airliner-style avionics for your sub: an **MCDU** (flight computer), an **FCU** (autopilot knobs), a **TCAS** (traffic warning),
a **Pilot Remote** and an **ECAM** (the sub's warnings, with a speaker). Fly the sub with a heading / speed / depth autopilot and a flight plan of your objectives, with
pathfinding around the rock, automatic docking at ports, wrecks and outposts, and reactor control.

**No hardware needed.** Everything works with the mouse: the Pilot Remote and the devices themselves open MCDU, FCU and TCAS
panels on screen. On Linux, the [companion app](../../README.md) also puts the pages on a real WINCTRL MCDU and FCU.

Barotrauma 1.15 or later, on Linux, Windows and Mac. The mod adds items, so everyone on a server needs it (the server sends it
like any item mod). The flight logic runs on the server, or in your game in single player.

## Set it up in 5 steps

All the devices are in the **Electrical** category: build them at a fabricator or buy them at an outpost.

1. **Place the MCDU** on a wall near the nav terminal (attach it with a wrench).
2. **Wire the MCDU** with a screwdriver:

   | MCDU connection | Wire it to | Needed for |
   |---|---|---|
   | `power_in` | the grid (a junction box) | everything |
   | `helm_out` | the nav terminal's `velocity_in` | flying the sub |
   | `fission_out` | the reactor's `set_fissionrate` | reactor control |
   | `turbine_out` | the reactor's `set_turbineoutput` | reactor control |
   | `feeding_out` | a singularity reactor's `set_feedingrate` (Home & Harbor DLC) | that reactor's control |
   | `containment_out` | a singularity reactor's `set_containmentrate` | that reactor's control |

   Only `power_in` and `helm_out` are required. Without the reactor wires the reactor stays on its own automatic control.
3. **Optional: place an FCU and a TCAS.** Wire each one's `power_in` to the grid, and its `data_out` to the MCDU:
   the FCU to `fcu_in`, the TCAS to `tcas_in`.
4. **Get a Pilot Remote**, put a battery cell in it, and **use** it to switch it on. You are now the sub's pilot: the MCDU panel
   shows on the left, the FCU and TCAS panels at the top. No remote? Click the MCDU (or FCU, or TCAS) to open its panel there.
5. **Fly:** press **F-PLN** on the MCDU to see the flight plan (your missions, then the level's end). On the FCU, **PUSH**
   the HDG knob (NAV: follow the plan), then press **AP1**. The sub flies the plan and stops at each objective. At a port,
   **APPR** docks or undocks.

Docking needs no wire: the MCDU works the sub's own docking ports.

## Devices

| Device | Power | Connections |
|---|---|---|
| MCDU | 40 kW | in: `power_in`, `fcu_in`, `tcas_in` · out: `helm_out`, `fission_out`, `turbine_out`, `feeding_out`, `containment_out` |
| FCU | 20 kW | in: `power_in` · out: `data_out` → MCDU `fcu_in` |
| TCAS | 20 kW | in: `power_in` · out: `data_out` → MCDU `tcas_in` |
| Pilot Remote | battery cell | none: it links to the MCDU of the sub you are aboard |
| ECAM | 20 kW | in: `power_in` · out: `warning_out`, `caution_out` (`1` while MASTER WARN / MASTER CAUT is lit, else `0`) |
| ECAM Speaker | 5 kW | in: `power_in`, `warning_in`, `caution_in` |
| APU | gives 1500 kW | out: `power_out`, `condition_out`, `load_value_out`, `power_value_out`, `avail_out`, `fault_out`, `n_out`, `egt_out`, `fuel_out` · in: `master_in`, `start_in`, `set_max_output`, `disable_output` |

- **Power:** below 90 % voltage the screens glitch and the MCDU shows MCDU POWER LOW. Below 50 % the device is off, the
  autopilot disengages and the MCDU shows MCDU NO POWER. When power comes back, a 2 s self test runs, and the autopilot
  stays off.
- **Device windows:** anyone aboard can open them. The MCDU and FCU windows have Power OFF / ON. The TCAS window has its mode:
  OFF, TA or TA/RA.
- **At the device, no remote needed:** clicking the MCDU also opens the MCDU panel, the FCU the FCU panel, the TCAS the TCAS
  panel. While you are at one of them you fly as the remote's pilot does. The autopilot keeps flying when you walk away (as the
  nav terminal's own does), until someone turns it off.
- **MCDU lamp:** dark means nobody flies it. White means a pilot or a player at a device, autopilot off. Green means the
  autopilot is engaged.

### Pilot Remote

- **Use** turns the remote on or off. It needs a battery cell; a fulgurium cell lasts twice as long. Left on, it stays on
  from one round to the next: it links again as soon as you are aboard.
- **Pilot:** while it's on, you are the sub's pilot and fly it from anywhere in range. One pilot per sub; a second remote shows
  NOT ALLOWED. Turning it off or losing the link leaves the autopilot flying.
- **Panels:** while you hold it switched on, an MCDU panel (left), plus FCU and TCAS panels (top) when an FCU or TCAS is wired
  to the MCDU. Click the keys: they do what the real ones do. INIT opens SURV, DATA opens WAYPOINTS. With the
  companion connected the panels stay hidden (setting: **Panels with companion**).
- **Range:** 100 m by default, up to 1000 m with the mod setting **Remote range (m)**. Its window shows the link, battery,
  signal and draw.
- **Battery:** no draw within 100 m or while docked to a station. Beyond 100 m it draws like a radio that has to reach that
  far.
- **Link lost:** past the limit, or with an empty battery, the MCDU shows LINK LOST and the autopilot disengages.

Steering by hand or with the game's own autopilot also disengages the MCDU's autopilot (AP OFF).

## ECAM

The sub's warnings on two screens, as on an airliner. It works on its own: no MCDU needed.

| Connection | Wire it to |
|---|---|
| ECAM `power_in` | the grid (a junction box) |
| ECAM `warning_out` | the ECAM Speaker's `warning_in` |
| ECAM `caution_out` | the ECAM Speaker's `caution_in` |
| ECAM Speaker `power_in` | the grid |

No speaker, no sound. `warning_out` and `caution_out` also work with the game's own circuits (an alarm light, a buzzer).

- **Upper screen:** the ENGINE gauge (reverse to forward, 0 at the top), the reactor's TEMP, FISSION and TURBINE (INSTAB,
  FEEDING and CONTAIN for a singularity reactor), depth, crush depth, V/S, speed, output and load. Under them the alerts:
  red warnings, amber cautions, the first one's actions in cyan. With no alert: the memos (AP ON, REACTOR MANAGED, SONAR
  ACTIVE, DIVER OUT, DOCKED, PUMPS MAX).
- **Lower screen:** the page of the first alert, or the one you pick: ENG, RCT, ELEC, BALL, HULL, DOOR, WPN, STS. **HULL** is
  drawn from your sub's own rooms, each with its water; wet rooms (ballast, airlock) are dashed, a room with a breach, fire or
  intruder is red.
- **Keys:** a page key shows that page (again: back to the automatic page), **ALL** the next page, **CLR** clears the first
  alert, **RCL** brings the cleared ones back, **EMER CANC** puts out both master lights.
- **MASTER WARN / MASTER CAUT:** a new red alert lights MASTER WARN (and the speaker chimes until it is pressed), a new amber
  one MASTER CAUT (one chime). Each goes out when pressed or when its alerts end. The lights show on the device too.
- **Speaker:** volume in its window, slider or typed, 0-100 % in 5 % steps, 25 % at first, saved with the sub. Heard
  nearby, muffled behind walls.

| Alert | Level | When |
|---|---|---|
| HULL BREACH *room* | red | water coming in through a hole in a room's wall |
| HULL DEPTH LIMIT | red | within 200 m of the crush depth |
| FIRE *room* | red | a fire |
| SEC INTRUDER *room* | red | a monster or hostile aboard |
| ENG FAULT | red | the engine broken |
| RCT OVHT | red | reactor temperature in the red |
| RCT SINGULARITY ESCAPING | red | the singularity reactor escaping its containment |
| ENG DEGRADED | amber | engine condition below 30 % |
| ENG NO POWER | amber | thrust asked, the engine without power |
| HULL FLOODING *room* | amber | water above 30 % in a room without a breach |
| AIR O2 LO *room* | amber | oxygen below 70 % where crew is |
| AIR O2 GEN FAULT | amber | an oxygen generator broken or without power |
| RCT FUEL LO | amber | the fuel rods together below 15 % |
| RCT OUTPUT LO | amber | the reactor under the load for 10 s |
| ELEC JB *n* FAULT | amber | a junction box broken |
| ELEC BAT *n* LO | amber | a battery or supercapacitor below 20 % |
| BALL PUMP *n* FAULT | amber | a pump broken |
| DOOR AIRLOCK OPEN | amber | an outer door or hatch open while the sub moves (not at a docked port) |
| WPN AMMO LO *gun* | amber | a turret with nothing in its loaders |

## APU

A gas turbine with a 1500 kW generator: more than the ethanol generator (400 kW), less than a reactor. Bought in engineering,
city and military stores, or made at a fabricator (6 steel, 2 titanium-aluminium, 4 copper, an FPGA circuit; mechanical 55).

| Connection | |
|---|---|
| `power_out` | the grid: it shares the load with the reactor, before the batteries |
| `master_in`, `start_in` | MASTER SW (a change of signal: `0` off, anything else on) and START (a non-zero pulse) |
| `set_max_output` | the output limit in kW (also in its window) |
| `disable_output` | as on the ethanol generator: not `0` disconnects the generator |
| `avail_out`, `fault_out` | `1` while AVAIL, `1` after an automatic shutdown or with a fire |
| `n_out`, `egt_out`, `fuel_out` | N in %, EGT in °C, fuel left in % |

- **Starting, as on an A320:** **MASTER SW** opens the intake flap (15 s), **START** spins it up (light-off at 7 % N),
  **AVAIL** about 45 s later; the output then ramps up over 40 s. MASTER SW off: a minute of cooling at idle (the output goes
  down in 10 s), then it spools down. It can start again below 7 % N. **APU GEN** off disconnects the generator.
- **Fuel:** the first slot burns one bottle at a time; two queue slots of 32 feed it (the next bottle moves in by itself). Any item tagged `generatorfuel` (EK Dockyard's diesel: 1.8 times the energy of ethanol,
  incendium diesel 3.6 times) is burnt first, then ethanol (240 MJ a bottle). Without load it burns 35 % of the full-load fuel:
  at full load one bottle of ethanol lasts 160 s.
- **Shuts itself down (FAULT on MASTER SW, until MASTER SW goes off):** no fuel, less than 15 % oxygen in its room (it uses
  some), water, fire, EGT in the red for 5 s, broken. Water also wears it. Worn below 15 %, it can catch fire; broken while
  burning, it explodes.
- **Loud:** monsters hear it from up to 6 km while it runs.
- **Window:** MASTER SW, START and APU GEN with their lights, the N and EGT gauges, output, load, fuel and endurance, and the
  output limit (slider or typed, in 50 kW steps).
- **ECAM:** the APU key (its page: N and EGT gauges, generator, fuel, endurance), the APU's output on the upper screen, the
  memos APU AVAIL, APU START, APU COOLING, and its alerts. Several APUs are APU 1, APU 2 …
- **On a station (an outpost),** the ECAM shows the station: APU and STN keys in place of ENG and BALL, APU N as the first
  gauge, population, food and ethanol in place of depth and speed (read from Home & Harbor, when the DLC is loaded). With
  Home & Harbor, a running APU on your station burns 3 bottles of the station's ethanol each world step while you are away,
  as its ethanol generators do.

| Alert | Level | When |
|---|---|---|
| APU FIRE | red | a fire at the APU |
| STN NEST ACTIVE | red | a crawler, mudraptor or thresher nest at the station |
| APU AUTO SHUT DOWN | amber | it shut itself down (the actions say why) |
| APU FUEL LO | amber | running with 2 bottles or less, or less than 10 minutes left |
| APU EGT OVER LIMIT | amber | EGT above 700 °C |
| APU GEN OFF LINE | amber | AVAIL with APU GEN off |
| APU DAMAGED | amber | condition below 30 % |
| ELEC GEN *n* FUEL LO | amber | an ethanol generator's bottle below 20 % (an empty one too, on a station) |
| STN FOOD LO / BUNKS FULL / ETHANOL LO | amber | less food than people, more people than bunks, less than 4 ethanol in stock |

## MCDU pages

| Key        | Page      | Shows / does                                                            |
|------------|-----------|-------------------------------------------------------------------------|
| F-PLN      | F-PLN     | The flight plan                                                         |
| DIR        | DIR TO    | Fly straight to a waypoint                                              |
| PERF       | REACTOR   | Reactor control                                                         |
| PROG       | PROG      | Depth, crush depth, speed, V/S, next waypoint (distance, time), destination, autopilot modes |
| INIT       | SURV      | TCAS, hostiles, wrecks, dock port, closing speeds, reverse. Press INIT again (or R6, ← →): MISSIONS |
|            | MISSIONS  | Missions, rewards, balance, reputation where you are. L6: back to SURV  |
| DATA       | WAYPOINTS | Every known point. Press DATA again: INDEX (every page and its key)     |
| RAD NAV    | SONAR     | Map of walls and contacts. Press again: CONTACTS list. L6 active / passive, R6 range |
| FUEL PRED  | SUPPLIES  | Fuel rods, oxygen, welding fuel, extinguishers, ammo (other turrets and DLC too), diving suits |
| SEC F-PLN  | ECAM      | The ECAM's alerts; ← → its pages. R6 CLR*, L6 RCL (works without an ECAM device) |
| ATC COMM   | COMMS     | Chat and orders. Type with the letter keys, R6 sends                    |
| AIRPORT    | OUTPOST   | Next outpost, faction, reputation                                       |
| 28 (blank) | CREW      | Health of each crew member. L1-L5 open one (← → next, L6 back)          |

- **Alerts in the scratchpad:** a new alert's title shows at the bottom of any page, red or amber. The MCDU's CLR takes it
  away there; it stays on the ECAM.
- **F-PLN:** the objectives in order (missions, then the level's end), each followed by an F-PLN DISCONTINUITY, so the sub
  stops at each one.
  - Lnn opens a waypoint's LAT REV: HOLD, NEXT WPT, NEW DEST, and for a wreck DOCK / STOP NEAR.
  - Type a waypoint, then Lnn: insert it there.
  - CLR, then Lnn: delete a waypoint or clear a discontinuity.
  - The path avoids walls with a 3 m margin, for the sub and anything docked to it, and keeps 10 m off the rock where there is
    room. NAV stays on the line, slows down before turns and near the rock.
  - Stops (caves, ruins, the end of a leg) are moved to open water nearby, 6 m around the hull, so divers can get out.
  - **Moving targets:** a mission's waypoint follows its sonar marker (a monster mission's moves with the monsters and closes in
    as you near them). NAV plans again on the way without stopping, stops 20 m short of a moving marker, sets off again when it
    moves on, and shows MSNn DONE when the mission's marker is gone.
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
- **REACTOR:** L5 MANAGED (the MCDU sets the reactor to the load, with the least fuel), L6 AUTO (the reactor's own automatic
  control), R6 MANUAL (L2 / R2 set fission and turbine). R5 is power, pressed twice to turn the reactor off. MANAGED and
  MANUAL need the reactor wires (step 2). A/THR on the FCU turns the reactor's own automatic control on and off.
  - **Two reactors** (nuclear and singularity): the page shows one at a time, **1/2** at the top: UP / DOWN switch. Each has
    its own wires and its own MANAGED / AUTO / MANUAL; A/THR switches all of them to AUTO, on or off.
  - **Singularity reactor** (Home & Harbor DLC): the same page with feeding and containment in place of fission and turbine,
    the singularity's strength and instability, and SINGULARITY ESCAPING / REACTOR CRITICAL. Wire `feeding_out` and
    `containment_out` (`fission_out` / `turbine_out` work too when it is the only reactor). MANAGED keeps the instability a
    quarter under the escape limit with the least feeding (fuel) that powers the load, and below the strength that damages
    the reactor.

The sonar pages follow the nav terminal's sonar, with the game's rules: active shows everything within its range, passive only
what noise reveals (the walls near your sub, loud creatures and what is around them). Map: `▶` your sub, `*` small creature,
`⬡` large, `Δ` huge, `H` diver, `→` a big creature further away, walls in grey, other subs in cyan. The line below gives the
distance to the walls above, below, left and right.

Edits need the pilot's remote, or being at one of the devices. Anyone with the mod can look at the pages.

## FCU

The FCU panel (or a real WINCTRL FCU through the companion) works while you are the pilot and an FCU is wired to the MCDU.
Otherwise it shows dashes.

Airbus style: **PULL** flies the value in the window (selected), **PUSH** hands it to the F-PLN (managed). Turning a knob
changes the target at once when its mode flies; otherwise the window shows the new value for 3 s, and a PULL then takes it.
With the autopilot off the knobs choose the modes AP1 engages in. The FCU panel says under each knob what PUSH and PULL do now.

| | Shows | Turn | Push | Pull |
|---|---|---|---|---|
| SPD | target speed, km/h (negative is backwards, only with reverse on); dashes when managed | ±1 | managed: cruise speed | the selected speed (in NAV: at most this) |
| HDG | target heading: 360 up, 090 right, 180 down, 270 left; dashes in NAV | 5° | NAV: fly the F-PLN | fly the heading (no value turned: the current track) |
| ALT | target depth, m (negative under water) | 10 m on 100, 100 m on 1000 | go to the depth (in NAV: the F-PLN's path) | go to the depth (leaves NAV for HDG) |
| V/S | target climb (+) or dive (−), km/h | ±1 | level off (V/S 0) | fly the V/S (no value turned: the current one) |

With V/S toward the ALT window, ALT is armed and caught there. NAV follows a path that keeps clear of the rock, so a selected
depth or V/S leaves NAV for HDG on the current track.

| Button | Press | Lamp |
|---|---|---|
| AP1 | autopilot on / off (no knob touched since AP OFF: keeps the current depth and course) | engaged |
| AP2 | the nav terminal holds position | holding |
| A/THR | the reactor's automatic control on / off | managed or automatic |
| LOC | sonar active / passive | active |
| EXPED | escape: top speed, hostiles warn only | on |
| APPR | dock / undock | flashes: a port in reach; lit: docked |

**Modes on the nav terminal** (top of its display, Airbus FMA style): speed (SPD SEL / SPD MAN), vertical (ALT, OP CLB, OP DES,
V/S, PATH, EXPED), lateral (HDG, NAV, HOLD, APPR, TCAS) and AP1 / AP2, green; armed modes cyan below (NAV while the path is
planned or the AP is off, ALT, APPR on a leg that ends at a port); grey while the AP is off.

**F-PLN path on the nav terminal:** solid green while NAV flies it. While it does not (AP off, HDG or TCAS), the path NAV would
fly from where the sub is to the TO waypoint is dashed, as on an Airbus ND: green, or grey with the setting **Dashed path grey**.
It is planned again after the sub moves 10 m (at most every 4 s), and not while docked to a station.

The TCAS warns (TA) at 40 m and climbs or dives away (RA) at 20 m, measured hull to hull.

## Settings

**Settings › Mod Settings › Sub Avionics**:

| Setting | Default | |
|---|---|---|
| Remote range (m) | 100 (100–1000) | how far from the MCDU a Pilot Remote keeps its link; the server's value, changed by players allowed to manage its settings |
| Dashed path grey | off | the nav terminal's dashed F-PLN path in grey instead of green (your game only) |
| APU sounds: no whine | on | low APU sounds without the turbine's whine; off = the turbine sounds, whine filtered out (your game only) |
| Panels with companion | off | shows the on-screen panels while the companion is connected too (to debug) |
| Port | 52200 | the companion's Game API port |
| Reconnect attempts | 5 (0–20) | tries after the first one at round start; a connection lost mid-round starts the count again |
| Retry every (s) | 30 (10–300) | time between tries |
| Reconnect now | | tries again at once (unticks itself); console: `mcdu_reconnect` |

The last four are for the companion only. When the tries run out, the MCDU shows **off · Reconnect now in settings**.

## With the companion (Linux, WINCTRL MCDU / FCU)

1. Companion: **Settings › Game API › Enable** (tick **FCU** for Barotrauma to use a real FCU).
2. Load a game, then allow it on the MCDU (R6 ALLOW) or in the companion. Both show the same 4-digit code as the game.

The real MCDU then shows the pages above, and the on-screen panels stay hidden. Key 18 (the companion's switch key) cycles
MSFS, the game and the desktop pages. To pair again, delete
`~/.local/share/Daedalic Entertainment GmbH/Barotrauma/ModData/McduCompanion/config.json`.

## Build

Build it into the game's `LocalMods` folder (needs the .NET SDK 8 or later; set `BAROTRAUMA_DIR` if the game isn't found):

```sh
game-mods/barotrauma/build.sh
```

Then **Mods**, enable **Sub Avionics** and confirm (asked again after each update). The mod was called MCDU Companion up to
0.2.13; subs saved with it still load (the old name is kept as an alternative name), and so do their wires (the mod's devices
match saved wires by connection name).

**Steam Workshop:** publish from the game (**Mods › Publish › Sub Avionics**). The game writes the item's id into the installed
`filelist.xml`; `build.sh` keeps it, so after the next build the same place offers to update that item. The Workshop page's
text is in `WORKSHOP.txt`.

## Sprites

`tools/sprites/gen_game_sprites.py` renders the devices from `sprites3.py` with headless Firefox (each drawn on black and on
white, the alpha from the difference). `tools/sprites/sheet.py` puts them on `Content/Items/links.png` (and the ECAM and its speaker on `ecam.png`).
The APU's sheet (`Content/Items/apu.png`: the body, its broken look, the fan, its blur, the guard, 8 frames of the flap) comes from
`tools/sprites/apu/make_sheet.sh` (the parts chosen in the sprite builder, same Firefox method).

The speaker's chimes are made by `tools/sounds/make_ecam_sounds.py` (a synthesized 1 kHz chime, no recording), then `oggenc`.
The APU's sounds are synthesized too: `tools/sounds/make_apu_sounds.py` (worn turbine, hard start, spool-down) and
`tools/sounds/make_apu_low.py` (the ones without whine: everything under 1 kHz), then `oggenc -q 4`. The turbine sounds
in the mod have their whine filtered out: `tools/sounds/tune_apu_sounds.py SND1-141o0g0c160m <wav dir> Content/Sounds`
(the tuner's code: 40 dB notch at 3.5 kHz, overtones -16 dB, treble -12 dB, high cut 4.2 kHz, +2 dB).
