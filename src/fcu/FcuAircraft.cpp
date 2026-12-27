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
// The iniBuilds Airbuses (MSFS 2024): their own variables, the ones Winwing's SimAppPro reads for this FCU, checked against the
// A320neo V2 in flight (2026-12-08: SPD and HDG dashes with their dots, ALT 31000, V/S dashes, AP1 and A/THR lit).
constexpr const char* kIni[] = {
    "L:INI_Airspeed_is_mach", "L:INI_AIRSPEED_DIAL", "L:INI_PRESET_DIAL", "L:INI_managed_speed", "L:INI_FCU_SPD_DASHED",
    "L:INI_FCU_SPD_DOT", "(A:AUTOPILOT HEADING LOCK DIR, degrees)", "L:INI_TRK_DIAL", "L:INI_FCU_HDG_DASHED", "L:INI_FCU_HDG_DOT",
    "L:INI_ROLL_MODE_ARM", "L:INI_TRACK_FPA_STATE", "(A:AUTOPILOT ALTITUDE LOCK VAR:3, feet)", "L:INI_FCU_ALT_DOT",
    "(A:AUTOPILOT VERTICAL HOLD VAR:3, feet per minute)", "L:INI_FPA_DIAL", "L:INI_FCU_VS_DASHED", "L:INI_ap1_on", "L:INI_ap2_on",
    "L:INI_ATHR_LIGHT", "L:INI_MCU_LOC_LIGHT", "L:A320_EXPEDITE_LIGHT", "L:INI_APPROACH_BUTTON",
};
constexpr const char* kStd[] = {
    "(A:AUTOPILOT AIRSPEED HOLD VAR, knots)", "(A:AUTOPILOT MACH HOLD VAR, number)", "(A:AUTOPILOT MANAGED SPEED IN MACH, bool)",
    "(A:AUTOPILOT HEADING LOCK DIR, degrees)", "(A:AUTOPILOT ALTITUDE LOCK VAR, feet)", "(A:AUTOPILOT VERTICAL HOLD VAR, feet per minute)",
    "(A:AUTOPILOT SPEED SLOT INDEX, number)", "(A:AUTOPILOT HEADING SLOT INDEX, number)", "(A:AUTOPILOT ALTITUDE SLOT INDEX, number)",
    "(A:AUTOPILOT MASTER, bool)", "(A:AUTOPILOT YAW DAMPER, bool)", "(A:AUTOPILOT THROTTLE ARM, bool)", "(A:AUTOPILOT NAV1 LOCK, bool)",
    "(A:AUTOPILOT APPROACH HOLD, bool)", "(A:AUTOPILOT FLIGHT LEVEL CHANGE, bool)",
};
std::string digits(double v, int width) {
    char buf[24];  // a long has up to 19 digits
    std::snprintf(buf, sizeof buf, "%0*ld", width, std::lround(std::max(0.0, v)));
    return buf;
}
}  // namespace

std::vector<std::string> watchedCodes(AircraftKind kind) {
    if (kind == AircraftKind::FlyByWire) return {std::begin(kFbw), std::end(kFbw)};
    if (kind == AircraftKind::IniBuilds) return {std::begin(kIni), std::end(kIni)};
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
    if (kind == AircraftKind::IniBuilds) {
        const bool mach = on("L:INI_Airspeed_is_mach"), trk = on("L:INI_TRACK_FPA_STATE");
        d.spdLabel = !mach, d.machLabel = mach;
        d.hdgLabel = !trk, d.trkLabel = trk, d.latLabel = true;
        d.hdgVsLabel = !trk, d.trkFpaLabel = trk;
        d.altLabel = true, d.lvlChLabel = true;
        d.vsLabel = !trk, d.fpaLabel = trk;
        // a speed preset while the speed is managed shows the preset
        const double spd = on("L:INI_managed_speed") ? val("L:INI_PRESET_DIAL") : val("L:INI_AIRSPEED_DIAL");
        if (on("L:INI_FCU_SPD_DASHED")) d.spd = "---";
        else if (mach) d.spd = digits(val("L:INI_AIRSPEED_DIAL") * 100, 3), d.machComma = true;
        else d.spd = digits(spd, 3);
        d.spdDot = on("L:INI_FCU_SPD_DOT");
        const double hdg = trk ? val("L:INI_TRK_DIAL") : val("(A:AUTOPILOT HEADING LOCK DIR, degrees)");
        d.hdg = on("L:INI_FCU_HDG_DASHED") ? "---" : digits(std::fmod(std::lround(hdg) + 360.0, 360.0), 3);
        d.hdgDot = on("L:INI_FCU_HDG_DOT") || on("L:INI_ROLL_MODE_ARM");  // managed, or NAV armed
        d.alt = digits(val("(A:AUTOPILOT ALTITUDE LOCK VAR:3, feet)"), 5);
        d.altDot = on("L:INI_FCU_ALT_DOT");
        if (on("L:INI_FCU_VS_DASHED")) {
            d.vs = "----";
            d.vsMinus = true;
        } else if (trk) {
            const double fpa = val("L:INI_FPA_DIAL");
            d.vs = digits(std::fabs(fpa) * 10, 2) + "  ";
            d.fpaComma = true;
            d.vsPlus = fpa >= 0, d.vsMinus = fpa < 0;
        } else {
            d.vs = formatVs(val("(A:AUTOPILOT VERTICAL HOLD VAR:3, feet per minute)"), d.vsPlus, d.vsMinus);
        }
        return d;
    }
    // the standard variables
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
    return d;
}

namespace {
constexpr const char* kFbwLighting[] = {
    "L:A32NX_OVHD_INTLT_ANN", "L:A32NX_FCU_HEALTHY", "L:A32NX_ELEC_AC_1_BUS_IS_POWERED", "L:A32NX_ELEC_DC_ESS_BUS_IS_POWERED",
    "(A:LIGHT POTENTIOMETER:84, percent)", "(A:LIGHT POTENTIOMETER:87, percent)",
};
}  // namespace

std::vector<std::string> lightingCodes(AircraftKind kind) {
    if (kind == AircraftKind::FlyByWire) return {std::begin(kFbwLighting), std::end(kFbwLighting)};
    return {};
}

AircraftLighting aircraftLighting(AircraftKind kind, const ReadFn& read) {
    AircraftLighting l;
    if (kind != AircraftKind::FlyByWire) return l;
    // a value not read (yet, or an older A32NX without it) counts as on: never a dark FCU for want of a variable
    const auto on = [&](const char* code) { return read(code).value_or(1.0) > 0.5; };
    const auto knob = [&](const char* code) { return std::clamp(read(code).value_or(100.0) / 100.0, 0.0, 1.0); };
    const double ann = read("L:A32NX_OVHD_INTLT_ANN").value_or(1.0);  // 0 TEST, 1 BRT, 2 DIM
    const bool ac1 = on("L:A32NX_ELEC_AC_1_BUS_IS_POWERED");
    const bool powered = ac1 || on("L:A32NX_ELEC_DC_ESS_BUS_IS_POWERED");
    l.test = powered && ann < 0.5;
    l.digits = l.test || on("L:A32NX_FCU_HEALTHY");
    l.backlight = powered ? knob("(A:LIGHT POTENTIOMETER:84, percent)") : 0.0;
    l.screen = l.digits ? knob("(A:LIGHT POTENTIOMETER:87, percent)") * (ac1 ? 1.0 : 0.25) : 0.0;
    l.lamps = !powered ? 0.0 : l.test ? 1.0 : ann > 1.5 ? 0.4 : 1.0;
    return l;
}

Display testDisplay() {
    Display d;
    d.spd = "888", d.hdg = "888", d.alt = "88888", d.vs = "8888";
    d.spdLabel = d.machLabel = d.machComma = d.spdDot = true;
    d.hdgLabel = d.trkLabel = d.latLabel = d.hdgDot = true;
    d.hdgVsLabel = d.trkFpaLabel = true;
    d.altLabel = d.altDot = d.lvlChLabel = true;
    d.vsLabel = d.fpaLabel = d.fpaComma = true;
    d.vsPlus = d.vsMinus = true;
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
    if (kind == AircraftKind::IniBuilds) {
        l.ap1 = on("L:INI_ap1_on"), l.ap2 = on("L:INI_ap2_on"), l.athr = on("L:INI_ATHR_LIGHT");
        l.loc = on("L:INI_MCU_LOC_LIGHT"), l.exped = on("L:A320_EXPEDITE_LIGHT"), l.appr = on("L:INI_APPROACH_BUTTON");
        return l;
    }
    l.ap1 = on("(A:AUTOPILOT MASTER, bool)");
    l.ap2 = on("(A:AUTOPILOT YAW DAMPER, bool)");
    l.athr = on("(A:AUTOPILOT THROTTLE ARM, bool)");
    l.appr = on("(A:AUTOPILOT APPROACH HOLD, bool)");
    l.loc = on("(A:AUTOPILOT NAV1 LOCK, bool)") && !l.appr;
    return l;
}

// ---------------------------------------------------------------- the profile's own readings

const char* partLabel(const std::string& part) {
    if (part == "spd") return "SPD";
    if (part == "hdg") return "HDG";
    if (part == "alt") return "ALT";
    if (part == "vs") return "V/S";
    Button b{};
    return buttonFromId(part, b) ? buttonLabel(b) : "";
}

std::string Reading::source() const {
    auto trim = [](const std::string& s) {
        const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    if (useCode) return trim(code);
    std::string v = trim(var);
    if (v.empty() || v[0] == '(' || v.rfind("L:", 0) == 0) return v;
    return "L:" + v;
}

bool Reading::lit(double v) const {
    switch (test) {
        case LampTest::Equal: return std::fabs(v - value) < 1e-6;
        case LampTest::Above: return v > value;
        case LampTest::NotZero: break;
    }
    return std::fabs(v) > 1e-6;
}

std::string defaultSource(AircraftKind kind, const std::string& part) {
    if (kind == AircraftKind::FlyByWire) {
        if (part == "spd") return "L:A32NX_FCU_AFS_DISPLAY_SPD_MACH_VALUE";
        if (part == "hdg") return "L:A32NX_FCU_AFS_DISPLAY_HDG_TRK_VALUE";
        if (part == "alt") return "L:A32NX_FCU_AFS_DISPLAY_ALT_VALUE";
        if (part == "vs") return "L:A32NX_FCU_AFS_DISPLAY_VS_FPA_VALUE";
        if (part == "ap1") return "L:A32NX_FCU_AP_1_LIGHT_ON";
        if (part == "ap2") return "L:A32NX_FCU_AP_2_LIGHT_ON";
        if (part == "athr") return "L:A32NX_FCU_ATHR_LIGHT_ON";
        if (part == "loc") return "L:A32NX_FCU_LOC_LIGHT_ON";
        if (part == "exped") return "L:A32NX_FCU_EXPED_LIGHT_ON";
        if (part == "appr") return "L:A32NX_FCU_APPR_LIGHT_ON";
        return {};
    }
    if (kind == AircraftKind::IniBuilds) {
        if (part == "spd") return "L:INI_AIRSPEED_DIAL";
        if (part == "hdg") return "(A:AUTOPILOT HEADING LOCK DIR, degrees)";
        if (part == "alt") return "(A:AUTOPILOT ALTITUDE LOCK VAR:3, feet)";
        if (part == "vs") return "(A:AUTOPILOT VERTICAL HOLD VAR:3, feet per minute)";
        if (part == "ap1") return "L:INI_ap1_on";
        if (part == "ap2") return "L:INI_ap2_on";
        if (part == "athr") return "L:INI_ATHR_LIGHT";
        if (part == "loc") return "L:INI_MCU_LOC_LIGHT";
        if (part == "exped") return "L:A320_EXPEDITE_LIGHT";
        if (part == "appr") return "L:INI_APPROACH_BUTTON";
        return {};
    }
    if (part == "spd") return "(A:AUTOPILOT AIRSPEED HOLD VAR, knots)";
    if (part == "hdg") return "(A:AUTOPILOT HEADING LOCK DIR, degrees)";
    if (part == "alt") return "(A:AUTOPILOT ALTITUDE LOCK VAR, feet)";
    if (part == "vs") return "(A:AUTOPILOT VERTICAL HOLD VAR, feet per minute)";
    if (part == "ap1") return "(A:AUTOPILOT MASTER, bool)";
    if (part == "ap2") return "(A:AUTOPILOT YAW DAMPER, bool)";
    if (part == "athr") return "(A:AUTOPILOT THROTTLE ARM, bool)";
    if (part == "loc") return "(A:AUTOPILOT NAV1 LOCK, bool)";
    if (part == "appr") return "(A:AUTOPILOT APPROACH HOLD, bool)";
    return {};
}

bool* lampFlag(Lamps& l, const std::string& part) {
    if (part == "ap1") return &l.ap1;
    if (part == "ap2") return &l.ap2;
    if (part == "athr") return &l.athr;
    if (part == "loc") return &l.loc;
    if (part == "exped") return &l.exped;
    if (part == "appr") return &l.appr;
    return nullptr;
}

void applyReadings(const Readings& readings, Display& d, Lamps& l, const ReadFn& read) {
    for (const auto& [part, r] : readings) {
        const std::string src = r.source();
        if (src.empty()) continue;
        const std::optional<double> v = read(src);
        if (!v || !std::isfinite(*v)) continue;
        if (bool* lamp = lampFlag(l, part)) *lamp = r.lit(*v);
        else if (part == "spd") d.spd = digits(*v, 3), d.machComma = false;
        else if (part == "hdg") d.hdg = digits(std::fmod(std::lround(*v) % 360 + 360.0, 360.0), 3);
        else if (part == "alt") d.alt = digits(*v, 5);
        else if (part == "vs") d.vs = formatVs(*v, d.vsPlus, d.vsMinus), d.fpaComma = false;
    }
}

}  // namespace lr::fcu
