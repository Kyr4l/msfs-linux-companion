// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// What a profile changes on the FCU (EFIS › FCU › Mapping): which value a display shows and when a lamp is lit. A part the profile
// does not set shows what fcu/FcuAircraft.hpp gives for the aircraft. The buttons and knobs are ordinary bindings of the profile on
// the input device kInputDevice; one without a binding does what FcuAircraft gives.
#include <cstdint>
#include <map>
#include <string>

namespace lr::fcu {

// The device key of the FCU's buttons in bindings. Vendor and product 0000:0000, so that the adoption of renamed devices
// (app/Profile.hpp) never moves these bindings to a joystick.
inline constexpr const char* kInputDevice = "0000:0000:WINCTRL FCU";

// Displays: "spd", "hdg", "alt", "vs". Lamps: the id of their button ("loc", "ap1", "ap2", "athr", "exped", "appr").
inline constexpr const char* kDisplayParts[] = {"spd", "hdg", "alt", "vs"};
inline constexpr const char* kLampParts[] = {"ap1", "ap2", "athr", "loc", "exped", "appr"};
inline bool isDisplayPart(const std::string& part) {
    for (const char* p : kDisplayParts)
        if (part == p) return true;
    return false;
}
inline bool isLampPart(const std::string& part) {
    for (const char* p : kLampParts)
        if (part == p) return true;
    return false;
}
const char* partLabel(const std::string& part);  // "SPD", "AP1" ...

enum class LampTest : uint8_t { NotZero, Equal, Above };

struct Reading {
    std::string var;      // "L:NAME" or "(A:NAME, unit)"
    std::string code;     // RPN calculator code, used instead of var when useCode
    bool useCode = false;
    LampTest test = LampTest::NotZero;  // lamps: lit when the value is not 0, equal to `value` or above it
    double value = 0;
    bool operator==(const Reading&) const = default;
    // What is read from the sim: the variable ("INI_X" is taken as "L:INI_X") or the code; "" when nothing is set.
    std::string source() const;
    bool lit(double v) const;  // lamps
};

using Readings = std::map<std::string, Reading>;  // by part

}  // namespace lr::fcu
