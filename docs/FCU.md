# The WINCTRL 32 FCU

> **Not tried on a unit yet.** Everything here follows the protocol notes of two community projects that drive the panel on
> Linux and macOS (schenlap/winwing_fcu, rswilem/winctrl-xplane-plugin). Expect fixes once the panel is plugged in.

Plug the unit in; it is found by itself, with or without the EFIS panels plugged into it (the EFIS panels' own controls are not
used yet). It needs the same udev rule as the other WINCTRL devices ([Troubleshooting](TROUBLESHOOTING.md)).

The **EFIS** page has one tab per panel: **MCDU** and **FCU**. A panel that is not plugged in has its tab greyed. The FCU tab
shows a picture of the unit with what its displays and lamps show now; it works like the unit, with the mouse as in MSFS: click a
button; turn a knob with the wheel, or hold the left button on it and move the mouse; right-click a knob to push it, click the wheel on it
to pull it.

Settings are edited in place: the panels show a change at once, changed settings are framed, and **Save** keeps them all
(**Revert** puts the saved ones back). Leaving the page with changes not saved puts the saved settings back on the panels until
you come back.

## In flight

While MSFS runs the FCU belongs to the aircraft:

| Aircraft | Controls | Displays and lamps |
|---|---|---|
| FlyByWire A32NX | the A32NX's own FCU events (`A32NX.FCU_*`) | its FCU variables (`A32NX_FCU_AFS_DISPLAY_*`, `A32NX_FCU_*_LIGHT_ON`): dashes, managed dots, Mach, TRK/FPA |
| iniBuilds Airbuses of MSFS 2024 (A320neo v2, A321, A330, Beluga) | the aircraft's own L: variables (`data/microsoft_a320neo_catalog.json`) | the aircraft's own variables (`INI_FCU_*_DASHED`, `INI_FCU_*_DOT`, `INI_ap1_on`, `INI_ATHR_LIGHT` ...), checked in the A320neo v2 |
| Any other aircraft | the standard autopilot events (SPD, HDG, ALT, V/S, AP, A/THR, LOC, APPR) | the standard autopilot variables |

**Flight** lists every control with its action in the loaded aircraft; untick one to turn it off. **Show sim data** off leaves the displays dark in flight.

**Aircraft lighting** (A32NX, on by default): the panel lights up as the aircraft's does, scaled from the levels set under Brightness
(FlyByWire's FCU and flight deck API):

| In the aircraft | On the unit |
|---|---|
| No DC ESS and no AC 1 (cold and dark) | everything dark |
| Glareshield INTEG LT knob | the panel backlight |
| FCU computers running (`A32NX_FCU_HEALTHY`, from DC ESS or DC 2) | the digits; faint until AC 1 has power |
| AC 1, and the glareshield LCD knob | the displays' backlight |
| ANN LT at DIM | the button lamps at 40 % |
| ANN LT at TEST | `888` on every display, every mark and every lamp |

Other aircraft keep the set levels.

## Fixing an aircraft yourself (Mapping)

When a lamp stays dark, a display shows the wrong value or a button does the wrong thing, change it on **EFIS › FCU › Mapping**,
no code needed. The changes belong to the active profile, so they follow it to every aircraft it is for (and Auto switches them
with it); a part the profile does not set keeps the default of the table above.

* Pick a part in the lists (**Displays**, **Lamps**, **Buttons and knobs**) or click it on the picture (on this tab a click
  selects instead of pressing). **From** says *Default*, *Profile* or *Not saved*; the picture frames the parts the profile sets.
* A display or lamp: **Change**, then a **Variable** (`L:NAME` or `(A:NAME, unit)`; **Browse** lists the aircraft's L: variables)
  or **Code** (RPN, for example `(L:AP1) (L:AP2) or`). A lamp is lit when the value is not 0, equal to a number or above it. A
  display shows the value as a whole number. **Value** shows what the sim gives now.
* **Learn** finds the variable: press it, keep your hands off for 3 seconds (what changes by itself is hidden), then switch the
  thing on and off in the sim. The variables that followed are listed; **Use** takes one. It watches up to 300 of the aircraft's
  L: variables (autopilot-looking names first; type part of a name to narrow) and the standard autopilot A: variables.
* A button or knob: **Change** turns it into an ordinary binding of the profile, starting from what it sends now: actions as on
  the Bindings page (**From catalog**, Run), *Repeat while held*, *Hold to trigger*. Learn cannot find what a button sends (the
  sim does not show K: events); the catalog or the Catalog page's *Find by clicking* can.
* **Use default** drops the profile's own one. The page's **Save** keeps everything, with the other settings.

The Bindings page lists these bindings under **WINCTRL FCU**; opening one there brings you here. *Detect* in the Bindings editor
also hears the FCU's buttons while the aircraft has the unit.

## On the desktop

When MSFS is not running, or after the switch button gave the FCU to the desktop:

| | Choices |
|---|---|
| SPD, HDG, ALT, V/S displays | CPU load, CPU temperature, GPU load, GPU temperature, memory, clock, timer, ping, download, upload, progress, none |
| Knobs | Timer (turn: minutes, push: start or stop, pull: reset), Scroll MCDU (the MCDU's up and down keys), none |
| AP1, AP2, A/THR, LOC, EXPED, APPR, SPD/MACH, HDG-TRK, METRIC ALT | Mute mic, Deafen (the **Voice app** set under Deafen, GoofCord by default), Timer, Play/Pause, Next track, Previous track, Audio output, Voice (TX), Progress, none |

A button's lamp shows its state: the microphone muted, the voice app deafened, the timer running (blinking once done).

| Choice | What it does |
|---|---|
| Ping | The latency to **Ping host** (1.1.1.1 by default; `host` or `host:port`, port 443 by default) in ms, every 2 s: a TCP connection is timed, so no root is needed. A refused connection counts as an answer, so a router with no open port works too. Dashes when nothing answers. |
| Download, Upload | All network interfaces together, in KB/s; in MB/s when the number does not fit the display. |
| Progress (display) | The percentage of the first task of the MCDU's PROG page: a Steam download, a file copy, an update. Dashes while it has no percentage yet, blank with no task. |
| Progress (button) | The lamp is lit while a task runs and flashes once one has ended, until the button is pressed. |
| Audio output | Switches the default sound output between **Lamp on** and **Lamp off** (e.g. headset and speakers); what plays on the old output moves along. The lamp is lit on the first. |
| Voice (TX) | The lamp is lit while the **Microphone** picks up your voice, like a radio's TX light; the button mutes that microphone. Set **Threshold** with **Mic level** on the page: talk, then put the threshold between your voice and the room's noise. Only the level is read (8 kHz, mono, through `parec`), nothing is recorded or kept. KDE shows its microphone icon while a button has it. With Easy Effects, pick its source: the hardware microphone behind it may read silence. |
Defaults: SPD shows the CPU load, HDG the GPU temperature, ALT the clock; the HDG knob scrolls the MCDU, the ALT knob sets the
timer; AP1 mutes the microphone, AP2 deafens, A/THR starts the timer. The PC's sensors are read only while a display shows them.

## Plugins and games

While a plugin's pages or a Game API program have the MCDU, they can have the FCU too: their numbers and lamps on it, every button and
knob click to them. Key 18 (or MCDU MENU) going back to MSFS or the desktop pages gives the FCU back with the MCDU. The League plugin
([plugins/league](../plugins/league)) and the Barotrauma mod ([Sub Avionics](https://github.com/Kyr4l/barotrauma-sub-avionics)) use it; a program needs the
`fcu` scope ([Game API](GAME_API.md#fcu)).

## Mode switch

A button that gives the FCU to the desktop while MSFS runs, and back (SPD/MACH by default). **Trigger: Hold**: hold it about a
second; a short press still does what the button does. **Trigger: Press**: it does nothing else.

## Brightness

**Automatic** (default): the displays, the backlight and the button lamps each follow a curve of the room light, which the
MCDU's light sensors read, the same kind of graph as on the MCDU page: drag the level at Dark, Dim, Lit and Bright, straight
lines between. The FCU's curves are its own, so the displays can stay at full in a dim room while the MCDU dims. The FCU goes
dark while the MCDU sleeps. **Current** shows the levels sent. Without an MCDU, or with Automatic off, the **Manual** levels
are used. (Before 0.9.40 the FCU followed the MCDU's levels plus an offset; a saved offset becomes the curve that gave the same.)

## What is sent to the unit

Only frames the program already sends to WINCTRL devices, checked before they are written (`haptics/WinwingHid.hpp`): lights
are SET_LEDX to the FCU's controller (the backlight goes to light 0 and to the EXPED key's own backlight, 30, as SimAppPro does), the displays are the live report 0xF0 (functions 258 and 259). The one other report is
the start report the community drivers and SimAppPro send when the panel is opened (`F0 02` and zeros).
