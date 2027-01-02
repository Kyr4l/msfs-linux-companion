# Plugins

A plugin adds to the program without changing it: a new aircraft, a tab, a menu, a command your bindings can run, a vibration rule,
something else to vibrate, or anything else. There are two kinds:

* **Data plugins**: a folder with a `data/` folder in it. The catalogs (`*_catalog.json`), guides (`*_guide.json`) and keypads
  (`*_keypads.json`) in it are read like the program's own files in [`data/`](../data). This is how an aircraft is added without
  writing code. See [`examples/plugins/my-aircraft`](../examples/plugins/my-aircraft) and [GUIDES.md](GUIDES.md).
* **Code plugins**: a shared library (`.so`) written in C++. It is loaded into the program and can use all of it: the connection to the
  sim, the binding engine, the catalogs, the settings, the vibration engine, and Dear ImGui to draw. See
  [`examples/plugins/hello`](../examples/plugins/hello), which uses every hook below.

A plugin can be both: a library next to a `data/` folder.

## Where plugins go

| Folder | |
|---|---|
| `~/.config/msfs-linux-companion/plugins/<name>/` | your plugins (`$XDG_CONFIG_HOME` is used when set) |
| `<prefix>/lib/msfs-linux-companion/plugins/<name>/` | installed with the program |
| `$MSFS_LINUX_COMPANION_PLUGIN_PATH` | more folders, separated by `:` |
| `--plugin PATH` | one more: a `.so`, a plugin folder, or a folder of plugins |

A `.so` placed directly in a plugins folder is loaded too. `--no-plugins` skips the first two folders. Plugins are listed in
**Settings > Plugins**, where each can be switched off (after a restart). A plugin that fails to load is listed with its error and
the log says why; the program carries on without it.

A data plugin may have a `plugin.json` with `id`, `name`, `version` and `description`; without it, the folder name is its id.
A plugin's data comes after your own files in `~/.config/msfs-linux-companion/` and before the shipped ones, so a plugin file with the
name of a shipped one replaces it.

## Writing a code plugin

```cpp
#include "plugin/Plugin.hpp"

COMPANION_PLUGIN("hello", "Hello", "1.0", "Says hello") {
    host.addTab("Hello", [] { ImGui::TextUnformatted("Hello"); });
    host.addCommand("wave", "Hello: wave", [](double value) { LOG_INFO("hello: wave %g", value); });
    return true;
}
```

`CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.20)
project(hello-plugin LANGUAGES CXX)
set(COMPANION_SOURCE_DIR /path/to/msfs-linux-companion)
include(${COMPANION_SOURCE_DIR}/cmake/CompanionPlugin.cmake)
companion_add_plugin(hello hello.cpp)
```

```sh
cmake -S . -B build && cmake --build build
mkdir -p ~/.config/msfs-linux-companion/plugins/hello && cp build/hello.so ~/.config/msfs-linux-companion/plugins/hello/
```

`companion_add_plugin` sets the include paths (the program's `src/`, Dear ImGui, nlohmann/json) and the version the plugin is built for.
The plugin does not link Dear ImGui: it uses the program's, so it draws in the same window.

### What the host offers

Everything is registered from the load function (`COMPANION_PLUGIN(...) { ... }`); calls made later are refused.
The full interface with comments is [`src/plugin/Plugin.hpp`](../src/plugin/Plugin.hpp).

| Call | Runs on | |
|---|---|---|
| `addTab(name, draw)` | window | a tab after Vibration; `--tab name` opens it |
| `addMenu(name, draw)` | window | a menu in the menu bar; `draw` adds the items |
| `addStatusItem(draw)` | window | something at the end of the status line |
| `addSettingsPage(title, page)` | window | its settings, on the plugin's own page in **Settings**, kept by the page's **Save**: `page` has `draw`, `changes`, `canSave` (optional), `save` and `revert` (API 3.1) |
| `addSettingsSection(title, draw)` | window | the same place, for settings the plugin saves by itself |
| `addWindow(draw)` | window | called every frame: own windows, popups |
| `addCommand(name, label, run)` | input / window | a command for bindings (below) |
| `addInputListener(fn)` | input | every joystick event, before the bindings |
| `addVibrationRule(id, label, description, level)` | haptics | a rule in the Vibration tab: flight data to a level 0..1 |
| `addVibrationOutput(fn)` | haptics | something else to vibrate: gets the computed levels, the level of each rule and the flight data about 30 times a second while flying (the flight data also while vibration is off) |
| `addMcduPages(name, pages)` | MCDU | pages on the Winwing MCDU (below), listed in its MCDU MENU and on the switch key |
| `onStart(fn)` / `onShutdown(fn)` | main | after everything has started / when the program ends (and before a reload) |
| `settings()` / `setSettings(json)` | window | the plugin's settings, saved in `config.json` under `plugins` |
| `dataFolder()` | any | the plugin's own folder for what it keeps between runs (caches, history): `<state folder>/plugins/<id>` (in the Flatpak `~/.var/app/io.github.Kyr4l.MsfsLinuxCompanion/.local/state/msfs-linux-companion/plugins/<id>`), created when first asked for |
| `app()` | any | the whole program (`app::AppContext`): `bridge` (send events, read L: vars and input events, flight data), `engine`, `catalogs`, `guides`, `settings`, `haptics`, `winwing`, `input` |

A draw function, a command or a rule that throws is logged and switched off until the next start; the window carries on.

### MCDU pages

`addMcduPages(name, pages)` takes a `std::shared_ptr<lr::mcdu::McduApp>` ([`src/mcdu/McduApp.hpp`](../src/mcdu/McduApp.hpp)). The
MCDU thread calls `render(screen)` (24 columns by 14 rows) and `onKey(key)` (every key but MCDU MENU) while the pages have the screen,
and `shown(bool)` when they get it or lose it (lost too when the unit is unplugged and the MCDU panel is closed: work the pages
do on their own, like asking a server, can stop until they are shown again). From any other thread, `refresh()` asks for a redraw and `askForScreen()` asks for the
screen (granted only while no aircraft has it). `refreshMs()` redraws on a timer; `keepAwake()` keeps the screen from sleeping.
The unit draws ASCII, `°`, the arrows `←↑→↓`, `☐`, `Δ`, `▶`, `◀` and `⬡`; accented Latin letters lose their accents, anything else shows `?`.

Pages that also derive from `lr::fcu::FcuClient` ([`src/fcu/FcuApp.hpp`](../src/fcu/FcuApp.hpp)) have the WINCTRL FCU while they have
the screen: `fcuView(view)` is called after each `render()` and fills an `lr::fcu::AppView` (the SPD, HDG, ALT and V/S texts, the V/S
sign, lamps lit and flashing); returning false leaves the FCU to the aircraft or the desktop. Its buttons and knob clicks come to
`onFcu(button)`, on the MCDU thread like the keys. It is optional: pages without it, and companions older than it, simply leave the FCU alone.
[`plugins/league`](../plugins/league) is a full example.

### Reloading

**Settings > Plugins > Reload**, `msfs-linux-companion --reload-plugins` while the program runs (the Flatpak too), or
`kill -USR1 <pid>`, loads
every plugin again without restarting: what they registered is taken off, their `onShutdown` hooks run, the libraries are closed,
the folders are read again (switched-off plugins stay off) and the `onStart` hooks run. So a plugin must stop its own threads in
`onShutdown`. A vibration rule or output the plugin did not have at the first start works after a restart; data plugins' catalogs
and guides are read again at the next start. The helper builds with `-fno-gnu-unique`, without which a library can stay in memory;
the program then loads a copy of the new build.

### Commands in bindings

A command is run by an action of the kind **Plugin command** (in the binding editor, pick the command from the list), saved as
`{"kind": "plugin", "name": "<plugin id>.<command>", "value": 1}`. On an axis binding the value is the axis position, scaled to the
binding's output range. A catalog entry with `"kind": "plugin"` puts a command in the Catalog tab. From the command line:
`--fire plugin:hello.wave=2`.

### Compatibility

A plugin runs inside the program and uses its types directly. The plugin API has a number, MAJOR.MINOR
(`lr::plugin::kApiVersion`.`lr::plugin::kApiMinor`), and a plugin keeps working across updates of the program as long as it stays:

* the major and the Dear ImGui version must match, or the plugin is refused. The major goes up when something a built plugin uses
  changes shape (`Host`, `Info`, `HapticsFrame`, `McduApp`, `FcuClient`, or a type they hand over such as `Telemetry` or `InputEvent`);
* the minor goes up when something is only added. A plugin built for an older minor loads as it is, without a rebuild; one built
  for a newer minor than the program's is refused (update the program). Plugins built before the minor existed count as minor 0;
* a function of the program the plugin calls and this build lacks makes the load fail with the name of the function, not a crash later;
* `host.app()` is the program's inside, not the API: its types change with every version. A plugin built for another version gets
  one warning in the log the first time it calls it. Rebuild such a plugin when you update the program.

Build plugins with the compiler the program was built with, without `-fvisibility=hidden` (the helper takes care of that).
The AppImage carries its own C++ runtime; a plugin for it is safest built from the same source on the same machine.

## Testing

`tests/plugins.sh` (part of `ctest`) loads the example plugin, the example aircraft and two broken plugins into the real program, and
checks the API minor with a plugin built for a newer minor and one built for an older version of the program.
Test runs (`MSFS_LINUX_COMPANION_ISOLATED=1`) only load the plugins given with `--plugin` or `MSFS_LINUX_COMPANION_PLUGIN_PATH`.
