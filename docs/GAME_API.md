# Game API

Game mods can show pages on the WINCTRL MCDU and get its keys through a small local server in the companion. It's not tied to one game.
The Barotrauma mod [Sub Avionics](https://github.com/Kyr4l/barotrauma-sub-avionics) uses it.

Turn it on in **Settings > Connections > Game API**. It's off by default.

## Connection

- TCP to `127.0.0.1`, port **52200** by default (set in Settings). "Network" in Settings listens on every interface instead.
- One JSON object per line (UTF-8, ending with `\n`), in both directions.
- Send something at least every 15 seconds. `{"t":"ping"}` every 3 seconds is enough. A silent program is disconnected.
- At most 4 programs at a time. A message is at most 64 KiB. A program that stops reading what the companion sends is disconnected.

## Pairing

The first time, a program has no token:

```json
{"t":"hello","v":1,"app":"Barotrauma","code":"4721","want":["screen","keys","fcu"]}
```

- `app`: the name shown to the user (printable ASCII, 24 characters at most).
- `code`: optional, 4 digits. Show the same code in the game, so the user can tell it's really that program asking.
- `want`: the scopes it asks for (below).

The companion answers `{"t":"waiting"}` and asks the user, in its window and on the MCDU (L6 DENY, R6 ALLOW). Then:

- `{"t":"paired","v":1,"token":"<32 hex digits>","scopes":["screen","keys"]}`: keep the token and send it from now on.
- `{"t":"denied"}`, then the connection closes. Asking again within 10 seconds is refused straight away.

With a token:

```json
{"t":"hello","v":1,"app":"Barotrauma","token":"<token>"}
```

The answer is `{"t":"ok","v":1,"scopes":[...]}`. A token the companion doesn't know starts a new pairing.

## Scopes

The user picks them per program in Settings, and can change them at any time. The program then receives `{"t":"scopes","scopes":[...]}`.
A program removed in Settings receives `{"t":"revoked"}` and is disconnected.

| Scope    | Allows                                                    |
|----------|-----------------------------------------------------------|
| `screen` | its pages on the MCDU (key 18 and MCDU MENU switch to it) |
| `keys`   | the MCDU keys pressed while its pages are on screen       |
| `fcu`    | values and lamps on the WINCTRL FCU, and its buttons and knobs, while its pages are on screen |
| `status` | a `status` message each time MSFS, another program, a plugin or a unit connects or goes away |

`fcu` and `status` are only given when the program asks for them (`want`), or when the user ticks them in Settings.

## Pages

A page is a template sent once. After that, only the values of its fields are sent when they change.

```json
{"t":"page","id":"crew","rows":[
  {"r":0,"a":"c","t":"CREW"},
  {"r":1,"x":1,"s":true,"f":"name0"},
  {"r":2,"f":"hp0","c":"g"},
  {"r":2,"a":"r","f":"af0"},
  {"r":12,"t":"<SHIP"},
  {"r":12,"a":"r","t":"SONAR>"}
]}
{"t":"set","page":"crew","f":{"name0":"R. HALVORSEN","hp0":" 96%","af0":["BLEEDING","r"]}}
{"t":"show","page":"crew"}
```

A segment (one item of `rows`):

| Key | Meaning                                                                    | Default                     |
|-----|----------------------------------------------------------------------------|-----------------------------|
| `r` | row, 0 to 13 (13 is the scratchpad)                                        | 0                           |
| `x` | column, 0 to 23. With `"a":"r"`, the column the text ends at               | 0, or 23 when right-aligned |
| `a` | `l`, `r` or `c` (centred on the row; `x` is ignored)                       | `l`                         |
| `s` | small font                                                                 | false                       |
| `c` | colour                                                                     | white                       |
| `w` | at most this many characters                                               | up to the edge              |
| `t` | text shown as is, or                                                       |                             |
| `f` | the name of a field: its value is shown (nothing until it has one)         |                             |

- **Colours:** `w` white, `c` cyan, `g` green, `a` amber, `m` magenta, `r` red, `y` yellow, `grey`, `khaki`, `brown`.
- **Field values:** a text, a number, or `["text","colour"]`, where the colour replaces the segment's own colour.
- **Text:** the unit shows upper case best. Text past the edge of the screen is cut off.
- **Limits:** 32 pages per program, 256 segments and 256 fields per page, 32 bytes per name, 96 bytes per text.

`show` picks which of the program's pages is on the MCDU. A page may be sent again at any time; its fields keep their values.

## Shown and hidden

The MCDU has one owner at a time: MSFS first, then the programs in the order they connected, then the companion's desktop pages.

- When a program connects while the desktop pages are showing, it takes the screen.
- Key 18 (the blank key above MCDU MENU, configurable) cycles through the owners.
- MCDU MENU over a program's pages lists the owners.

The companion says when the program's pages appear and disappear:

```json
{"t":"shown"}
{"t":"hidden"}
```

**Send `set` only while shown.** On `shown`, send the current values of the page on screen again.

## Keys

While shown, with the `keys` scope:

```json
{"t":"key","k":"L1"}
```

| Names                                                          | Keys                                     |
|----------------------------------------------------------------|------------------------------------------|
| `L1` to `L6`, `R1` to `R6`                                     | line select keys                         |
| `DIR` `PROG` `PERF` `INIT` `DATA` `FPLN` `RAD` `FUEL` `SEC` `ATC` `AIRPORT` | function keys                   |
| `BLANK1`, `BLANK2`                                             | key 18 (if it isn't the switch key), key 28 |
| `LEFT` `UP` `RIGHT` `DOWN`                                     | arrows                                   |
| `A` to `Z`, `0` to `9`, `.`, `/`, `+/-`, `SP`, `OVFY`, `CLR`   | keypad                                   |

BRT, DIM, MCDU MENU and the switch key are never sent.

## FCU

With the `fcu` scope, while its pages are on the MCDU, a program can show four numbers and six lamps on the FCU. It comes before the
aircraft and the desktop; until the program sends one, the FCU keeps what it showed.

```json
{"t":"fcu","spd":"42","hdg":"62","alt":"3450","vs":"12","sign":"-","lamps":["ap1","athr"],"flash":["exped"]}
```

| Field | |
|---|---|
| `spd`, `hdg`, `alt`, `vs` | right-aligned, at most 3, 3, 5 and 4 characters: digits, space, `-` and the letters 7 segments can draw (`A C D E F G H I J L N O P R S T U X Y Z`, lower case too). Missing: blank |
| `sign` | `"+"` or `"-"` in front of V/S, `""` none |
| `lamps`, `flash` | lamps lit / flashing twice a second: `loc`, `ap1`, `ap2`, `athr`, `exped`, `appr` |

Each message replaces the last one. `{"t":"fcu","off":true}` gives the FCU back. Send it when something changes, not on a timer.

Its buttons and knob clicks:

```json
{"t":"fcu_key","k":"HDG_INC"}
```

`SPD_MACH`, `LOC`, `HDG_TRK`, `AP1`, `AP2`, `ATHR`, `EXPED`, `METRIC`, `APPR`, and for each knob (`SPD`, `HDG`, `ALT`, `VS`): `_DEC` and
`_INC` (one click left or right), `_PUSH`, `_PULL`. The ALT 100 / 1000 switch sends `ALT_100` or `ALT_1000` when it moves to that side.

## Status

With the `status` scope, the companion sends what is connected to it: once after `ok` or `paired` (or when the user gives the scope), then
again each time something in it changes. Each message is complete and replaces the last one.

```json
{"t":"status","msfs":{"running":true,"connected":true},"programs":["Barotrauma"],"plugins":[{"id":"league","name":"League","version":"1.0"}],"devices":["mcdu","fcu"]}
```

| Field      | |
|------------|---|
| `msfs`     | `running`: MSFS is running. `connected`: the companion is connected to it (SimConnect) |
| `programs` | the other Game API programs connected now, in the order they connected. The program itself is not listed |
| `plugins`  | the companion plugins loaded now |
| `devices`  | the units the companion has open: `mcdu`, `fcu`, `x52` |

Changes to MSFS and the units are seen within about a second, programs at once, plugins when they are loaded again. Fields may be added
later: ignore the ones you don't know.

## Other messages

- `{"t":"ping"}` → `{"t":"pong"}`
- `{"t":"bye"}` closes the connection.
- `{"t":"error","msg":"..."}` explains what was wrong with the last message. After a malformed message (not JSON, or a field of the
  wrong type) the connection is closed.
- Messages with an unknown `t` are ignored, both ways, so newer programs and newer companions get along.
