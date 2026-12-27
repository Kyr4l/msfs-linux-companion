// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The Saitek X52 / X52 Pro (Logitech, Mad Catz): its MFD, clock, shift indicator and LEDs, and the mini stick that drives the pages.
//
// The unit takes vendor control requests on endpoint 0 (request 0x91, no data; wIndex = command, wValue = its value), as documented
// by libx52 (github.com/nirenjan/libx52, docs/specs/vendor_api.md). They go through usbfs (/dev/bus/usb/BBB/DDD, USBDEVFS_CONTROL)
// while the kernel's HID driver keeps the joystick: the sim and the companion's own input see it as before. Checked on an X52
// (06a3:0255) on 2026-12-27: text on the three lines, MFD brightness, clock 1 and 2, date, shift indicator.
//
// FUNCTION, START/STOP and RESET under the MFD belong to the unit's firmware (clock / stopwatch) and cannot be taken from it, so the
// pages are driven by the throttle's mini stick (two 4-bit axes) and the button next to it.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lr::x52 {

inline constexpr uint16_t kVendorId = 0x06a3;
bool isX52Product(uint16_t productId);  // 0x0255, 0x075c (X52), 0x0762 (X52 Pro)
bool isPro(uint16_t productId);         // only the Pro has LEDs that can be set one by one (red / amber / green)
const char* productLabel(uint16_t productId);

inline constexpr int kLines = 3, kColumns = 16;

// One vendor request.
struct Command {
    uint16_t index = 0, value = 0;
    bool operator==(const Command&) const = default;
};
inline constexpr uint8_t kRequest = 0x91;

// The MFD keeps ASCII from space to '~'; anything else (UTF-8 included) becomes '?'. At most 16 characters.
std::string mfdText(const std::string& s);
// One line (0..2): cleared, then two characters a request (low byte first). Trailing spaces are not sent: the cleared line is blank.
std::vector<Command> encodeLine(int line, const std::string& text);
Command mfdBrightness(int percent);  // 0..100 -> 0..128
Command ledBrightness(int percent);
Command shiftIndicator(bool on);
Command blink(bool on);  // the clutch (i) button and hat LEDs blink
// Clock 1: absolute, 24 h. Clocks 2 and 3 (which 2 or 3): an offset in minutes from clock 1 (-1023..1023).
Command clock1(int hour, int minute);
Command clockOffset(int which, int minutes);
Command date(int day, int month);
Command year(int year);

// The X52 Pro's LEDs (libx52's numbering): 1 fire, 2/3 A red/green, 4/5 B, 6/7 D, 8/9 E, 10/11 T1, 12/13 T2, 14/15 T3, 16/17 POV,
// 18/19 clutch (i), 20 throttle. A button with a red and a green LED is amber with both on.
Command led(int number, bool on);
enum class LedColor { Off, Red, Amber, Green };
struct ProLed {
    const char* id;     // for the settings file: "fire", "a", "b", "d", "e", "t1", "t2", "t3", "pov", "clutch", "throttle"
    const char* label;
    int red, green;     // LED numbers; a single-colour LED has green = 0 and is on with any colour
};
const std::vector<ProLed>& proLeds();
std::vector<Command> ledColor(const ProLed& l, LedColor c);
const char* colorId(LedColor c);  // "off", "red", "amber", "green"
std::optional<LedColor> colorFromId(const std::string& id);

// ---------------------------------------------------------------- the mini stick and its button (evdev codes, checked on the X52)

inline constexpr int kAbsStickX = 0x28, kAbsStickY = 0x29;  // 0..15, centre 8; up and left are 0
inline constexpr int kKeyPage = 0x2ce;                       // the button next to the mini stick (button 30)

enum class Nav { Up, Down, Left, Right };
struct NavEvent {
    Nav nav;
    bool pressed;
};
// The two axes as four direction keys: a push counts past 3 / 13, ends back within 6..10 (a resting stick that wobbles a step
// does nothing), and the stronger axis wins on a diagonal.
class Stick {
public:
    std::vector<NavEvent> update(int axis, int value);
    std::optional<Nav> held() const { return held_; }

private:
    int x_ = 8, y_ = 8;
    std::optional<Nav> held_;
};

// ---------------------------------------------------------------- finding a unit

struct Unit {
    std::string usbPath;    // /dev/bus/usb/BBB/DDD
    std::string eventPath;  // /dev/input/eventN of its joystick
    uint16_t productId = 0;
    bool operator==(const Unit&) const = default;
};
// The first X52 plugged in (sysfs: under `sysRoot`, "" for /sys); nullopt when there is none.
std::optional<Unit> findUnit(const std::string& sysRoot = {});

}  // namespace lr::x52
