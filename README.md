<div align="center">

<img src="packaging/icons/msfs-linux-companion.svg" width="112" alt="">

# MSFS Linux Companion

**Your HOTAS, MCDU and cockpit lights for Microsoft Flight Simulator 2020 and 2024, from Linux.**

Native Linux. No Wine component: it talks SimConnect over TCP to the sim running under Proton.

[![Release](https://img.shields.io/github/v/release/Kyr4l/msfs-linux-companion?label=release)](https://github.com/Kyr4l/msfs-linux-companion/releases)
[![License: GPL-3.0](https://img.shields.io/badge/license-GPL--3.0-blue)](LICENSE)
![Linux](https://img.shields.io/badge/platform-Linux-informational)
![MSFS 2020 | 2024](https://img.shields.io/badge/MSFS-2020%20%7C%202024-success)

[Install](#install) · [Features](#features) · [Hardware](#hardware) · [Aircraft](#aircraft) · [Documentation](#documentation)

</div>

![Bindings](docs/screenshots/bindings.png)

## Why

The in-game controls menu binds sim events, but most cockpit controls of add-on aircraft (the A32NX FCU, EFIS, autobrake,
the iniBuilds overhead) are `L:` variables, cockpit input events or calculator code. This program binds your buttons, hats and
axes to all of those, and adds what Winwing's SimAppPro does on Windows: vibration, the MCDU and the lights.

## Features

### Bindings
* Buttons, hats and axes to sim events, cockpit controls (`B:`), `L:` variables or RPN code. *Bind a control*: press it, then
  click the control in the cockpit.
* Press and release actions, repeat while held, two-position switches, and **hold to trigger** for switches that must not move
  by accident (engine masters, batteries).
* Profiles per aircraft family, switched automatically. Home shows what needs a look, such as buttons your MSFS control profile
  also uses.

### Throttle
* Calibration of levers with gates: leave out the cut-off, idle to the max gate or to the end, named stages (Airbus CL,
  FLX/MCT, TOGA).
* Recipes per aircraft, and a cut-off zone that runs reverse thrust (Airbus, Boeing, ES-30).

### Lights
* Edit and save the stored colours of Winwing devices, live on the device while you edit.
* **Dynamic lights**: the throttle's B keys follow the aircraft (APU AVAIL, engine running, autobrake level, ECAM page ...),
  in cockpit colours. The stick's backlight follows the panel lights and flashes for stall and overspeed.

### WINCTRL MCDU
* Mirrors the aircraft's MCDU (A32NX, A380X, iniBuilds Airbuses) or the CJ4's FMC; the characters are learned on your own PC.
* For aircraft without one (C172, Corvalis TT, Vision Jet ...): Airbus-style pages for radios, autopilot, transponder, QNH,
  flight plan, fuel and engine, and the G1000 or G3000 controls.
* On the desktop: time, PC load, media, shortcuts, web searches, weather, a small bash terminal and Discord mute / deafen.
* Other games, through a local [Game API](docs/GAME_API.md) for mods: the Barotrauma mod [Sub Avionics](https://github.com/Kyr4l/barotrauma-sub-avionics)
  shows crew health, the sub, sonar and missions, and its keys give orders and set the autopilot.
* League of Legends, through a plugin (`plugins/league`): your live game's players (rank, mastery, recent games), your history,
  LP, mastery, a watch list and server status, from Riot's web API with your own key.
* Git, through a plugin (`plugins/git`): your repositories, what is left to commit, push and pull, staging and committing from the
  unit, transfers step by step, and failed GitHub Actions runs.

### WINCTRL FCU (not tried on a unit yet)
* In flight: the A32NX's FCU, the iniBuilds Airbuses' and any other aircraft's autopilot, displays and lamps included.
* An aircraft it does not read right is fixed in the app: per profile, a lamp or display reads another variable (Learn finds
  it), a button or knob becomes an ordinary binding.
* On the desktop: PC load and temperatures, ping, network speed, a task's progress, a clock and a timer on the displays; mic mute,
  deafen, a voice (TX) lamp, headset / speakers and media on the buttons.
* Its brightness follows the room light (the MCDU's sensors) on curves of its own. See [docs/FCU.md](docs/FCU.md).

### Saitek X52 and X52 Pro
* MFD pages controlled with the mini stick: autopilot, flight plan, radios, transponder, baro, fuel and lights in flight; CPU,
  memory and volume on the desktop.
* Local time and UTC clocks, LED brightness, and warning patterns on the i LED. Per-button LED colours on the X52 Pro.
  See [docs/X52.md](docs/X52.md).

### And also
* **Vibration** for Winwing URSA MINOR devices, from flight data, helicopter rotors included.
* **Cockpit catalogs** to pick controls from, and **guides**: step-by-step procedures, with the steps the sim confirms ticked.
* **Desktop controls**: joysticks as mouse and keyboard while the sim is not running; tray icon; start at login.
* **Gamepad**: the HOTAS as a virtual Xbox Series X|S pad for games that only know gamepads, a profile per game.
* **Discord status** (off by default, Settings): while MSFS runs, the aircraft, the flight phase, altitude, speed, landing rate
  and flight time or time left, with a free photo of the aircraft type. Works with Discord, GoofCord or Vesktop on the same PC.
* **Plugins** for new aircraft, tabs and commands. **Themes**, flight-deck ones included, and three densities (Comfortable,
  Compact, Dense).
* The MCDU and the FCU are set up on one **EFIS** page; each settings page keeps its changes until you press **Save**.
* Wayland or X11, or `--headless`. About 0.2 % of one core next to a running sim.

| | |
|---|---|
| ![Throttle with Airbus stages](docs/screenshots/lever-editor.png) | ![Catalog](docs/screenshots/catalog.png) |
| **Throttle**: idle to end with CL, FLX/MCT and TOGA stages | **Catalog**: the A32NX cockpit by panel |
| ![Guide](docs/screenshots/guide.png) | ![Vibration](docs/screenshots/vibration.png) |
| **Guides**: a step of the A32NX start-up, with the control lit | **Vibration**: rules that drive the Winwing motors |
| ![MCDU](docs/screenshots/mcdu.png) | ![Profiles](docs/screenshots/profiles.png) |
| **EFIS**: the MCDU's PC status page in the Airbus layout, and its settings | **Profiles**: one per aircraft family, switched automatically |

## Hardware

| Device | Bindings | Vibration | Lights | Other |
|---|:-:|:-:|:-:|---|
| Any joystick, throttle or panel Linux sees | ✓ | | | |
| WINCTRL URSA MINOR Combat Throttle | ✓ | ✓ | ✓ colours, dynamic B keys | lever gates |
| WINCTRL URSA MINOR Fighter Stick R | ✓ | ✓ | ✓ backlight, dynamic | |
| WINCTRL MCDU | | | ✓ brightness | screen and keys |
| WINCTRL 32 FCU (not tried yet) | | | ✓ brightness, lamps | displays, knobs and buttons |

What was checked on the real devices, and what was not: [docs/TESTED.md](docs/TESTED.md).

## Aircraft

A catalog lists an aircraft's cockpit controls by panel; a guide walks through its procedures. Any other aircraft gets an
automatic catalog built from what the sim reports.

| Aircraft | Sim | Catalog | Guide |
|---|---|:-:|:-:|
| FlyByWire A32NX, A380X | 2020 / 2024 | ✓ | ✓ |
| iniBuilds A320neo V2 | 2024 | ✓ | |
| Airbus A400M | 2024 | ✓ | ✓ |
| Cessna Citation CJ4 (Working Title) | 2020 / 2024 | ✓ | ✓ |
| F/A-18E Super Hornet | 2020 | ✓ | ✓ |
| Cirrus Vision Jet SF50, Cessna Corvalis TT | 2024 | ✓ | ✓ |
| Spirit of St. Louis | 2020 | ✓ | ✓ |
| Cabri G2, Airbus H125, Bell UH-1H, Erickson S-64F Air-Crane | 2024 | ✓ | ✓ |

Many catalog entries and guide steps have not been tried in the aircraft yet; [docs/TESTED.md](docs/TESTED.md) says which.

## Install

Download the AppImage or the Flatpak from [Releases](https://github.com/Kyr4l/msfs-linux-companion/releases).

```sh
chmod +x msfs-linux-companion-*-x86_64.AppImage
./msfs-linux-companion-*-x86_64.AppImage
```

```sh
flatpak install --user msfs-linux-companion-*-x86_64.flatpak
flatpak run io.github.Kyr4l.MsfsLinuxCompanion
```

On the sim side there is usually nothing to do: the program finds the port SimConnect listens on under Proton. For `H:`
events and `L:` variables, install the [MobiFlight WASM module](https://github.com/MobiFlight/MobiFlight-WASM-Module/releases)
in the `Community` folder.

<details>
<summary><b>Flatpak notes</b></summary>

The Flatpak keeps its settings in `~/.var/app/io.github.Kyr4l.MsfsLinuxCompanion/config/msfs-linux-companion`. To bring over
the AppImage's, with the program closed: `cp -a ~/.config/msfs-linux-companion ~/.var/app/io.github.Kyr4l.MsfsLinuxCompanion/config/`.

It reads Steam libraries under `~/.local/share/Steam`, `/mnt`, `/media` and `/run/media`; for one elsewhere:
`flatpak override --user --filesystem=/path/to/SteamLibrary:ro io.github.Kyr4l.MsfsLinuxCompanion`.

</details>

<details>
<summary><b>Build from source</b></summary>

GCC 12+, CMake 3.20+, GLFW 3.4+:

```sh
git clone --recursive https://github.com/Kyr4l/msfs-linux-companion.git
cd msfs-linux-companion
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
ninja -C build
./build/msfs-linux-companion
```

`packaging/build-flatpak.sh` and `packaging/build-appimage.sh` build the packages.

</details>

Details, command-line options and upgrading: [docs/INSTALL.md](docs/INSTALL.md).

## Quick start

1. Start MSFS and the program.
2. **Bindings**: *Add binding*, *Detect*, press the button, add actions by hand or *From catalog*, *Save*. *Test* fires them.
3. Leave the same buttons and axes unassigned in the MSFS controls menu, otherwise both fire.

## Documentation

| | |
|---|---|
| [Install and set up](docs/INSTALL.md) | build, AppImage, SimConnect port, MobiFlight, options, upgrading |
| [Using the program](docs/USAGE.md) | bindings, axes, profiles, finding a control by clicking it, guides, tips |
| [Throttle calibration](docs/THROTTLE.md) | gates, ranges, stages, recipes, reverse thrust |
| [Lights](docs/LIGHTS.md) | colours, dynamic lights, and how to describe a device's lights in one shareable file |
| [Desktop controls and MCDU](docs/MCDU.md) | joystick to mouse and keyboard, the HOTAS as a gamepad, tray, start at login, the WINCTRL MCDU |
| [FCU](docs/FCU.md) | the WINCTRL 32 FCU in flight and on the desktop |
| [X52](docs/X52.md) | Saitek X52 MFD pages, clocks and LEDs |
| [Vibration](docs/VIBRATION.md) | how the Winwing motors are driven, supported devices |
| [Troubleshooting](docs/TROUBLESHOOTING.md) | device permissions (udev), session logs when the sim crashes |
| [What was tested](docs/TESTED.md) | what was checked on real hardware and aircraft, and what was not |
| [Performance](docs/PERFORMANCE.md) | what the program costs next to the sim |
| [Plugins](docs/PLUGINS.md) · [Guide files](docs/GUIDES.md) | writing plugins and guides |
| [Development](docs/DEVELOPMENT.md) | mock simulator, catalog tools, tests |

## How it was made

Written with AI assistance (Claude), directed and reviewed by the maintainer. Every hardware path was run on the real devices
it targets.

## License

Copyright (C) 2026 Kyr4l. **GPL-3.0-only** (see [LICENSE](LICENSE)); third-party components and data sources are listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Releases up to 0.5.0 were published under the MIT licence and stay MIT for
whoever received them.
