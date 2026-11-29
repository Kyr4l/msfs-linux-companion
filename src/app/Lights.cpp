// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "app/Lights.hpp"

#include <cstdio>
#include <filesystem>
#include <algorithm>
#include <fstream>
#include <sstream>

#include <nlohmann/json.hpp>

#include "app/Paths.hpp"
#include "util/Log.hpp"

namespace lr::app {

namespace {
constexpr size_t kMaxLeds = 256, kMaxStates = 8, kMaxParts = 512, kMaxSettings = 32, kMaxLevels = 16;
constexpr uint32_t kMaxOffset = 0x1000;  // the stored settings the read command reaches

long number(const nlohmann::json& v) {  // 64 or "0x40"
    if (v.is_number_integer()) return v.get<long>();
    if (v.is_string()) return std::stol(v.get<std::string>(), nullptr, 0);
    throw std::runtime_error("not a number");
}
}  // namespace

bool parseLightDevice(const std::string& text, LightDevice& out, std::string& err) {
    try {
        const auto j = nlohmann::json::parse(text);
        LightDevice d;
        d.name = j.at("name").get<std::string>();
        d.driver = j.at("driver").get<std::string>();
        const std::string usb = j.at("usb").get<std::string>();
        const size_t colon = usb.find(':');
        if (colon == std::string::npos) throw std::runtime_error("usb is \"vendor:product\" in hexadecimal");
        d.vendor = static_cast<uint16_t>(std::stoul(usb.substr(0, colon), nullptr, 16));
        d.product = static_cast<uint16_t>(std::stoul(usb.substr(colon + 1), nullptr, 16));
        if (j.contains("winwing")) {
            d.device = static_cast<int>(number(j["winwing"].at("device")));
            d.family = static_cast<int>(number(j["winwing"].at("family")));
        }
        d.aspect = j.value("aspect", 1.5f);
        if (!(d.aspect > 0.2f && d.aspect < 5.f)) throw std::runtime_error("aspect out of range");
        for (const auto& s : j.value("states", nlohmann::json::array())) {
            if (d.states.size() >= kMaxStates) break;
            d.states.push_back({s.at("name").get<std::string>(), static_cast<uint32_t>(number(s.at("offset")))});
        }
        for (const auto& l : j.value("leds", nlohmann::json::array())) {
            if (d.leds.size() >= kMaxLeds) break;
            d.leds.push_back({static_cast<int>(number(l.at("id"))), l.at("name").get<std::string>(), l.value("guess", false)});
        }
        for (const auto& p : j.value("parts", nlohmann::json::array())) {
            if (d.parts.size() >= kMaxParts) break;
            LightPart part;
            part.text = p.value("text", "");
            part.shape = p.value("shape", "label");
            const auto& r = p.at("rect");
            part.x = r.at(0), part.y = r.at(1), part.w = r.at(2), part.h = r.at(3);
            part.textLed = p.value("text_led", 0);
            part.barLed = p.value("bar_led", 0);
            part.vertical = p.value("vertical", false);
            part.small = p.value("small", false);
            d.parts.push_back(part);
        }
        for (const auto& s : j.value("settings", nlohmann::json::array())) {
            if (d.settings.size() >= kMaxSettings) break;
            LightSetting ls;
            ls.name = s.at("name").get<std::string>();
            ls.kind = s.at("kind").get<std::string>();
            if (ls.kind != "percent" && ls.kind != "on_off" && ls.kind != "off_on" && ls.kind != "key_axis") throw std::runtime_error("unknown setting kind " + ls.kind);
            ls.device = static_cast<int>(number(s.at("device")));
            ls.family = static_cast<int>(number(s.at("family")));
            ls.offset = static_cast<uint32_t>(number(s.at("offset")));
            ls.byte = static_cast<int>(number(s.value("byte", nlohmann::json(0))));
            if (ls.offset >= kMaxOffset || ls.offset % 4 != 0 || ls.byte < 0 || ls.byte > 3) throw std::runtime_error("setting " + ls.name + ": offset or byte out of range");
            ls.save = s.value("save", false);
            if (ls.save && ls.kind == "key_axis") throw std::runtime_error("setting " + ls.name + ": key / axis modes cannot be saved yet");
            d.settings.push_back(ls);
        }
        for (const auto& l : j.value("levels", nlohmann::json::array())) {
            if (d.levels.size() >= kMaxLevels) break;
            LightLevel lv;
            lv.name = l.at("name").get<std::string>();
            lv.setting = l.value("setting", "");
            lv.device = static_cast<int>(number(l.at("device")));
            lv.family = static_cast<int>(number(l.at("family")));
            lv.index = static_cast<int>(number(l.at("index")));
            if (lv.index < 0 || lv.index > 31) throw std::runtime_error("level " + lv.name + ": index out of range");
            d.levels.push_back(lv);
        }
        if ((d.states.empty() || d.leds.empty()) && d.settings.empty() && d.levels.empty()) throw std::runtime_error("no states and leds, settings or levels");
        for (const auto& k : j.value("keys", nlohmann::json::array())) {
            if (d.keys.size() >= 64) break;
            LightKey key{k.at("name").get<std::string>(), static_cast<int>(number(k.at("button"))), static_cast<int>(number(k.at("led")))};
            const bool known = std::any_of(d.leds.begin(), d.leds.end(), [&](const LightLed& l) { return l.id == key.led; });
            if (key.button < 1 || key.button > 128 || !known) throw std::runtime_error("key " + key.name + ": button or led out of range");
            d.keys.push_back(key);
        }
        d.saveColors = j.value("save_colors", false);
        if (j.contains("live_colors")) {
            if (d.driver != "winwing" || d.states.empty() || d.leds.empty() || d.leds.size() > 64) throw std::runtime_error("live_colors needs a winwing device with states and leds");
            d.liveColors = true;
            d.normalState = static_cast<size_t>(number(j["live_colors"].value("normal_state", nlohmann::json(0))));
            if (d.normalState >= d.states.size()) throw std::runtime_error("live_colors normal_state out of range");
        }
        if (d.saveColors) {  // whole words of 4 bytes, one after another, inside the stored settings
            if (d.driver != "winwing" || d.states.empty() || d.leds.empty()) throw std::runtime_error("save_colors needs a winwing device with states and leds");
            for (const auto& s : d.states)
                if (s.offset % 4 != 0 || s.offset + d.leds.size() * 4 > kMaxOffset) throw std::runtime_error("state " + s.name + ": offset out of range");
            if (j.contains("save_check")) {  // the whole stored area, read before and after a save
                const auto& c = j["save_check"];
                d.checkEnd = static_cast<uint32_t>(number(c.at("end")));
                if (d.checkEnd % 4 != 0 || d.checkEnd > kMaxOffset) throw std::runtime_error("save_check end out of range");
                for (const auto& s : d.states)
                    if (s.offset + d.leds.size() * 4 > d.checkEnd) throw std::runtime_error("save_check does not cover state " + s.name);
                for (const auto& o : c.value("counters", nlohmann::json::array())) {
                    const auto off = static_cast<uint32_t>(number(o));
                    if (off % 4 != 0 || off >= d.checkEnd || d.counters.size() >= 8) throw std::runtime_error("save_check counter out of range");
                    for (const auto& s : d.states)
                        if (off >= s.offset && off < s.offset + d.leds.size() * 4) throw std::runtime_error("save_check counter inside the colours");
                    d.counters.push_back(off);
                }
            }
        }
        out = std::move(d);
        return true;
    } catch (const std::exception& e) {
        err = e.what();
        return false;
    }
}

std::vector<LightDevice> loadLightDevices() {
    std::vector<LightDevice> out;
    for (const auto& path : listDataFiles("_lights.json")) {
        std::ifstream f(path);
        std::stringstream ss;
        ss << f.rdbuf();
        LightDevice d;
        std::string err;
        if (!parseLightDevice(ss.str(), d, err)) {
            LOG_WARN("Ignoring %s: %s", path.c_str(), err.c_str());
            continue;
        }
        d.file = path;
        bool dup = false;
        for (const auto& o : out) dup = dup || (o.vendor == d.vendor && o.product == d.product);  // the first one found wins (user, plugin, shipped)
        if (!dup) out.push_back(std::move(d));
    }
    return out;
}

std::string describeLightSetting(const LightSetting& s, int value) {
    if (value < 0 || value > 255) return "?";
    if (s.kind == "percent") return std::to_string((value * 100 + 127) / 255) + "%";
    if (s.kind == "on_off") return value ? "On" : "Off";
    if (s.kind == "off_on") return value == 0 ? "On" : value == 1 ? "Off" : "?";
    if (s.kind == "key_axis") return value == 1 ? "Key" : value == 2 ? "Axis" : value == 3 ? "Both" : "?";
    return "?";
}

const std::vector<LightSwatch>& lightPalette() {
    static const std::vector<LightSwatch> p = {
        {"Airbus", "Green", 0x00, 0xff, 0x28},  {"Airbus", "Amber", 0xff, 0x3c, 0x00}, {"Airbus", "Blue", 0x00, 0x50, 0xff},
        {"Airbus", "White", 0xff, 0xff, 0xff},  {"Airbus", "Red", 0xff, 0x00, 0x00},
        {"Boeing", "Amber", 0xff, 0x78, 0x00},  {"Boeing", "White", 0xff, 0xff, 0xff}, {"Boeing", "Cyan", 0x00, 0xc8, 0xff},
        {"Boeing", "Green", 0x28, 0xff, 0x00},
        {"Bizjet", "Green", 0x00, 0xff, 0x30},  {"Bizjet", "Cyan", 0x00, 0xd0, 0xff},  {"Bizjet", "Grey", 0xa0, 0xa0, 0xa0},
        {"Bizjet", "Red", 0xff, 0x00, 0x00},    {"Bizjet", "Yellow", 0xff, 0xb0, 0x00}, {"Bizjet", "Pale yellow", 0xff, 0xc4, 0x5a},
    };
    return p;
}

const LightSwatch* lightSwatch(const char* name) {  // "Airbus Green"
    for (const auto& s : lightPalette())
        if (std::string(s.group) + " " + s.name == name) return &s;
    return nullptr;
}

const std::vector<LightPreset>& lightPresets() {
    static const std::vector<LightPreset> p = {
        {"onoff", "On / off", {{"ON", "Airbus Green", true}}},
        {"airbus_on", "Airbus push button: FAULT / ON", {{"FAULT", "Airbus Amber"}, {"ON", "Airbus Blue", true}}},
        {"airbus_avail", "Airbus push button: AVAIL / ON", {{"AVAIL", "Airbus Green"}, {"ON", "Airbus Blue", true}}},
        {"airbus_fault_avail", "Airbus push button: FAULT / AVAIL / ON", {{"FAULT", "Airbus Amber"}, {"AVAIL", "Airbus Green"}, {"ON", "Airbus Blue", true}}},
        {"airbus_off", "Airbus push button: FAULT / OFF", {{"FAULT", "Airbus Amber"}, {"OFF", "Airbus White", true, true}}},
        {"boeing", "Boeing: CAUTION / ON", {{"CAUTION", "Boeing Amber"}, {"ON", "Boeing White", true}}},
        {"bizjet_mode", "Bizjet mode: ARMED / ENGAGED", {{"ARMED", "Bizjet Grey"}, {"ENGAGED", "Bizjet Green", true}}},
        {"master_warning", "Master warning", {{"WARNING", "Airbus Red", true}}},
        {"master_caution", "Master caution", {{"CAUTION", "Airbus Amber", true}}},
    };
    return p;
}

uint32_t lightLedOffset(const LightDevice& d, size_t state, size_t led) {
    return d.states.at(state).offset + static_cast<uint32_t>(led) * 4;
}

namespace {
std::string profilesFile() { return configDir() + "/light-profiles.json"; }
}  // namespace

bool parseLightProfiles(const std::string& text, std::vector<LightProfile>& out, std::string& err) {
    try {
        std::vector<LightProfile> list;
        const auto j = nlohmann::json::parse(text);
        for (const auto& p : j.at("profiles")) {
            if (list.size() >= kMaxLightProfiles) break;
            LightProfile lp;
            lp.name = p.at("name").get<std::string>();
            lp.device = p.at("device").get<std::string>();
            for (const auto& st : p.at("states")) {
                if (lp.states.size() >= kMaxStates) break;
                std::vector<LightRgb> leds;
                for (const auto& c : st) {  // "#rrggbb" and a level 0..255
                    if (leds.size() >= kMaxLeds) break;
                    const std::string hex = c.at("color").get<std::string>();
                    if (hex.size() != 7 || hex[0] != '#') throw std::runtime_error("colour is #rrggbb");
                    const unsigned long v = std::stoul(hex.substr(1), nullptr, 16);
                    const long level = c.at("level").get<long>();
                    if (level < 0 || level > 255) throw std::runtime_error("level is 0..255");
                    leds.push_back({static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v), static_cast<uint8_t>(level)});
                }
                lp.states.push_back(std::move(leds));
            }
            if (lp.name.empty()) throw std::runtime_error("a profile has no name");
            list.push_back(std::move(lp));
        }
        out = std::move(list);
        return true;
    } catch (const std::exception& e) {
        err = e.what();
        return false;
    }
}

std::string lightProfilesJson(const std::vector<LightProfile>& profiles) {
    nlohmann::json list = nlohmann::json::array();
    for (const auto& p : profiles) {
        nlohmann::json states = nlohmann::json::array();
        for (const auto& st : p.states) {
            nlohmann::json leds = nlohmann::json::array();
            for (const auto& c : st) {
                char hex[8];
                snprintf(hex, sizeof hex, "#%02x%02x%02x", c.r, c.g, c.b);
                leds.push_back({{"color", hex}, {"level", c.level}});
            }
            states.push_back(std::move(leds));
        }
        list.push_back({{"name", p.name}, {"device", p.device}, {"states", std::move(states)}});
    }
    return nlohmann::json({{"profiles", std::move(list)}}).dump(1) + "\n";
}

std::vector<LightProfile> loadLightProfiles() {
    std::ifstream f(profilesFile());
    if (!f) return {};
    std::stringstream ss;
    ss << f.rdbuf();
    std::vector<LightProfile> out;
    std::string err;
    if (!parseLightProfiles(ss.str(), out, err)) LOG_WARN("Ignoring %s: %s", profilesFile().c_str(), err.c_str());
    return out;
}

bool saveLightProfiles(const std::vector<LightProfile>& profiles, std::string& err) {
    const std::string path = profilesFile(), tmp = path + ".tmp";
    std::error_code ec;
    std::filesystem::create_directories(configDir(), ec);
    {
        std::ofstream f(tmp, std::ios::trunc);
        f << lightProfilesJson(profiles);
        if (!f.flush()) {
            err = "Could not write " + tmp;
            return false;
        }
    }
    std::filesystem::rename(tmp, path, ec);  // whole or not at all
    if (ec) {
        err = ec.message();
        return false;
    }
    return true;
}

std::vector<LightRgb> decodeLightState(const LightDevice& d, const std::vector<uint8_t>& bytes) {
    std::vector<LightRgb> out;
    for (size_t i = 0; i < d.leds.size() && (i + 1) * 4 <= bytes.size(); ++i) out.push_back({bytes[i * 4], bytes[i * 4 + 1], bytes[i * 4 + 2], bytes[i * 4 + 3]});
    return out;
}

}  // namespace lr::app
