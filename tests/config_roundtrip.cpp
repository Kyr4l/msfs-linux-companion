// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// Config compatibility test: a schema-1 file (written by 0.1.x) must load without loss, saving it must
// keep a pristine backup, and the upgraded file must round-trip. Optional argv[1]: a real config to check
// (it is copied first, never modified).
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <unistd.h>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>

#include <nlohmann/json.hpp>

#include "app/DynamicLights.hpp"
#include "app/Profile.hpp"

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) { std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; } \
    } while (0)

static std::string slurp(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

using namespace lr::app;

static void sameBindings(const Profile& a, const Profile& b) {
    CHECK(a.bindings.size() == b.bindings.size());
    for (size_t i = 0; i < a.bindings.size() && i < b.bindings.size(); ++i) {
        const Binding &x = a.bindings[i], &y = b.bindings[i];
        CHECK(x.label == y.label);
        CHECK(x.input == y.input);
        CHECK(x.enabled == y.enabled && x.repeat == y.repeat && x.repeatDelayMs == y.repeatDelayMs && x.repeatIntervalMs == y.repeatIntervalMs && x.holdMs == y.holdMs && x.allowTwice == y.allowTwice);
        CHECK(x.onPress.size() == y.onPress.size() && x.onRelease.size() == y.onRelease.size());
        for (size_t k = 0; k < x.onPress.size() && k < y.onPress.size(); ++k)
            CHECK(x.onPress[k].kind == y.onPress[k].kind && x.onPress[k].name == y.onPress[k].name && x.onPress[k].value == y.onPress[k].value);
        for (size_t k = 0; k < x.onRelease.size() && k < y.onRelease.size(); ++k)
            CHECK(x.onRelease[k].kind == y.onRelease[k].kind && x.onRelease[k].name == y.onRelease[k].name);
    }
}

static int versionOf(const fs::path& p) {
    try {
        nlohmann::json j;
        std::ifstream in(p);
        in >> j;
        return j.value("version", 1);
    } catch (...) {
        return 1;
    }
}

static void checkUpgrade(const fs::path& original, const fs::path& work, bool verifyFixtureValues) {
    const int from = versionOf(original);
    const std::string bakName = work.string() + ".v" + std::to_string(from) + ".bak";
    fs::remove(work);
    fs::remove(bakName);
    fs::copy_file(original, work);
    const std::string before = slurp(work);

    Settings s;
    std::string err;
    CHECK(loadSettings(work.string(), s, err));
    CHECK(s.loadedVersion == from);
    CHECK(!s.profiles.empty());
    if (from == 1) for (const auto& p : s.profiles) CHECK(p.aircraft == "A32NX");  // schema 1 profiles are A32NX profiles
    if (from >= 2 && verifyFixtureValues) CHECK(s.profiles.size() == 2 && s.profiles[1].aircraft == "A380X");

    if (verifyFixtureValues) {
        CHECK(s.profiles.size() == (from >= 2 ? 2u : 1u) && s.profiles[0].bindings.size() == 2);
        const Binding& b0 = s.profiles[0].bindings[0];
        CHECK(b0.label == "APU master" && b0.onPress.size() == 1 && b0.onPress[0].kind == ActionKind::LVarToggle);
        const Binding& b1 = s.profiles[0].bindings[1];
        CHECK(b1.input.kind == lr::input::InputKind::Hat && b1.input.dir == 1 && b1.repeat && !b1.enabled);
        CHECK(b1.repeatDelayMs == 300 && b1.repeatIntervalMs == 80 && b1.onRelease.size() == 1);
        CHECK(s.haptics.enabled && s.haptics.master > 0.79f && s.haptics.master < 0.81f);
        CHECK(s.haptics.rules.count("stall") && !s.haptics.rules["stall"].enabled);
        auto it = s.haptics.devices.find("4098:b970");
        CHECK(it != s.haptics.devices.end());
        if (it != s.haptics.devices.end()) CHECK(it->second.identity.left.device == 4 && it->second.identity.left.index == 14 && it->second.identity.right.device == 8 && it->second.identity.right.index == 16);
    }

    // save (the upgrade): backup must appear, byte-identical to what was on disk
    CHECK(saveSettings(work.string(), s, err));
    const std::string bak = bakName;
    CHECK(fs::exists(bak));
    CHECK(slurp(bak) == before);

    Settings t;
    CHECK(loadSettings(work.string(), t, err));
    CHECK(t.loadedVersion == kConfigVersion);
    CHECK(t.profiles.size() == s.profiles.size());
    for (size_t i = 0; i < s.profiles.size() && i < t.profiles.size(); ++i) {
        CHECK(t.profiles[i].name == s.profiles[i].name && t.profiles[i].aircraft == s.profiles[i].aircraft);
        sameBindings(s.profiles[i], t.profiles[i]);
    }
    CHECK(t.activeProfile == s.activeProfile && t.host == s.host && t.port == s.port && t.autoConnect == s.autoConnect);
    CHECK(t.guideAutodetect == s.guideAutodetect);

    // second save must not overwrite the backup with the new format
    t.profiles[0].aircraft = "A380X";
    CHECK(saveSettings(work.string(), t, err));
    CHECK(slurp(bak) == before);
    Settings u;
    CHECK(loadSettings(work.string(), u, err));
    CHECK(u.profiles[0].aircraft == "A380X");
    sameBindings(s.profiles[0], u.profiles[0]);
}

int main(int argc, char** argv) {
    const fs::path tmp = fs::temp_directory_path() / "msfs-linux-companion-config-test";
    fs::create_directories(tmp);

    std::printf("fixture: schema 1 -> %d upgrade\n", kConfigVersion);
    checkUpgrade(fs::path(COMPANION_TEST_FIXTURES) / "config_v1.json", tmp / "fixture1.json", true);
    std::printf("fixture: schema 2 -> %d upgrade\n", kConfigVersion);
    checkUpgrade(fs::path(COMPANION_TEST_FIXTURES) / "config_v2.json", tmp / "fixture2.json", true);

    if (argc > 1) {
        std::printf("real config copy: %s\n", argv[1]);
        checkUpgrade(argv[1], tmp / "real.json", false);
    }

    std::printf("future schema + unknown fields load without error\n");
    {
        const fs::path f = tmp / "future.json";
        std::ofstream(f) << R"({"version": 99, "mystery": [1,2,3], "profiles": [{"name": "X", "aircraft": "B787", "extra": true, "bindings": []}]})";
        Settings s;
        std::string err;
        CHECK(loadSettings(f.string(), s, err));
        CHECK(s.profiles.size() == 1 && s.profiles[0].aircraft == "B787");
    }

    std::printf("an action of an unknown kind is left out, not turned into a sim event\n");
    {
        const fs::path f = tmp / "unknown_kind.json";
        std::ofstream(f) << R"({"version": 4, "profiles": [{"name": "X", "aircraft": "A32NX", "bindings": [{"label": "b", "input": {"device": "d", "kind": "button", "code": 1},
            "on_press": [{"kind": "key_press", "name": "SPACE"}, {"kind": "sim_event", "name": "GEAR_UP"}]}]}]})";
        Settings s;
        std::string err;
        CHECK(loadSettings(f.string(), s, err));
        CHECK(s.profiles.size() == 1 && s.profiles[0].bindings.size() == 1 && s.profiles[0].bindings[0].onPress.size() == 1);
        if (s.profiles[0].bindings[0].onPress.size() == 1) CHECK(s.profiles[0].bindings[0].onPress[0].name == "GEAR_UP");
    }

    std::printf("a number that is not finite does not make the saved file unreadable\n");
    {
        Settings s;
        Profile p;
        p.name = "P";
        Binding b;
        b.input = {"dev", lr::input::InputKind::Axis, 3, 0};
        Action a;
        a.name = "THROTTLE_SET";
        a.value = std::numeric_limits<double>::infinity();
        b.onPress.push_back(a);
        b.axis.outMax = std::numeric_limits<double>::quiet_NaN();
        p.bindings.push_back(b);
        s.profiles.push_back(p);
        s.activeProfile = "P";
        std::string err;
        const fs::path f = tmp / "nonfinite.json";
        CHECK(saveSettings(f.string(), s, err));
        Settings t;
        CHECK(loadSettings(f.string(), t, err));
        CHECK(t.profiles.size() == 1 && t.profiles[0].bindings.size() == 1 && t.profiles[0].bindings[0].onPress[0].value == 0.0 && t.profiles[0].bindings[0].axis.outMax == 0.0);
    }

    std::printf("the tray icon is kept, the colour one by default\n");
    {
        std::string err;
        const fs::path f = tmp / "tray.json";
        Settings s;
        CHECK(saveSettings(f.string(), s, err));
        Settings t;
        CHECK(loadSettings(f.string(), t, err) && t.trayIcon == lr::desktop::TrayIcon::Colour);
        s.trayIcon = lr::desktop::TrayIcon::Dark;
        CHECK(saveSettings(f.string(), s, err));
        Settings u;
        CHECK(loadSettings(f.string(), u, err) && u.trayIcon == lr::desktop::TrayIcon::Dark);
    }

    std::printf("the Game API settings and paired apps are kept; nothing is written while they are the defaults\n");
    {
        std::string err;
        const fs::path f = tmp / "gameapi.json";
        Settings s;
        CHECK(s.api.isDefault() && !s.api.enabled && s.api.port == 52200);
        CHECK(saveSettings(f.string(), s, err));
        {
            std::ifstream in(f);
            const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            CHECK(text.find("game_api") == std::string::npos);
        }
        s.api.enabled = true;
        s.api.port = 52300;
        s.api.network = true;
        s.api.apps.push_back({"Barotrauma", std::string(32, 'f'), "2026-12-05", {"screen", "keys"}});
        s.api.apps.push_back({"Broken", "short", "2026-12-05", {"screen"}});  // not a real token: dropped on load
        CHECK(saveSettings(f.string(), s, err));
        Settings t;
        CHECK(loadSettings(f.string(), t, err));
        CHECK(t.api.enabled && t.api.port == 52300 && t.api.network);
        CHECK(t.api.apps.size() == 1 && t.api.apps[0] == s.api.apps[0]);
    }

    std::printf("MCDU load colours are kept\n");
    {
        std::string err;
        const fs::path f = tmp / "loadcolors.json";
        Settings s;
        CHECK(s.mcdu.loadColors.warn.above == 80 && s.mcdu.loadColors.alert.above == 95 && s.mcdu.isDefault());
        s.mcdu.loadColors.warn = {true, 60, "yellow"};
        s.mcdu.loadColors.alert.on = false;
        s.mcdu.loadColors.normal = "cyan";
        CHECK(!s.mcdu.isDefault());
        CHECK(saveSettings(f.string(), s, err));
        Settings t;
        CHECK(loadSettings(f.string(), t, err) && t.mcdu.loadColors == s.mcdu.loadColors);
    }
    {
        std::string err;
        const fs::path f = tmp / "switchkey.json";
        Settings s;
        CHECK(s.mcdu.switchKey == 18 && s.mcdu.switchHold);  // key 18, held
        s.mcdu.switchKey = 28;
        s.mcdu.switchHold = false;
        CHECK(!s.mcdu.isDefault());
        CHECK(saveSettings(f.string(), s, err));
        Settings t;
        CHECK(loadSettings(f.string(), t, err) && t.mcdu.switchKey == 28 && !t.mcdu.switchHold);
        // as 0.9.23 wrote it: a name
        std::ofstream(f) << R"({"mcdu": {"switch_key": "menu"}})";
        Settings u;
        CHECK(loadSettings(f.string(), u, err) && u.mcdu.switchKey == 25);
    }
    {  // a button's dynamic light: kept with its binding, read back the same; a binding without one has none
        std::string err;
        const fs::path f = tmp / "light.json";
        Settings s;
        Profile& p = s.ensureActive();
        Binding b;
        b.input.device = "4098:b970:WINCTRL URSA MINOR Combat Throttle Metal.EX";
        b.input.code = 288;
        b.onPress.push_back({ActionKind::LVarToggle, "A32NX_OVHD_APU_START_PB_IS_ON", 0});
        BindingLight l;
        l.preset = "airbus_avail";
        l.states.push_back({"AVAIL", "A32NX_OVHD_APU_START_PB_IS_AVAILABLE", false, 0x00, 0xff, 0x28, 230});
        l.states.push_back({"ON", "", false, 0x00, 0x50, 0xff, 200});
        l.otherwise = "colour";
        l.r = 0x12, l.g = 0x34, l.b = 0x56, l.level = 99;
        b.light = l;
        p.bindings.push_back(b);
        p.bindings.push_back(Binding{});
        s.dynamicLights = false;
        CHECK(saveSettings(f.string(), s, err));
        Settings t;
        CHECK(loadSettings(f.string(), t, err));
        const Profile& q = t.ensureActive();
        CHECK(q.bindings.size() == 2 && q.bindings[0].light && *q.bindings[0].light == l && !q.bindings[1].light && !t.dynamicLights);
    }
    {  // the stick's dynamic light: everyone's, and one profile's own, read back the same
        std::string err;
        const fs::path f = tmp / "level.json";
        Settings s;
        LevelLights all = defaultLevelLights();
        all.otherwise = "steady";
        all.otherLevel = 35;
        all.lowest = 5;
        all.strobeRate = 60;
        s.levelLights["4098:bc2a"] = all;
        LevelLights own;
        own.rules = {{false, "Beacon", "(A:LIGHT BEACON, Bool)", "beacon", 40}};
        own.followPanel = false;
        s.ensureActive().levelLights["4098:bc2a"] = own;
        CHECK(saveSettings(f.string(), s, err));
        Settings t;
        CHECK(loadSettings(f.string(), t, err));
        CHECK(t.levelLights["4098:bc2a"] == all && t.ensureActive().levelLights["4098:bc2a"] == own);
        CHECK(all.rules[0].variable == kStallWarningCode);
    }
    {  // a stall warning rule saved by an older version (the plain variable, lit on the ground too) is read as the in-the-air code
        std::string err;
        const fs::path f = tmp / "stall.json";
        Settings s;
        LevelLights old = defaultLevelLights();
        old.rules[0].variable = kStallWarningOld;
        s.levelLights["4098:bc2a"] = old;
        CHECK(saveSettings(f.string(), s, err));
        Settings t;
        CHECK(loadSettings(f.string(), t, err));
        CHECK(t.levelLights["4098:bc2a"].rules[0].variable == kStallWarningCode);
    }
    {  // the FCU's readings of a profile, and the idle frame rate: read back the same; nonsense left out
        std::string err;
        const fs::path f = tmp / "fcu.json";
        Settings s;
        s.idleFps = 12;
        lr::fcu::Reading ap1;
        ap1.var = "L:INI_ap1_on";
        lr::fcu::Reading alt;
        alt.useCode = true;
        alt.code = "(A:AUTOPILOT ALTITUDE LOCK VAR:3, feet)";
        lr::fcu::Reading appr;
        appr.var = "L:SOME_MODE";
        appr.test = lr::fcu::LampTest::Equal;
        appr.value = 3;
        s.ensureActive().fcuReadings = {{"ap1", ap1}, {"alt", alt}, {"appr", appr}, {"not_a_part", ap1}};
        CHECK(saveSettings(f.string(), s, err));
        Settings t;
        CHECK(loadSettings(f.string(), t, err));
        const lr::fcu::Readings& r = t.ensureActive().fcuReadings;
        CHECK(r.size() == 3 && r.at("ap1") == ap1 && r.at("alt") == alt && r.at("appr") == appr && t.idleFps == 12);
        Settings none;  // a profile without any keeps its file as before
        CHECK(saveSettings(f.string(), none, err));
        std::ifstream in(f);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(text.find("fcu_readings") == std::string::npos);
    }
    {  // the X52's LEDs: the first true condition's pattern plays on the i, the other LEDs keep a steady level
        LevelLights l = defaultX52LevelLights();
        const std::string panel = DynamicLights::kPanelLights, on = DynamicLights::kPanelOn;
        bool dark = true;
        CHECK(DynamicLights::x52LevelFor(l, {}, 0.0, dark) == 255 && !dark);
        CHECK(DynamicLights::x52LevelFor(l, {{on, 1}, {panel, 40}}, 0.0, dark) == 102 && !dark);
        // the master warning chime (a strike every 0.25 s): the i lit on the strike, dark before the next; the level stays
        CHECK(DynamicLights::x52LevelFor(l, {{"A32NX_MASTER_WARNING", 1}, {on, 1}, {panel, 40}}, 0.0, dark) == 102 && !dark);
        CHECK(DynamicLights::x52LevelFor(l, {{"A32NX_MASTER_WARNING", 1}, {on, 1}, {panel, 40}}, 0.24, dark) == 102 && dark);
        // the stall: STALL, a dark gap, STALL, then the cricket (on 0.06 s, at 15 % 0.06 s: dark)
        CHECK(DynamicLights::x52LevelFor(l, {{kStallWarningCode, 1}}, 0.0, dark) == 255 && !dark);
        CHECK(DynamicLights::x52LevelFor(l, {{kStallWarningCode, 1}}, 0.5, dark) == 255 && dark);
        CHECK(DynamicLights::x52LevelFor(l, {{kStallWarningCode, 1}}, 1.40, dark) == 255 && !dark);
        CHECK(DynamicLights::x52LevelFor(l, {{kStallWarningCode, 1}}, 1.46, dark) == 255 && dark);
        std::string why;
        CHECK(DynamicLights::x52LevelFor(l, {{kX52ApOffCode, 1}}, 0.0, dark, &why) == 255 && !dark && why == "Otherwise");  // off by default
        l.rules.back().on = true;
        CHECK(DynamicLights::x52LevelFor(l, {{kX52ApOffCode, 1}}, 1.0, dark, &why) == 255 && dark && why == "Autopilot off (airborne)");  // beacon
        l.rules.push_back({true, "Night", "(A:LIGHT PANEL, Bool)", "steady", 30});  // a steady condition: a level, the i lit
        CHECK(DynamicLights::x52LevelFor(l, {{"(A:LIGHT PANEL, Bool)", 1}}, 0.5, dark) == 77 && !dark);
        l.rules.insert(l.rules.begin(), {true, "Gear", "(A:GEAR HANDLE POSITION, Bool)", "steady", 100});  // the first true one decides
        CHECK(DynamicLights::x52LevelFor(l, {{"(A:GEAR HANDLE POSITION, Bool)", 1}, {kX52ApOffCode, 1}}, 1.0, dark) == 255 && !dark);
    }
    {  // the X52: pages, units, clock, LEDs and their sim rules read back the same; a bad unit or level is mended
        std::string err;
        const fs::path f = tmp / "x52.json";
        Settings s;
        CHECK(s.x52.isDefault());
        s.x52.pagesOff = {"lights", "pc_sys"};
        s.x52.fuelUnit = "kg";
        s.x52.baroInHg = true;
        s.x52.zuluClock = false;
        s.x52.vfrSquawk = "1200";
        s.x52.mfdPercent = 40;
        s.x52.ledPercent = 70;
        s.x52.ledColors = {{"a", "amber"}, {"fire", "red"}};  // sorted, as the file keeps them
        s.x52.ledRules = {{"d", "(A:GEAR HANDLE POSITION, Bool)", "green", "off"}};
        CHECK(saveSettings(f.string(), s, err));
        Settings t;
        CHECK(loadSettings(f.string(), t, err));
        CHECK(t.x52 == s.x52);
        CHECK(!t.allPanelTabs);
        {
            Settings a;
            a.allPanelTabs = true;
            CHECK(saveSettings(f.string(), a, err));
            Settings b;
            CHECK(loadSettings(f.string(), b, err) && b.allPanelTabs);
        }
        // its dynamic lights are kept with the stick's (levelLights)
        Settings w;
        w.levelLights[kX52LightsKey] = defaultX52LevelLights();
        CHECK(saveSettings(f.string(), w, err));
        Settings v;
        CHECK(loadSettings(f.string(), v, err));
        CHECK(v.levelLights[kX52LightsKey] == defaultX52LevelLights() && v.levelLights[kX52LightsKey].rules.front().pattern == "stall_airbus");
        CHECK(saveSettings(f.string(), s, err));
        {
            std::ofstream out(f);
            out << R"({"version": 5, "x52": {"fuel_unit": "barrels", "mfd_percent": 250, "enabled": "yes"}})";
        }
        Settings u;
        CHECK(loadSettings(f.string(), u, err));
        CHECK(u.x52.fuelUnit == "gal" && u.x52.mfdPercent == 100 && u.x52.enabled);
        Settings none;
        CHECK(saveSettings(f.string(), none, err));
        std::ifstream in(f);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(text.find("\"x52\"") == std::string::npos);  // nothing written while it is all default
    }
    {  // the desktop FCU's choices: ping host, sound outputs, voice level read back the same; the level kept in range
        std::string err;
        const fs::path f = tmp / "fcu_desktop.json";
        Settings s;
        s.fcu.vsShows = "ping";
        s.fcu.pingHost = "192.168.1.1:80";
        s.fcu.outputLit = "alsa_output.usb-headset.analog-stereo";
        s.fcu.outputUnlit = "alsa_output.pci-0000_00_1f.3.analog-stereo";
        s.fcu.voiceDb = -55;
        s.fcu.voiceSource = "easyeffects_source";
        s.fcu.buttons = {{"appr", "progress"}, {"exped", "voice"}, {"hdg_trk", "output"}};  // sorted, as the page keeps them
        s.fcu.autoBrightness = false;
        s.fcu.autoScreen = {70, 100, 100, 100};
        s.fcu.autoBacklight = {10, 25, 40, 0};
        CHECK(saveSettings(f.string(), s, err));
        Settings t;
        CHECK(loadSettings(f.string(), t, err));
        CHECK(t.fcu == s.fcu);
        {
            std::ifstream in(f);
            std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            const size_t at = text.find("-55");
            CHECK(at != std::string::npos);
            if (at != std::string::npos) text.replace(at, 3, "-99");
            std::ofstream out(f);
            out << text;
        }
        Settings u;
        CHECK(loadSettings(f.string(), u, err));
        CHECK(u.fcu.voiceDb == -70);
    }
    {  // before 0.9.40 the FCU followed the MCDU's levels plus an offset: the curves that show the same (0 stays 0, clamped to 0..100)
        std::string err;
        const fs::path f = tmp / "fcu_offsets.json";
        {
            std::ofstream out(f);
            out << R"({"fcu": {"follow_mcdu": false, "backlight_offset": -40, "screen_offset": 50, "lights_offset": 25},
                       "mcdu": {"auto_brightness": true, "auto_keys": [50, 65, 80, 0], "auto_lights": [20, 45, 70, 90], "auto_screen": [25, 50, 75, 95]}})";
        }
        Settings s;
        CHECK(loadSettings(f.string(), s, err));
        CHECK(!s.fcu.autoBrightness);
        CHECK((s.fcu.autoScreen == std::array<int, 4>{75, 100, 100, 100}));
        CHECK((s.fcu.autoBacklight == std::array<int, 4>{10, 25, 40, 0}));
        CHECK((s.fcu.autoLights == std::array<int, 4>{45, 70, 95, 100}));
        {
            std::ofstream out(f);  // MCDU on fixed levels: flat curves; no "follow_mcdu" = it followed
            out << R"({"fcu": {"screen_offset": -10}, "mcdu": {"screen_percent": 60, "keys_percent": 0, "led_percent": 40}})";
        }
        Settings t;
        CHECK(loadSettings(f.string(), t, err));
        CHECK(t.fcu.autoBrightness);
        CHECK((t.fcu.autoScreen == std::array<int, 4>{50, 50, 50, 50}));
        CHECK((t.fcu.autoBacklight == std::array<int, 4>{0, 0, 0, 0}));
        CHECK((t.fcu.autoLights == std::array<int, 4>{40, 40, 40, 40}));
        CHECK(saveSettings(f.string(), t, err));
        std::ifstream in(f);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(text.find("_offset") == std::string::npos && text.find("follow_mcdu") == std::string::npos);
    }
    {  // the voice app of the old Comms page goes to the FCU's Deafen; the FCU's own one wins
        std::string err;
        const fs::path f = tmp / "voice_app.json";
        {
            std::ofstream out(f);
            out << R"({"mcdu": {"comms_app": "discord", "comms_shortcuts": [{"label": "x", "keys": [30]}]}})";
        }
        Settings s;
        CHECK(loadSettings(f.string(), s, err) && s.fcu.voiceApp == "discord");
        {
            std::ofstream out(f);
            out << R"({"fcu": {"voice_app": "vesktop"}, "mcdu": {"comms_app": "discord"}})";
        }
        Settings t;
        CHECK(loadSettings(f.string(), t, err) && t.fcu.voiceApp == "vesktop");
        CHECK(saveSettings(f.string(), t, err));
        std::ifstream in(f);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(text.find("comms_app") == std::string::npos && text.find("\"voice_app\": \"vesktop\"") != std::string::npos);
    }
    {  // the Direct To page's web searches: kept only once changed, read back the same
        std::string err;
        const fs::path f = tmp / "searches.json";
        Settings s;
        CHECK(s.mcdu.webSearches.empty() && s.mcdu.isDefault());
        s.mcdu.webSearches = {{"DuckDuckGo", "https://duckduckgo.com/?q=%s"}, {"", ""}, {"Wiki FR", "https://fr.wikipedia.org/w/index.php?search=%s"}};
        CHECK(!s.mcdu.isDefault());
        CHECK(saveSettings(f.string(), s, err));
        Settings t;
        CHECK(loadSettings(f.string(), t, err) && t.mcdu.webSearches == s.mcdu.webSearches);
    }

    std::printf("the settings of the gates stay in the file while the gates are off\n");
    {
        Settings s;
        Profile p;
        p.name = "P";
        Binding b;
        b.input = {"dev", lr::input::InputKind::Axis, 3, 0};
        b.axis.detents.enabled = false;
        b.axis.detents.outIdle = 0.25;
        Action a;
        a.name = "STOP";
        b.onCutoff.push_back(a);
        p.bindings.push_back(b);
        Binding plain;
        plain.input = {"dev", lr::input::InputKind::Axis, 4, 0};
        p.bindings.push_back(plain);
        s.profiles.push_back(p);
        s.activeProfile = "P";
        std::string err;
        const fs::path f = tmp / "gates_off.json";
        CHECK(saveSettings(f.string(), s, err));
        Settings t;
        CHECK(loadSettings(f.string(), t, err));
        CHECK(t.profiles.size() == 1 && t.profiles[0].bindings.size() == 2);
        if (t.profiles[0].bindings.size() == 2) {
            CHECK(!t.profiles[0].bindings[0].axis.detents.enabled && t.profiles[0].bindings[0].axis.detents.outIdle == 0.25);
            CHECK(t.profiles[0].bindings[0].onCutoff.size() == 1 && t.profiles[0].bindings[0].onCutoff[0].name == "STOP");
        }
        // a plain axis is written as before: no gate settings of its own
        nlohmann::json j;
        std::ifstream in(f);
        in >> j;
        CHECK(!j["profiles"][0]["bindings"][1]["axis"].contains("detents") && !j["profiles"][0]["bindings"][1].contains("zone_actions"));
    }

    std::printf("a port outside 0..65535 is clamped, a config path without a directory can be saved\n");
    {
        const fs::path f = tmp / "port.json";
        std::ofstream(f) << R"({"version": 4, "port": 70000, "profiles": [{"name": "X", "aircraft": "A32NX", "bindings": []}]})";
        Settings s;
        std::string err;
        CHECK(loadSettings(f.string(), s, err));
        CHECK(s.port == 65535);
        const fs::path before = fs::current_path();
        fs::current_path(tmp);
        CHECK(saveSettings("no-directory-part.json", s, err));
        CHECK(fs::exists(tmp / "no-directory-part.json") && !fs::exists(tmp / "no-directory-part.json.tmp"));
        fs::current_path(before);
    }

    std::printf("the engine is given a profile again only when something it uses has changed\n");
    {
        Profile p;
        p.name = "P";
        Binding b;
        b.input = {"dev", lr::input::InputKind::Button, 1, 0};
        Action a;
        a.name = "GEAR_UP";
        b.onPress.push_back(a);
        p.bindings.push_back(b);
        const std::vector<AxisCalibration> none;
        const std::string first = engineFingerprint(p, none);
        p.bindings[0].group = "Gear";  // only the Bindings tab looks at it
        CHECK(engineFingerprint(p, none) == first);
        p.bindings[0].onPress[0].name = "GEAR_DOWN";
        CHECK(engineFingerprint(p, none) != first);
        std::vector<AxisCalibration> cals(1);
        CHECK(engineFingerprint(p, cals) != engineFingerprint(p, none));
    }

    {   // the plugins' part of the config: which are off, and each one's own settings, unchanged through a save
        const fs::path work = fs::temp_directory_path() / ("plugins_roundtrip_" + std::to_string(getpid()) + ".json");
        Settings s;
        s.profiles.push_back(Profile{});
        s.disabledPlugins = {"hello"};
        s.pluginSettings["hello"] = R"({"greet":false,"list":[1,2]})";
        std::string err;
        CHECK(saveSettings(work.string(), s, err));
        Settings t;
        CHECK(loadSettings(work.string(), t, err));
        CHECK(t.disabledPlugins == s.disabledPlugins);
        CHECK(t.pluginSettings.size() == 1 && t.pluginSettings["hello"] == R"({"greet":false,"list":[1,2]})");
        Settings none;
        none.profiles.push_back(Profile{});
        CHECK(saveSettings(work.string(), none, err));
        CHECK(slurp(work).find("\"plugins\"") == std::string::npos);  // a config without plugins is written as before
        fs::remove(work);
    }

    std::printf("profiles: other aircraft and switching automatically\n");
    {
        const fs::path work = tmp / "also.json";
        Settings s;
        Profile a320;
        a320.name = "A320neo v2";
        a320.aircraft = "microsoft-a320neo";
        a320.alsoAircraft = {"microsoft-a321"};
        a320.autoSwitch = true;
        Profile cj4;
        cj4.name = "CJ4 2024";
        cj4.aircraft = "Asobo_CJ4";
        cj4.autoSwitch = true;
        Profile c172;
        c172.name = "C172";
        c172.aircraft = "asobo_c172sp_g1000";
        s.profiles = {c172, a320, cj4};
        s.activeProfile = "C172";
        std::string err;
        CHECK(saveSettings(work.string(), s, err));
        Settings t;
        CHECK(loadSettings(work.string(), t, err));
        CHECK(t.profiles.size() == 3 && t.profiles[1].alsoAircraft == std::vector<std::string>{"microsoft-a321"} && t.profiles[1].autoSwitch);
        CHECK(!t.profiles[0].autoSwitch && t.profiles[0].alsoAircraft.empty());
        // the rule: the A321 picks the A320 profile, spelling does not matter, the CJ4 its own, the active profile is kept when it fits
        CHECK(profileFitsAircraft(t.profiles[1], "Microsoft_A321") && !profileFitsAircraft(t.profiles[1], "Asobo_CJ4"));
        const Profile* to = autoSwitchTarget(t, "microsoft-a321");
        CHECK(to && to->name == "A320neo v2");
        to = autoSwitchTarget(t, "asobo_cj4");
        CHECK(to && to->name == "CJ4 2024");
        CHECK(autoSwitchTarget(t, "asobo_c172sp_g1000") == nullptr);  // the active profile fits
        CHECK(autoSwitchTarget(t, "microsoft-a330") == nullptr);      // nothing fits: stay
        t.profiles[2].autoSwitch = false;
        CHECK(autoSwitchTarget(t, "asobo_cj4") == nullptr);           // fits, but does not switch by itself
        // a file without the new fields stays as it was
        Settings plain;
        plain.profiles.push_back(Profile{});
        CHECK(saveSettings(work.string(), plain, err));
        CHECK(slurp(work).find("also_aircraft") == std::string::npos && slurp(work).find("auto_switch") == std::string::npos);
        fs::remove(work);
    }

    {   // a device that now reports another name keeps its bindings (the stick's firmware turned "Winwing WINCTRL" into "WINCTRL WINCTRL")
        const std::string oldStick = "4098:bc2a:Winwing WINCTRL URSA MINOR Combat Joystick R", newStick = "4098:bc2a:WINCTRL WINCTRL URSA MINOR Combat Joystick R";
        const std::string throttle = "4098:b970:WINCTRL WINCTRL URSA MINOR Combat Throttle Metal.EX";
        auto bind = [](const std::string& dev, int code, const char* label) {
            Binding b;
            b.input = {dev, lr::input::InputKind::Button, code, 0};
            b.label = label;
            return b;
        };
        Settings s;
        Profile a321, a320;
        a321.name = "A321LR";
        a321.bindings = {bind(oldStick, 707, "AP disconnect"), bind(oldStick, 715, "A/THR"), bind(throttle, 300, "throttle")};
        a320.name = "A320neo v2";
        a320.bindings = {bind(oldStick, 707, "old AP disconnect"), bind(newStick, 707, "AP disconnect, bound again"), bind(oldStick, 288, "HDG")};
        s.profiles = {a321, a320};
        AxisCalibration cal;
        cal.device = oldStick;
        cal.code = 3;
        s.calibrations = {cal};
        lr::desktop::Binding db;
        db.input = {oldStick, lr::input::InputKind::Button, 290, 0};
        s.desktop.bindings = {db};

        // whichever name is plugged wins: the old one plugged takes the one binding made under the new name
        {
            Settings t = s;
            const auto back = adoptRenamedDevices(t, {oldStick, throttle});
            CHECK(back.size() == 1 && back[0].from == newStick && back[0].to == oldStick);
            CHECK(t.profiles[1].bindings.size() == 2 && t.profiles[1].bindings[0].label == "old AP disconnect");
        }
        // two devices share the vendor:product, or it is 0000:0000: nothing moves
        CHECK(adoptRenamedDevices(s, {newStick, "4098:bc2a:another stick", throttle}).empty());
        CHECK(adoptRenamedDevices(s, {"0000:0000:a", "0000:0000:b"}).empty());
        CHECK(s.profiles[0].bindings[0].input.device == oldStick);

        const auto renamed = adoptRenamedDevices(s, {newStick, throttle});
        CHECK(renamed.size() == 1 && renamed[0].from == oldStick && renamed[0].to == newStick);
        CHECK(s.profiles[0].bindings.size() == 3 && s.profiles[0].bindings[0].input.device == newStick && s.profiles[0].bindings[1].input.device == newStick);
        CHECK(s.profiles[0].bindings[2].input.device == throttle);  // another device: untouched
        // bound again under the new name: that one stays, the old one goes (one press must not act twice)
        CHECK(s.profiles[1].bindings.size() == 2 && s.profiles[1].bindings[0].label == "AP disconnect, bound again");
        CHECK(s.profiles[1].bindings[1].input.device == newStick && s.profiles[1].bindings[1].input.code == 288);
        CHECK(s.calibrations.size() == 1 && s.calibrations[0].device == newStick);
        CHECK(s.desktop.bindings.size() == 1 && s.desktop.bindings[0].input.device == newStick);
        CHECK(adoptRenamedDevices(s, {newStick, throttle}).empty());  // done once
    }
    {   // a left and a right stick that share a vendor:product: with only the left one plugged, the right one keeps its bindings
        const std::string left = "1234:5678:Acme Combat Stick L", right = "1234:5678:Acme Combat Stick R";
        Settings s;
        Profile p;
        Binding b;
        b.input = {right, lr::input::InputKind::Button, 288, 0};
        p.bindings = {b};
        s.profiles = {p};
        CHECK(adoptRenamedDevices(s, {left}).empty());
        CHECK(s.profiles[0].bindings[0].input.device == right);
        // the manufacturer came or went (a device without one is named by its product alone): one device
        CHECK(adoptRenamedDevices(s, {"1234:5678:Acme Combat Stick R v2"}).empty());   // another product
        CHECK(adoptRenamedDevices(s, {"1234:5678:Combat Stick R", right}).empty());    // the old name is plugged too
        Settings t = s;
        CHECK(adoptRenamedDevices(t, {"1234:5678:Combat Stick R"}).size() == 1);       // the manufacturer went
        t = s;
        CHECK(adoptRenamedDevices(t, {"1234:5678:Other Combat Stick R"}).size() == 1); // the manufacturer changed
    }

    std::printf(failures ? "\n%d check(s) FAILED\n" : "\nall checks passed\n", failures);
    return failures ? 1 : 0;
}
