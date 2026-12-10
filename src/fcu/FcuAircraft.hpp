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

#include "fcu/FcuMapping.hpp"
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

// The aircraft's own power and lights over its FCU, each 0..1 of the level set on the FCU tab. Only the A32NX so far (FlyByWire's
// FCU instrument and flight deck API): the digits need the FCU computers (A32NX_FCU_HEALTHY, from DC ESS or DC 2), the displays'
// backlight AC 1 (without it they stay faint, as the sim's LCD under cockpit light) and the glareshield's LCD knob
// (LIGHT POTENTIOMETER:87), the panel backlight the glareshield's INTEG LT knob (:84); ANN LT at DIM dims the button lamps, at TEST
// every segment, mark and lamp lights. Others: everything at 1.
struct AircraftLighting {
    bool digits = true;  // the displays show anything at all
    bool test = false;   // ANN LT TEST: every segment, mark and lamp
    double backlight = 1, screen = 1, lamps = 1;
};
AircraftLighting aircraftLighting(AircraftKind k, const ReadFn& read);
std::vector<std::string> lightingCodes(AircraftKind k);  // what aircraftLighting() reads, to keep watched
Display testDisplay();  // "888" everywhere, every mark and sign

// What a display or lamp reads in this aircraft when the profile does not set it, for the Mapping tab ("" when nothing: the EXPED lamp
// of the standard autopilot). Several values make some of them (dashes, dots, Mach): this is the main one.
std::string defaultSource(AircraftKind k, const std::string& part);
// The profile's own readings over what the aircraft gives: a display shows the value as a whole number (V/S as the unit shows it),
// a lamp is lit as its test says. A part whose value cannot be read yet keeps what it had.
void applyReadings(const Readings& readings, Display& d, Lamps& l, const ReadFn& read);
bool* lampFlag(Lamps& l, const std::string& part);  // nullptr for a part that is no lamp

// Formatting shared with the desktop: "+15##" style vertical speed, Mach as "078".
std::string formatVs(double fpm, bool& plus, bool& minus);

}  // namespace lr::fcu
