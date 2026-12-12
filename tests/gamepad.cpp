// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The Gamepad mode without a real pad: how an axis or a button becomes a stick, a trigger or a button of the pad, what the engine
// sends to the pad (a fake one here: a test never creates a device), and the profiles and hidden tabs in the config file.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <unistd.h>

#include "app/Profile.hpp"
#include "desktop/Gamepad.hpp"

namespace fs = std::filesystem;
using namespace lr;
using desktop::PadControl;

static int failures = 0;
#define CHECK(cond)                                                                                   \
    do {                                                                                              \
        if (!(cond)) { std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; } \
    } while (0)

namespace {
struct FakePad : desktop::PadSink {
    int opens = 0, closes = 0, sends = 0;
    bool isOpen = false;
    desktop::PadState last;
    bool open(std::string&) override { ++opens; isOpen = true; return true; }
    void close() override { ++closes; isOpen = false; }
    void send(const desktop::PadState& s) override { ++sends; last = s; }
};

input::InputEvent axis(const std::string& dev, int code, float pos) {
    input::InputEvent e;
    e.id = {dev, input::InputKind::Axis, code, 0};
    e.axis = pos;
    return e;
}
input::InputEvent button(const std::string& dev, int code, bool down) {
    input::InputEvent e;
    e.id = {dev, input::InputKind::Button, code, 0};
    e.pressed = down;
    return e;
}
input::InputEvent hat(const std::string& dev, int dir, bool down) {
    input::InputEvent e;
    e.id = {dev, input::InputKind::Hat, 0, dir};
    e.pressed = down;
    return e;
}
desktop::PadBinding bind(PadControl c, input::InputId id) {
    desktop::PadBinding b;
    b.control = c;
    b.input = std::move(id);
    return b;
}
int at(const desktop::PadState& s, PadControl c) { return s.value[static_cast<size_t>(c)]; }
bool down(const desktop::PadState& s, PadControl c) { return s.pressed[static_cast<size_t>(c)]; }
}  // namespace

static void mappingMath() {
    std::printf("mapping\n");
    // sticks: centre is 0, the ends are the full travel, up (the low end) is negative
    CHECK(desktop::padStick(0.5, false, 0.05) == 0);
    CHECK(desktop::padStick(0.0, false, 0.05) == -32767);
    CHECK(desktop::padStick(1.0, false, 0.05) == 32767);
    CHECK(desktop::padStick(1.0, true, 0.05) == -32767);
    CHECK(desktop::padStick(0.52, false, 0.05) == 0);  // inside the dead zone
    CHECK(desktop::padStick(0.75, false, 0.0) > 16000 && desktop::padStick(0.75, false, 0.0) < 16800);
    // triggers: the part of the travel from start to end
    CHECK(desktop::padTrigger(0.0, false, 0.0, 1.0) == 0);
    CHECK(desktop::padTrigger(1.0, false, 0.0, 1.0) == desktop::kPadTriggerMax);
    CHECK(desktop::padTrigger(0.5, false, 0.5, 1.0) == 0);
    CHECK(desktop::padTrigger(0.75, false, 0.5, 1.0) == 512);
    CHECK(desktop::padTrigger(0.0, true, 0.0, 1.0) == desktop::kPadTriggerMax);
    CHECK(desktop::padTrigger(0.6, false, 0.5, 0.5) == desktop::kPadTriggerMax);  // start = end: a step
    // a button from an axis, with a little room before it lets go
    CHECK(!desktop::padAxisButton(0.85, false, 0.9, false));
    CHECK(desktop::padAxisButton(0.9, false, 0.9, false));
    CHECK(desktop::padAxisButton(0.88, false, 0.9, true));
    CHECK(!desktop::padAxisButton(0.85, false, 0.9, true));
    CHECK(desktop::padAxisButton(0.05, true, 0.9, false));
}

static void engine() {
    std::printf("engine\n");
    const std::string dev = "4098:bc2a:URSA";
    desktop::GamepadProfile p;
    p.name = "Test";
    p.bindings.push_back(bind(PadControl::A, {dev, input::InputKind::Button, 300, 0}));
    p.bindings.push_back(bind(PadControl::LeftX, {dev, input::InputKind::Axis, 0, 0}));
    p.bindings.push_back(bind(PadControl::RT, {dev, input::InputKind::Axis, 2, 0}));
    p.bindings.push_back(bind(PadControl::LT, {dev, input::InputKind::Button, 301, 0}));
    p.bindings.push_back(bind(PadControl::DpadUp, {dev, input::InputKind::Hat, 0, 0}));
    p.bindings.push_back(bind(PadControl::DpadRight, {dev, input::InputKind::Hat, 0, 1}));
    desktop::PadBinding y = bind(PadControl::Y, {dev, input::InputKind::Axis, 5, 0});
    y.pressAt = 0.8;
    p.bindings.push_back(y);

    FakePad pad;
    desktop::GamepadEngine e(pad);
    e.setAxisProbe([&](const std::string& d, int code) -> float { return d == dev && code == 2 ? 1.0f : d == dev ? 0.5f : -1.0f; });
    e.setProfile(p);
    CHECK(pad.opens == 0 && pad.sends == 0);  // off: no pad, nothing sent
    e.onInput(button(dev, 300, true));
    CHECK(down(e.state(), PadControl::A));    // the page's picture follows even while the pad is off
    CHECK(pad.sends == 0);
    e.onInput(button(dev, 300, false));

    CHECK(e.setActive(true));
    CHECK(pad.opens == 1 && pad.isOpen);
    CHECK(at(pad.last, PadControl::RT) == desktop::kPadTriggerMax);  // the throttle read where it is on the way in
    CHECK(at(pad.last, PadControl::LeftX) == 0);
    e.onInput(button(dev, 300, true));
    CHECK(down(pad.last, PadControl::A));
    e.onInput(axis(dev, 0, 0.0f));
    CHECK(at(pad.last, PadControl::LeftX) == -32767);
    e.onInput(button(dev, 301, true));
    CHECK(at(pad.last, PadControl::LT) == desktop::kPadTriggerMax);
    e.onInput(hat(dev, 1, true));
    CHECK(down(pad.last, PadControl::DpadRight) && !down(pad.last, PadControl::DpadUp));
    e.onInput(axis(dev, 5, 0.85f));
    CHECK(down(pad.last, PadControl::Y));
    e.onInput(axis(dev, 5, 0.78f));
    CHECK(down(pad.last, PadControl::Y));   // still within the room before it lets go
    e.onInput(axis(dev, 5, 0.5f));
    CHECK(!down(pad.last, PadControl::Y));
    const int sendsBefore = pad.sends;
    e.onInput(button("other:dev", 300, true));
    CHECK(pad.sends == sendsBefore);        // another device: nothing

    // another profile: the same pad, everything let go
    desktop::GamepadProfile q;
    q.name = "Other";
    q.bindings.push_back(bind(PadControl::B, {dev, input::InputKind::Button, 300, 0}));
    e.setProfile(q);
    CHECK(pad.opens == 1 && pad.closes == 0);
    CHECK(!down(pad.last, PadControl::A) && !down(pad.last, PadControl::DpadRight));
    e.onInput(button(dev, 300, true));
    CHECK(down(pad.last, PadControl::B) && !down(pad.last, PadControl::A));

    // off: released, then the pad goes
    CHECK(!e.setActive(false));
    CHECK(pad.closes == 1 && !pad.isOpen);
    CHECK(pad.last == desktop::PadState{});
}

static void configFile() {
    std::printf("config\n");
    char tmpl[] = "/tmp/lr-gamepad-XXXXXX";
    const char* dir = mkdtemp(tmpl);
    CHECK(dir != nullptr);
    if (!dir) return;
    const std::string path = std::string(dir) + "/config.json";
    app::Settings s;
    s.hiddenTabs = {"Guides", "League of Legends"};
    s.gamepad.enabled = true;
    s.gamepad.active = "Ace Combat 7";
    desktop::GamepadProfile p;
    p.name = "Ace Combat 7";
    desktop::PadBinding rt = bind(PadControl::RT, {"4098:bc2a:URSA", input::InputKind::Axis, 2, 0});
    rt.start = 0.25;
    rt.end = 0.75;
    rt.invert = true;
    p.bindings.push_back(rt);
    desktop::PadBinding up = bind(PadControl::DpadUp, {"4098:bc2a:URSA", input::InputKind::Hat, 0, 0});
    p.bindings.push_back(up);
    desktop::PadBinding ls = bind(PadControl::LeftY, {"4098:bc2a:URSA", input::InputKind::Axis, 1, 0});
    ls.deadZone = 0.1;
    p.bindings.push_back(ls);
    s.gamepad.profiles.push_back(p);
    s.gamepad.profiles.push_back({"Forza", {}});
    std::string err;
    CHECK(app::saveSettings(path, s, err));
    app::Settings back;
    CHECK(app::loadSettings(path, back, err));
    CHECK(back.hiddenTabs == s.hiddenTabs);
    CHECK(back.gamepad == s.gamepad);

    // never both: a file with the desktop controls and the pad on keeps the desktop controls
    s.desktop.enabled = true;
    CHECK(app::saveSettings(path, s, err));
    CHECK(app::loadSettings(path, back, err));
    CHECK(back.desktop.enabled && !back.gamepad.enabled);

    // a renamed device takes its pad bindings along
    app::Settings r = back;
    r.gamepad.profiles[0].bindings[0].input.device = "4098:bc2a:Winwing URSA";
    const auto moved = app::adoptRenamedDevices(r, {"4098:bc2a:WINCTRL URSA"});
    (void)moved;
    CHECK(r.gamepad.profiles[0].bindings[0].input.device == "4098:bc2a:WINCTRL URSA");
    fs::remove_all(dir);
}

int main() {
    mappingMath();
    engine();
    configFile();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("all passed\n");
    return 0;
}
