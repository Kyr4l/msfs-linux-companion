// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "app/Profile.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>

#include <nlohmann/json.hpp>

#include "mcdu/McduProtocol.hpp"
#include "sim/AircraftId.hpp"
#include "util/AtomicFile.hpp"
#include "util/Log.hpp"

namespace lr::app {

using nlohmann::json;

const char* actionKindName(ActionKind k) {
    switch (k) {
        case ActionKind::SimEvent: return "sim_event";
        case ActionKind::HEvent: return "h_event";
        case ActionKind::LVarSet: return "lvar_set";
        case ActionKind::LVarToggle: return "lvar_toggle";
        case ActionKind::CalcCode: return "calc_code";
        case ActionKind::InputEvent: return "input_event";
        case ActionKind::InputEventToggle: return "input_event_toggle";
        case ActionKind::Delay: return "delay";
        case ActionKind::Plugin: return "plugin";
    }
    return "sim_event";
}

const char* actionKindLabel(ActionKind k) {
    switch (k) {
        case ActionKind::SimEvent: return "K: sim event";
        case ActionKind::HEvent: return "H: event";
        case ActionKind::LVarSet: return "L: set variable";
        case ActionKind::LVarToggle: return "L: toggle variable";
        case ActionKind::CalcCode: return "Calculator code";
        case ActionKind::InputEvent: return "B: set input";
        case ActionKind::InputEventToggle: return "B: toggle input";
        case ActionKind::Delay: return "Wait";
        case ActionKind::Plugin: return "Plugin command";
    }
    return "?";
}

bool actionKindFromName(const std::string& s, ActionKind& out) {
    for (ActionKind k : {ActionKind::SimEvent, ActionKind::HEvent, ActionKind::LVarSet, ActionKind::LVarToggle, ActionKind::CalcCode,
                         ActionKind::InputEvent, ActionKind::InputEventToggle, ActionKind::Delay, ActionKind::Plugin}) {
        if (s == actionKindName(k)) { out = k; return true; }
    }
    return false;
}

bool actionNeedsMobiFlight(ActionKind k) {
    return k != ActionKind::SimEvent && k != ActionKind::InputEvent && k != ActionKind::InputEventToggle && k != ActionKind::Delay && k != ActionKind::Plugin;
}

static std::string num(double v) {
    char buf[64];
    if (std::fabs(v - std::round(v)) < 1e-9) snprintf(buf, sizeof buf, "%lld", static_cast<long long>(std::llround(v)));
    else snprintf(buf, sizeof buf, "%g", v);
    return buf;
}

std::string Action::describe() const {
    switch (kind) {
        case ActionKind::SimEvent: return "K:" + name + (value != 0 ? " " + num(value) : "");
        case ActionKind::HEvent: return "H:" + name;
        case ActionKind::LVarSet: return "L:" + name + " = " + num(value);
        case ActionKind::LVarToggle: return "L:" + name + " toggle";
        case ActionKind::CalcCode: return "calc: " + name;
        case ActionKind::InputEvent: return "B:" + name + " = " + num(value);
        case ActionKind::InputEventToggle: return "B:" + name + (value > 2 ? " cycle " + num(value) : std::string(" toggle"));
        case ActionKind::Delay: return "wait " + num(value) + " ms";
        case ActionKind::Plugin: return "plugin: " + name + (value != 0 ? " " + num(value) : "");
    }
    return name;
}

bool AxisCalibration::valid() const {
    const bool rev = idle > mil;  // the direction of the dry range; a lever mounted the other way round reads descending
    auto n = [rev](double x) { return rev ? 1.0 - x : x; };
    const double c = n(cutoff), i = n(idle), m = n(mil), a = n(ab);
    if (i < 0.0 || m > 1.0 || snap < 0.0) return false;
    if (m - i < (idleBtn >= 0 ? 0.05 : 0.1)) return false;       // the dry range must exist
    if (idleBtn < 0 && snap >= (m - i) / 2) return false;         // an idle band that swallows it
    if (cutoffBtn < 0 && (c < 0.0 || i - c < 0.01)) return false;  // cut-off judged from the position: before idle
    if (abBtn < 0 && (a > 1.0 || a - m < 0.01)) return false;      // afterburner judged from the position: after the dry range
    return true;
}

const AxisCalibration* Settings::calibrationFor(const input::InputId& axis) const {
    for (const auto& c : calibrations)
        if (c.device == axis.device && c.code == axis.code) return &c;
    return nullptr;
}

void Settings::setCalibration(const AxisCalibration& c) {
    for (auto& x : calibrations)
        if (x.device == c.device && x.code == c.code) { x = c; return; }
    calibrations.push_back(c);
}

void Settings::clearCalibration(const input::InputId& axis) {
    calibrations.erase(std::remove_if(calibrations.begin(), calibrations.end(),
                                      [&](const AxisCalibration& c) { return c.device == axis.device && c.code == axis.code; }),
                       calibrations.end());
}

// "4098:bc2a" of "4098:bc2a:Name"; empty when the key has no vendor:product or it is 0000:0000 (a virtual device: only its name tells it apart)
static std::string vendorProduct(const std::string& key) {
    if (key.size() < 10 || key[4] != ':' || key[9] != ':' || key.compare(0, 9, "0000:0000") == 0) return {};
    return key.substr(0, 9);
}

// Whether two keys of the same vendor:product can be one device that changed its name. The kernel names a USB device "<manufacturer>
// <product>": a firmware update changed the manufacturer ("Winwing" -> "WINCTRL"), the product stayed. A left and a right stick that
// share a vendor:product differ in the product ("... Joystick L" / "... Joystick R"): never one device.
static bool sameProduct(const std::string& a, const std::string& b) {
    auto name = [](const std::string& k) { return k.size() > 10 ? k.substr(10) : std::string(); };
    auto product = [](const std::string& n) { const size_t sp = n.find(' '); return sp == std::string::npos ? std::string() : n.substr(sp + 1); };
    const std::string na = name(a), nb = name(b), pa = product(na), pb = product(nb);
    return (!pa.empty() && pa == pb) || (!pa.empty() && pa == nb) || (!pb.empty() && na == pb);  // the manufacturer changed, came or went
}

// Moves the bindings of device `from` to `to`. One made again under the new name wins over the old one: kept both, one press would
// act twice (a toggle twice: nothing).
template <class B>
static void moveBindings(std::vector<B>& bindings, const std::string& from, const std::string& to) {
    std::vector<input::InputId> already;
    for (const auto& b : bindings) if (b.input.device == to) already.push_back(b.input);
    bindings.erase(std::remove_if(bindings.begin(), bindings.end(), [&](const B& b) {
        if (b.input.device != from) return false;
        input::InputId id = b.input;
        id.device = to;
        return std::find(already.begin(), already.end(), id) != already.end();
    }), bindings.end());
    for (auto& b : bindings) if (b.input.device == from) b.input.device = to;
}

std::vector<DeviceRename> adoptRenamedDevices(Settings& s, const std::vector<std::string>& plugged) {
    std::vector<DeviceRename> out;
    for (const auto& now : plugged) {
        const std::string vp = vendorProduct(now);
        if (vp.empty()) continue;
        // two plugged devices of that vendor:product: which one an old name was is not known
        if (std::count_if(plugged.begin(), plugged.end(), [&](const std::string& k) { return vendorProduct(k) == vp; }) > 1) continue;
        auto stale = [&](const std::string& k) {
            return k != now && vendorProduct(k) == vp && sameProduct(k, now) && std::find(plugged.begin(), plugged.end(), k) == plugged.end();
        };
        std::vector<std::string> old;
        auto note = [&](const std::string& k) { if (stale(k) && std::find(old.begin(), old.end(), k) == old.end()) old.push_back(k); };
        for (const auto& p : s.profiles) for (const auto& b : p.bindings) note(b.input.device);
        for (const auto& c : s.calibrations) note(c.device);
        for (const auto& b : s.desktop.bindings) note(b.input.device);
        for (const auto& gp : s.gamepad.profiles) for (const auto& b : gp.bindings) note(b.input.device);
        for (const auto& from : old) {
            for (auto& p : s.profiles) moveBindings(p.bindings, from, now);
            moveBindings(s.desktop.bindings, from, now);
            for (auto& gp : s.gamepad.profiles)  // one binding per pad control: nothing to merge
                for (auto& b : gp.bindings) if (b.input.device == from) b.input.device = now;
            // a lever calibrated again under the new name keeps that calibration
            std::vector<int> calibratedNow;
            for (const auto& c : s.calibrations) if (c.device == now) calibratedNow.push_back(c.code);
            s.calibrations.erase(std::remove_if(s.calibrations.begin(), s.calibrations.end(), [&](const AxisCalibration& c) {
                return c.device == from && std::find(calibratedNow.begin(), calibratedNow.end(), c.code) != calibratedNow.end();
            }), s.calibrations.end());
            for (auto& c : s.calibrations) if (c.device == from) c.device = now;
            out.push_back({from, now});
        }
    }
    return out;
}

Profile* Settings::active() {
    for (auto& p : profiles)
        if (p.name == activeProfile) return &p;
    return profiles.empty() ? nullptr : &profiles.front();
}

const Profile* Settings::active() const {
    for (const auto& p : profiles)
        if (p.name == activeProfile) return &p;
    return profiles.empty() ? nullptr : &profiles.front();
}

Profile& Settings::ensureActive() {
    if (profiles.empty()) { Profile first; first.name = "A32NX"; profiles.push_back(first); }
    Profile* p = active();
    if (!p) p = &profiles.front();
    activeProfile = p->name;
    return *p;
}

// NaN and infinity would be written as null, which the next load refuses (and with it the whole file): a number the user typed as 1e999 is 0.
static double finiteOr0(double v) { return std::isfinite(v) ? v : 0.0; }

static json toJson(const Action& a) {
    return json{{"kind", actionKindName(a.kind)}, {"name", a.name}, {"value", finiteOr0(a.value)}};
}

// An action of a kind this build does not know (a file written by a newer one) is left out: reading it as the default kind would send
// something the user never bound.
static std::optional<Action> actionFromJson(const json& j) {
    Action a;
    const std::string kind = j.value("kind", "sim_event");
    if (!actionKindFromName(kind, a.kind)) {
        LOG_WARN("Config: an action of the unknown kind \"%s\" was skipped", kind.c_str());
        return std::nullopt;
    }
    a.name = j.value("name", "");
    a.value = j.value("value", 0.0);
    return a;
}

static void readActions(const json& list, std::vector<Action>& into) {
    for (const auto& a : list)
        if (auto action = actionFromJson(a)) into.push_back(*action);
}

static json toJson(const AxisConfig& c) {
    json j{{"mode", c.mode == AxisMode::Steps ? "steps" : "value"}, {"invert", c.invert},
           {"in_min", finiteOr0(c.inMin)}, {"in_max", finiteOr0(c.inMax)}, {"out_min", finiteOr0(c.outMin)}, {"out_max", finiteOr0(c.outMax)},
           {"integer", c.integer}, {"min_interval_ms", c.minIntervalMs}, {"step_percent", finiteOr0(c.stepPercent)}};
    // omitted while they are the defaults and the gates are off (files of plain axes stay as before); kept once set, even when the gates
    // are switched off, so switching them on again finds the values where they were left
    const AxisDetents defaults;
    if (c.detents.enabled || c.detents.outCutoff != defaults.outCutoff || c.detents.outIdle != defaults.outIdle || c.detents.outMil != defaults.outMil ||
        c.detents.top != defaults.top || !c.detents.stages.empty()) {
        json d{{"enabled", c.detents.enabled}, {"out_cutoff", finiteOr0(c.detents.outCutoff)}, {"out_idle", finiteOr0(c.detents.outIdle)},
               {"out_mil", finiteOr0(c.detents.outMil)}};
        // schema 5; an older build ignores them and reads the lever as idle-to-max without stages
        if (c.detents.top == LeverTop::Full) d["top"] = "full";
        if (!c.detents.stages.empty()) {
            json stages = json::array();
            for (const auto& st : c.detents.stages)
                stages.push_back(json{{"name", st.name}, {"at", finiteOr0(st.at)}, {"value", finiteOr0(st.value)}, {"band", finiteOr0(st.band)}});
            d["stages"] = stages;
        }
        j["detents"] = d;
    }
    return j;
}

static AxisConfig axisFromJson(const json& j) {
    AxisConfig c;
    c.mode = j.value("mode", "value") == "steps" ? AxisMode::Steps : AxisMode::Value;
    c.invert = j.value("invert", false);
    c.inMin = j.value("in_min", 0.0);
    c.inMax = j.value("in_max", 1.0);
    c.outMin = j.value("out_min", 0.0);
    c.outMax = j.value("out_max", 100.0);
    c.integer = j.value("integer", true);
    c.minIntervalMs = j.value("min_interval_ms", 40);
    c.stepPercent = j.value("step_percent", 5.0);
    if (j.contains("detents") && j["detents"].is_object()) {
        const json& d = j["detents"];
        c.detents.enabled = d.value("enabled", false);
        c.detents.outCutoff = d.value("out_cutoff", c.detents.outCutoff);
        c.detents.outIdle = d.value("out_idle", c.detents.outIdle);
        c.detents.outMil = d.value("out_mil", c.detents.outMil);
        c.detents.top = d.contains("top") && d["top"].is_string() && d["top"].get<std::string>() == "full" ? LeverTop::Full : LeverTop::Max;
        if (d.contains("stages") && d["stages"].is_array())
            for (const auto& sj : d["stages"]) {
                if (!sj.is_object()) continue;  // a broken stage is skipped, not the whole file
                LeverStage st;
                auto num = [&](const char* key, double fallback) { return sj.contains(key) && sj[key].is_number() ? sj[key].get<double>() : fallback; };
                st.name = sj.contains("name") && sj["name"].is_string() ? sj["name"].get<std::string>() : "";
                st.at = std::clamp(num("at", st.at), 0.0, 1.0);
                st.value = num("value", st.value);
                st.band = std::clamp(num("band", st.band), 0.0, 0.5);
                c.detents.stages.push_back(st);
            }
    }
    if (c.inMax <= c.inMin) { c.inMin = 0.0; c.inMax = 1.0; }
    if (c.stepPercent < 0.5) c.stepPercent = 0.5;
    return c;
}

static json toJson(const Binding& b) {
    json press = json::array(), release = json::array();
    for (const auto& a : b.onPress) press.push_back(toJson(a));
    for (const auto& a : b.onRelease) release.push_back(toJson(a));
    json out = json{
        {"label", b.label},
        {"input", {{"device", b.input.device}, {"kind", input::kindName(b.input.kind)}, {"code", b.input.code}, {"dir", b.input.dir}}},
        {"on_press", press},
        {"on_release", release},
        {"repeat", b.repeat},
        {"repeat_delay_ms", b.repeatDelayMs},
        {"repeat_interval_ms", b.repeatIntervalMs},
        {"enabled", b.enabled},
    };
    if (b.input.kind == input::InputKind::Axis) out["axis"] = toJson(b.axis);  // omitted for buttons/hats: files stay as before
    if (!b.group.empty()) out["group"] = b.group;  // omitted when empty: files stay as before
    if (b.holdMs > 0) out["hold_ms"] = b.holdMs;    // likewise
    if (b.allowTwice) out["allow_twice"] = true;    // likewise
    const bool hasZoneActions = !b.onCutoff.empty() || !b.onCutoffLeave.empty() || !b.onAfterburner.empty() || !b.onAfterburnerLeave.empty();
    if ((b.axis.detents.enabled || hasZoneActions) && b.input.kind == input::InputKind::Axis) {
        auto list = [](const std::vector<Action>& v) { json a = json::array(); for (const auto& x : v) a.push_back(toJson(x)); return a; };
        out["zone_actions"] = json{{"cutoff", list(b.onCutoff)}, {"cutoff_leave", list(b.onCutoffLeave)},
                                   {"afterburner", list(b.onAfterburner)}, {"afterburner_leave", list(b.onAfterburnerLeave)}};
    }
    if (b.cutoffMode == ZoneMode::Reverse && b.input.kind == input::InputKind::Axis) {  // left out otherwise: files stay as before
        const ReverseZone& r = b.reverse;
        out["cutoff_zone"] = json{{"mode", "reverse"}, {"engine", r.engine}, {"other_engines", r.others}, {"toggle_event", r.toggleEvent},
                                  {"reversed", r.reversedCode}, {"axis_event", r.axisEvent}, {"amount", finiteOr0(r.amount)},
                                  {"idle", finiteOr0(r.idle)}, {"ground_only", r.groundOnly}};
    }
    if (!b.recipe.empty()) out["recipe"] = b.recipe;
    if (b.light) {  // only for a button that has one
        auto hex = [](uint8_t r, uint8_t g, uint8_t bl) {
            char h[8];
            snprintf(h, sizeof h, "#%02x%02x%02x", r, g, bl);
            return std::string(h);
        };
        json states = json::array();
        for (const auto& s : b.light->states)
            states.push_back({{"name", s.name}, {"variable", s.variable}, {"invert", s.invert}, {"color", hex(s.r, s.g, s.b)}, {"level", s.level}});
        out["light"] = json{{"preset", b.light->preset}, {"states", states}, {"otherwise", b.light->otherwise},
                            {"color", hex(b.light->r, b.light->g, b.light->b)}, {"level", b.light->level}};
    }
    return out;
}

static Binding bindingFromJson(const json& j) {
    Binding b;
    b.label = j.value("label", "");
    if (j.contains("input")) {
        const json& i = j["input"];
        b.input.device = i.value("device", "");
        b.input.kind = input::kindFromName(i.value("kind", "button"));
        b.input.code = i.value("code", 0);
        b.input.dir = i.value("dir", 0);
    }
    readActions(j.value("on_press", json::array()), b.onPress);
    readActions(j.value("on_release", json::array()), b.onRelease);
    if (j.contains("axis")) b.axis = axisFromJson(j["axis"]);
    if (j.contains("zone_actions") && j["zone_actions"].is_object()) {
        const json& z = j["zone_actions"];
        auto read = [&z](const char* key, std::vector<Action>& into) { readActions(z.value(key, json::array()), into); };
        read("cutoff", b.onCutoff);
        read("cutoff_leave", b.onCutoffLeave);
        read("afterburner", b.onAfterburner);
        read("afterburner_leave", b.onAfterburnerLeave);
    }
    if (j.contains("cutoff_zone") && j["cutoff_zone"].is_object() && j["cutoff_zone"].value("mode", "") == "reverse") {
        const json& z = j["cutoff_zone"];
        ReverseZone& r = b.reverse;
        auto num = [&z](const char* key, double fallback) { return z.contains(key) && z[key].is_number() ? z[key].get<double>() : fallback; };
        auto str = [&z](const char* key, const std::string& fallback) { return z.contains(key) && z[key].is_string() ? z[key].get<std::string>() : fallback; };
        b.cutoffMode = ZoneMode::Reverse;
        r.engine = std::clamp(static_cast<int>(num("engine", r.engine)), 1, 8);
        r.others.clear();
        if (z.contains("other_engines") && z["other_engines"].is_array()) {
            for (const auto& e : z["other_engines"])
                if (e.is_number() && e.get<double>() >= 1 && e.get<double>() <= 8 && static_cast<int>(e.get<double>()) != r.engine &&
                    r.others.size() < 8)
                    r.others.push_back(static_cast<int>(e.get<double>()));
        } else if (const int other = static_cast<int>(num("other_engine", 0)); other >= 1 && other <= 8 && other != r.engine) {
            r.others.push_back(other);  // files from 0.9.28 and before: one other lever
        }
        r.toggleEvent = str("toggle_event", r.toggleEvent);
        r.reversedCode = str("reversed", r.reversedCode);
        r.axisEvent = str("axis_event", r.axisEvent);
        r.amount = num("amount", r.amount);
        r.idle = num("idle", r.idle);
        r.groundOnly = z.contains("ground_only") && z["ground_only"].is_boolean() ? z["ground_only"].get<bool>() : r.groundOnly;
    }
    b.recipe = j.value("recipe", "");
    b.group = j.value("group", "");
    b.repeat = j.value("repeat", false);
    b.repeatDelayMs = j.value("repeat_delay_ms", 400);
    b.repeatIntervalMs = j.value("repeat_interval_ms", 100);
    b.holdMs = std::max(0, j.value("hold_ms", 0));
    b.allowTwice = j.value("allow_twice", false);
    b.enabled = j.value("enabled", true);
    if (j.contains("light") && j["light"].is_object()) {
        const json& l = j["light"];
        auto colour = [](const json& o, uint8_t& r, uint8_t& g, uint8_t& bl, uint8_t& level) {
            const std::string h = o.value("color", "#000000");
            if (h.size() == 7 && h[0] == '#') {
                const unsigned long v = std::strtoul(h.c_str() + 1, nullptr, 16);
                r = static_cast<uint8_t>(v >> 16), g = static_cast<uint8_t>(v >> 8), bl = static_cast<uint8_t>(v);
            }
            level = static_cast<uint8_t>(std::clamp(o.value("level", 230), 0, 255));
        };
        BindingLight light;
        light.preset = l.value("preset", "");
        for (const auto& s : l.value("states", json::array())) {
            if (!s.is_object() || light.states.size() >= 16) continue;  // bounded: one state per ECAM page fits
            BindingLightState st;
            st.name = s.value("name", "");
            st.variable = s.value("variable", "");
            st.invert = s.value("invert", false);
            colour(s, st.r, st.g, st.b, st.level);
            light.states.push_back(st);
        }
        light.otherwise = l.value("otherwise", "off");
        if (light.otherwise != "off" && light.otherwise != "saved" && light.otherwise != "colour") light.otherwise = "off";
        colour(l, light.r, light.g, light.b, light.level);
        b.light = light;
    }
    return b;
}

std::string bindingFingerprint(const Binding& b) { return toJson(b).dump(); }

LevelLights defaultLevelLights() {
    LevelLights l;
    l.rules = {{true, "Stall warning", kStallWarningCode, "stall_airbus", 100},
               {true, "Overspeed", "(A:OVERSPEED WARNING, Bool)", "warning_airbus", 100},
               {true, "Strobes", "(A:LIGHT STROBE, Bool)", "strobe_single", 100},
               {true, "Landing lights", "(A:LIGHT LANDING, Bool)", "steady", 100}};
    return l;
}

LevelLights defaultX52LevelLights() {
    LevelLights l;
    l.rules = {{true, "Stall warning", kStallWarningCode, "stall_airbus", 100},
               {true, "Overspeed", "(A:OVERSPEED WARNING, Bool)", "warning_airbus", 100},
               {true, "Master warning (A32NX)", "A32NX_MASTER_WARNING", "warning_airbus", 100},
               {true, "Master warning (iniBuilds)", "INI_MASTER_WARNING_CAPT_TOP", "warning_airbus", 100},
               {false, "Autopilot off (airborne)", kX52ApOffCode, "beacon", 100}};
    l.otherwise = "steady";  // the buttons stay lit as usual
    l.otherLevel = 100;
    return l;
}

static json levelLightsJson(const std::map<std::string, LevelLights>& m) {
    json out = json::object();
    for (const auto& [dev, l] : m) {
        json rules = json::array();
        for (const auto& r : l.rules)
            rules.push_back({{"on", r.on}, {"name", r.name}, {"variable", r.variable}, {"pattern", r.pattern}, {"level", r.level}});
        out[dev] = {{"rules", rules}, {"otherwise", l.otherwise}, {"other_level", l.otherLevel}, {"follow_panel", l.followPanel}, {"lowest", l.lowest},
                    {"strobe_rate", l.strobeRate}};
    }
    return out;
}

static json fcuReadingsJson(const fcu::Readings& m) {
    json out = json::object();
    for (const auto& [part, r] : m) {
        json rj{{"var", r.var}};
        if (!r.code.empty()) rj["code"] = r.code;
        if (r.useCode) rj["use_code"] = true;
        if (r.test != fcu::LampTest::NotZero) rj["test"] = r.test == fcu::LampTest::Equal ? "equal" : "above";
        if (r.value != 0) rj["value"] = finiteOr0(r.value);
        out[part] = rj;
    }
    return out;
}

static fcu::Readings fcuReadingsFromJson(const json& j) {
    fcu::Readings out;
    if (!j.is_object()) return out;
    for (const auto& [part, v] : j.items()) {
        if (!v.is_object() || !(fcu::isDisplayPart(part) || fcu::isLampPart(part))) continue;
        fcu::Reading r;
        r.var = v.contains("var") && v["var"].is_string() ? v["var"].get<std::string>() : "";
        r.code = v.contains("code") && v["code"].is_string() ? v["code"].get<std::string>() : "";
        r.useCode = v.contains("use_code") && v["use_code"].is_boolean() && v["use_code"].get<bool>();
        const std::string test = v.contains("test") && v["test"].is_string() ? v["test"].get<std::string>() : "";
        r.test = test == "equal" ? fcu::LampTest::Equal : test == "above" ? fcu::LampTest::Above : fcu::LampTest::NotZero;
        r.value = v.contains("value") && v["value"].is_number() ? v["value"].get<double>() : 0.0;
        if (!std::isfinite(r.value)) r.value = 0;
        out[part] = std::move(r);
    }
    return out;
}

static std::map<std::string, LevelLights> levelLightsFromJson(const json& j) {
    std::map<std::string, LevelLights> out;
    if (!j.is_object()) return out;
    for (const auto& [dev, v] : j.items()) {
        if (!v.is_object() || out.size() >= 8) continue;
        LevelLights l;
        for (const auto& r : v.value("rules", json::array())) {
            if (!r.is_object() || l.rules.size() >= 16) continue;
            LevelLightRule rule;
            rule.on = r.value("on", true);
            rule.name = r.value("name", "");
            rule.variable = r.value("variable", "");
            if (rule.variable == kStallWarningOld) rule.variable = kStallWarningCode;
            rule.pattern = r.value("pattern", "steady");
            static const char* const known[] = {"steady", "breathing", "strobe", "strobe_single", "beacon", "fast_flash", "stall_airbus", "warning_airbus"};
            if (std::none_of(std::begin(known), std::end(known), [&](const char* k) { return rule.pattern == k; })) rule.pattern = "steady";
            rule.level = std::clamp(r.value("level", 100), 0, 100);
            l.rules.push_back(rule);
        }
        l.otherwise = v.value("otherwise", "off") == "steady" ? "steady" : "off";
        l.otherLevel = std::clamp(v.value("other_level", 60), 0, 100);
        l.followPanel = v.value("follow_panel", true);
        l.lowest = std::clamp(v.value("lowest", 10), 0, 100);
        l.strobeRate = std::clamp(v.value("strobe_rate", 45), 40, 100);
        out[dev] = l;
    }
    return out;
}

bool axisEventRange(const std::string& eventName, double& lo, double& hi) {
    std::string n = eventName;
    if (n.rfind("K:", 0) == 0) n.erase(0, 2);
    auto ends = [&](const char* suffix) { return n.size() >= strlen(suffix) && n.compare(n.size() - strlen(suffix), strlen(suffix), suffix) == 0; };
    if (ends("_AXIS_SET_EX1")) { lo = -16384; hi = 16383; return true; }
    if (n.rfind("AXIS_", 0) == 0 && ends("_SET")) { lo = -16383; hi = 16383; return true; }
    return false;
}

bool axisRangeLooksWrong(const AxisConfig& axis, double lo, double hi) {
    if (axis.mode != AxisMode::Value) return false;
    return (hi - lo) >= 1000 && std::fabs(axis.outMax - axis.outMin) < 1000;
}

bool loadSettings(const std::string& path, Settings& out, std::string& err) {
    std::ifstream in(path);
    if (!in) { err = "cannot open " + path; return false; }
    json j;
    try {
        in >> j;
        Settings s;
        s.loadedVersion = j.value("version", 1);
        s.host = j.value("host", s.host);
        s.port = std::clamp(j.value("port", s.port), 0, 65535);  // the bridge takes a 16-bit port: 70000 would become 4464
        s.autoConnect = j.value("auto_connect", s.autoConnect);
        s.guideAutodetect = j.value("guide_autodetect", s.guideAutodetect);
        if (j.contains("ui_scale") && j["ui_scale"].is_number()) s.uiScale = std::clamp(j["ui_scale"].get<double>(), 0.75, 2.0);
        if (j.contains("ui_theme") && j["ui_theme"].is_string()) s.uiTheme = j["ui_theme"].get<std::string>();
        if (j.contains("ui_density") && j["ui_density"].is_string()) s.uiDensity = j["ui_density"].get<std::string>();
        if (j.contains("idle_fps") && j["idle_fps"].is_number_integer()) s.idleFps = std::clamp(j["idle_fps"].get<int>(), 1, 30);
        s.themeFromProfile = j.contains("theme_from_profile") && j["theme_from_profile"].is_boolean() && j["theme_from_profile"].get<bool>();
        s.activeProfile = j.value("active_profile", "");
        if (j.contains("bindings_view") && j["bindings_view"].is_object()) {
            const json& v = j["bindings_view"];
            const std::string by = v.value("group_by", "none");
            s.bindingsGroupBy = by == "device" ? BindingsGroupBy::Device : by == "type" ? BindingsGroupBy::InputType : by == "custom" ? BindingsGroupBy::Custom : BindingsGroupBy::None;
            s.bindingsAutoSort = v.value("auto_sort", false);
        }
        for (const auto& cj : j.value("calibrations", json::array())) {
            AxisCalibration c;
            c.device = cj.value("device", "");
            c.code = cj.value("code", 0);
            c.cutoff = cj.value("cutoff", c.cutoff);
            c.idle = cj.value("idle", c.idle);
            c.mil = cj.value("mil", c.mil);
            c.ab = cj.value("ab", c.ab);
            c.snap = cj.value("snap", c.snap);
            c.cutoffBtn = cj.value("cutoff_btn", -1);
            c.idleBtn = cj.value("idle_btn", -1);
            c.milBtn = cj.value("mil_btn", -1);
            c.abBtn = cj.value("ab_btn", -1);
            if (!c.device.empty()) s.calibrations.push_back(c);
        }
        if (j.contains("haptics")) {
            const json& h = j["haptics"];
            s.haptics.enabled = h.value("enabled", false);
            s.haptics.master = h.value("master", 1.0f);
            const json rulesJ = h.value("rules", json::object());
            for (const auto& [id, rj] : rulesJ.items()) {
                haptics::RuleConfig rc;
                rc.enabled = rj.value("enabled", true);
                rc.gain = rj.value("gain", 1.0f);
                s.haptics.rules[id] = rc;
            }
            const json devicesJ = h.value("devices", json::object());
            for (const auto& [key, dj] : devicesJ.items()) {
                haptics::DeviceConfig dc;
                dc.enabled = dj.value("enabled", true);
                dc.identity.family = dj.value("family", -1);
                dc.identity.left.device = dj.value("left_device", -1);
                dc.identity.left.index = dj.value("left_index", 0);
                dc.identity.right.device = dj.value("right_device", -1);
                dc.identity.right.index = dj.value("right_index", 0);
                s.haptics.devices[key] = dc;
            }
        }
        if (j.contains("plugins") && j["plugins"].is_object()) {
            const json& pl = j["plugins"];
            for (const auto& id : pl.value("disabled", json::array()))
                if (id.is_string()) s.disabledPlugins.push_back(id.get<std::string>());
            const json settings = pl.value("settings", json::object());
            for (const auto& [id, v] : settings.items()) s.pluginSettings[id] = v.dump();
        }
        s.closeToTray = !j.contains("close_to_tray") || !j["close_to_tray"].is_boolean() || j["close_to_tray"].get<bool>();
        s.dynamicLights = j.value("dynamic_lights", true);
        if (j.contains("level_lights")) s.levelLights = levelLightsFromJson(j["level_lights"]);
        if (const std::string t = j.value("tray_icon", ""); t == "light") s.trayIcon = desktop::TrayIcon::Light;
        else if (t == "dark") s.trayIcon = desktop::TrayIcon::Dark;
        if (const auto a = j.find("game_api"); a != j.end() && a->is_object()) {
            s.api.enabled = a->value("enabled", false);
            s.api.port = std::clamp(a->value("port", api::kDefaultPort), 0, 65535);
            s.api.network = a->value("network", false);
            for (const auto& e : a->value("apps", json::array())) {
                if (!e.is_object() || s.api.apps.size() >= api::kMaxApps) continue;
                api::ApiApp app;
                app.name = e.value("name", "");
                app.token = e.value("token", "");
                app.paired = e.value("paired", "");
                for (const auto& sc : e.value("scopes", json::array()))
                    if (sc.is_string()) app.scopes.push_back(sc.get<std::string>());
                if (!app.name.empty() && app.token.size() == 32) s.api.apps.push_back(std::move(app));
            }
        }
        for (const auto& t : j.value("hidden_tabs", json::array()))
            if (t.is_string() && s.hiddenTabs.size() < 64) s.hiddenTabs.push_back(t.get<std::string>());
        if (j.contains("all_panel_tabs") && j["all_panel_tabs"].is_boolean()) s.allPanelTabs = j["all_panel_tabs"].get<bool>();
        if (j.contains("gamepad") && j["gamepad"].is_object()) {
            const json& g = j["gamepad"];
            s.gamepad.enabled = g.value("enabled", false);
            s.gamepad.active = g.value("active", "");
            for (const auto& pj : g.value("profiles", json::array())) {
                if (!pj.is_object() || s.gamepad.profiles.size() >= desktop::kMaxPadProfiles) continue;
                desktop::GamepadProfile gp;
                gp.name = pj.value("name", "");
                if (gp.name.empty()) continue;
                for (const auto& bj : pj.value("bindings", json::array())) {
                    desktop::PadBinding b;
                    if (!bj.is_object() || !desktop::padControlFromId(bj.value("control", ""), b.control) || gp.find(b.control)) continue;
                    b.input.device = bj.value("device", "");
                    b.input.kind = input::kindFromName(bj.value("kind", "button"));
                    b.input.code = bj.value("code", 0);
                    b.input.dir = bj.value("dir", 0);
                    b.invert = bj.value("invert", false);
                    b.deadZone = std::clamp(bj.value("dead_zone", b.deadZone), 0.0, 0.9);
                    b.start = std::clamp(bj.value("start", b.start), 0.0, 1.0);
                    b.end = std::clamp(bj.value("end", b.end), 0.0, 1.0);
                    b.pressAt = std::clamp(bj.value("press_at", b.pressAt), 0.05, 1.0);
                    gp.bindings.push_back(b);
                }
                s.gamepad.profiles.push_back(std::move(gp));
            }
        }
        if (const auto dj = j.find("discord"); dj != j.end() && dj->is_object()) {
            s.discord.enabled = dj->value("enabled", false);
            s.discord.aircraft = dj->value("aircraft", true);
            s.discord.altitude = dj->value("altitude", true);
            s.discord.speed = dj->value("speed", true);
            s.discord.landingRate = dj->value("landing_rate", true);
            s.discord.callsign = dj->value("callsign", false);
            const std::string t = dj->value("timer", "flight");
            s.discord.timer = t == "left" ? desktop::DiscordTimer::Left : t == "off" ? desktop::DiscordTimer::Off : desktop::DiscordTimer::Flight;
        }
        if (j.contains("desktop") && j["desktop"].is_object()) {
            const json& d = j["desktop"];
            s.desktop.enabled = d.value("enabled", false);
            s.desktop.importedFrom = d.value("imported_from", "");
            for (const auto& bj : d.value("bindings", json::array())) {
                if (s.desktop.bindings.size() >= desktop::kMaxBindings) break;
                desktop::Binding b;
                b.label = bj.value("label", "");
                b.input.device = bj.value("device", "");
                b.input.kind = input::kindFromName(bj.value("kind", "button"));
                b.input.code = bj.value("code", 0);
                b.input.dir = bj.value("dir", 0);
                b.side = bj.value("side", 0);
                b.deadZone = std::clamp(bj.value("dead_zone", b.deadZone), 0.0, 0.99);
                b.maxZone = std::clamp(bj.value("max_zone", b.maxZone), 0.01, 1.0);
                b.mouseSpeed = std::clamp(bj.value("mouse_speed", b.mouseSpeed), 1, 300);
                b.wheelSpeed = std::clamp(bj.value("wheel_speed", b.wheelSpeed), 1, 100);
                const std::string axisMode = bj.value("mode", "normal"), mouseCurve = bj.value("curve", "precision");
                b.mode = axisMode == "negative" ? desktop::AxisMode::Negative : axisMode == "positive" ? desktop::AxisMode::Positive : axisMode == "negativehalf" ? desktop::AxisMode::NegativeHalf
                         : axisMode == "positivehalf" ? desktop::AxisMode::PositiveHalf : desktop::AxisMode::Normal;
                b.curve = mouseCurve == "linear" ? desktop::MouseCurve::Linear : mouseCurve == "quadratic" ? desktop::MouseCurve::Quadratic : mouseCurve == "cubic" ? desktop::MouseCurve::Cubic
                          : mouseCurve == "quadratic-extreme" ? desktop::MouseCurve::QuadraticExtreme : mouseCurve == "power" ? desktop::MouseCurve::Power : desktop::MouseCurve::EnhancedPrecision;
                b.sensitivity = std::clamp(bj.value("sensitivity", b.sensitivity), 0.001, 1000.0);
                for (const auto& oj : bj.value("outputs", json::array())) {
                    const std::string kind = oj.value("kind", "key");
                    desktop::Output o;
                    o.kind = kind == "mouse_button" ? desktop::OutputKind::MouseButton : kind == "mouse_move" ? desktop::OutputKind::MouseMove : kind == "wheel" ? desktop::OutputKind::Wheel : desktop::OutputKind::Key;
                    o.code = oj.value("code", 0);
                    b.outputs.push_back(o);
                }
                if (!b.input.device.empty() && !b.outputs.empty()) s.desktop.bindings.push_back(std::move(b));
            }
        }
        if (s.gamepad.enabled && s.desktop.enabled) s.gamepad.enabled = false;  // never both (a hand-edited file): the desktop controls win
        bool fcuVoiceApp = false;  // the FCU's own voice app, over an older config's comms_app
        bool fcuOld = false;  // an FCU section without brightness curves (before 0.9.40, it followed the MCDU's levels plus an offset each)
        int fcuOffsets[3] = {0, 0, 0};
        if (j.contains("fcu") && j["fcu"].is_object()) {
            const json& f = j["fcu"];
            desktop::FcuConfig& c = s.fcu;
            auto text = [&f](const char* key, std::string& out) {
                if (const auto it = f.find(key); it != f.end() && it->is_string()) out = it->get<std::string>();
            };
            if (const auto it = f.find("flight_off"); it != f.end() && it->is_array()) {
                c.flightOff.clear();
                for (const auto& v : *it)
                    if (v.is_string() && c.flightOff.size() < 64) c.flightOff.push_back(v.get<std::string>());
            }
            c.flightDisplays = f.value("flight_displays", c.flightDisplays);
            c.aircraftLighting = f.value("aircraft_lighting", c.aircraftLighting);
            text("spd_shows", c.spdShows), text("hdg_shows", c.hdgShows), text("alt_shows", c.altShows), text("vs_shows", c.vsShows);
            text("spd_knob", c.spdKnob), text("hdg_knob", c.hdgKnob), text("alt_knob", c.altKnob), text("vs_knob", c.vsKnob);
            if (const auto it = f.find("buttons"); it != f.end() && it->is_object()) {
                c.buttons.clear();
                for (const auto& [id, fn] : it->items())
                    if (fn.is_string() && c.buttons.size() < 64) c.buttons.emplace_back(id, fn.get<std::string>());
            }
            fcuVoiceApp = f.contains("voice_app");
            text("voice_app", c.voiceApp), text("ping_host", c.pingHost), text("output_lit", c.outputLit), text("output_unlit", c.outputUnlit), text("voice_source", c.voiceSource);
            c.voiceDb = std::clamp(f.value("voice_db", c.voiceDb), -70, -10);
            auto flag = [&f](const char* key, bool fallback) {
                const auto it = f.find(key);
                return it != f.end() && it->is_boolean() ? it->get<bool>() : fallback;
            };
            c.autoBrightness = flag("auto_brightness", flag("follow_mcdu", c.autoBrightness));
            auto curve = [&f](const char* key, std::array<int, 4>& out) {
                const auto it = f.find(key);
                if (it == f.end() || !it->is_array() || it->size() != out.size()) return false;
                for (size_t i = 0; i < out.size(); ++i)
                    if ((*it)[i].is_number_integer()) out[i] = std::clamp((*it)[i].get<int>(), 0, 100);
                return true;
            };
            fcuOld = !(curve("auto_backlight", c.autoBacklight) | curve("auto_screen", c.autoScreen) | curve("auto_lights", c.autoLights));
            const char* offsetKeys[3] = {"backlight_offset", "screen_offset", "lights_offset"};
            for (int i = 0; i < 3; ++i)
                if (const auto it = f.find(offsetKeys[i]); it != f.end() && it->is_number_integer()) fcuOffsets[i] = std::clamp(it->get<int>(), -50, 50);
            c.backlightPercent = std::clamp(f.value("backlight_percent", c.backlightPercent), 0, 100);
            c.screenPercent = std::clamp(f.value("screen_percent", c.screenPercent), 0, 100);
            c.lightsPercent = std::clamp(f.value("lights_percent", c.lightsPercent), 0, 100);
            text("switch_button", c.switchButton);
            c.switchHold = f.value("switch_hold", c.switchHold);
        }
        if (const auto xit = j.find("x52"); xit != j.end() && xit->is_object()) {
            const json& x = *xit;
            desktop::X52Config& c = s.x52;
            auto flag = [&x](const char* key, bool& out) {
                if (const auto it = x.find(key); it != x.end() && it->is_boolean()) out = it->get<bool>();
            };
            auto text = [&x](const char* key, std::string& out) {
                if (const auto it = x.find(key); it != x.end() && it->is_string()) out = it->get<std::string>();
            };
            auto percent = [&x](const char* key, int& out) {
                if (const auto it = x.find(key); it != x.end() && it->is_number_integer()) out = std::clamp(it->get<int>(), 0, 100);
            };
            flag("enabled", c.enabled), flag("baro_inhg", c.baroInHg), flag("zulu_clock", c.zuluClock);
            text("fuel_unit", c.fuelUnit), text("vfr_squawk", c.vfrSquawk);
            if (c.fuelUnit != "gal" && c.fuelUnit != "l" && c.fuelUnit != "kg" && c.fuelUnit != "lb") c.fuelUnit = "gal";
            percent("mfd_percent", c.mfdPercent), percent("led_percent", c.ledPercent);
            if (const auto it = x.find("pages_off"); it != x.end() && it->is_array()) {
                c.pagesOff.clear();
                for (const auto& v : *it)
                    if (v.is_string() && c.pagesOff.size() < 32) c.pagesOff.push_back(v.get<std::string>());
                // 0.9.41a: the PC page split into three; an old "pc" turns all three off
                if (std::find(c.pagesOff.begin(), c.pagesOff.end(), "pc") != c.pagesOff.end()) {
                    c.pagesOff.erase(std::remove(c.pagesOff.begin(), c.pagesOff.end(), "pc"), c.pagesOff.end());
                    for (const char* id : {"pc_sys", "pc_audio", "pc_net"})
                        if (std::find(c.pagesOff.begin(), c.pagesOff.end(), id) == c.pagesOff.end()) c.pagesOff.push_back(id);
                }
            }
            if (const auto it = x.find("led_colors"); it != x.end() && it->is_object()) {
                c.ledColors.clear();
                for (const auto& [id, color] : it->items())
                    if (color.is_string() && c.ledColors.size() < 32) c.ledColors.emplace_back(id, color.get<std::string>());
            }
            if (const auto it = x.find("led_rules"); it != x.end() && it->is_array()) {
                c.ledRules.clear();
                for (const auto& r : *it) {
                    if (!r.is_object() || c.ledRules.size() >= 32) continue;
                    desktop::X52Config::LedRule rule;
                    auto field = [&r](const char* key, std::string& out) {
                        if (const auto f = r.find(key); f != r.end() && f->is_string()) out = f->get<std::string>();
                    };
                    field("led", rule.led), field("code", rule.code), field("on", rule.on), field("off", rule.off);
                    if (!rule.led.empty()) c.ledRules.push_back(std::move(rule));
                }
            }
        }
        if (j.contains("mcdu") && j["mcdu"].is_object()) {
            const json& m = j["mcdu"];
            s.mcdu.screenPercent = std::clamp(m.value("screen_percent", s.mcdu.screenPercent), 10, 100);
            s.mcdu.keysPercent = std::clamp(m.value("keys_percent", s.mcdu.keysPercent), 0, 100);
            s.mcdu.ledPercent = std::clamp(m.value("led_percent", s.mcdu.ledPercent), 0, 100);
            s.mcdu.autoBrightness = m.value("auto_brightness", false);
            auto curve = [&m](const char* key, std::array<int, 4>& c, int lowest) {
                const auto it = m.find(key);
                if (it == m.end() || !it->is_array() || it->size() != c.size()) return;
                for (size_t i = 0; i < c.size(); ++i)
                    if ((*it)[i].is_number_integer()) c[i] = std::clamp((*it)[i].get<int>(), lowest, 100);
            };
            curve("auto_screen", s.mcdu.autoScreen, 5);
            curve("auto_keys", s.mcdu.autoKeys, 0);
            curve("auto_lights", s.mcdu.autoLeds, 0);
            s.mcdu.sleepMinutes = std::clamp(m.value("sleep_minutes", s.mcdu.sleepMinutes), 0, 240);
            {
                const std::string f = m.value("font", s.mcdu.font);
                s.mcdu.font = f == "b612" || f == "aircraft" ? f : "built-in";
            }
            s.mcdu.keyboardLayout = m.value("keyboard_layout", s.mcdu.keyboardLayout);
            s.mcdu.systemLook = m.value("system_look", s.mcdu.systemLook);
            s.mcdu.gpuView = m.value("gpu_view", s.mcdu.gpuView);
            s.mcdu.diskView = m.value("disk_view", s.mcdu.diskView);
            s.mcdu.diskMount = m.value("disk_mount", s.mcdu.diskMount);
            s.mcdu.gpuIndex = std::clamp(m.value("gpu_index", 0), 0, 7);
            s.mcdu.refreshSeconds = std::clamp(m.value("refresh_seconds", s.mcdu.refreshSeconds), 1, 5);
            s.mcdu.clockUtc = m.value("clock_utc", false);
            s.mcdu.clock12h = m.value("clock_12h", false);
            s.mcdu.mediaVolumeAll = m.value("media_volume_all", false);
            s.mcdu.pageStyle = m.value("page_style", std::string("classic")) == "airbus" ? "airbus" : "classic";
            if (const auto k = m.find("switch_key"); k != m.end()) {
                if (k->is_number_integer()) s.mcdu.switchKey = std::clamp(k->get<int>(), 0, mcdu::kKeyCount);
                else if (k->is_string()) {  // as 0.9.23 wrote it
                    const std::string v = k->get<std::string>();
                    s.mcdu.switchKey = v == "blank2" ? 28 : v == "menu" ? 25 : v == "none" ? 0 : 18;
                }
            }
            s.mcdu.switchHold = m.value("switch_hold", true);
            {
                const std::string t = m.value("avionics_temp", std::string("aircraft"));
                s.mcdu.avionicsTemp = t == "c" || t == "f" || t == "both" ? t : "aircraft";
                const std::string f = m.value("avionics_fuel", std::string("gal"));
                s.mcdu.avionicsFuel = f == "l" || f == "kg" || f == "gal_kg" || f == "l_kg" ? f : "gal";
            }
            if (m.contains("load_colors") && m["load_colors"].is_object()) {
                const json& lc = m["load_colors"];
                auto colorName = [](const json& o, const std::string& fallback) {
                    const std::string c = o.is_object() ? o.value("color", fallback) : fallback;
                    for (const char* n : desktop::kLoadColorNames)
                        if (c == n) return c;
                    return fallback;
                };
                auto stage = [&](const char* key, desktop::LoadStage& st) {
                    if (!lc.contains(key) || !lc[key].is_object()) return;
                    const json& o = lc[key];
                    st.on = o.value("on", st.on);
                    st.above = std::clamp(o.value("above", st.above), 0, 99);
                    st.color = colorName(o, st.color);
                };
                s.mcdu.loadColors.on = lc.value("on", true);
                s.mcdu.loadColors.normal = colorName(json{{"color", lc.value("normal", s.mcdu.loadColors.normal)}}, s.mcdu.loadColors.normal);
                stage("warn", s.mcdu.loadColors.warn);
                stage("alert", s.mcdu.loadColors.alert);
            }
            auto readShortcuts = [&m](const char* key, std::vector<desktop::Shortcut>& out, int slots) {
                for (const auto& sj : m.value(key, json::array())) {
                    if (out.size() >= static_cast<size_t>(slots)) break;
                    desktop::Shortcut sc;
                    sc.label = sj.value("label", "");
                    for (const auto& k : sj.value("keys", json::array()))
                        if (k.is_number_integer() && sc.keys.size() < 4) sc.keys.push_back(k.get<int>());
                    out.push_back(std::move(sc));
                }
            };
            readShortcuts("shortcuts", s.mcdu.shortcuts, desktop::kShortcutSlots);
            s.mcdu.homeAirport = m.value("home_airport", "");
            // the voice app was the MCDU's Comms page's before the terminal took ATC COMM: the FCU's Deafen keeps it
            if (const auto it = m.find("comms_app"); it != m.end() && it->is_string() && !fcuVoiceApp) s.fcu.voiceApp = it->get<std::string>();
            for (const auto& app : m.value("direct_apps", json::array()))
                if (app.is_string() && s.mcdu.directApps.size() < static_cast<size_t>(desktop::kDirectApps)) s.mcdu.directApps.push_back(app.get<std::string>());
            for (const auto& w : m.value("web_searches", json::array()))
                if (w.is_object() && s.mcdu.webSearches.size() < static_cast<size_t>(desktop::kWebSearches))
                    s.mcdu.webSearches.push_back({w.value("name", ""), w.value("address", "")});
            s.mcdu.netBits = m.value("net_bits", false);
        }
        if (fcuOld) {  // an older config: the curves that give what the FCU showed, the MCDU's level plus the offset (0 stayed 0)
            const desktop::McduConfig& m = s.mcdu;
            const std::array<int, 4>* from[3] = {&m.autoKeys, &m.autoScreen, &m.autoLeds};
            const int fixed[3] = {m.keysPercent, m.screenPercent, m.ledPercent};
            std::array<int, 4>* to[3] = {&s.fcu.autoBacklight, &s.fcu.autoScreen, &s.fcu.autoLights};
            for (int i = 0; i < 3; ++i)
                for (int k = 0; k < 4; ++k) {
                    const int src = m.autoBrightness ? (*from[i])[k] : fixed[i];
                    (*to[i])[k] = src <= 0 ? 0 : std::clamp(src + fcuOffsets[i], 0, 100);
                }
        }
        for (const auto& pj : j.value("profiles", json::array())) {
            Profile p;
            p.name = pj.value("name", "Profile");
            p.aircraft = pj.value("aircraft", std::string(kDefaultAircraft));
            if (p.aircraft.empty()) p.aircraft = kDefaultAircraft;
            for (const auto& a : pj.value("also_aircraft", json::array()))
                if (a.is_string() && !a.get<std::string>().empty()) p.alsoAircraft.push_back(a.get<std::string>());
            p.autoSwitch = pj.contains("auto_switch") && pj["auto_switch"].is_boolean() && pj["auto_switch"].get<bool>();
            p.uiTheme = pj.contains("ui_theme") && pj["ui_theme"].is_string() ? pj["ui_theme"].get<std::string>() : "";
            p.lightProfile = pj.contains("light_profile") && pj["light_profile"].is_string() ? pj["light_profile"].get<std::string>() : "";
            if (pj.contains("level_lights")) p.levelLights = levelLightsFromJson(pj["level_lights"]);
            for (const auto& bj : pj.value("bindings", json::array())) p.bindings.push_back(bindingFromJson(bj));
            if (pj.contains("fcu_readings")) p.fcuReadings = fcuReadingsFromJson(pj["fcu_readings"]);
            s.profiles.push_back(std::move(p));
        }
        out = std::move(s);
    } catch (const std::exception& e) {
        err = std::string("parse error: ") + e.what();
        return false;
    }
    return true;
}

static json toJson(const AxisCalibration& c) {
    json cj{{"device", c.device}, {"code", c.code}, {"cutoff", finiteOr0(c.cutoff)}, {"idle", finiteOr0(c.idle)}, {"mil", finiteOr0(c.mil)},
             {"ab", finiteOr0(c.ab)}, {"snap", finiteOr0(c.snap)}};
    if (c.cutoffBtn >= 0) cj["cutoff_btn"] = c.cutoffBtn;  // omitted without a button: files stay as before
    if (c.idleBtn >= 0) cj["idle_btn"] = c.idleBtn;
    if (c.milBtn >= 0) cj["mil_btn"] = c.milBtn;
    if (c.abBtn >= 0) cj["ab_btn"] = c.abBtn;
    return cj;
}

std::string engineFingerprint(const Profile& p, const std::vector<AxisCalibration>& calibrations) {
    json bindings = json::array();
    for (Binding b : p.bindings) {
        b.group.clear();  // only the Bindings tab looks at it
        bindings.push_back(toJson(b));
    }
    json cals = json::array();
    for (const auto& c : calibrations) cals.push_back(toJson(c));
    return json{{"name", p.name}, {"aircraft", p.aircraft}, {"bindings", bindings}, {"calibrations", cals}}.dump();
}

bool saveSettings(const std::string& path, const Settings& s, std::string& err) {
    json profiles = json::array();
    for (const auto& p : s.profiles) {
        json bindings = json::array();
        for (const auto& b : p.bindings) bindings.push_back(toJson(b));
        json pj{{"name", p.name}, {"aircraft", p.aircraft}, {"bindings", bindings}};
        if (!p.alsoAircraft.empty()) pj["also_aircraft"] = p.alsoAircraft;  // left out when unused: files stay as before
        if (p.autoSwitch) pj["auto_switch"] = true;
        if (!p.uiTheme.empty()) pj["ui_theme"] = p.uiTheme;
        if (!p.lightProfile.empty()) pj["light_profile"] = p.lightProfile;
        if (!p.levelLights.empty()) pj["level_lights"] = levelLightsJson(p.levelLights);
        if (!p.fcuReadings.empty()) pj["fcu_readings"] = fcuReadingsJson(p.fcuReadings);
        profiles.push_back(pj);
    }
    json rules = json::object(), devices = json::object();
    for (const auto& [id, rc] : s.haptics.rules) rules[id] = json{{"enabled", rc.enabled}, {"gain", finiteOr0(rc.gain)}};
    for (const auto& [key, dc] : s.haptics.devices)
        devices[key] = json{{"enabled", dc.enabled}, {"family", dc.identity.family},
                            {"left_device", dc.identity.left.device}, {"left_index", dc.identity.left.index},
                            {"right_device", dc.identity.right.device}, {"right_index", dc.identity.right.index}};
    json calibrations = json::array();
    for (const auto& c : s.calibrations) calibrations.push_back(toJson(c));
    json j{{"version", kConfigVersion}, {"host", s.host}, {"port", s.port}, {"auto_connect", s.autoConnect}, {"guide_autodetect", s.guideAutodetect},
           {"ui_scale", finiteOr0(s.uiScale)}, {"ui_theme", s.uiTheme}, {"ui_density", s.uiDensity}, {"idle_fps", s.idleFps}, {"theme_from_profile", s.themeFromProfile}, {"active_profile", s.activeProfile}, {"profiles", profiles}, {"calibrations", calibrations},
           {"bindings_view", {{"group_by", s.bindingsGroupBy == BindingsGroupBy::Device ? "device" : s.bindingsGroupBy == BindingsGroupBy::InputType ? "type" : s.bindingsGroupBy == BindingsGroupBy::Custom ? "custom" : "none"}, {"auto_sort", s.bindingsAutoSort}}},
           {"haptics", {{"enabled", s.haptics.enabled}, {"master", finiteOr0(s.haptics.master)}, {"rules", rules}, {"devices", devices}}}};
    if (!s.disabledPlugins.empty() || !s.pluginSettings.empty()) {  // left out when there is nothing: files without plugins stay as before
        json settings = json::object();
        for (const auto& [id, text] : s.pluginSettings) {
            json v = json::parse(text, nullptr, false);
            if (!v.is_discarded()) settings[id] = std::move(v);
        }
        j["plugins"] = json{{"disabled", s.disabledPlugins}, {"settings", settings}};
    }
    if (!s.closeToTray) j["close_to_tray"] = false;  // these are left out at their defaults: files stay as before
    if (!s.dynamicLights) j["dynamic_lights"] = false;
    if (!s.levelLights.empty()) j["level_lights"] = levelLightsJson(s.levelLights);
    if (!s.discord.isDefault()) {
        const auto& dc = s.discord;
        j["discord"] = json{{"enabled", dc.enabled}, {"aircraft", dc.aircraft}, {"altitude", dc.altitude}, {"speed", dc.speed},
                            {"landing_rate", dc.landingRate}, {"callsign", dc.callsign},
                            {"timer", dc.timer == desktop::DiscordTimer::Left ? "left" : dc.timer == desktop::DiscordTimer::Off ? "off" : "flight"}};
    }
    if (s.trayIcon != desktop::TrayIcon::Colour) j["tray_icon"] = s.trayIcon == desktop::TrayIcon::Light ? "light" : "dark";
    if (!s.api.isDefault()) {
        json apps = json::array();
        for (const auto& a : s.api.apps) apps.push_back(json{{"name", a.name}, {"token", a.token}, {"paired", a.paired}, {"scopes", a.scopes}});
        j["game_api"] = json{{"enabled", s.api.enabled}, {"port", s.api.port}, {"network", s.api.network}, {"apps", apps}};
    }
    if (!s.desktop.isDefault()) {
        json bindingsJ = json::array();
        for (const auto& b : s.desktop.bindings) {
            json outputs = json::array();
            for (const auto& o : b.outputs) {
                const char* kind = o.kind == desktop::OutputKind::MouseButton ? "mouse_button" : o.kind == desktop::OutputKind::MouseMove ? "mouse_move" : o.kind == desktop::OutputKind::Wheel ? "wheel" : "key";
                outputs.push_back(json{{"kind", kind}, {"code", o.code}});
            }
            bindingsJ.push_back(json{{"label", b.label}, {"device", b.input.device}, {"kind", input::kindName(b.input.kind)}, {"code", b.input.code}, {"dir", b.input.dir}, {"side", b.side},
                                     {"dead_zone", finiteOr0(b.deadZone)}, {"max_zone", finiteOr0(b.maxZone)}, {"mouse_speed", b.mouseSpeed}, {"wheel_speed", b.wheelSpeed}, {"outputs", outputs},
                                     {"mode", b.mode == desktop::AxisMode::Negative ? "negative" : b.mode == desktop::AxisMode::Positive ? "positive" : b.mode == desktop::AxisMode::NegativeHalf ? "negativehalf"
                                              : b.mode == desktop::AxisMode::PositiveHalf ? "positivehalf" : "normal"},
                                     {"curve", b.curve == desktop::MouseCurve::Linear ? "linear" : b.curve == desktop::MouseCurve::Quadratic ? "quadratic" : b.curve == desktop::MouseCurve::Cubic ? "cubic"
                                               : b.curve == desktop::MouseCurve::QuadraticExtreme ? "quadratic-extreme" : b.curve == desktop::MouseCurve::Power ? "power" : "precision"},
                                     {"sensitivity", finiteOr0(b.sensitivity)}});
        }
        j["desktop"] = json{{"enabled", s.desktop.enabled}, {"imported_from", s.desktop.importedFrom}, {"bindings", bindingsJ}};
    }
    if (!s.hiddenTabs.empty()) j["hidden_tabs"] = s.hiddenTabs;
    if (s.allPanelTabs) j["all_panel_tabs"] = true;
    if (!s.gamepad.isDefault()) {
        json profiles = json::array();
        for (const auto& gp : s.gamepad.profiles) {
            json bindings = json::array();
            for (const auto& b : gp.bindings)
                bindings.push_back(json{{"control", desktop::padControlId(b.control)}, {"device", b.input.device}, {"kind", input::kindName(b.input.kind)}, {"code", b.input.code},
                                        {"dir", b.input.dir}, {"invert", b.invert}, {"dead_zone", finiteOr0(b.deadZone)}, {"start", finiteOr0(b.start)}, {"end", finiteOr0(b.end)},
                                        {"press_at", finiteOr0(b.pressAt)}});
            profiles.push_back(json{{"name", gp.name}, {"bindings", std::move(bindings)}});
        }
        j["gamepad"] = json{{"enabled", s.gamepad.enabled}, {"active", s.gamepad.active}, {"profiles", std::move(profiles)}};
    }
    if (!s.fcu.isDefault()) {
        const desktop::FcuConfig& c = s.fcu;
        json buttons = json::object();
        for (const auto& [id, fn] : c.buttons) buttons[id] = fn;
        j["fcu"] = json{{"flight_off", c.flightOff}, {"flight_displays", c.flightDisplays}, {"aircraft_lighting", c.aircraftLighting},
                        {"spd_shows", c.spdShows}, {"hdg_shows", c.hdgShows}, {"alt_shows", c.altShows}, {"vs_shows", c.vsShows},
                        {"spd_knob", c.spdKnob}, {"hdg_knob", c.hdgKnob}, {"alt_knob", c.altKnob}, {"vs_knob", c.vsKnob},
                        {"buttons", std::move(buttons)}, {"voice_app", c.voiceApp}, {"ping_host", c.pingHost}, {"output_lit", c.outputLit},
                        {"output_unlit", c.outputUnlit}, {"voice_db", c.voiceDb}, {"voice_source", c.voiceSource}, {"auto_brightness", c.autoBrightness},
                        {"auto_backlight", c.autoBacklight}, {"auto_screen", c.autoScreen}, {"auto_lights", c.autoLights},
                        {"backlight_percent", c.backlightPercent}, {"screen_percent", c.screenPercent}, {"lights_percent", c.lightsPercent},
                        {"switch_button", c.switchButton}, {"switch_hold", c.switchHold}};
    }
    if (!s.x52.isDefault()) {
        const desktop::X52Config& c = s.x52;
        json colors = json::object();
        for (const auto& [id, color] : c.ledColors) colors[id] = color;
        json rules = json::array();
        for (const auto& r : c.ledRules) rules.push_back(json{{"led", r.led}, {"code", r.code}, {"on", r.on}, {"off", r.off}});
        j["x52"] = json{{"enabled", c.enabled}, {"pages_off", c.pagesOff}, {"fuel_unit", c.fuelUnit}, {"baro_inhg", c.baroInHg},
                        {"zulu_clock", c.zuluClock}, {"vfr_squawk", c.vfrSquawk}, {"mfd_percent", c.mfdPercent}, {"led_percent", c.ledPercent},
                        {"led_colors", std::move(colors)}, {"led_rules", std::move(rules)}};
    }
    if (!s.mcdu.isDefault()) {
        auto shortcutList = [](const std::vector<desktop::Shortcut>& list) {
            json out = json::array();
            for (const auto& sc : list) out.push_back(json{{"label", sc.label}, {"keys", sc.keys}});
            return out;
        };
        const json shortcuts = shortcutList(s.mcdu.shortcuts);
        j["mcdu"] = json{{"screen_percent", s.mcdu.screenPercent}, {"keys_percent", s.mcdu.keysPercent}, {"led_percent", s.mcdu.ledPercent}, {"auto_brightness", s.mcdu.autoBrightness}, {"auto_screen", s.mcdu.autoScreen}, {"auto_keys", s.mcdu.autoKeys}, {"auto_lights", s.mcdu.autoLeds},
                         {"sleep_minutes", s.mcdu.sleepMinutes}, {"font", s.mcdu.font}, {"keyboard_layout", s.mcdu.keyboardLayout}, {"shortcuts", shortcuts}, {"system_look", s.mcdu.systemLook},
                         {"gpu_view", s.mcdu.gpuView}, {"disk_view", s.mcdu.diskView}, {"disk_mount", s.mcdu.diskMount}, {"gpu_index", s.mcdu.gpuIndex}, {"refresh_seconds", s.mcdu.refreshSeconds},
                         {"clock_utc", s.mcdu.clockUtc}, {"clock_12h", s.mcdu.clock12h}, {"media_volume_all", s.mcdu.mediaVolumeAll},
                         {"home_airport", s.mcdu.homeAirport}, {"net_bits", s.mcdu.netBits}, {"direct_apps", s.mcdu.directApps}};
        json searches = json::array();
        for (const auto& w : s.mcdu.webSearches) searches.push_back({{"name", w.name}, {"address", w.address}});
        if (!searches.empty()) j["mcdu"]["web_searches"] = std::move(searches);
        const desktop::LoadColors& lc = s.mcdu.loadColors;
        auto stageJ = [](const desktop::LoadStage& st) { return json{{"on", st.on}, {"above", st.above}, {"color", st.color}}; };
        j["mcdu"]["page_style"] = s.mcdu.pageStyle;
        j["mcdu"]["switch_key"] = s.mcdu.switchKey;
        j["mcdu"]["switch_hold"] = s.mcdu.switchHold;
        j["mcdu"]["avionics_temp"] = s.mcdu.avionicsTemp;
        j["mcdu"]["avionics_fuel"] = s.mcdu.avionicsFuel;
        j["mcdu"]["load_colors"] = json{{"on", lc.on}, {"normal", lc.normal}, {"warn", stageJ(lc.warn)}, {"alert", stageJ(lc.alert)}};
    }
    try {
        // First save over a file written by an older schema: keep a copy of it once, untouched, so an
        // upgrade can always be rolled back (config.json.v1.bak).
        if (std::filesystem::exists(path)) {
            int onDisk = 1;
            try {
                std::ifstream old(path);
                json oj;
                old >> oj;
                onDisk = oj.value("version", 1);
            } catch (...) {
            }
            const std::string bak = path + ".v" + std::to_string(onDisk) + ".bak";
            if (onDisk < kConfigVersion && !std::filesystem::exists(bak)) std::filesystem::copy_file(path, bak);
        }
    } catch (const std::exception& e) {
        err = e.what();
        return false;
    }
    return writeFileAtomically(path, j.dump(2) + "\n", err);
}

bool profileFitsAircraft(const Profile& p, const std::string& aircraftId) {
    if (aircraftId.empty()) return false;
    if (sim::sameAircraft(p.aircraft, aircraftId)) return true;
    for (const auto& a : p.alsoAircraft)
        if (sim::sameAircraft(a, aircraftId)) return true;
    return false;
}

const Profile* autoSwitchTarget(const Settings& s, const std::string& aircraftId) {
    if (aircraftId.empty()) return nullptr;
    if (const Profile* active = s.active(); active && profileFitsAircraft(*active, aircraftId)) return nullptr;
    for (const auto& p : s.profiles)
        if (p.autoSwitch && profileFitsAircraft(p, aircraftId)) return &p;
    return nullptr;
}

}  // namespace lr::app
