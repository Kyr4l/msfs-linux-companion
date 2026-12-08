// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "fcu/FcuAircraft.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lr::fcu {

const char* kindLabel(AircraftKind k) {
    switch (k) {
        case AircraftKind::FlyByWire: return "FlyByWire A32NX";
        case AircraftKind::IniBuilds: return "iniBuilds Airbus";
        default: return "Standard autopilot";
    }
}

namespace {
std::string k(const char* event) { return std::string("(>K:") + event + ")"; }
std::string l(const char* var) { return std::string("1 (>L:") + var + ")"; }

std::string fbw(Button b) {
    switch (b) {
        case Button::SpdDec: return k("A32NX.FCU_SPD_DEC");
        case Button::SpdInc: return k("A32NX.FCU_SPD_INC");
        case Button::SpdPush: return k("A32NX.FCU_SPD_PUSH");
        case Button::SpdPull: return k("A32NX.FCU_SPD_PULL");
        case Button::HdgDec: return k("A32NX.FCU_HDG_DEC");
        case Button::HdgInc: return k("A32NX.FCU_HDG_INC");
        case Button::HdgPush: return k("A32NX.FCU_HDG_PUSH");
        case Button::HdgPull: return k("A32NX.FCU_HDG_PULL");
        case Button::AltDec: return k("A32NX.FCU_ALT_DEC");
        case Button::AltInc: return k("A32NX.FCU_ALT_INC");
        case Button::AltPush: return k("A32NX.FCU_ALT_PUSH");
        case Button::AltPull: return k("A32NX.FCU_ALT_PULL");
        case Button::VsDec: return k("A32NX.FCU_VS_DEC");
        case Button::VsInc: return k("A32NX.FCU_VS_INC");
        case Button::VsPush: return k("A32NX.FCU_VS_PUSH");
        case Button::VsPull: return k("A32NX.FCU_VS_PULL");
        case Button::SpdMach: return k("A32NX.FCU_SPD_MACH_TOGGLE_PUSH");
        case Button::Loc: return k("A32NX.FCU_LOC_PUSH");
        case Button::HdgTrk: return k("A32NX.FCU_TRK_FPA_TOGGLE_PUSH");
        case Button::Ap1: return k("A32NX.FCU_AP_1_PUSH");
        case Button::Ap2: return k("A32NX.FCU_AP_2_PUSH");
        case Button::Athr: return k("A32NX.FCU_ATHR_PUSH");
        case Button::Exped: return k("A32NX.FCU_EXPED_PUSH");
        case Button::Metric: return k("A32NX.FCU_METRIC_ALT_TOGGLE_PUSH");
        case Button::Appr: return k("A32NX.FCU_APPR_PUSH");
        case Button::Alt100: return "100 " + k("A32NX.FCU_ALT_INCREMENT_SET");
        case Button::Alt1000: return "1000 " + k("A32NX.FCU_ALT_INCREMENT_SET");
    }
    return {};
}

std::string ini(Button b) {
    switch (b) {
        case Button::SpdDec: return l("INI_AIRSPEED_DIAL_DN_COMMAND");
        case Button::SpdInc: return l("INI_AIRSPEED_DIAL_UP_COMMAND");
        case Button::SpdPush: return l("INI_FCU_MANAGED_SPEED_BUTTON");
        case Button::SpdPull: return l("INI_FCU_SELECTED_SPEED_BUTTON");
        case Button::HdgDec: return l("INI_HEADING_DIAL_DN_COMMAND");
        case Button::HdgInc: return l("INI_HEADING_DIAL_UP_COMMAND");
        case Button::HdgPush: return l("INI_FCU_MANAGED_HEADING_BUTTON");
        case Button::HdgPull: return l("INI_FCU_SELECTED_HEADING_BUTTON");
        case Button::AltDec: return l("INI_ALTITUDE_DIAL_DN_COMMAND");
        case Button::AltInc: return l("INI_ALTITUDE_DIAL_UP_COMMAND");
        case Button::AltPush: return l("INI_FCU_ALTITUDE_PUSH_COMMAND");
        case Button::AltPull: return l("INI_FCU_ALTITUDE_PULL_COMMAND");
        case Button::VsDec: return l("INI_VVI_DIAL_DN_COMMAND");
        case Button::VsInc: return l("INI_VVI_DIAL_UP_COMMAND");
        case Button::VsPush: return l("INI_FCU_PUSH_COMMAND");
        case Button::VsPull: return l("AP9_BUTTON");
        case Button::SpdMach: return l("INI_SPD_MACH_BUTTON");
        case Button::Loc: return l("AP6_BUTTON");
        case Button::HdgTrk: return l("INI_FCU_HDG_VS_COMMAND");
        case Button::Ap1: return l("INI_AP1_BUTTON");
        case Button::Ap2: return l("INI_AP2_BUTTON");
        case Button::Athr: return l("AP8_BUTTON");
        case Button::Exped: return l("A320_FCU_EXPEDITE_COMMAND");
        case Button::Metric: return "(L:INI_FCU_METRIC_STATE) ! (>L:INI_FCU_METRIC_STATE)";
        case Button::Appr: return l("AP7_BUTTON");
        // the checked toggle, sent only when the knob is on the other step (catalog: "ALT 100/1000: 100" and ": 1000")
        case Button::Alt100: return "(L:INI_ALTITUDE_STATE) if{ 1 (>L:INI_FCU_ALTITUDE_MODE_COMMAND) }";
        case Button::Alt1000: return "(L:INI_ALTITUDE_STATE) ! if{ 1 (>L:INI_FCU_ALTITUDE_MODE_COMMAND) }";
    }
    return {};
}

std::string generic(Button b, bool alt1000) {
    switch (b) {
        case Button::SpdDec: return k("AP_SPD_VAR_DEC");
        case Button::SpdInc: return k("AP_SPD_VAR_INC");
        case Button::SpdPush: return k("AP_PANEL_SPEED_HOLD");
        case Button::HdgDec: return k("HEADING_BUG_DEC");
        case Button::HdgInc: return k("HEADING_BUG_INC");
        case Button::HdgPush: return "(A:PLANE HEADING DEGREES MAGNETIC, degrees) (>K:HEADING_BUG_SET)";  // the bug to the nose
        case Button::HdgPull: return k("AP_PANEL_HEADING_HOLD");
        // the 1000 step: to the next (or previous) whole thousand
        case Button::AltDec: return alt1000 ? "(A:AUTOPILOT ALTITUDE LOCK VAR, feet) 1 - 1000 / flr 1000 * 0 max (>K:AP_ALT_VAR_SET_ENGLISH)" : k("AP_ALT_VAR_DEC");
        case Button::AltInc: return alt1000 ? "(A:AUTOPILOT ALTITUDE LOCK VAR, feet) 1000 / flr 1 + 1000 * (>K:AP_ALT_VAR_SET_ENGLISH)" : k("AP_ALT_VAR_INC");
        case Button::AltPush: return k("AP_PANEL_ALTITUDE_HOLD");
        case Button::AltPull: return k("FLIGHT_LEVEL_CHANGE");
        case Button::VsDec: return k("AP_VS_VAR_DEC");
        case Button::VsInc: return k("AP_VS_VAR_INC");
        case Button::VsPush: return "0 (>K:AP_VS_VAR_SET_ENGLISH)";  // level off, as on the Airbus
        case Button::VsPull: return k("AP_PANEL_VS_HOLD");
        case Button::SpdMach: return k("AP_MANAGED_SPEED_IN_MACH_TOGGLE");
        case Button::Loc: return k("AP_NAV1_HOLD");
        case Button::Ap1: return k("AP_MASTER");
        case Button::Ap2: return k("YAW_DAMPER_TOGGLE");
        case Button::Athr: return k("AUTO_THROTTLE_ARM");
        case Button::Appr: return k("AP_APR_HOLD");
        default: return {};  // SPD pull, HDG-TRK, EXPED, METRIC ALT and the 100/1000 switch (read by the ALT knob) have no standard event
    }
}
}  // namespace

std::string actionCode(AircraftKind kind, Button b, bool alt1000) {
    switch (kind) {
        case AircraftKind::FlyByWire: return fbw(b);
        case AircraftKind::IniBuilds: return ini(b);
        default: return generic(b, alt1000);
    }
}

std::string actionLabel(AircraftKind kind, Button b) {
    if (actionCode(kind, b, false).empty()) return {};
    const bool airbus = kind != AircraftKind::Generic;
    switch (b) {
        case Button::SpdDec: return "Speed down";
        case Button::SpdInc: return "Speed up";
        case Button::SpdPush: return airbus ? "Managed speed" : "Speed hold";
        case Button::SpdPull: return "Selected speed";
        case Button::HdgDec: return "Heading left";
        case Button::HdgInc: return "Heading right";
        case Button::HdgPush: return airbus ? "Managed heading" : "Heading bug to nose";
        case Button::HdgPull: return airbus ? "Selected heading" : "Heading mode";
        case Button::AltDec: return "Altitude down";
        case Button::AltInc: return "Altitude up";
        case Button::AltPush: return airbus ? "Managed climb / descent" : "Altitude hold";
        case Button::AltPull: return airbus ? "Open climb / descent" : "Flight level change";
        case Button::VsDec: return "V/S down";
        case Button::VsInc: return "V/S up";
        case Button::VsPush: return "Level off";
        case Button::VsPull: return airbus ? "Selected V/S" : "V/S mode";
        case Button::SpdMach: return "Speed / Mach";
        case Button::Loc: return airbus ? "LOC" : "NAV";
        case Button::HdgTrk: return "HDG-V/S / TRK-FPA";
        case Button::Ap1: return airbus ? "AP1" : "Autopilot";
        case Button::Ap2: return airbus ? "AP2" : "Yaw damper";
        case Button::Athr: return airbus ? "A/THR" : "Autothrottle";
        case Button::Exped: return "EXPED";
        case Button::Metric: return "Metric altitude";
        case Button::Appr: return "Approach";
        case Button::Alt100: return "100 ft steps";
        case Button::Alt1000: return "1000 ft steps";
    }
    return {};
}

namespace {
constexpr const char* kFbw[] = {
    "L:A32NX_FCU_AFS_DISPLAY_SPD_MACH_VALUE", "L:A32NX_FCU_AFS_DISPLAY_SPD_MACH_DASHES", "L:A32NX_FCU_AFS_DISPLAY_SPD_MACH_MANAGED",
    "L:A32NX_FCU_AFS_DISPLAY_MACH_MODE", "L:A32NX_FCU_AFS_DISPLAY_HDG_TRK_VALUE", "L:A32NX_FCU_AFS_DISPLAY_HDG_TRK_DASHES",
    "L:A32NX_FCU_AFS_DISPLAY_HDG_TRK_MANAGED", "L:A32NX_FCU_AFS_DISPLAY_TRK_FPA_MODE", "L:A32NX_FCU_AFS_DISPLAY_ALT_VALUE",
    "L:A32NX_FCU_AFS_DISPLAY_LVL_CH_MANAGED", "L:A32NX_FCU_AFS_DISPLAY_VS_FPA_VALUE", "L:A32NX_FCU_AFS_DISPLAY_VS_FPA_DASHES",
    "L:A32NX_FCU_AP_1_LIGHT_ON", "L:A32NX_FCU_AP_2_LIGHT_ON", "L:A32NX_FCU_ATHR_LIGHT_ON", "L:A32NX_FCU_LOC_LIGHT_ON",
    "L:A32NX_FCU_EXPED_LIGHT_ON", "L:A32NX_FCU_APPR_LIGHT_ON",
};
constexpr const char* kStd[] = {
    "(A:AUTOPILOT AIRSPEED HOLD VAR, knots)", "(A:AUTOPILOT MACH HOLD VAR, number)", "(A:AUTOPILOT MANAGED SPEED IN MACH, bool)",
    "(A:AUTOPILOT HEADING LOCK DIR, degrees)", "(A:AUTOPILOT ALTITUDE LOCK VAR, feet)", "(A:AUTOPILOT VERTICAL HOLD VAR, feet per minute)",
    "(A:AUTOPILOT SPEED SLOT INDEX, number)", "(A:AUTOPILOT HEADING SLOT INDEX, number)", "(A:AUTOPILOT ALTITUDE SLOT INDEX, number)",
    "(A:AUTOPILOT MASTER, bool)", "(A:AUTOPILOT YAW DAMPER, bool)", "(A:AUTOPILOT THROTTLE ARM, bool)", "(A:AUTOPILOT NAV1 LOCK, bool)",
    "(A:AUTOPILOT APPROACH HOLD, bool)", "(A:AUTOPILOT FLIGHT LEVEL CHANGE, bool)",
};
std::string digits(double v, int width) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%0*ld", width, std::lround(std::max(0.0, v)));
    return buf;
}
}  // namespace

std::vector<std::string> watchedCodes(AircraftKind kind) {
    if (kind == AircraftKind::FlyByWire) return {std::begin(kFbw), std::end(kFbw)};
    return {std::begin(kStd), std::end(kStd)};
}

std::string formatVs(double fpm, bool& plus, bool& minus) {
    const long v = std::lround(fpm);
    plus = v >= 0;
    minus = v < 0;
    const long a = std::labs(v);
    char buf[16];
    if (a % 100 == 0) std::snprintf(buf, sizeof buf, "%02ld##", std::min(a / 100, 99L));  // 1500 -> "15oo"
    else std::snprintf(buf, sizeof buf, "%04ld", std::min(a, 9999L));
    return buf;
}

Display aircraftDisplay(AircraftKind kind, const ReadFn& read) {
    auto val = [&](const char* code) { return read(code).value_or(0.0); };
    auto on = [&](const char* code) { return val(code) > 0.5; };
    Display d;
    if (kind == AircraftKind::FlyByWire) {
        const bool mach = on("L:A32NX_FCU_AFS_DISPLAY_MACH_MODE"), trk = on("L:A32NX_FCU_AFS_DISPLAY_TRK_FPA_MODE");
        d.spdLabel = !mach, d.machLabel = mach;
        d.hdgLabel = !trk, d.trkLabel = trk, d.latLabel = true;
        d.hdgVsLabel = !trk, d.trkFpaLabel = trk;
        d.altLabel = true, d.lvlChLabel = true;
        d.vsLabel = !trk, d.fpaLabel = trk;
        const double spd = val("L:A32NX_FCU_AFS_DISPLAY_SPD_MACH_VALUE");
        if (on("L:A32NX_FCU_AFS_DISPLAY_SPD_MACH_DASHES")) d.spd = "---";
        else if (mach) d.spd = digits(spd * 100, 3), d.machComma = true;  // 0.78 -> "078" with the point after the first digit
        else d.spd = digits(spd, 3);
        d.spdDot = on("L:A32NX_FCU_AFS_DISPLAY_SPD_MACH_MANAGED");
        d.hdg = on("L:A32NX_FCU_AFS_DISPLAY_HDG_TRK_DASHES") ? "---" : digits(std::fmod(val("L:A32NX_FCU_AFS_DISPLAY_HDG_TRK_VALUE"), 360.0), 3);
        d.hdgDot = on("L:A32NX_FCU_AFS_DISPLAY_HDG_TRK_MANAGED");
        d.alt = digits(val("L:A32NX_FCU_AFS_DISPLAY_ALT_VALUE"), 5);
        d.altDot = on("L:A32NX_FCU_AFS_DISPLAY_LVL_CH_MANAGED");
        const double vs = val("L:A32NX_FCU_AFS_DISPLAY_VS_FPA_VALUE");
        if (on("L:A32NX_FCU_AFS_DISPLAY_VS_FPA_DASHES")) {
            d.vs = "----";
            d.vsMinus = true;
        } else if (trk) {  // FPA: "1.2" as "12" with the point
            d.vs = digits(std::fabs(vs) * 10, 2) + "  ";
            d.fpaComma = true;
            d.vsPlus = vs >= 0, d.vsMinus = vs < 0;
        } else {
            d.vs = formatVs(vs, d.vsPlus, d.vsMinus);
        }
        return d;
    }
    // the standard variables (iniBuilds and the others)
    const bool mach = on("(A:AUTOPILOT MANAGED SPEED IN MACH, bool)");
    d.spdLabel = !mach, d.machLabel = mach;
    d.hdgLabel = true;
    d.altLabel = true;
    d.vsLabel = true;
    if (mach) d.spd = digits(val("(A:AUTOPILOT MACH HOLD VAR, number)") * 100, 3), d.machComma = true;
    else d.spd = digits(val("(A:AUTOPILOT AIRSPEED HOLD VAR, knots)"), 3);
    d.hdg = digits(std::fmod(val("(A:AUTOPILOT HEADING LOCK DIR, degrees)"), 360.0), 3);
    d.alt = digits(val("(A:AUTOPILOT ALTITUDE LOCK VAR, feet)"), 5);
    d.vs = formatVs(val("(A:AUTOPILOT VERTICAL HOLD VAR, feet per minute)"), d.vsPlus, d.vsMinus);
    if (kind == AircraftKind::IniBuilds) {  // Airbus: the managed modes show dashes and the dot (slot 2 = managed)
        d.latLabel = true, d.hdgVsLabel = true, d.lvlChLabel = true;
        if (std::lround(val("(A:AUTOPILOT SPEED SLOT INDEX, number)")) == 2) d.spd = "---", d.spdDot = true, d.machComma = false;
        if (std::lround(val("(A:AUTOPILOT HEADING SLOT INDEX, number)")) == 2) d.hdg = "---", d.hdgDot = true;
        d.altDot = std::lround(val("(A:AUTOPILOT ALTITUDE SLOT INDEX, number)")) == 2;
    }
    return d;
}

Lamps aircraftLamps(AircraftKind kind, const ReadFn& read) {
    auto on = [&](const char* code) { return read(code).value_or(0.0) > 0.5; };
    Lamps l;
    if (kind == AircraftKind::FlyByWire) {
        l.ap1 = on("L:A32NX_FCU_AP_1_LIGHT_ON"), l.ap2 = on("L:A32NX_FCU_AP_2_LIGHT_ON"), l.athr = on("L:A32NX_FCU_ATHR_LIGHT_ON");
        l.loc = on("L:A32NX_FCU_LOC_LIGHT_ON"), l.exped = on("L:A32NX_FCU_EXPED_LIGHT_ON"), l.appr = on("L:A32NX_FCU_APPR_LIGHT_ON");
        return l;
    }
    l.ap1 = on("(A:AUTOPILOT MASTER, bool)");
    l.ap2 = kind == AircraftKind::Generic && on("(A:AUTOPILOT YAW DAMPER, bool)");
    l.athr = on("(A:AUTOPILOT THROTTLE ARM, bool)");
    l.appr = on("(A:AUTOPILOT APPROACH HOLD, bool)");
    l.loc = on("(A:AUTOPILOT NAV1 LOCK, bool)") && !l.appr;
    return l;
}

}  // namespace lr::fcu
