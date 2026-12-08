// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// What the FCU's knobs and buttons do in an aircraft, and what its displays and lamps show there.
//
// FlyByWire A32NX: the events and variables of its flight deck API (docs.flybywiresim.com, a32nx-api; fbw-a32nx/docs/a320-simvars.md).
// iniBuilds Airbuses of MSFS 2024: the controls of data/microsoft_a320neo_catalog.json (ALT knob and 100/1000 checked on the
// aircraft, the rest MobiFlight HubHop presets); its displays and lamps are read from the standard autopilot variables (not checked).
// Any other aircraft: the standard autopilot events and variables of MSFS, which most autopilots (G1000 NXi, CJ4 ...) follow.
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "fcu/FcuProtocol.hpp"

namespace lr::fcu {

enum class AircraftKind { Generic, FlyByWire, IniBuilds };
const char* kindLabel(AircraftKind k);  // "Standard autopilot", "FlyByWire A32NX", "iniBuilds Airbus"

// Calculator code for one press of `b` ("" when it does nothing in this aircraft). `alt1000`: the 100/1000 switch is on 1000.
std::string actionCode(AircraftKind k, Button b, bool alt1000);
std::string actionLabel(AircraftKind k, Button b);  // what it does, for the settings ("Speed down", "AP1" ...); "" for nothing

// The values to watch (L: names and calculator code), and the display and lamps built from them.
std::vector<std::string> watchedCodes(AircraftKind k);
using ReadFn = std::function<std::optional<double>(const std::string&)>;
Display aircraftDisplay(AircraftKind k, const ReadFn& read);
struct Lamps {
    bool loc = false, ap1 = false, ap2 = false, athr = false, exped = false, appr = false;
    bool operator==(const Lamps&) const = default;
};
Lamps aircraftLamps(AircraftKind k, const ReadFn& read);

// Formatting shared with the desktop: "+15##" style vertical speed, Mach as "078".
std::string formatVs(double fpm, bool& plus, bool& minus);

}  // namespace lr::fcu
