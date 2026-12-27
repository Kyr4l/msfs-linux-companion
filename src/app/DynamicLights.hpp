// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// Dynamic lights: the light of a bound button (a B key of the URSA MINOR throttle) follows the simulator. While the simulator runs
// with a profile that has such lights, the device is put in its live light mode (Winwing parameter 0x0A = 3, never saved) and shown
// its saved colours with those LEDs coloured by their binding's states; when it stops (or the lights are switched off) the mode read
// before is written back and the device shows its own colours again. Runs on its own thread: the window may be closed to the tray.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "app/Lights.hpp"
#include "app/Profile.hpp"

namespace lr::sim {
class SimBridge;
}
namespace lr::haptics {
class WinwingHidManager;
}

namespace lr::app {

class DynamicLights {
public:
    struct Led {                                  // one LED that follows a binding
        size_t index = 0;                         // its place in the device's light table
        std::vector<BindingLightState> states;    // variables filled in (the bound one too)
        std::string otherwise = "off";
        LightRgb other;
        input::InputId input;                     // its button: flashes while held for a binding with a hold time
    };
    struct Device {
        std::string key;                          // "4098:b970"
        int device = 0, family = 0;               // the controller with the lights
        uint32_t savedOffset = 0;                 // the stored colours of the state it normally shows
        size_t ledCount = 0;
        int normalMode = 1;                       // the light mode of that state
        std::vector<LightRgb> base;               // the profile's own colours for every LED (a light profile); empty = its saved ones
        std::vector<Led> lit;
    };

    // A light with a brightness only (the stick's backlight), drawn by the conditions of LevelLights; its saved level is put back after.
    struct LevelDevice {
        std::string key;
        int device = 0, family = 0, index = 0;        // the light command's address
        int savedDevice = 0, savedFamily = 0;         // where its saved level is (a percent setting); savedOffset 0 = none
        uint32_t savedOffset = 0;
        int savedByte = 0;
        LevelLights cfg;
        // A device that is not a Winwing one (the Saitek X52's LEDs): whether it is there, its level (0..255) and whether its i is
        // dark; a level of -1 gives it its own back. Called on the lights' thread. The pattern plays on the i only, the level is
        // steady (x52LevelFor).
        std::function<bool()> isOpen;
        std::function<bool(int level, bool iDark)> send;
    };
    // The panel lights' power (switch and dimmer together: the potentiometer's number differs between aircraft, this does not), and
    // whether they are on: off (by day) leaves every level as it is.
    static constexpr const char* kPanelLights = "(A:LIGHT PANEL POWER SETTING:1, Percent)";
    static constexpr const char* kPanelOn = "(A:LIGHT PANEL, Bool)";

    DynamicLights(sim::SimBridge& bridge, haptics::WinwingHidManager& winwing);
    ~DynamicLights();  // stops, and gives the devices their own colours back

    void setConfig(std::vector<Device> devices, bool enabled);
    // The buttons held down now that wait for their hold time (Engine::holding): their LED flashes until the binding runs.
    void setHoldingSource(std::function<std::vector<input::InputId>()> source);
    void setLevelConfig(std::vector<LevelDevice> devices);
    int levelNow(const std::string& key, std::string* why = nullptr) const;  // 0..255 shown now; -1 not running
    bool running(const std::string& key) const;                       // the device shows dynamic lights now
    void setEditing(const std::string& key, bool editing);            // the Lights page previews colours on it: wait meanwhile
    void reloadSaved(const std::string& key);                         // its stored colours changed (a save on the Lights page)
    std::vector<std::optional<LightRgb>> shown(const std::string& key) const;  // what it shows live (empty: not running)
    // The colour of one LED for the values given (variable -> value; a variable not there reads 0). Used by the thread and the tests.
    static LightRgb colourFor(const Led& led, const LightRgb& saved, const std::map<std::string, double>& values) {
        for (const auto& s : led.states) {
            if (s.variable.empty()) continue;
            auto it = values.find(s.variable);
            const double v = it == values.end() ? 0.0 : it->second;
            if ((v != 0.0) != s.invert) return {s.r, s.g, s.b, s.level};
        }
        if (led.otherwise == "saved") return saved;
        if (led.otherwise == "colour") return led.other;
        return {0, 0, 0, 0};  // off
    }

    // A pattern's brightness at a time (0..1), and a level light's value (0..255) for the values given; `why` says which condition.
    static double patternAt(const std::string& pattern, double seconds, int strobeRate = 45);
    static int levelFor(const LevelLights& cfg, const std::map<std::string, double>& values, double seconds, std::string* why = nullptr);
    // The X52: the level of the first true condition, steady, and whether its pattern has the i dark now (below half).
    static int x52LevelFor(const LevelLights& cfg, const std::map<std::string, double>& values, double seconds, bool& iDark,
                           std::string* why = nullptr);

private:
    struct LevelRun {
        bool live = false, wasOpen = false, blink = false;
        int saved = 255, sent = -1;
    };
    std::vector<LevelDevice> levelDevices_;                 // guarded by m_
    std::map<std::string, LevelRun> levelRuns_;             // thread only
    std::map<std::string, std::pair<int, std::string>> levelNow_;  // guarded by m_
    std::chrono::steady_clock::time_point nextStep_{}, lastReady_{};
    bool animating_ = false, idle_ = true;  // guarded by m_: how long the thread may sleep
    uint64_t configGen_ = 0;                // guarded by m_: bumped by every setConfig / setLevelConfig / setEditing / reloadSaved
    // the thread's own copy of the configuration, taken when configGen_ changed
    uint64_t seenGen_ = ~0ull;
    std::vector<Device> cfgDevices_;
    std::vector<LevelDevice> cfgLevels_;
    bool cfgEnabled_ = true;
    std::set<std::string> cfgEditing_;
    std::vector<std::string> cfgVars_;
    void levelStep(bool simReady, bool enabled, const std::map<std::string, double>& values);
    struct Run {
        bool live = false, wasOpen = false, savedOk = false, fromBase = false;
        int originalMode = -1;
        std::vector<LightRgb> saved;
        std::vector<std::optional<LightRgb>> shown;
        std::chrono::steady_clock::time_point retryAt{};
    };
    void loop();
    void step();
    void endLive(const Device& d, Run& r);

    sim::SimBridge& bridge_;
    haptics::WinwingHidManager& winwing_;
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::vector<Device> devices_;
    bool enabled_ = true;
    std::set<std::string> editing_, reload_;
    std::map<std::string, Run> runs_;                                   // thread only
    std::map<std::string, std::vector<std::optional<LightRgb>>> shown_;  // guarded by m_
    std::vector<std::string> watched_;                                  // thread only
    std::function<std::vector<input::InputId>()> holdingSource_;        // guarded by m_
    bool flashOn_ = false;                                              // thread only: the flash of a held key, toggled every tick
    std::atomic<bool> stop_{false};
    std::thread thread_;
};

inline double DynamicLights::patternAt(const std::string& pattern, double s, int strobeRate) {
    if (pattern == "breathing") return 0.5 - 0.5 * std::cos(s * 2 * M_PI / 3.0);
    if (pattern == "strobe" || pattern == "strobe_single") {  // anticollision lights: 40 to 100 cycles a minute; Airbus double-flash
        const double p = std::fmod(s, 60.0 / std::clamp(strobeRate, 40, 100));
        return p < 0.06 || (pattern == "strobe" && p > 0.16 && p < 0.22) ? 1.0 : 0.0;
    }
    if (pattern == "beacon") {
        const double p = std::fmod(s, 1.5);
        return p < 0.35 ? std::sin(p / 0.35 * M_PI) : 0.0;
    }
    if (pattern == "fast_flash") return std::fmod(s, 0.25) < 0.125 ? 1.0 : 0.0;
    if (pattern == "stall_airbus") {  // measured on the A320's stall alert: STALL, STALL (0.37 s, fading), the cricket (1 s at 8.3 Hz); every 2.75 s
        const double p = std::fmod(s, 2.75);
        if (p < 0.37) return 1.0 - 0.7 * p / 0.37;
        if (p >= 0.62 && p < 0.99) return 1.0 - 0.7 * (p - 0.62) / 0.37;
        if (p >= 1.37 && p < 2.37) return std::fmod(p - 1.37, 0.12) < 0.06 ? 1.0 : 0.15;
        return 0.0;
    }
    if (pattern == "warning_airbus") return 1.0 - 0.75 * std::fmod(s, 0.25) / 0.25;  // the continuous repetitive chime: a strike every 0.25 s
    return 1.0;  // steady
}

inline int DynamicLights::levelFor(const LevelLights& cfg, const std::map<std::string, double>& values, double seconds, std::string* why) {
    auto value = [&](const std::string& v) { auto it = values.find(v); return it == values.end() ? 0.0 : it->second; };
    const LevelLightRule* hit = nullptr;
    for (const auto& r : cfg.rules)
        if (r.on && !r.variable.empty() && value(r.variable) != 0.0) {
            hit = &r;
            break;
        }
    double base;
    std::string pattern = "steady";
    if (hit) {
        base = hit->level / 100.0;
        pattern = hit->pattern;
        if (why) *why = hit->name;
    } else if (cfg.otherwise == "steady") {
        base = cfg.otherLevel / 100.0;
        if (why) *why = "Otherwise";
    } else {
        if (why) *why = "Otherwise: off";
        return 0;
    }
    double scale = 1.0;
    auto on = values.find(kPanelOn);
    const bool alert = pattern == "fast_flash" || pattern == "stall_airbus" || pattern == "warning_airbus";
    if (cfg.followPanel && !alert && on != values.end() && on->second != 0.0) {  // alerts always at full brightness
        auto it = values.find(kPanelLights);
        const double panel = it == values.end() ? 100.0 : it->second;
        scale = std::max<double>(cfg.lowest, std::clamp(panel, 0.0, 100.0)) / 100.0;
    }
    return static_cast<int>(std::lround(255.0 * std::clamp(base * patternAt(pattern, seconds, cfg.strobeRate) * scale, 0.0, 1.0)));
}

inline int DynamicLights::x52LevelFor(const LevelLights& cfg, const std::map<std::string, double>& values, double seconds, bool& iDark,
                                      std::string* why) {
    auto value = [&](const std::string& v) { auto it = values.find(v); return it == values.end() ? 0.0 : it->second; };
    iDark = false;
    for (const auto& r : cfg.rules)  // the first true condition, as levelFor
        if (r.on && !r.variable.empty() && value(r.variable) != 0.0) {
            iDark = patternAt(r.pattern, seconds, cfg.strobeRate) < 0.5;
            break;
        }
    LevelLights steady = cfg;
    for (auto& r : steady.rules) r.pattern = "steady";
    return levelFor(steady, values, 0.0, why);
}

}  // namespace lr::app
