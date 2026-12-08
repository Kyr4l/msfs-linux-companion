# The WINCTRL 32 FCU

> **Not tried on a unit yet.** Everything here follows the protocol notes of two community projects that drive the panel on
> Linux and macOS (schenlap/winwing_fcu, rswilem/winctrl-xplane-plugin). Expect fixes once the panel is plugged in.

Plug the unit in; it is found by itself, with or without the EFIS panels plugged into it (the EFIS panels' own controls are not
used yet). It needs the same udev rule as the other WINCTRL devices ([Troubleshooting](TROUBLESHOOTING.md)).

The **EFIS** page has one tab per panel: **MCDU** and **FCU**. A panel that is not plugged in has its tab greyed. The FCU tab
shows a picture of the unit with what its displays and lamps show now; it works like the unit: click a button, turn a knob with
the mouse wheel, click a knob to push it, right-click it to pull it.

Settings are edited in place: the panels show a change at once, changed settings are framed, and **Save** keeps them all
(**Revert** puts the saved ones back). Leaving the page with changes not saved puts the saved settings back on the panels until
you come back.

## In flight

While MSFS runs the FCU belongs to the aircraft:

| Aircraft | Controls | Displays and lamps |
|---|---|---|
| FlyByWire A32NX | the A32NX's own FCU events (`A32NX.FCU_*`) | its FCU variables (`A32NX_FCU_AFS_DISPLAY_*`, `A32NX_FCU_*_LIGHT_ON`): dashes, managed dots, Mach, TRK/FPA |
| iniBuilds Airbuses of MSFS 2024 (A320neo v2, A321, A330, Beluga) | the aircraft's own L: variables (`data/microsoft_a320neo_catalog.json`) | the standard autopilot variables (not checked) |
| Any other aircraft | the standard autopilot events (SPD, HDG, ALT, V/S, AP, A/THR, LOC, APPR) | the standard autopilot variables |

**Flight** lists every control with its action in the loaded aircraft; untick one to turn it off. **Show sim data** off leaves the displays dark in flight.

## On the desktop

When MSFS is not running, or after the switch button gave the FCU to the desktop:

| | Choices |
|---|---|
| SPD, HDG, ALT, V/S displays | CPU load, CPU temperature, GPU load, GPU temperature, memory, clock, timer, none |
| Knobs | Timer (turn: minutes, push: start or stop, pull: reset), Scroll MCDU (the MCDU's up and down keys), none |
| AP1, AP2, A/THR, LOC, EXPED, APPR, SPD/MACH, HDG-TRK, METRIC ALT | Mute mic, Deafen (the voice app of the MCDU's Comms page), Timer, Play/Pause, Next track, Previous track, none |

A button's lamp shows its state: the microphone muted, the voice app deafened, the timer running (blinking once done).
Defaults: SPD shows the CPU load, HDG the GPU temperature, ALT the clock; the HDG knob scrolls the MCDU, the ALT knob sets the
timer; AP1 mutes the microphone, AP2 deafens, A/THR starts the timer. The PC's sensors are read only while a display shows them.

## Mode switch

A button that gives the FCU to the desktop while MSFS runs, and back (SPD/MACH by default). **Trigger: Hold**: hold it about a
second; a short press still does what the button does. **Trigger: Press**: it does nothing else.

## Brightness

**Sync with MCDU** (default): the MCDU's key light sets the FCU's backlight, its screen the displays and its lamps the button
lamps, each with an offset (-50 to +50 %) in case the two units do not look the same at the same level. A level the MCDU
has at 0 (asleep) stays 0. **Current** shows the levels sent. Without an MCDU, or with Sync with MCDU off, the **Manual** levels are used.

## What is sent to the unit

Only frames the program already sends to WINCTRL devices, checked before they are written (`haptics/WinwingHid.hpp`): lights
are SET_LEDX to the FCU's controller, the displays are the live report 0xF0 (functions 258 and 259). The one other report is
the start report the community drivers and SimAppPro send when the panel is opened (`F0 02` and zeros).
