// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// What a plugin's MCDU pages or a Game API program shows on the WINCTRL FCU while it has the MCDU's screen (McduApp::fcuView,
// the Game API's "fcu" message). It comes before the aircraft and the desktop; without one the FCU keeps theirs.
#include <cstdint>
#include <string>

#include "fcu/FcuProtocol.hpp"

namespace lr::fcu {

enum AppLamp : uint8_t { kLampLoc = 1, kLampAp1 = 2, kLampAp2 = 4, kLampAthr = 8, kLampExped = 16, kLampAppr = 32 };
inline constexpr uint8_t kAppLamps = 63;

struct AppView {
    // Right-aligned into 3, 3, 5 and 4 digits; a longer text loses its first characters. Digits, space, '-' and the letters
    // segmentsOf() knows; anything else is blank.
    std::string spd, hdg, alt, vs;
    int vsSign = 0;      // +1 a plus, -1 a minus in front of V/S, 0 none
    uint8_t lamps = 0;   // AppLamp bits: lit
    uint8_t flash = 0;   // AppLamp bits: flashing (twice a second)
    bool operator==(const AppView&) const = default;
};

// "loc", "ap1", "ap2", "athr", "exped", "appr" -> its bit (0 for another name)
inline uint8_t appLampBit(const std::string& name) {
    if (name == "loc") return kLampLoc;
    if (name == "ap1") return kLampAp1;
    if (name == "ap2") return kLampAp2;
    if (name == "athr") return kLampAthr;
    if (name == "exped") return kLampExped;
    if (name == "appr") return kLampAppr;
    return 0;
}

// The text the FCU can show of `s` in `width` digits: upper case, characters it cannot draw as spaces, the last `width` kept.
inline std::string appText(const std::string& s, size_t width) {
    std::string out;
    for (char c : s) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        out += c == ' ' || segmentsOf(c) ? c : ' ';
    }
    return out.size() > width ? out.substr(out.size() - width) : out;
}

// Pages that want the FCU (a plugin's MCDU pages) also derive from this. The MCDU's thread asks for it while the pages have the screen:
// fcuView() after each render (false leaves the FCU to the aircraft or the desktop), onFcu() for its buttons, a knob's click, push and
// pull (not the 100 / 1000 switch). Kept apart from McduApp so plugins built without it still load and run (they simply have no FCU).
class FcuClient {
public:
    virtual ~FcuClient() = default;
    virtual bool fcuView(AppView& view) = 0;
    virtual void onFcu(Button button) = 0;
};

}  // namespace lr::fcu
