// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "desktop/Gamepad.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "input/Evdev.hpp"
#include "util/Isolated.hpp"
#include "util/Log.hpp"

namespace lr::desktop {

namespace {
// The Linux code of each control, in the order of PadControl: the key of a button, the ABS_* of an axis, -1 the D-pad (one hat).
constexpr int kCodes[kPadControls] = {
    BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST,  // A B X Y: BTN_NORTH is BTN_X, BTN_WEST BTN_Y, as the xpad driver sends them
    BTN_TL, BTN_TR, BTN_SELECT, BTN_START, BTN_MODE,
    KEY_RECORD,  // Share, as the xpad driver reports the Series X|S pad's
    BTN_THUMBL, BTN_THUMBR, -1, -1, -1, -1, ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ,
};
constexpr int idx(PadControl c) { return static_cast<int>(c); }
}  // namespace

int padStick(double position, bool invert, double deadZone) {
    double v = std::clamp(position, 0.0, 1.0) * 2.0 - 1.0;
    if (invert) v = -v;
    const double dz = std::clamp(deadZone, 0.0, 0.9);
    const double a = std::fabs(v);
    if (a <= dz) return 0;
    const double out = (a - dz) / (1.0 - dz) * kPadStickMax;
    return static_cast<int>(std::lround(v < 0 ? -out : out));
}

int padTrigger(double position, bool invert, double start, double end) {
    double p = std::clamp(position, 0.0, 1.0);
    if (invert) p = 1.0 - p;
    double t;
    if (end - start < 0.01) t = p >= start ? 1.0 : 0.0;
    else t = std::clamp((p - start) / (end - start), 0.0, 1.0);
    return static_cast<int>(std::lround(t * kPadTriggerMax));
}

bool padAxisButton(double position, bool invert, double pressAt, bool wasPressed) {
    double p = std::clamp(position, 0.0, 1.0);
    if (invert) p = 1.0 - p;
    return wasPressed ? p >= pressAt - 0.03 : p >= pressAt;
}

// ---------------------------------------------------------------- the virtual pad

bool UinputPad::open(std::string& err) {
    if (isolatedRun()) { err = "test run"; return false; }  // a test never creates real devices
    if (fd_ >= 0) return true;
    const int fd = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        err = std::string("/dev/uinput: ") + strerror(errno);
        return false;
    }
    bool ok = ioctl(fd, UI_SET_EVBIT, EV_KEY) == 0 && ioctl(fd, UI_SET_EVBIT, EV_ABS) == 0 && ioctl(fd, UI_SET_EVBIT, EV_SYN) == 0;
    for (int i = 0; i < kPadControls; ++i) {
        const PadControl c = static_cast<PadControl>(i);
        if (kCodes[i] >= 0 && !padIsStick(c) && !padIsTrigger(c)) ok = ok && ioctl(fd, UI_SET_KEYBIT, kCodes[i]) == 0;
    }
    auto axis = [&](int code, int lo, int hi, int fuzz, int flat) {
        uinput_abs_setup a{};
        a.code = static_cast<__u16>(code);
        a.absinfo.minimum = lo;
        a.absinfo.maximum = hi;
        a.absinfo.fuzz = fuzz;
        a.absinfo.flat = flat;
        ok = ok && ioctl(fd, UI_SET_ABSBIT, code) == 0 && ioctl(fd, UI_ABS_SETUP, &a) == 0;
    };
    // as the xpad driver sets up a real Series X|S pad
    for (int code : {ABS_X, ABS_Y, ABS_RX, ABS_RY}) axis(code, -32768, 32767, 16, 128);
    axis(ABS_Z, 0, kPadTriggerMax, 0, 0);
    axis(ABS_RZ, 0, kPadTriggerMax, 0, 0);
    axis(ABS_HAT0X, -1, 1, 0, 0);
    axis(ABS_HAT0Y, -1, 1, 0, 0);
    ok = ok && ioctl(fd, UI_SET_PHYS, input::kOwnPadPhys) == 0;
    uinput_setup setup{};
    setup.id.bustype = BUS_USB;
    setup.id.vendor = 0x045e;   // Microsoft
    setup.id.product = 0x0b12;  // Xbox Series X|S controller
    setup.id.version = 0x0509;
    snprintf(setup.name, sizeof setup.name, "%s", "Microsoft Xbox Series S|X Controller");
    ok = ok && ioctl(fd, UI_DEV_SETUP, &setup) == 0 && ioctl(fd, UI_DEV_CREATE) == 0;
    if (!ok) {
        err = std::string("cannot create the virtual pad: ") + strerror(errno);
        ::close(fd);
        return false;
    }
    fd_ = fd;
    sent_ = PadState{};
    LOG_INFO("Gamepad: virtual Xbox pad created");
    return true;
}

void UinputPad::close() {
    if (fd_ < 0) return;
    ioctl(fd_, UI_DEV_DESTROY);
    ::close(fd_);
    fd_ = -1;
    LOG_INFO("Gamepad: virtual Xbox pad removed");
}

void UinputPad::send(const PadState& s) {
    if (fd_ < 0) return;
    std::vector<input_event> evs;
    evs.reserve(32);
    auto push = [&](int type, int code, int value) {
        input_event e{};
        e.type = static_cast<__u16>(type);
        e.code = static_cast<__u16>(code);
        e.value = value;
        evs.push_back(e);
    };
    for (int i = 0; i < kPadControls; ++i) {
        const PadControl pc = static_cast<PadControl>(i);
        if (kCodes[i] < 0) continue;
        if (padIsStick(pc) || padIsTrigger(pc)) {
            if (s.value[i] != sent_.value[i]) push(EV_ABS, kCodes[i], s.value[i]);
        } else if (s.pressed[i] != sent_.pressed[i]) {
            push(EV_KEY, kCodes[i], s.pressed[i] ? 1 : 0);
        }
    }
    auto hat = [](const PadState& st, PadControl neg, PadControl pos) { return (st.pressed[idx(pos)] ? 1 : 0) - (st.pressed[idx(neg)] ? 1 : 0); };
    const int hx = hat(s, PadControl::DpadLeft, PadControl::DpadRight), hy = hat(s, PadControl::DpadUp, PadControl::DpadDown);
    if (hx != hat(sent_, PadControl::DpadLeft, PadControl::DpadRight)) push(EV_ABS, ABS_HAT0X, hx);
    if (hy != hat(sent_, PadControl::DpadUp, PadControl::DpadDown)) push(EV_ABS, ABS_HAT0Y, hy);
    if (evs.empty()) {
        sent_ = s;
        return;
    }
    push(EV_SYN, SYN_REPORT, 0);
    // A write to uinput goes straight to the input core: there is no queue to fill (O_NONBLOCK only concerns reads), and it fails only on a
    // signal or a bad frame. Then the state is not taken as sent: the next frame sends the difference again.
    const size_t size = evs.size() * sizeof(input_event);
    if (::write(fd_, evs.data(), size) == static_cast<ssize_t>(size)) sent_ = s;
}

// ---------------------------------------------------------------- the engine

void GamepadEngine::setAxisProbe(DesktopEngine::AxisProbe probe) {
    std::lock_guard<std::mutex> lock(m_);
    probe_ = std::move(probe);
}

void GamepadEngine::setProfile(const GamepadProfile& profile) {
    std::lock_guard<std::mutex> lock(m_);
    if (profile == profile_) return;
    profile_ = profile;
    resetLocked();
    sendLocked();
}

bool GamepadEngine::setActive(bool on) {
    std::lock_guard<std::mutex> lock(m_);
    if (on == active_) return active_;
    if (on) {
        std::string err;
        if (!sink_.open(err)) {
            if (err != error_) LOG_WARN("Gamepad: %s", err.c_str());
            error_ = err;
            return false;
        }
        error_.clear();
        active_ = true;
        resetLocked();
        sink_.send(state_);
    } else {
        sink_.send(PadState{});  // let go of everything before the pad goes
        sink_.close();
        active_ = false;
    }
    return active_;
}

bool GamepadEngine::active() const {
    std::lock_guard<std::mutex> lock(m_);
    return active_;
}

std::string GamepadEngine::error() const {
    std::lock_guard<std::mutex> lock(m_);
    return error_;
}

PadState GamepadEngine::state() const {
    std::lock_guard<std::mutex> lock(m_);
    return state_;
}

void GamepadEngine::resetLocked() {
    state_ = PadState{};
    sourceDown_.fill(false);
    for (const auto& b : profile_.bindings) {
        if (b.input.device.empty() || b.input.kind != input::InputKind::Axis || !probe_) continue;
        const float now = probe_(b.input.device, b.input.code);
        if (now >= 0) applyLocked(b, nullptr, now);
    }
}

void GamepadEngine::applyLocked(const PadBinding& b, const input::InputEvent* ev, float axisNow) {
    const int i = idx(b.control);
    if (i < 0 || i >= kPadControls) return;
    const bool axisSource = b.input.kind == input::InputKind::Axis;
    const float pos = ev ? ev->axis : axisNow;
    if (padIsStick(b.control)) {
        if (axisSource) state_.value[i] = padStick(pos, b.invert, b.deadZone);
    } else if (padIsTrigger(b.control)) {
        if (axisSource) state_.value[i] = padTrigger(pos, b.invert, b.start, b.end);
        else state_.value[i] = ev && ev->pressed ? kPadTriggerMax : 0;
    } else {
        if (axisSource) sourceDown_[i] = padAxisButton(pos, b.invert, b.pressAt, sourceDown_[i]);
        else sourceDown_[i] = ev && ev->pressed;
        state_.pressed[i] = sourceDown_[i];
    }
}

void GamepadEngine::sendLocked() {
    if (active_) sink_.send(state_);
}

void GamepadEngine::onInput(const input::InputEvent& ev) {
    std::lock_guard<std::mutex> lock(m_);
    bool touched = false;
    for (const auto& b : profile_.bindings) {
        const input::InputId& in = b.input;
        if (in.device.empty() || in.device != ev.id.device || in.kind != ev.id.kind || in.code != ev.id.code) continue;
        if (in.kind == input::InputKind::Hat && in.dir != ev.id.dir) continue;
        applyLocked(b, &ev, ev.axis);
        touched = true;
    }
    if (touched) sendLocked();
}

}  // namespace lr::desktop
