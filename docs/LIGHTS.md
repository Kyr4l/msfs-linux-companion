# Lights: device files

The **Lights** page shows the colours stored in a device, drawn on a picture of it, and lets you change them: click a key or
an LED, pick its colour and brightness (slider or typed number), and **Save** writes every change at once. A changed LED gets a
yellow dot until it is saved; **Discard** drops the changes.

On a device with `live_colors` (the Combat Throttle) the device shows the colours as you edit them ("Live on device"): nothing is
stored until **Save**. Discard, or leaving the page, gives the device its own colours back at once. Picking another state than the
one the device normally shows (Start-up, Game) shows that state's colours live while it is picked. The throttle reads its stored
colours only when it starts, so after a save the saved colours are kept live until it restarts or is plugged in again.

**Restart** restarts the device as SimAppPro does (`DEVICE_RESTART` 0x04 to the whole device, no data): it disconnects for a
few seconds and comes back with its stored lights, live changes gone. Before it, every controller of the device is asked for
its reset flag (word 0xB4, which SimAppPro sets to 1 before a restart for a factory reset): unless all read `ff ff ff ff`, nothing
is sent. After a restart the page waits for the device to start up and reads it again by itself.

**Live** levels change the device right away and are not saved: the device forgets them when unplugged (the throttle's
**Overall brightness** dims all its LEDs).

**Dynamic** (devices with lit keys: the Combat Throttle's B1 to B8) lists each key with the active profile's binding on it, and gives
it a light that follows the simulator: pick a preset (On / off, Airbus push button FAULT / ON, AVAIL / ON, FAULT / AVAIL / ON,
FAULT / OFF, Boeing CAUTION / ON), then each state's variable, colour (Airbus and Boeing cockpit colours, or any colour) and
brightness. A variable is an `L:` name, calculator code (`(A:GENERAL ENG COMBUSTION:1, Bool)`, `(L:INI_AUTOBRAKE_LEVEL) 3 ==`),
or `B:NAME`, the position of a cockpit control (input event) such as `B:ELECTRICAL_SWITCH_BATTERY_MASTER`, for a switch whose position no
variable shows; a state is on while its value is not 0 (with *invert*, while it is 0). Up to 16 states. States are checked from
the top; the last one (ON) reads the variable the binding sets unless another is given; when none is true, **Otherwise**: off, the
saved colour, or a colour. A key whose binding has *Hold to trigger* flashes while it is held. The light is kept with the binding, in the profile. While the
simulator runs (with MobiFlight) and the switch **Dynamic lights** is on, the device is put in its live mode: the keys follow their
states, every other LED keeps its saved colour. When the simulator stops, the device gets its own colours back. A state's colour
swatch shows it on the device for a moment (while the lights do not run). While they run, the Colours tab edits and saves but
shows no live preview.

The Saitek X52 is listed while it is connected, with the same conditions; its patterns play on the i LED (see X52.md).

A device with a brightness only (the Fighter Stick's backlight) has its own **Dynamic** tab: conditions checked from the top,
each with a variable, a pattern (Steady, Breathing, Strobe single or double, Beacon, Fast flash, and the Airbus alerts' rhythms:
Stall, "STALL STALL" then the cricket every 2.75 s, and Master warning, the continuous repetitive chime at 4 strikes a second) and
a brightness; when none is true, **Otherwise**
(off or steady). **Follow panel lights**: while the panel lights are on (`(A:LIGHT PANEL, Bool)`), every brightness but an alert's
(Fast flash) follows their power (`(A:LIGHT PANEL POWER SETTING:1, Percent)`: the switch and the dimmer together, the same in every
aircraft), never below **Lowest**; with them off (by day) the brightness stays as set. **Strobe rate**: 40 to 100 flashes a minute (default 45),
the range of real anticollision lights (14 CFR 25.1401(c)); Airbus double-flashes, most others single-flash. The defaults: stall warning in the stall rhythm, overspeed in the
master warning rhythm, strobes single-flash, landing lights steady, otherwise off. **Applies to** keeps them for every profile, or for the active profile only. The
patterns are drawn live with the light command (nothing is saved to the stick; its own breathing light, when on, can hide them),
and the stick's saved level comes back when the simulator stops.

**Profiles** keep all the states' colours of a device under a name, on this PC (`light-profiles.json` in the settings folder).
**Apply** loads a profile into the page as changes; **Save** then writes it to the device. The row's menu (⋯) renames or deletes a
profile.

Each device is described by one file, `data/<name>_lights.json`. Adding or correcting a device means sharing that one file.
A file in `~/.config/msfs-linux-companion/` (Flatpak: `~/.var/app/io.github.Kyr4l.MsfsLinuxCompanion/config/msfs-linux-companion/`)
or in a plugin's `data/` folder replaces the shipped one for the same USB id.

## The file

```json
{
 "name": "URSA MINOR Combat Throttle",
 "usb": "4098:b970",
 "driver": "winwing",
 "winwing": {"device": "0x40", "family": "0xb9"},
 "aspect": 1.5,
 "save_colors": true,
 "states": [{"name": "Start-up", "offset": "0x210"}, {"name": "Normal", "offset": "0x240"}],
 "leds": [{"id": 1, "name": "B labels", "guess": true}],
 "parts": [{"text": "B1", "shape": "key", "rect": [0.03, 0.30, 0.12, 0.14], "text_led": 1, "bar_led": 3}]
}
```

| Key | Meaning |
|---|---|
| `name` | shown on the page |
| `usb` | vendor and product id, hexadecimal |
| `driver` | how the colours are read: `winwing` (more later) |
| `winwing` | the controller that stores the colours (`device`, `family`), as `--probe-winwing` lists them |
| `aspect` | width / height of the picture |
| `save_colors` | the page may save the stored colours (Winwing only; see below) |
| `keys` | buttons with a light of their own: `{"name": "B1", "button": 1, "led": 10}` (the button's number on the device from 1, and the LED it lights); dynamic lights follow their bindings |
| `live_colors` | the device can show colours live: `{"normal_state": 1}`, the state it shows when nothing is edited |
| `states` | the lighting states and where each one is stored: 4 bytes per LED (red, green, blue, brightness), in LED order |
| `leds` | the LEDs in stored order; `guess: true` while nobody has confirmed which part an LED lights |
| `parts` | what is drawn: `rect` is `[x, y, width, height]` from 0 to 1; `text_led` colours its text, `bar_led` its bar; a label can be `vertical` (reads upwards) or `small` |
| `settings` | values the device stores, shown read only: `name`, `kind`, the controller (`device`, `family`), the 4-byte word (`offset`) and its `byte` (0 to 3). Kinds: `percent` (0..255), `on_off` (0 = off), `off_on` (0 = on), `key_axis` (1 key, 2 axis, 3 both). `save: true` lets the page save a light setting to the device (see below) |
| `levels` | lights whose brightness the page sets live: `name`, the controller, the light's `index`, and the `setting` it starts from. Live means the light command only (Winwing `0x49`): the device forgets it when unplugged, nothing is saved |

`states`, `leds` and `parts` are optional for a device that only has settings or levels.

Shapes: `key` (a button with its lit bar above the text), `label`, `diamond` (a framed label turned 45°; `tag` is the same),
`knob`, `lever`, `toggle`, `rocker`, `button` (a red push button), `wheel` (a thumbwheel). The picture's sizes are made for a width
of 400: text is 11 high (keys 13, small labels 9).

## Finding where a device stores its colours (Winwing)

Reading is safe: the settings of a Winwing controller are read 4 bytes at a time with opcode `0x05`. Dump them, change one
colour in SimAppPro (on Windows), dump again, and compare: the bytes that changed are that LED. Never send other opcodes to
find out: a wrong write can change the device's stored settings.

## Saving to a device (Winwing)

A setting marked `save: true` is edited in place and saved with the page's **Save**, together with the colours. Saving writes one 4-byte word
of the controller's stored settings with opcode `0x06`, as SimAppPro does (`[02 dev fam 00 00 08 06 offset x3 data x4]`, acknowledged
with `[06 offset x3]`). Before it, the words around it are read and kept as a backup file in
`~/.local/state/msfs-linux-companion/winwing-backups/` (the newest 20); after it, they are read again and only the changed byte may
differ, otherwise the original word is written back. Key / axis modes cannot be saved yet. Checked on the URSA MINOR Fighter Stick R
(2026-11-28): backlight and breathing light saved and kept after unplugging.

Colours (`save_colors`) are saved the same way, one word per changed LED (red, green, blue, brightness). With `save_check`
(`{"end": "0x300", "counters": ["0xC0"]}`) the controller's whole stored area, from 0 to `end`, is read and kept as a backup first,
every word must be acknowledged, and the whole area is read again: only the edited words may differ (`counters` are words the
device changes by itself, such as the plug-in counter). Otherwise every word written is put back and the area read once more.
Without `save_check`, the words from 0x40 before the first to 0x40 after the last are checked. A progress bar shows while it
runs (a few seconds); the window keeps working. Checked on the Combat Throttle (2026-11-28):
B1's bar in the start-up and normal states, written and put back.

## What the companion may send (whitelist)

Every frame to a Winwing device is checked against a whitelist before it is written: REQUEST_DEVICE_HW 0x01, READ_CFG_DATA 0x05,
WRITE_CFG_DATA 0x06, SET_LEDX 0x49, and DEVICE_RESTART 0x04 only to the whole device. Everything else is refused, in particular
the firmware update group and boot mode (0x20 to 0x25, ENTER_UPDATA_MODE 0x40), REQUEST_DEVICE_MODE 0x18, calibration and axis
data (0x41 to 0x48) and the parameters (0x55 to 0x57), with one exception: reading and writing the light mode (parameter 0x0A,
values 0 to 3; SimAppPro's live mode is 3), never saving it (0x57), so a restart always brings the stored mode back. The live
colour report (0xF0) may carry only functions 258 (set colours) and 259 (apply), to the controller named in it. Stored words have a whitelist too: only the words the light files name
(settings marked `save`, the colours of a `save_colors` device) can be written, and the reset flag 0xB4 never.

## Devices

| Device | Status |
|---|---|
| URSA MINOR Combat Throttle Metal.EX (4098:b970) | 3 states of 12 LEDs at 0x210 (start-up: the first seconds after plug-in) / 0x240 (normal) / 0x270 (game) of controller 0x40/0xb9; colours can be saved. The LEDs, from SimAppPro2's definition of this throttle: key backlight, panel labels, B8 to B1, mode selected, mode others. Live: overall brightness (light 3 of the base). Settings: three inputs set to key, axis or both (which controls they are is not known yet) |
| URSA MINOR Fighter Flight Stick R (4098:bc2a) | from SimAppPro2's definition: backlight on the J5 base (controller 0x20/0xbb), light 0, stored in byte 0 of word 0xEC (0..255); breathing light in byte 0 of word 0xF8 (0 = on). The page reads both and sets the backlight live |
| WINCTRL MCDU | 3 brightness levels and 9 lamps, set live by the companion (see MCDU.md) |
| Saitek X52 / X52 Pro | All models: LEDs on/off (brightness on the Pro); condition patterns play on the i and hat LEDs (see X52.md). X52 Pro: colour per button (not tested) |
