<div align="center">

<img src="packaging/icons/msfs-linux-companion.svg" width="112" alt="">

# MSFS Linux Companion

**Your HOTAS, MCDU, FCU and cockpit lights for Microsoft Flight Simulator 2020 and 2024, from Linux.**

Native Linux. No Wine component: it talks SimConnect over TCP to the sim running under Proton.

[![Release](https://img.shields.io/github/v/release/Kyr4l/msfs-linux-companion?label=release)](https://github.com/Kyr4l/msfs-linux-companion/releases)
[![License: GPL-3.0](https://img.shields.io/badge/license-GPL--3.0-blue)](LICENSE)
![Linux](https://img.shields.io/badge/platform-Linux-informational)
![MSFS 2020 | 2024](https://img.shields.io/badge/MSFS-2020%20%7C%202024-success)

[Install](#install) · [Features](#features) · [Hardware](#hardware) · [Aircraft](#aircraft) · [Documentation](#documentation)

</div>

![Bindings](docs/screenshots/bindings.png)

## Why

The sim's controls menu binds sim events, but most cockpit controls of add-on aircraft (the A32NX FCU, EFIS, autobrake, the
iniBuilds overhead) are `L:` variables, cockpit input events or calculator code. This program binds your buttons, hats and axes to
all of those. It also does what SimAppPro does on Windows: vibration, the lights, the MCDU and the FCU.

## Features

### Bindings
* Buttons, hats and axes to sim events, cockpit controls (`B:`), `L:` variables or RPN code.
* **Bind a control**: press it, then click the control in the cockpit.
* Press and release actions, repeat while held, two-position switches, and **hold to trigger** for switches that must not move by
  accident (engine masters, batteries).
* A profile per aircraft family, switched automatically.

### Throttle
* Levers with gates: cut-off left out, idle to the max gate or to the end, named stages (Airbus CL, FLX/MCT, TOGA).
* Recipes per aircraft, and a cut-off zone that runs reverse thrust (Airbus, Boeing, ES-30).

### WINCTRL MCDU
* **Airliners**: mirrors the aircraft's own MCDU (A32NX, A380X, iniBuilds Airbuses) or FMC (CJ4).
* **Aircraft without one** (C172, Corvalis TT, Vision Jet ...): Airbus-style pages for radios, autopilot, transponder, QNH, flight
  plan, fuel and engine, and the G1000 or G3000 controls.
* **On the desktop**: time, PC load, media, shortcuts, web searches, weather, a bash terminal, Discord mute and deafen.

### WINCTRL FCU
* **In flight**: displays, lamps, knobs and buttons follow the A32NX, the iniBuilds Airbuses and any other aircraft's autopilot.
* **Your own mapping** per profile: a button or knob is an ordinary binding, a lamp or display can read another variable.
* **On the desktop**: PC load and temperatures, ping, network speed, a task's progress, clock and timer; mic mute, deafen, audio
  output and media on the buttons.
* Brightness follows the room light, on its own curves, and the aircraft's lighting knobs.

### Lights and vibration
* **Colours** of Winwing devices, edited live and saved on the device.
* **Dynamic lights**: the throttle's B keys follow the aircraft (APU AVAIL, engine running, autobrake level, ECAM page ...). The
  stick's backlight follows the panel lights and flashes for stall and overspeed.
* **Vibration** from flight data: touchdown, stall, gear, flaps, reverse thrust, helicopter rotors ...

### Saitek X52 and X52 Pro
* MFD pages driven with the mini stick: autopilot, flight plan, radios, transponder, baro, fuel and lights in flight; CPU, memory
  and volume on the desktop.
* Local and UTC clocks, LED brightness, warning patterns on the i LED. Colours per button on the X52 Pro.

### Plugins and other games
* **[Git](plugins/git)**: your repositories on the MCDU. Stage, commit, push and pull from the unit, and see failed GitHub runs.
* **[League of Legends](plugins/league)**: the live game's players, your match history, LP and mastery on the MCDU and the FCU.
* **[Barotrauma](https://github.com/Kyr4l/barotrauma-sub-avionics)**: the Sub Avionics mod shows the submarine on the MCDU and the
  FCU, and takes orders from their keys.
* Write your own: [plugins](docs/PLUGINS.md) in C++, or mods for other games through the local [Game API](docs/GAME_API.md).

### And also
* **Cockpit catalogs** to pick controls from, and **guides**: step-by-step procedures that tick themselves as you do them.
* **Desktop controls**: the HOTAS as mouse and keyboard while the sim is not running.
* **Gamepad**: the HOTAS as a virtual Xbox Series X|S pad, with a profile per game.
* **Discord status** (off by default): aircraft, flight phase, altitude, speed, landing rate and flight time.
* **Themes**, flight-deck ones included, and three densities.
* Tray icon, start at login, Wayland, X11 or `--headless`. About 0.2 % of one core next to a running sim.

| | |
|---|---|
| ![MCDU](docs/screenshots/mcdu.png) | ![FCU](docs/screenshots/fcu.png) |
| **MCDU**: the menu with two plugins, and the desktop page settings | **FCU**: the unit's displays and lamps, and what each control does |
| ![Throttle with Airbus stages](docs/screenshots/lever-editor.png) | ![Catalog](docs/screenshots/catalog.png) |
| **Throttle**: idle to end with CL, FLX/MCT and TOGA stages | **Catalog**: the A320neo cockpit by panel |
| ![Guide](docs/screenshots/guide.png) | ![Vibration](docs/screenshots/vibration.png) |
| **Guides**: a step of the A32NX start-up, with the control lit | **Vibration**: rules that drive the Winwing motors |

## Hardware

| Device | Bindings | Vibration | Lights | Other |
|---|:-:|:-:|:-:|---|
| Any joystick, throttle or panel Linux sees | ✓ | | | |
| WINCTRL URSA MINOR Combat Throttle | ✓ | ✓ | ✓ colours, dynamic B keys | lever gates |
| WINCTRL URSA MINOR Fighter Stick R | ✓ | ✓ | ✓ backlight, dynamic | |
| WINCTRL MCDU | | | ✓ brightness, lamps | screen and keys |
| WINCTRL 32 FCU | ✓ | | ✓ brightness, lamps | displays, knobs and buttons |
| Saitek X52, X52 Pro | ✓ | | ✓ LEDs, dynamic | MFD, clocks |

## Aircraft

Any aircraft works with bindings, and gets an automatic catalog from what the sim reports. These have their own: a **catalog** lists
the cockpit controls by panel, a **guide** walks through the procedures.

| Aircraft | Sim | Catalog | Guide |
|---|---|:-:|:-:|
| FlyByWire A32NX, A380X | 2020 / 2024 | ✓ | ✓ |
| iniBuilds A320neo V2 | 2024 | ✓ | |
| iniBuilds A400M Atlas | 2024 | ✓ | ✓ |
| Cessna Citation CJ4 (Working Title) | 2020 / 2024 | ✓ | ✓ |
| F/A-18E Super Hornet | 2020 | ✓ | ✓ |
| Cirrus Vision Jet SF50, Cessna Corvalis TT | 2024 | ✓ | ✓ |
| Spirit of St. Louis | 2020 | ✓ | ✓ |
| Cabri G2, Airbus H125, Bell UH-1H, Erickson S-64F Air-Crane | 2024 | ✓ | ✓ |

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

**Plugins**: each release also has the Git and League of Legends plugins as `.so` files. Copy one to `plugins/git/git.so` or
`plugins/league/league.so` in the settings folder (AppImage: `~/.config/msfs-linux-companion`), then **Settings > Plugins > Reload**.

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
| [Performance](docs/PERFORMANCE.md) | what the program costs next to the sim |
| [Plugins](docs/PLUGINS.md) · [Game API](docs/GAME_API.md) · [Guide files](docs/GUIDES.md) | writing plugins, mods for other games, and guides |
| [Git plugin](plugins/git/README.md) · [League plugin](plugins/league/README.md) | their pages, keys and setup |
| [Development](docs/DEVELOPMENT.md) | mock simulator, catalog tools, tests |

## How it was made

Written with AI assistance (Claude), directed and reviewed by the maintainer.

## License

Copyright (C) 2026 Kyr4l. **GPL-3.0-only** (see [LICENSE](LICENSE)); third-party components and data sources are listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Releases up to 0.5.0 were published under the MIT licence and stay MIT for
whoever received them.
