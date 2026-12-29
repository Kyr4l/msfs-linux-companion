// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// What the joysticks do on the desktop while the simulator is not running, and how the MCDU behaves there. Saved in the config file.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "input/Evdev.hpp"

namespace lr::desktop {

enum class OutputKind { Key, MouseButton, MouseMove, Wheel };
enum class Direction { Up = 0, Down = 1, Left = 2, Right = 3 };
// How the travel of an axis is read (antiMicroX's throttle setting). Negative and Positive stretch the whole travel over one side, the half modes fold it.
enum class AxisMode { Normal, Negative, Positive, NegativeHalf, PositiveHalf };
// the tray icon: the app icon in its colours, or in one colour to match the panel (Light for a dark panel, Dark for a light one)
enum class TrayIcon { Colour, Light, Dark };
enum class MouseCurve { EnhancedPrecision, Linear, Quadratic, Cubic, QuadraticExtreme, Power };

struct Output {
    OutputKind kind = OutputKind::Key;
    int code = 0;  // Key, MouseButton: the Linux code (KEY_*, BTN_*). MouseMove, Wheel: a Direction.
    bool operator==(const Output&) const = default;
};

// The defaults are antiMicroX's, so that an imported profile feels the same.
inline constexpr double kAxisUnits = 32767.0;
inline constexpr double kDefaultDeadZone = 6000.0 / kAxisUnits;
inline constexpr double kDefaultMaxZone = 32000.0 / kAxisUnits;
inline constexpr int kDefaultMouseSpeed = 50;   // times 20 = pixels a second at full deflection
inline constexpr int kDefaultWheelSpeed = 20;   // notches a second
inline constexpr size_t kMaxBindings = 128;

struct Binding {
    std::string label;
    input::InputId input;
    int side = 0;  // an axis: -1 the lower half of its travel, +1 the upper half
    std::vector<Output> outputs;
    double deadZone = kDefaultDeadZone, maxZone = kDefaultMaxZone;  // of an axis: fractions of the half travel from the centre
    int mouseSpeed = kDefaultMouseSpeed;
    int wheelSpeed = kDefaultWheelSpeed;
    AxisMode mode = AxisMode::Normal;
    MouseCurve curve = MouseCurve::EnhancedPrecision;
    double sensitivity = 1.0;  // the Power curve only
};

struct Config {
    bool enabled = false;       // off until the user turns it on: antiMicroX may still be running next to it
    std::string importedFrom;   // the profile file the bindings came from
    std::vector<Binding> bindings;
    bool isDefault() const { return !enabled && importedFrom.empty() && bindings.empty(); }
};

// ---- Gamepad: the HOTAS as a virtual Xbox Series X|S pad, for games that only know gamepads (desktop/Gamepad.hpp)

// The pad's controls. A stick is two controls (X and Y), the D-pad four.
enum class PadControl { A, B, X, Y, LB, RB, View, Menu, Guide, Share, L3, R3, DpadUp, DpadRight, DpadDown, DpadLeft, LeftX, LeftY, RightX, RightY, LT, RT, Count };
inline constexpr int kPadControls = static_cast<int>(PadControl::Count);
inline constexpr size_t kMaxPadProfiles = 30;
// Each control's id in the config file and its name, in the order of PadControl.
inline constexpr std::pair<const char*, const char*> kPadControlNames[kPadControls] = {
    {"a", "A"}, {"b", "B"}, {"x", "X"}, {"y", "Y"}, {"lb", "LB"}, {"rb", "RB"}, {"view", "View"}, {"menu", "Menu"}, {"guide", "Guide"}, {"share", "Share"},
    {"l3", "L3"}, {"r3", "R3"}, {"dpad_up", "D-pad up"}, {"dpad_right", "D-pad right"}, {"dpad_down", "D-pad down"}, {"dpad_left", "D-pad left"},
    {"left_x", "Left stick X"}, {"left_y", "Left stick Y"}, {"right_x", "Right stick X"}, {"right_y", "Right stick Y"}, {"lt", "LT"}, {"rt", "RT"},
};
inline const char* padControlId(PadControl c) { const int i = static_cast<int>(c); return i >= 0 && i < kPadControls ? kPadControlNames[i].first : ""; }
inline const char* padControlName(PadControl c) { const int i = static_cast<int>(c); return i >= 0 && i < kPadControls ? kPadControlNames[i].second : ""; }
inline bool padControlFromId(const std::string& id, PadControl& out) {
    for (int i = 0; i < kPadControls; ++i)
        if (id == kPadControlNames[i].first) { out = static_cast<PadControl>(i); return true; }
    return false;
}
inline bool padIsStick(PadControl c) { return c >= PadControl::LeftX && c <= PadControl::RightY; }
inline bool padIsTrigger(PadControl c) { return c == PadControl::LT || c == PadControl::RT; }

// What drives one control of the pad. An empty device: nothing (the settings are kept).
struct PadBinding {
    PadControl control = PadControl::A;
    input::InputId input;
    bool invert = false;
    double deadZone = 0.05;          // a stick: of its half travel
    double start = 0.0, end = 1.0;   // a trigger driven by an axis: the part of the axis travel from released to fully pressed
    double pressAt = 0.9;            // a button driven by an axis: where along the travel it is pressed
    bool operator==(const PadBinding& o) const {
        return control == o.control && input == o.input && invert == o.invert && deadZone == o.deadZone && start == o.start && end == o.end && pressAt == o.pressAt;
    }
};

struct GamepadProfile {
    std::string name;
    std::vector<PadBinding> bindings;  // at most one per control
    bool operator==(const GamepadProfile&) const = default;
    const PadBinding* find(PadControl c) const {
        for (const auto& b : bindings)
            if (b.control == c) return &b;
        return nullptr;
    }
    PadBinding& at(PadControl c) {  // made when missing
        for (auto& b : bindings)
            if (b.control == c) return b;
        PadBinding b;
        b.control = c;
        bindings.push_back(b);
        return bindings.back();
    }
};

struct GamepadConfig {
    bool enabled = false;  // the HOTAS drives the pad while MSFS is not running (never together with the desktop controls)
    std::string active;    // the profile in use, by name
    std::vector<GamepadProfile> profiles;
    bool operator==(const GamepadConfig&) const = default;
    bool isDefault() const { return !enabled && active.empty() && profiles.empty(); }
    const GamepadProfile* activeProfile() const {
        for (const auto& p : profiles)
            if (p.name == active) return &p;
        return profiles.empty() ? nullptr : &profiles.front();
    }
};

struct Shortcut {
    std::string label;
    std::vector<int> keys;  // pressed together, in order (KEY_LEFTCTRL, KEY_C)
    bool operator==(const Shortcut&) const = default;
};

inline constexpr int kShortcutSlots = 12;
inline constexpr int kDirectApps = 6;
inline constexpr int kWebSearches = 5;  // the Direct To page's right side keys

// A web search of the Direct To page: its name on the key, and the address it opens, %s standing for the text typed.
struct WebSearch {
    std::string name, address;
    bool operator==(const WebSearch&) const = default;
};

// The room light, 0..100 %, from the MCDU's two light sensors (each 0..4095). A logarithmic scale, as the eye judges light, keeps
// ordinary rooms off the bottom (about 2,700 in afternoon light indoors, 38 to 61 in the evening). The sensors report in steps, the
// first at 14, and a sensor holds its step until the light clearly changes: in a dark room, one sensor covered by hand stayed at 0 for
// over a minute after the hand went, the other read 0 throughout (2026-12-14). So everything up to the first step is dark (0 %), and
// from there the scale climbs back to the plain logarithmic one at an evening room's light, unchanged from there up (the curves were
// set on it).
inline constexpr double kSensorDarkRaw = 14, kSensorKneeRaw = 60, kSensorMaxRaw = 4095;
inline int roomLight(double left, double right) {
    const double raw = std::max((left + right) / 2.0, 0.0);
    auto plain = [](double r) { return 100.0 * std::log1p(r) / std::log1p(kSensorMaxRaw); };
    if (raw <= kSensorDarkRaw) return 0;
    if (raw >= kSensorKneeRaw) return static_cast<int>(std::lround(std::min(plain(raw), 100.0)));
    const double f = (std::log1p(raw) - std::log1p(kSensorDarkRaw)) / (std::log1p(kSensorKneeRaw) - std::log1p(kSensorDarkRaw));
    return static_cast<int>(std::lround(plain(kSensorKneeRaw) * f));
}

inline constexpr int kCurvePoints = 4;
// A brightness curve's level at a room light (0..100 %).
inline int curveAt(const std::array<int, 4>& c, int room) {
    const float p = std::clamp(room, 0, 100) / 100.f * (kCurvePoints - 1);
    const int i = std::min(static_cast<int>(p), kCurvePoints - 2);
    return static_cast<int>(c[i] + (c[i + 1] - c[i]) * (p - i) + 0.5f);
}

// One press of BRT or DIM: the new offset on a screen level of `base` %. A press at the end of the range changes nothing; any
// other press changes what is shown, even when the offset was made in another room light and reaches past the range.
inline int stepOffset(int base, int offset, bool up, int step, int lowest) {
    if (up ? base + offset >= 100 : base + offset <= lowest) return offset;
    do offset += up ? step : -step;
    while (up ? base + offset <= lowest : base + offset >= 100);
    return offset;
}

// The colour of a load (CPU, memory, GPU, disk) on the MCDU's desktop pages: one colour, or another above each stage.
// Colours by name: green, amber, red, yellow, cyan, white, magenta.
struct LoadStage {
    bool on = true;
    int above = 80;  // percent
    std::string color = "amber";
    bool operator==(const LoadStage&) const = default;
};
struct LoadColors {
    bool on = true;  // off: every load in the normal colour
    std::string normal = "green";
    LoadStage warn{true, 80, "amber"}, alert{true, 95, "red"};
    bool operator==(const LoadColors&) const = default;
};
inline constexpr const char* kLoadColorNames[] = {"green", "amber", "red", "yellow", "cyan", "white", "magenta"};

struct McduConfig {
    int screenPercent = 80, keysPercent = 60, ledPercent = 80;
    bool autoBrightness = false;  // follow the panel's light sensors
    // Automatic: each light's level at room light 0, 33, 67 and 100 % (dark, dim, lit, bright), straight lines between.
    // Calibrated by hand on a real unit (2026-11-30); the key labels need no light in a bright room.
    std::array<int, 4> autoScreen{35, 60, 85, 90}, autoKeys{50, 75, 100, 0}, autoLeds{25, 50, 75, 100};
    int sleepMinutes = 30;        // screen and lights off after this long without a key; 0 = never
    std::string keyboardLayout = "qwerty";  // "qwerty" or "azerty": the Type page sends physical keys
    std::vector<Shortcut> shortcuts;        // the Keys page; empty = the built-in set
    std::vector<std::string> directApps;    // the Direct To page (DIR): what its left side keys open; empty = the built-in set
    std::vector<WebSearch> webSearches;     // the Direct To page: its right side keys; empty = the built-in set
    std::string homeAirport;                // the Weather page (AIRPORT): four letters, empty = none yet
    bool netBits = false;                   // the network pages show Mbit/s instead of MB/s
    std::string systemLook = "list";        // the System page: "list" or "bars"
    std::string gpuView = "both";           // "both" on the page, "switch" with a side key, "page" of their own
    std::string diskView = "switch";        // "switch" with a side key, "pick" from a list, "page" of their own
    std::string diskMount;                  // the disk shown on the System page; empty = the first
    int gpuIndex = 0;                       // the GPU shown when only one is
    int refreshSeconds = 2;                 // 1, 2 or 5
    bool clockUtc = false, clock12h = false;
    bool mediaVolumeAll = false;  // the Airbus media page's ↑ ↓ and MUTE act on the PC's output (else on the player's program)
    std::string font = "built-in";          // the screen's font: "built-in" (the unit's own), "b612" or "aircraft" (sent to the unit)
    LoadColors loadColors;
    std::string avionicsFuel = "gal";       // the avionics pages' fuel: "gal", "l", "kg", "gal_kg" or "l_kg" (volume, mass small)
    std::string avionicsTemp = "aircraft";  // the avionics pages' temperatures: "aircraft" (engine °F, outside °C), "c", "f" or "both"
    std::string pageStyle = "classic";      // the desktop pages: "classic", or "airbus" (laid out like the aircraft's)
    // The key that switches the unit between the aircraft and the desktop pages while MSFS runs: its number on the unit, from 1
    // (0: none; 18 is the blank key above MCDU MENU). Held about a second, or pressed (only a key that does nothing else).
    int switchKey = 18;
    bool switchHold = true;
    bool operator==(const McduConfig&) const = default;
    bool isDefault() const {
        const McduConfig d;
        return screenPercent == d.screenPercent && keysPercent == d.keysPercent && ledPercent == d.ledPercent && autoBrightness == d.autoBrightness && autoScreen == d.autoScreen && autoKeys == d.autoKeys && autoLeds == d.autoLeds &&
               sleepMinutes == d.sleepMinutes && keyboardLayout == d.keyboardLayout && shortcuts.empty() && directApps.empty() && webSearches.empty() && homeAirport.empty() && !netBits && systemLook == d.systemLook && gpuView == d.gpuView &&
               diskView == d.diskView && diskMount.empty() && gpuIndex == 0 && refreshSeconds == d.refreshSeconds && !clockUtc && !clock12h && !mediaVolumeAll && font == d.font && loadColors == d.loadColors && pageStyle == d.pageStyle && avionicsTemp == d.avionicsTemp && avionicsFuel == d.avionicsFuel &&
               switchKey == d.switchKey && switchHold == d.switchHold;
    }
};

// The WINCTRL 32 FCU (fcu/FcuService.hpp). Ids of its controls: fcu::buttonId().
struct FcuConfig {
    // In flight: controls that do nothing (their id), the rest do what the aircraft's table says (fcu/FcuAircraft.hpp)
    std::vector<std::string> flightOff;
    bool flightDisplays = true;  // the displays and lamps show the aircraft's FCU
    bool aircraftLighting = true;  // the aircraft's power, light knobs and annunciator test dim or light the panel (fcu::aircraftLighting)
    // On the desktop: what each display shows ("none", "cpu", "cpu_temp", "gpu", "gpu_temp", "ram", "clock", "timer", "ping",
    // "net_down", "net_up", "progress")
    std::string spdShows = "cpu", hdgShows = "gpu_temp", altShows = "clock", vsShows = "none";
    // what each knob does ("none", "timer": turn sets minutes, push starts / stops, pull resets; "mcdu_scroll": the MCDU's up / down)
    std::string spdKnob = "none", hdgKnob = "mcdu_scroll", altKnob = "timer", vsKnob = "none";
    // what each button does, by button id ("mic", "deafen", "timer", "play_pause", "next", "previous", "output", "voice", "progress");
    // missing = nothing
    std::vector<std::pair<std::string, std::string>> buttons{{"ap1", "mic"}, {"ap2", "deafen"}, {"athr", "timer"}};
    std::string voiceApp = "goofcord";  // "deafen": the voice program whose sound (and microphone) it mutes
    std::string pingHost = "1.1.1.1";  // "ping": host or host:port (desktop::splitHostPort)
    std::string outputLit, outputUnlit;  // "output": the two sound outputs it switches between (sink names); lamp lit on the first
    int voiceDb = -40;                   // "voice": the lamp lights above this microphone level (-70..-10 dB)
    std::string voiceSource;             // "voice": the microphone it listens to and mutes (a source name; "" the default)
    // Brightness. Automatic: each light on a curve of the room light that the MCDU's sensors read (levels at 0, 33, 67 and 100 %: dark,
    // dim, lit, bright, straight lines between), dark while the MCDU sleeps; the fixed levels otherwise, and while no MCDU is plugged in.
    // The curves start as the MCDU's (0.9.40 replaced "follow the MCDU's levels plus an offset": saved offsets become curves, Profile.cpp).
    bool autoBrightness = true;
    std::array<int, 4> autoBacklight{50, 75, 100, 0}, autoScreen{35, 60, 85, 90}, autoLights{25, 50, 75, 100};
    int backlightPercent = 60, screenPercent = 80, lightsPercent = 70;
    // The button that switches the FCU between the aircraft and the desktop while MSFS runs ("" = none), held about a second or pressed
    std::string switchButton = "spd_mach";
    bool switchHold = true;
    bool operator==(const FcuConfig&) const = default;
    bool isDefault() const { return *this == FcuConfig{}; }
    std::string buttonFunction(const std::string& id) const {
        for (const auto& [b, f] : buttons)
            if (b == id) return f;
        return "none";
    }
};

// The Saitek X52 / X52 Pro (x52/X52Service.hpp): the pages of its MFD, its clock and its LEDs.
struct X52Config {
    bool enabled = true;  // drive the MFD of a plugged-in unit
    // pages turned off, by id ("ap", "fpln", "radios", "xpdr", "baro", "fuel", "lights", "pc_sys", "pc_audio", "pc_net"); the rest are shown in that order
    std::vector<std::string> pagesOff;
    std::string fuelUnit = "gal";  // "gal", "l", "kg", "lb": changed on the FUEL page too
    bool baroInHg = false;         // BARO in inHg instead of hPa: changed on the BARO page too
    bool zuluClock = true;         // the unit's clock 2 shows UTC (START/STOP and RESET switch the clocks)
    std::string vfrSquawk = "7000";  // the XPDR page's VFR line (four digits 0..7)
    int mfdPercent = 100, ledPercent = 100;  // the LEDs' level when the dynamic lights do not draw them (Lights: conditions, "x52")
    // The LEDs. Only the Pro sets them one by one: by led id (x52::proLeds()), "off" / "red" / "amber" / "green"; missing ones are left
    // as the unit has them. In flight a LED can follow the sim instead: by led id, the calculator code whose value lights it (above 0.5)
    // and the colours for lit and unlit.
    std::vector<std::pair<std::string, std::string>> ledColors;
    struct LedRule {
        std::string led, code, on = "green", off = "red";
        bool operator==(const LedRule&) const = default;
    };
    std::vector<LedRule> ledRules;
    bool operator==(const X52Config&) const = default;
    bool isDefault() const { return *this == X52Config{}; }
    bool pageOn(const std::string& id) const { return std::find(pagesOff.begin(), pagesOff.end(), id) == pagesOff.end(); }
    std::string ledColor(const std::string& id) const {
        for (const auto& [l, c] : ledColors)
            if (l == id) return c;
        return {};
    }
};

// The Discord status while MSFS runs (Settings, Discord): what it shows. Sent to the Discord client on this computer (its local socket).
enum class DiscordTimer { Flight, Left, Off };  // time since the start of the flight, time left to the destination (the GPS's estimate), none
struct DiscordConfig {
    bool enabled = false;
    bool aircraft = true, altitude = true, speed = true, landingRate = true, callsign = false;
    DiscordTimer timer = DiscordTimer::Flight;
    bool operator==(const DiscordConfig&) const = default;
    bool isDefault() const { return *this == DiscordConfig{}; }
};

}  // namespace lr::desktop
