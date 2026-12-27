// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// Data model for bindings/profiles plus JSON (de)serialization of the config file.
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "api/GameApiTypes.hpp"
#include "desktop/DesktopTypes.hpp"
#include "fcu/FcuMapping.hpp"
#include "haptics/Haptics.hpp"
#include "input/Evdev.hpp"

namespace lr::app {

// Delay: value = milliseconds; what follows in the list waits. Plugin: a command of a plugin, name "<plugin id>.<command>" (see plugin/Plugin.hpp).
enum class ActionKind { SimEvent, HEvent, LVarSet, LVarToggle, CalcCode, InputEvent, InputEventToggle, Delay, Plugin };

const char* actionKindName(ActionKind k);   // "sim_event" ... (stable, used in JSON)
const char* actionKindLabel(ActionKind k);  // "K: event" ... (UI)
bool actionKindFromName(const std::string& s, ActionKind& out);
bool actionNeedsMobiFlight(ActionKind k);

struct Action {
    ActionKind kind = ActionKind::SimEvent;
    std::string name;   // event name / L var / H event / RPN code
    double value = 0;   // event parameter, L var / input event value, plugin command value; for input_event_toggle the number of positions (default 2); for delay the milliseconds
    std::string describe() const;
};

// How an axis input acts. Value: the position is rescaled to [outMin, outMax] and substituted into the actions
// (event parameter, L: var value, or {v} inside RPN code). Steps: moving up runs the "press" actions and moving
// down the "release" actions, once per stepPercent of travel (a knob made from an axis).
enum class AxisMode { Value, Steps };

// A lever with mechanical gates (the URSA MINOR throttle: cut-off stop, idle detent, afterburner gate). Where the gates are on the
// physical axis is a property of the hardware and is learned once in the calibration (AxisCalibration); what the sim should be told
// at those points is per binding, here. Between idle and the end of the dry range the output runs linearly from outIdle to outMil;
// in the cut-off zone it is outCutoff and in the afterburner zone outMil. Value mode only; the dead zone and range of AxisConfig
// are then ignored.
//
// The range of the lever that is used ends either at the max gate (`LeverTop::Max`: what lies beyond is the afterburner zone and sends
// outMil, the F/A-18E) or at the end of the travel (`LeverTop::Full`: an aircraft without afterburner uses everything above idle). Stages
// put named points on that range (an Airbus: CL, FLX/MCT): at a stage the output is the stage's value, held flat over +-band, and linear
// between stages. `at` and `band` are fractions of the used range (0 = idle, 1 = top), so they survive a new calibration of the gates.
enum class LeverTop { Max, Full };

struct LeverStage {
    std::string name;
    double at = 0.5;
    double value = 0;
    double band = 0.03;
};

struct AxisDetents {
    bool enabled = false;
    double outCutoff = 0.0, outIdle = 0.1, outMil = 0.8;  // outMil: the value at the top of the range
    LeverTop top = LeverTop::Max;
    std::vector<LeverStage> stages;
};

struct AxisConfig {
    AxisMode mode = AxisMode::Value;
    bool invert = false;
    double inMin = 0.0, inMax = 1.0;      // part of the physical travel that is used (0..1); the rest is dead zone
    double outMin = 0.0, outMax = 100.0;  // Value mode: output range
    bool integer = true;                  // Value mode: round the output (event parameters are integers)
    int minIntervalMs = 40;               // Value mode: at most one update per interval (the last value is never lost)
    double stepPercent = 5.0;             // Steps mode: travel per step, in percent of the used travel
    AxisDetents detents;                  // Value mode: a lever with gates (needs the axis to be calibrated)
};

// What the cut-off zone of a lever does besides sending its value. Actions: the lists below (empty = nothing). Reverse: the program runs
// the aircraft's reverse thrust itself (app/LeverZones.hpp), the safe way: it switches reverse on, sends the reverse amount only once the
// aircraft reports reverse (an axis value sent without reverse would be forward thrust), and switches reverse off when no lever that
// shares the switch is left in its cut-off.
enum class ZoneMode { Actions, Reverse };

struct ReverseZone {
    int engine = 1;              // this lever's engine ({n} in the texts below)
    std::vector<int> others;     // the other levers that share the one reverse switch (their engines: an Airbus 2, a 747 3); empty = its own
    std::string toggleEvent = "THROTTLE_REVERSE_THRUST_TOGGLE";  // K: event that switches reverse on and off
    std::string reversedCode;    // calculator code that is true while reverse is engaged on engine {n}
    std::string axisEvent;       // K: event that sets the lever (THROTTLE{n}_AXIS_SET_EX1); empty = the binding's own (all of them)
    double amount = 16384;       // the axis value while in reverse (the aircraft's maximum reverse)
    double idle = -8192;         // the axis value when the lever leaves (reverse idle)
    bool groundOnly = true;      // reverse only switches on with the aircraft on the ground
    bool operator==(const ReverseZone&) const = default;
};

// The light of a button that has one (a B key of the URSA MINOR throttle): its colour follows the simulator. States are checked from
// the first: the first whose variable is not 0 (or is 0, for an inverted state such as OFF) gives the colour; none: `otherwise`.
struct BindingLightState {
    std::string name;      // "ON", "AVAIL", "FAULT" ...
    std::string variable;  // an L: variable name, calculator code "(A:...)", or "B:NAME" (a cockpit input event); empty = the variable the binding sets (its L: var)
    bool invert = false;   // true while the variable is 0
    uint8_t r = 0, g = 0, b = 0, level = 230;
    bool operator==(const BindingLightState&) const = default;
};
struct BindingLight {
    std::string preset;                    // the preset it started from (data: app/Lights.cpp)
    std::vector<BindingLightState> states;
    std::string otherwise = "off";         // "off", "saved" (the stored colour) or "colour"
    uint8_t r = 0, g = 0, b = 0, level = 230;  // otherwise = "colour"
    bool operator==(const BindingLight&) const = default;
};

// A light that has a brightness only (the stick's backlight): the first condition that is true sets a pattern and a level; none:
// `otherwise`. With followPanel every level but an alert's ("fast_flash") is scaled by the cockpit's panel-light knob.
struct LevelLightRule {
    bool on = true;
    std::string name;
    std::string variable;          // an L: variable name, or calculator code "(A:...)"
    // "steady", "breathing", "strobe" (double flash), "strobe_single", "beacon", "fast_flash", and the Airbus alerts' rhythms
    // "stall_airbus" (STALL STALL then the cricket) and "warning_airbus" (the continuous repetitive chime)
    std::string pattern = "steady";
    int level = 100;               // 0..100 %
    bool operator==(const LevelLightRule&) const = default;
};
struct LevelLights {
    std::vector<LevelLightRule> rules;
    std::string otherwise = "off";  // "off" or "steady"
    int otherLevel = 60;
    bool followPanel = true;
    int lowest = 10;                // follow panel: never below this %
    int strobeRate = 45;            // strobe flashes (cycles) a minute: 40 to 100, as anticollision lights (14 CFR 25.1401(c))
    bool operator==(const LevelLights&) const = default;
};
// The stall warning as a light condition: only in the air. The sim sets (A:STALL WARNING) on the ground too (a helicopter such as the
// S-64F with its rotor stopped or spooling up); the plain variable, saved by older versions, is read as this code.
inline constexpr const char* kStallWarningCode = "(A:STALL WARNING, Bool) (A:SIM ON GROUND, Bool) ! and";
inline constexpr const char* kStallWarningOld = "(A:STALL WARNING, Bool)";
LevelLights defaultLevelLights();  // stall and overspeed warnings flash, strobes strobe, landing lights steady
// The Saitek X52's LEDs, kept in levelLights under this key: the pattern of the first true condition plays on the i (and the stick's
// hat), the other LEDs keep a steady level (DynamicLights::x52LevelFor).
inline constexpr const char* kX52LightsKey = "x52";
inline constexpr const char* kX52ApOffCode = "(A:AUTOPILOT MASTER, Bool) ! (A:SIM ON GROUND, Bool) ! and";
LevelLights defaultX52LevelLights();

struct Binding {
    std::string label;
    input::InputId input;
    AxisConfig axis;                      // only used when input.kind == Axis
    std::vector<Action> onPress;
    std::vector<Action> onRelease;
    // Lever with gates (axis.detents.enabled): run when the lever enters or leaves the cut-off or the afterburner zone.
    std::vector<Action> onCutoff, onCutoffLeave, onAfterburner, onAfterburnerLeave;
    ZoneMode cutoffMode = ZoneMode::Actions;  // Reverse: onCutoff / onCutoffLeave are not used, the program runs `reverse`
    ReverseZone reverse;
    std::string recipe;         // id of the lever recipe this binding started from (data/levers.json), for "changed since the recipe"
    std::string group;          // the user's own group of this binding in the Bindings tab ("Throttle"); empty = ungrouped
    bool repeat = false;        // re-fire onPress while held (knob turning)
    int repeatDelayMs = 400;
    int repeatIntervalMs = 100;
    int holdMs = 0;             // > 0: a button runs onPress only once held this long (a shorter press does nothing; onRelease only after it ran)
    bool allowTwice = false;    // the user wants the MSFS control profile to act on this button too: no "bound twice" warning for it
    bool enabled = true;
    std::optional<BindingLight> light;  // buttons with a light only
};

// Where the gates of a lever are on the physical axis (0..1 of the device's travel), learned by the user moving the lever to each one.
// A lever mounted the other way round reads descending (cutoff above ab): everything is mirrored.
struct AxisCalibration {
    std::string device;                       // device key "vvvv:pppp:Name"
    int code = 0;                             // ABS_* code of the axis
    // Where the gates are on the axis. `idle` is where the lever leaves the idle gate and `mil` where it reaches the end of the
    // dry range; they matter for the linear part in between. `cutoff` and `ab` only decide the zones of a gate without a button.
    double cutoff = 0.0, idle = 0.12, mil = 0.80, ab = 0.95;
    double snap = 0.015;                      // half width of the idle band of an idle gate without a button
    // Some levers have a switch at each gate (the URSA MINOR throttle): the evdev code of the button of this device that is
    // closed while the lever is in the cut-off, idle, end-of-dry-range or afterburner gate. A gate with a button is decided by
    // the button, which is exact and cannot overlap the next gate however close the gates are; -1 = judged from the position.
    int cutoffBtn = -1, idleBtn = -1, milBtn = -1, abBtn = -1;
    bool valid() const;                       // the gates in order, far enough apart
};

enum class AxisZone { Dry, Cutoff, Afterburner };

// Aircraft ids match the "aircraft" field of the catalogs in data/ (a32nx_catalog.json -> "A32NX").
constexpr const char* kDefaultAircraft = "A32NX";

struct Profile {
    std::string name = "Default";
    std::string aircraft = kDefaultAircraft;  // which catalog the editor offers; old configs without it are A32NX
    std::vector<std::string> alsoAircraft;    // other aircraft this profile works with (an A320neo profile for the A321)
    bool autoSwitch = false;                  // becomes the active profile when one of its aircraft is loaded
    std::string uiTheme;                      // this profile's colour theme (Settings: "use the profile's theme"); empty = none
    std::string lightProfile;                 // the light profile (Lights page) the throttle shows live while this profile flies; empty = its own colours
    std::map<std::string, LevelLights> levelLights;  // by device ("4098:bc2a"): this profile's own, instead of the settings' ones
    std::vector<Binding> bindings;
    fcu::Readings fcuReadings;  // what the FCU's displays and lamps read in this profile's aircraft (EFIS › FCU › Mapping); empty = the defaults
};


// Config schema: 1 = original, 2 = profiles carry an "aircraft", 3 = input event (B:) actions, 4 = axis calibrations and lever gates, 5 = lever
// range to the end of the travel, lever stages, text size. Newer files stay readable by older
// builds (unknown fields are ignored; an action of a kind they do not know is skipped). The first save over a file of an older schema keeps a copy of it
// (config.json.v<N>.bak); a file that cannot be read at all is kept aside by main() before the defaults take its place.
constexpr int kConfigVersion = 5;

// How the Bindings tab arranges the bindings of a profile (see BindingView.hpp).
enum class BindingsGroupBy { None, Device, InputType, Custom };

struct Settings {
    int loadedVersion = kConfigVersion;  // schema version of the file this was read from
    std::string host = "127.0.0.1";
    int port = 0;  // 0: find the sim's port (under Proton MSFS cannot use 500 and picks a random one)
    bool autoConnect = true;
    bool guideAutodetect = true;  // guides: take the answer the simulator reports instead of asking
    double uiScale = 1.0;         // text and widget size, on top of the screen's own scale (Settings tab)
    std::string uiTheme = "slate";  // colour theme (ui/Theme.hpp)
    std::string uiDensity = "compact";  // "comfortable", "compact" or "dense": how much room the widgets take
    bool themeFromProfile = false;  // the active profile's theme, when it has one, wins over uiTheme
    int idleFps = 4;                // frames a second the window draws while nobody uses it (1 to 30; 30 while in use)
    std::string activeProfile;
    std::vector<Profile> profiles;
    haptics::HapticsConfig haptics;
    std::vector<AxisCalibration> calibrations;  // one per calibrated axis, shared by every profile
    BindingsGroupBy bindingsGroupBy = BindingsGroupBy::None;
    bool bindingsAutoSort = false;  // sorted by group and input instead of in the order of the file (which is the manual, dragged order)
    std::vector<std::string> disabledPlugins;              // ids of the plugins not to load
    std::map<std::string, std::string> pluginSettings;     // each plugin's own settings by id, as JSON text (see plugin::Host::settings)
    desktop::Config desktop;       // what the joysticks do while the simulator is not running
    desktop::GamepadConfig gamepad;  // the HOTAS as a virtual Xbox pad (Gamepad page)
    std::vector<std::string> hiddenTabs;  // pages left out of the sidebar, by name (Settings, Sidebar)
    bool allPanelTabs = false;            // the EFIS page shows the MCDU, FCU and X52 tabs with no unit plugged in too
    desktop::McduConfig mcdu;      // the WINCTRL MCDU
    desktop::FcuConfig fcu;        // the WINCTRL FCU
    desktop::X52Config x52;        // the Saitek X52's MFD and LEDs
    bool closeToTray = true;       // closing the window leaves the program running in the tray
    bool dynamicLights = true;     // the lights of bound buttons follow the simulator (Lights page, Dynamic)
    std::map<std::string, LevelLights> levelLights;  // by device: the dynamic light of every profile that has none of its own
    desktop::TrayIcon trayIcon = desktop::TrayIcon::Colour;
    api::ApiConfig api;  // the Game API: game mods that show pages on the MCDU (docs/GAME_API.md)
    desktop::DiscordConfig discord;  // the Discord status while MSFS runs

    const AxisCalibration* calibrationFor(const input::InputId& axis) const;
    void setCalibration(const AxisCalibration& c);  // replaces the one of the same axis
    void clearCalibration(const input::InputId& axis);

    Profile* active();
    const Profile* active() const;
    Profile& ensureActive();
};

// A device that now reports another name keeps its vendor:product: a firmware update turned "4098:bc2a:Winwing WINCTRL URSA MINOR
// Combat Joystick R" into "4098:bc2a:WINCTRL WINCTRL URSA MINOR ...", and every binding made before stopped working. Given the keys
// of the plugged devices, moves the bindings (profiles, desktop) and lever calibrations of an old name that is not plugged to the
// plugged device of the same vendor:product. Only the manufacturer part of the name may differ (the first word): a left and a right
// stick of one vendor:product are never merged. Not done when two plugged devices share it, nor for vendor:product 0000:0000.
struct DeviceRename { std::string from, to; };
std::vector<DeviceRename> adoptRenamedDevices(Settings& s, const std::vector<std::string>& plugged);

// Whether the profile is made for this aircraft: its own aircraft or one of alsoAircraft (spelling does not matter).
// The binding as it would be saved, to tell whether an edited copy differs from it.
std::string bindingFingerprint(const Binding& b);
bool profileFitsAircraft(const Profile& p, const std::string& aircraftId);
// The profile to switch to now that `aircraftId` is loaded: none when the active profile already fits it, else the first profile with
// autoSwitch that fits it (none when there is no such profile).
const Profile* autoSwitchTarget(const Settings& s, const std::string& aircraftId);

// Parameter range that a sim axis event expects, judged from its name alone (used when the catalog does not know
// the event): THROTTLEn_AXIS_SET_EX1 and friends take -16384..16383, AXIS_*_SET take -16383..16383.
bool axisEventRange(const std::string& eventName, double& lo, double& hi);

// True when a value-mode axis binding drives an event that expects `lo..hi` (span >= 1000) but its output range
// is far smaller (the 0..100 default is the classic mistake: the lever then moves under 1 % of its travel).
bool axisRangeLooksWrong(const AxisConfig& axis, double lo, double hi);

bool loadSettings(const std::string& path, Settings& out, std::string& err);
bool saveSettings(const std::string& path, const Settings& s, std::string& err);

// Everything the binding engine is given (the profile's bindings and the lever calibrations) as text: two equal strings mean the engine
// would behave the same, so it need not be given the profile again (which makes it forget the zone of every lever).
std::string engineFingerprint(const Profile& p, const std::vector<AxisCalibration>& calibrations);

}  // namespace lr::app
