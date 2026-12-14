// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The WINCTRL 32 FCU on its hidraw node: the input report (buttons and knob clicks), the light frames and the display reports.
//
// Not tried on a unit yet. Everything here follows two community projects that drive the panel on Linux and macOS:
// schenlap/winwing_fcu (the protocol notes: digit wiring, commit report) and rswilem/winctrl-xplane-plugin (GPL-3.0, the C++
// driver: report layout, flag bits, light indexes). Written again here, not copied.
//
// Both kinds of frame are ones this program already sends to WINCTRL devices and checks before it writes them
// (haptics/WinwingHid.hpp): a light is SET_LEDX (0x49) to the FCU's controller (device 0x10, family 0xBB); the displays are the
// live report 0xF0 with function 258 (set) and then 259 (apply), the same pair as the throttle's live colours.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace lr::fcu {

inline constexpr uint16_t kVendorId = 0x4098;
inline constexpr uint8_t kDevice = 0x10, kFamily = 0xBB;  // the FCU's controller inside the USB device
inline constexpr size_t kReportSize = 64;

// 0xbb10 the FCU alone; with EFIS panels plugged into it: 0xbc1d (left), 0xbc1e (right), 0xba01 (both).
bool isFcuProduct(uint16_t productId);
bool hasEfisLeft(uint16_t productId);
bool hasEfisRight(uint16_t productId);

// The FCU's bits in the input report (report 1, bytes 1 to 4), in order. A knob turned one click is a short press of its Dec or
// Inc bit; push and pull are presses too. Alt100 / Alt1000 is a two-position switch: one of the two bits is always set.
enum class Button : uint8_t {
    SpdMach, Loc, HdgTrk, Ap1, Ap2, Athr, Exped, Metric, Appr,
    SpdDec, SpdInc, SpdPush, SpdPull,
    HdgDec, HdgInc, HdgPush, HdgPull,
    AltDec, AltInc, AltPush, AltPull,
    VsDec, VsInc, VsPush, VsPull,
    Alt100, Alt1000,
};
inline constexpr int kButtonCount = 27;
const char* buttonLabel(Button b);  // as printed or as the knob is used: "SPD/MACH", "SPD knob push" ...
const char* buttonId(Button b);     // for the settings file: "spd_mach", "spd_push" ...
bool buttonFromId(const std::string& id, Button& out);

// Which bits are set in an input report as read from hidraw (with its report id first). False for another report.
bool parseButtons(const uint8_t* report, size_t size, uint32_t& bits);

// Light indexes of SET_LEDX. Backlight, Screen (the displays) and Lights (how bright the green button lamps are) take 0..255;
// the lamps of the buttons take 0 or 1. The EXPED key has a backlight of its own (30): SimAppPro sends it the panel backlight's
// level each time (its FCU page sets lights 0 and 30 together, its A320neo workflow BacklightElLed and ExpedBacklightElLed).
enum class Led : uint8_t { Backlight = 0, Screen = 1, Lights = 2, Loc = 3, Ap1 = 5, Ap2 = 7, Athr = 9, Exped = 11, Appr = 13, ExpedBacklight = 30 };
using Frame = std::array<uint8_t, 14>;
Frame encodeLed(Led led, uint8_t value);
inline uint8_t percentToLevel(int percent) { return static_cast<uint8_t>(percent <= 0 ? 0 : percent >= 100 ? 255 : (percent * 255 + 50) / 100); }

// What the display strip shows. The texts are right-aligned into 3 (speed, heading), 5 (altitude) and 4 (vertical speed) digits;
// digits, space, '-' and a few letters work ('#' is the small "o" of "+15oo").
struct Display {
    std::string spd, hdg, alt, vs;
    bool spdLabel = false, machLabel = false, machComma = false, spdDot = false;   // SPD / MACH, the Mach point, the managed dot
    bool hdgLabel = false, trkLabel = false, latLabel = false, hdgDot = false;
    bool hdgVsLabel = false, trkFpaLabel = false;                                  // the HDG V/S - TRK FPA marks in the middle
    bool altLabel = false, altDot = false, lvlChLabel = false;                     // ALT, the managed dot, the LVL/CH bracket
    bool vsLabel = false, fpaLabel = false, fpaComma = false;
    bool vsPlus = false, vsMinus = false;                                           // the sign in front of the vertical speed
    bool operator==(const Display&) const = default;
};
uint8_t segmentsOf(char c);  // the FCU's segment bits of one character (0 for one it cannot show)

using Report = std::array<uint8_t, kReportSize>;
// The display report (function 258) and the one that makes the panel show it (259). `seq` is the report's sequence byte.
Report encodeDisplay(const Display& d, uint8_t seq);
Report encodeCommit(uint8_t seq);
// The first report SimAppPro and the community drivers send once the panel is open.
Report encodeInit();

}  // namespace lr::fcu
