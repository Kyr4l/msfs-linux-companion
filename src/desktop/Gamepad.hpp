// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The HOTAS as a virtual Xbox Series X|S pad (/dev/uinput), for games that only know gamepads. The pad exists only while the Gamepad
// mode is on and MSFS is not running, so the simulator never sees it. Switching profile keeps the same pad (only the mapping changes):
// a game never sees it unplugged. onInput() runs on the input thread, the rest on any thread.
#include <array>
#include <mutex>
#include <string>

#include "desktop/DesktopEngine.hpp"
#include "desktop/DesktopTypes.hpp"

namespace lr::desktop {

// What the pad reports, in its own units: buttons and the D-pad pressed or not, sticks -32768..32767 (up and left negative), triggers 0..1023.
struct PadState {
    std::array<bool, kPadControls> pressed{};  // the buttons and the D-pad
    std::array<int, kPadControls> value{};     // the sticks and the triggers
    bool operator==(const PadState&) const = default;
};

inline constexpr int kPadStickMax = 32767;
inline constexpr int kPadTriggerMax = 1023;

// An axis position (0..1 from the device) as a stick reading, after inverting and the dead zone (a fraction of the half travel).
int padStick(double position, bool invert, double deadZone);
// An axis position as a trigger reading: the part of the travel from `start` to `end` (0..1) goes from released to fully pressed.
int padTrigger(double position, bool invert, double start, double end);
// A button driven by an axis: pressed from `pressAt` along the travel, let go a little before it (no chatter at the edge).
bool padAxisButton(double position, bool invert, double pressAt, bool wasPressed);

class PadSink {
public:
    virtual ~PadSink() = default;
    virtual bool open(std::string& err) = 0;
    virtual void close() = 0;
    virtual void send(const PadState& state) = 0;  // only what changed since the last send
};

// The real pad. Its phys is input::kOwnPadPhys: this program's own joystick reader leaves it alone.
class UinputPad final : public PadSink {
public:
    ~UinputPad() override { close(); }
    bool open(std::string& err) override;
    void close() override;
    void send(const PadState& state) override;

private:
    int fd_ = -1;
    PadState sent_;
};

class GamepadEngine {
public:
    explicit GamepadEngine(PadSink& sink) : sink_(sink) {}
    void setAxisProbe(DesktopEngine::AxisProbe probe);
    void setProfile(const GamepadProfile& profile);  // the pad stays: everything is let go, then the axes are read where they are
    bool setActive(bool on);                         // on: the pad is made and shows the HOTAS as it is now; off: it goes away
    bool active() const;
    std::string error() const;
    PadState state() const;  // what the pad shows (worked out even while the pad is off, for the page's picture)

    void onInput(const input::InputEvent& ev);

private:
    void resetLocked();  // everything let go, the axes read where they are
    void applyLocked(const PadBinding& b, const input::InputEvent* ev, float axisNow);
    void sendLocked();

    mutable std::mutex m_;
    PadSink& sink_;
    DesktopEngine::AxisProbe probe_;
    GamepadProfile profile_;
    std::array<bool, kPadControls> sourceDown_{};  // per control: its source button / hat direction / axis past its point
    PadState state_;
    bool active_ = false;
    std::string error_;
};

}  // namespace lr::desktop
