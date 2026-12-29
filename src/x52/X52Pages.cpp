// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "x52/X52Pages.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>

namespace lr::x52 {

namespace {
using namespace std::chrono_literals;
constexpr auto kTitleFor = 1000ms;     // a page's name, after the button
constexpr auto kRepeatAfter = 400ms;   // a held stick repeats after this
constexpr auto kRepeatValue = 80ms;    // left / right on a value
constexpr auto kRepeatCursor = 200ms;  // up / down
constexpr auto kFastAfter = 1500ms;    // a value held this long moves in big steps
constexpr auto kPageBack = 500ms;      // the page button held this long goes back a page
constexpr auto kPendingFor = 1500ms;   // a value sent is shown until the sim has it, at most this long
constexpr int kText = kColumns - 1;    // after the cursor column

// ---------------------------------------------------------------- what is read
constexpr const char* kFplActive = "(A:GPS IS ACTIVE FLIGHT PLAN, Bool)";
constexpr const char* kWpDist = "(A:GPS WP DISTANCE, Nautical miles)";
constexpr const char* kWpEte = "(A:GPS WP ETE, Seconds)";
constexpr const char* kWpDtk = "(A:GPS WP DESIRED TRACK, Degrees)";
constexpr const char* kWpIndex = "(A:GPS FLIGHT PLAN WP INDEX, Number)";
constexpr const char* kWpCount = "(A:GPS FLIGHT PLAN WP COUNT, Number)";
constexpr const char* kDestEte = "(A:GPS ETE, Seconds)";
constexpr const char* kGs = "(A:GPS GROUND SPEED, Knots)";
constexpr const char* kComA[2] = {"(A:COM ACTIVE FREQUENCY:1, MHz)", "(A:COM ACTIVE FREQUENCY:2, MHz)"};
constexpr const char* kComS[2] = {"(A:COM STANDBY FREQUENCY:1, MHz)", "(A:COM STANDBY FREQUENCY:2, MHz)"};
constexpr const char* kNavA[2] = {"(A:NAV ACTIVE FREQUENCY:1, MHz)", "(A:NAV ACTIVE FREQUENCY:2, MHz)"};
constexpr const char* kNavS[2] = {"(A:NAV STANDBY FREQUENCY:1, MHz)", "(A:NAV STANDBY FREQUENCY:2, MHz)"};
constexpr const char* kSquawk = "(A:TRANSPONDER CODE:1, Bco16)";
constexpr const char* kXpdrState = "(A:TRANSPONDER STATE:1, Number)";
constexpr const char* kXpdrIdent = "(A:TRANSPONDER IDENT:1, Bool)";
constexpr const char* kBaroMb = "(A:KOHLSMAN SETTING MB:1, Millibars)";
constexpr const char* kBaroStd = "(A:KOHLSMAN SETTING STD:1, Bool)";
constexpr const char* kAltInd = "(A:INDICATED ALTITUDE, Feet)";
constexpr const char* kFuelTotal = "(A:FUEL TOTAL QUANTITY, Gallons)";
constexpr const char* kFuelLeft = "(A:FUEL LEFT QUANTITY, Gallons)";
constexpr const char* kFuelRight = "(A:FUEL RIGHT QUANTITY, Gallons)";
constexpr const char* kFuelDensity = "(A:FUEL WEIGHT PER GALLON, Pounds)";

struct Light {
    const char* label;
    const char* read;
    const char* event;  // takes 0 or 1
};
constexpr Light kLights[] = {
    {"LANDING", "(A:LIGHT LANDING, Bool)", "LANDING_LIGHTS_SET"}, {"TAXI", "(A:LIGHT TAXI, Bool)", "TAXI_LIGHTS_SET"},
    {"NAV", "(A:LIGHT NAV, Bool)", "NAV_LIGHTS_SET"},             {"BEACON", "(A:LIGHT BEACON, Bool)", "BEACON_LIGHTS_SET"},
    {"STROBE", "(A:LIGHT STROBE, Bool)", "STROBES_SET"},          {"PANEL", "(A:LIGHT PANEL, Bool)", "PANEL_LIGHTS_SET"},
};

constexpr double kHgToMb = 33.8639;
constexpr int kXpdrModes[] = {0, 1, 3, 4};  // OFF, STBY, ON, ALT (2 is TEST)

struct FuelUnit {
    const char* id;
    const char* name;
    const char* perHour;
};
constexpr FuelUnit kFuelUnits[] = {{"gal", "GAL", "GPH"}, {"l", "L", "L/H"}, {"kg", "KG", "KG/H"}, {"lb", "LB", "LB/H"}};

std::string format(const char* f, ...) {
    char buf[64];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

// label on the left, value on the right, in the 15 columns after the cursor (a space between them at least)
std::string lr(const std::string& label, const std::string& value) {
    std::string l = label.substr(0, kText), v = value.substr(0, kText);
    if (l.size() + v.size() + 1 > static_cast<size_t>(kText)) l = l.substr(0, std::max<int>(0, kText - static_cast<int>(v.size()) - 1));
    return l + std::string(kText - l.size() - v.size(), ' ') + v;
}

std::string k(const char* event) { return format("(>K:%s)", event); }
std::string k(const char* event, long v) { return v < 0 ? format("%ld neg (>K:%s)", -v, event) : format("%ld (>K:%s)", v, event); }

// 754 s -> "12m34s", 3900 s -> "1h05m"
std::string duration(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0) return "---";
    const long s = std::lround(seconds);
    if (s >= 100 * 3600) return "---";
    return s < 3600 ? format("%ldm%02lds", s / 60, s % 60) : format("%ldh%02ldm", s / 3600, s / 60 % 60);
}

// the FCU's 3- or 5-digit strings without their leading zeros ("080" -> "80"); dashes stay
std::string number(const std::string& s) {
    if (s.empty() || s.find('-') != std::string::npos) return s;
    const size_t i = s.find_first_not_of('0');
    return i == std::string::npos ? "0" : s.substr(i);
}
}  // namespace

void Effects::add(Effects e) {
    codes.insert(codes.end(), e.codes.begin(), e.codes.end());
    volumeDelta += e.volumeDelta;
    toggleMute = toggleMute != e.toggleMute;
    if (e.fuelUnit) fuelUnit = e.fuelUnit;
    if (e.baroInHg) baroInHg = e.baroInHg;
}

const std::vector<PageId>& allPages() {
    static const std::vector<PageId> pages = {PageId::Ap, PageId::Fpln, PageId::Radios, PageId::Xpdr, PageId::Baro, PageId::Fuel, PageId::Lights,
                                               PageId::PcSys, PageId::PcAudio, PageId::PcNet};
    return pages;
}

const char* pageId(PageId p) {
    switch (p) {
        case PageId::Ap: return "ap";
        case PageId::Fpln: return "fpln";
        case PageId::Radios: return "radios";
        case PageId::Xpdr: return "xpdr";
        case PageId::Baro: return "baro";
        case PageId::Fuel: return "fuel";
        case PageId::Lights: return "lights";
        case PageId::PcSys: return "pc_sys";
        case PageId::PcAudio: return "pc_audio";
        case PageId::PcNet: return "pc_net";
    }
    return "";
}

const char* pageTitle(PageId p) {
    switch (p) {
        case PageId::Ap: return "AUTOPILOT";
        case PageId::Fpln: return "FLIGHT PLAN";
        case PageId::Radios: return "RADIOS";
        case PageId::Xpdr: return "XPDR";
        case PageId::Baro: return "BARO";
        case PageId::Fuel: return "FUEL";
        case PageId::Lights: return "LIGHTS";
        case PageId::PcSys: return "PC 1/3";
        case PageId::PcAudio: return "PC 2/3";
        case PageId::PcNet: return "PC 3/3";
    }
    return "";
}

const char* pageLabel(PageId p) {
    switch (p) {
        case PageId::Ap: return "Autopilot (SPD, HDG, ALT, V/S, AP)";
        case PageId::Fpln: return "Flight plan (active leg, destination)";
        case PageId::Radios: return "Radios (COM 1/2, NAV 1/2)";
        case PageId::Xpdr: return "Transponder (mode, squawk, ident, VFR)";
        case PageId::Baro: return "Baro (QNH, STD, unit)";
        case PageId::Fuel: return "Fuel (quantity, flow, endurance, range)";
        case PageId::Lights: return "Lights (landing, taxi, nav, beacon, strobe, panel)";
        case PageId::PcSys: return "PC 1/3 (CPU, RAM, swap)";
        case PageId::PcAudio: return "PC 2/3 (volume, mute, uptime)";
        case PageId::PcNet: return "PC 3/3 (GPU, disk, network)";
    }
    return "";
}

bool isFlightPage(PageId p) { return p != PageId::PcSys && p != PageId::PcAudio && p != PageId::PcNet; }

std::string Pages::fuelFlowCode() {
    return "(A:ENG FUEL FLOW GPH:1, Gallons per hour) (A:ENG FUEL FLOW GPH:2, Gallons per hour) + "
           "(A:ENG FUEL FLOW GPH:3, Gallons per hour) + (A:ENG FUEL FLOW GPH:4, Gallons per hour) +";
}

std::vector<std::string> Pages::codes(fcu::AircraftKind kind) {
    // cached per aircraft kind: the service calls this every loop to compare with what it watches
    static std::map<fcu::AircraftKind, std::vector<std::string>> cache;
    const auto it = cache.find(kind);
    if (it != cache.end()) return it->second;
    std::vector<std::string> out = fcu::watchedCodes(kind);
    for (const char* c : {kFplActive, kWpDist, kWpEte, kWpDtk, kWpIndex, kWpCount, kDestEte, kGs, kSquawk, kXpdrState, kXpdrIdent, kBaroMb,
                          kBaroStd, kAltInd, kFuelTotal, kFuelLeft, kFuelRight, kFuelDensity})
        out.emplace_back(c);
    for (int i = 0; i < 2; ++i)
        for (const char* c : {kComA[i], kComS[i], kNavA[i], kNavS[i]}) out.emplace_back(c);
    for (const Light& l : kLights) out.emplace_back(l.read);
    out.push_back(fuelFlowCode());
    return cache.emplace(kind, std::move(out)).first->second;
}

std::vector<PageId> Pages::visible(const Context& c) const {
    std::vector<PageId> out;
    for (PageId p : enabled_)
        if (c.simUp || !isFlightPage(p)) out.push_back(p);
    return out;
}

std::optional<PageId> Pages::current(const Context& c) const {
    const auto v = visible(c);
    if (v.empty()) return std::nullopt;
    return std::find(v.begin(), v.end(), page_) != v.end() ? page_ : v.front();
}

std::optional<double> Pages::value(const std::string& code, const Context& c) {
    const std::optional<double> read = c.read ? c.read(code) : std::nullopt;
    const auto it = pending_.find(code);
    if (it == pending_.end()) return read;
    if (c.now >= it->second.second || (read && std::fabs(*read - it->second.first) < 1e-6)) {
        pending_.erase(it);
        return read;
    }
    return it->second.first;
}

void Pages::expect(const std::string& code, double v, const Context& c) { pending_[code] = {v, c.now + kPendingFor}; }

bool Pages::apEngaged(const Context& c) const {
    if (!c.simUp || !c.read) return false;
    return fcu::aircraftLamps(c.kind, c.read).ap1;
}

bool Pages::pcShown(const Context& c) const {
    const auto p = current(c);
    return p && (*p == PageId::PcSys || *p == PageId::PcAudio || *p == PageId::PcNet);
}

// ---------------------------------------------------------------- the pages' lines

std::vector<Pages::Item> Pages::items(PageId p, const Context& c) {
    std::vector<Item> out;
    auto info = [&](const std::string& label, const std::string& v) { out.push_back({Kind::Info, lr(label, v)}); };
    auto val = [&](const std::string& label, const std::string& v) { out.push_back({Kind::Value, lr(label, v)}); };
    auto action = [&](const std::string& text) { out.push_back({Kind::Action, text.substr(0, kText)}); };
    auto toggle = [&](const std::string& label, std::optional<double> v) {
        out.push_back({Kind::Toggle, lr(label, !v ? "---" : *v > 0.5 ? "ON" : "OFF")});
    };
    auto get = [&](const char* code) { return value(code, c); };

    switch (p) {
        case PageId::Ap: {
            const fcu::Display d = fcu::aircraftDisplay(c.kind, c.read);
            const bool airbus = c.kind != fcu::AircraftKind::Generic;
            std::string spd = d.spd == "---" ? d.spd : d.machComma ? "M." + d.spd.substr(1) : number(d.spd) + " KT";
            val(std::string(d.machLabel ? "MACH" : "SPD") + (d.spdDot ? "*" : ""), spd);
            val(std::string(d.trkLabel ? "TRK" : "HDG") + (d.hdgDot ? "*" : ""), d.hdg);
            val(std::string("ALT") + (d.altDot ? "*" : ""), number(d.alt) + " FT");
            std::string vs;
            if (d.vs.find('-') != std::string::npos) vs = "-----";
            else if (d.fpaComma) {  // FPA, "12  " -> 1.2
                std::string digits = d.vs.substr(0, 2);
                vs = std::string(d.vsMinus ? "-" : "+") + digits.substr(0, 1) + "." + digits.substr(1, 1);
            } else {
                std::string digits = d.vs;
                std::replace(digits.begin(), digits.end(), '#', '0');
                digits = number(digits);
                vs = digits == "0" ? digits : std::string(d.vsMinus ? "-" : "+") + digits;
            }
            val(d.fpaLabel ? "FPA" : "V/S", vs);
            out.push_back({Kind::Toggle, lr(airbus ? "AP1" : "AP", c.read ? (fcu::aircraftLamps(c.kind, c.read).ap1 ? "ON" : "OFF") : "---")});
            break;
        }
        case PageId::Fpln: {
            const auto active = get(kFplActive), dist = get(kWpDist);
            if (!(active && *active > 0.5) && c.nextWp.empty()) {
                info("NO FLIGHT PLAN", "");
                break;
            }
            info("TO", c.nextWp.empty() ? "----" : c.nextWp);
            info("DIST", dist ? format("%.1f NM", *dist) : "---");
            const auto ete = get(kWpEte), dtk = get(kWpDtk);
            info("ETE", ete && *ete > 0 ? duration(*ete) : "---");
            info("DTK", dtk ? format("%03ld", std::lround(std::fmod(*dtk + 360.0, 360.0)) % 360) : "---");
            info("FROM", c.prevWp.empty() ? "----" : c.prevWp);
            const auto index = get(kWpIndex), count = get(kWpCount);
            info("LEG", index && count && *count > 0 ? format("%.0f/%.0f", *index, *count) : "---");
            const auto dest = get(kDestEte), gs = get(kGs);
            info("DEST ETE", dest && *dest > 0 ? duration(*dest) : "---");
            info("DEST DIST", dest && *dest > 0 && gs && *gs > 30 ? format("%.0f NM", *dest * *gs / 3600.0) : "---");
            break;
        }
        case PageId::Radios:
            for (int i = 0; i < 2; ++i) {
                const auto a = get(kComA[i]), s = get(kComS[i]);
                info(format("COM%d", i + 1), a ? format("%.3f", *a) : "---.---");
                val(" STBY", s ? format("%.3f", *s) : "---.---");
                action(format(" <> SWAP COM%d", i + 1));
            }
            for (int i = 0; i < 2; ++i) {
                const auto a = get(kNavA[i]), s = get(kNavS[i]);
                info(format("NAV%d", i + 1), a ? format("%.2f", *a) : "---.--");
                val(" STBY", s ? format("%.2f", *s) : "---.--");
                action(format(" <> SWAP NAV%d", i + 1));
            }
            break;
        case PageId::Xpdr: {
            const auto state = get(kXpdrState), code = get(kSquawk), ident = get(kXpdrIdent);
            static const char* const names[] = {"OFF", "STBY", "TEST", "ON", "ALT"};
            const int s = state ? static_cast<int>(std::lround(*state)) : -1;
            val("MODE", s >= 0 && s <= 4 ? names[s] : "---");
            const int bco = code ? static_cast<int>(std::lround(*code)) : -1;
            for (int i = 0; i < 4; ++i) {
                std::string shown;
                for (int j = 0; j < 4; ++j) {
                    const std::string digit = bco < 0 ? "-" : std::to_string((bco >> (12 - 4 * j)) & 0xF);
                    shown += j == i ? "[" + digit + "]" : digit;
                }
                val(format("SQWK %d", i + 1), shown);
            }
            out.push_back({Kind::Action, lr("IDENT", ident && *ident > 0.5 ? "ACTIVE" : "")});
            out.push_back({Kind::Action, lr("VFR", c.vfrSquawk)});
            break;
        }
        case PageId::Baro: {
            const auto mb = get(kBaroMb), flag = get(kBaroStd);
            const bool isStd = (flag && *flag > 0.5) || (stdByUs_ && mb && std::fabs(*mb - 1013.25) < 0.3);
            if (!isStd) stdByUs_ = false;
            val("BARO", isStd ? "STD" : !mb ? "---" : c.baroInHg ? format("%.2f IN", *mb / kHgToMb) : format("%.0f HPA", *mb));
            out.push_back({Kind::Toggle, lr("STD", !mb ? "---" : isStd ? "ON" : "OFF")});
            out.push_back({Kind::Toggle, lr("UNIT", c.baroInHg ? "INHG" : "HPA")});
            const auto alt = get(kAltInd);
            info("ALT", alt ? format("%.0f FT", *alt) : "---");
            break;
        }
        case PageId::Fuel: {
            const FuelUnit* unit = &kFuelUnits[0];
            for (const FuelUnit& u : kFuelUnits)
                if (c.fuelUnit == u.id) unit = &u;
            const double density = get(kFuelDensity).value_or(6.0);
            const double k = unit == &kFuelUnits[1] ? 3.78541 : unit == &kFuelUnits[2] ? density * 0.453592 : unit == &kFuelUnits[3] ? density : 1.0;
            auto qty = [&](std::optional<double> gal, bool perHour = false) -> std::string {
                if (!gal) return "---";
                const double v = *gal * k;
                return format(std::fabs(v) < 1000 ? "%.1f %s" : "%.0f %s", v, perHour ? unit->perHour : unit->name);
            };
            const auto total = get(kFuelTotal), flow = c.read ? c.read(fuelFlowCode()) : std::nullopt;
            const auto dest = get(kDestEte), gs = get(kGs);
            info("TOTAL", qty(total));
            info("FLOW", qty(flow, true));
            const bool burning = total && flow && *flow > 0.05;
            info("ENDUR", burning ? duration(*total / *flow * 3600.0) : "---");
            info("AT DST", burning && dest && *dest > 0 ? qty(*total - *flow * *dest / 3600.0) : "---");
            info("RANGE", burning && gs && *gs > 30 ? format("%.0f NM", *total / *flow * *gs) : "---");
            const auto l = get(kFuelLeft), r = get(kFuelRight);
            auto bare = [&](std::optional<double> gal) { return gal ? format(std::fabs(*gal * k) < 1000 ? "%.1f" : "%.0f", *gal * k) : std::string("---"); };
            info("L/R", bare(l) + "/" + bare(r));
            out.push_back({Kind::Toggle, lr("UNIT", unit->name)});
            break;
        }
        case PageId::Lights:
            for (const Light& l : kLights) toggle(l.label, get(l.read));
            break;
        case PageId::PcSys:
            info(format("CPU %3d%%", std::max(0, c.pc.cpuPercent)), c.pc.cpuTempC >= 0 ? format("%dC", c.pc.cpuTempC) : "");
            info("RAM", c.pc.memTotalGb > 0 ? format("%.1f/%.0fG", c.pc.memUsedGb, c.pc.memTotalGb) : "---");
            info("SWAP", c.pc.swapTotalGb > 0 ? format("%.1fG", c.pc.swapUsedGb) : "off");
            break;
        case PageId::PcAudio:
            val("VOLUME", c.pc.volume >= 0 ? format("%d%%", c.pc.volume) : "---");
            out.push_back({Kind::Action, lr("MUTE", c.pc.volume < 0 ? "---" : c.pc.muted ? "ON" : "OFF")});
            info("UP", c.pc.uptimeSeconds > 0 ? format("%ldH%02ldM", c.pc.uptimeSeconds / 3600, c.pc.uptimeSeconds / 60 % 60) : "---");
            break;
        case PageId::PcNet:
            info("GPU", c.pc.gpuLoadPercent < 0 ? "---"
                        : c.pc.gpuTempC >= 0  ? format("%3d%% %dC", c.pc.gpuLoadPercent, c.pc.gpuTempC)
                                              : format("%3d%%", c.pc.gpuLoadPercent));
            info("DSK", c.pc.diskTotalGb > 0 ? format("%.0fG free", c.pc.diskFreeGb) : "---");
            info("NET", c.pc.netDownMbps >= 0 ? format("D%.1fU%.1f", c.pc.netDownMbps, c.pc.netUpMbps) : "---");
            break;
    }
    return out;
}

// ---------------------------------------------------------------- what a push does

Effects Pages::turn(PageId p, int index, int dir, bool fast, const Context& c) {
    Effects e;
    auto get = [&](const char* code) { return value(code, c); };
    switch (p) {
        case PageId::Ap: {
            using B = fcu::Button;
            if (index == 4) {  // AP: on to the right, off to the left (its event toggles: only when it is not already so)
                const bool on = c.read && fcu::aircraftLamps(c.kind, c.read).ap1;
                if (on != (dir > 0)) e.codes.push_back(fcu::actionCode(c.kind, B::Ap1, false));
                break;
            }
            static const B inc[] = {B::SpdInc, B::HdgInc, B::AltInc, B::VsInc}, dec[] = {B::SpdDec, B::HdgDec, B::AltDec, B::VsDec};
            if (index < 0 || index > 3) break;
            const B b = dir > 0 ? inc[index] : dec[index];
            if (index == 2 && fast && c.kind == fcu::AircraftKind::Generic) {  // ALT: 1000 ft steps
                e.codes.push_back(fcu::actionCode(c.kind, b, true));
                break;
            }
            const std::string code = fcu::actionCode(c.kind, b, false);
            if (!code.empty())
                for (int i = 0; i < (fast ? 5 : 1); ++i) e.codes.push_back(code);
            break;
        }
        case PageId::Radios: {  // per radio: active (info), standby, swap; COM 1, COM 2, NAV 1, NAV 2
            const int radio = index / 3, line = index % 3;
            static const char* const whole[2][4] = {{"COM_RADIO_WHOLE_DEC", "COM2_RADIO_WHOLE_DEC", "NAV1_RADIO_WHOLE_DEC", "NAV2_RADIO_WHOLE_DEC"},
                                                    {"COM_RADIO_WHOLE_INC", "COM2_RADIO_WHOLE_INC", "NAV1_RADIO_WHOLE_INC", "NAV2_RADIO_WHOLE_INC"}};
            static const char* const fract[2][4] = {{"COM_RADIO_FRACT_DEC", "COM2_RADIO_FRACT_DEC", "NAV1_RADIO_FRACT_DEC", "NAV2_RADIO_FRACT_DEC"},
                                                    {"COM_RADIO_FRACT_INC", "COM2_RADIO_FRACT_INC", "NAV1_RADIO_FRACT_INC", "NAV2_RADIO_FRACT_INC"}};
            static const char* const swap[4] = {"COM_STBY_RADIO_SWAP", "COM2_RADIO_SWAP", "NAV1_RADIO_SWAP", "NAV2_RADIO_SWAP"};
            if (radio < 0 || radio > 3) break;
            if (line == 1) e.codes.push_back(k((fast ? whole : fract)[dir > 0][radio]));
            else if (line == 2) e.codes.push_back(k(swap[radio]));
            break;
        }
        case PageId::Xpdr: {
            if (index == 0) {  // MODE: OFF, STBY, ON, ALT
                const auto state = get(kXpdrState);
                int i = 0;
                for (int j = 0; j < 4; ++j)
                    if (state && std::lround(*state) >= kXpdrModes[j]) i = j;
                const int next = std::clamp(i + dir, 0, 3);
                if (next != i || !state) {
                    e.codes.push_back(format("%d (>A:TRANSPONDER STATE:1, Number)", kXpdrModes[next]));
                    expect(kXpdrState, kXpdrModes[next], c);
                }
            } else if (index >= 1 && index <= 4) {  // one digit, 0..7 around
                const auto code = get(kSquawk);
                if (!code) break;
                const int bco = static_cast<int>(std::lround(*code)), shift = 12 - 4 * (index - 1);
                const int digit = (((bco >> shift) & 0xF) + dir + 8) % 8;
                const int next = (bco & ~(0xF << shift)) | (digit << shift);
                e.codes.push_back(k("XPNDR_SET", next));
                expect(kSquawk, next, c);
            } else if (index == 5) {
                e.codes.push_back(k("XPNDR_IDENT_ON"));
            } else if (index == 6) {
                int bco = 0;
                bool ok = c.vfrSquawk.size() == 4;
                for (char ch : c.vfrSquawk) {
                    ok = ok && ch >= '0' && ch <= '7';
                    bco = bco << 4 | (ch - '0');
                }
                if (!ok) break;
                e.codes.push_back(k("XPNDR_SET", bco));
                expect(kSquawk, bco, c);
            }
            break;
        }
        case PageId::Baro: {
            const auto mb = get(kBaroMb), flag = get(kBaroStd);
            const bool isStd = (flag && *flag > 0.5) || (stdByUs_ && mb && std::fabs(*mb - 1013.25) < 0.3);
            // STD off: one click of the G1000's baro knob leaves STD and brings back the setting it kept (checked on the C400 through
            // the MCDU); other aircraft get the setting read before STD
            auto leaveStd = [&] {
                e.codes.push_back("(>H:AS1000_PFD_BARO_INC)");
                if (qnhBeforeStd_) e.codes.push_back(k("KOHLSMAN_SET", std::lround(*qnhBeforeStd_ * 16.0)));
                stdByUs_ = false;
            };
            if (index == 0) {
                if (!mb) break;
                if (isStd) {
                    leaveStd();
                    break;
                }
                double next;
                if (c.baroInHg) next = (std::round(*mb / kHgToMb * 100.0) + dir * (fast ? 10 : 1)) / 100.0 * kHgToMb;
                else next = std::round(*mb) + dir * (fast ? 5 : 1);
                next = std::clamp(next, 946.0, 1050.0);
                e.codes.push_back(k("KOHLSMAN_SET", std::lround(next * 16.0)));
                expect(kBaroMb, next, c);
            } else if (index == 1) {
                if (dir > 0 && !isStd) {
                    if (mb) qnhBeforeStd_ = *mb;
                    e.codes.push_back(k("BAROMETRIC_STD_PRESSURE"));
                    stdByUs_ = true;
                } else if (dir < 0 && isStd) {
                    leaveStd();
                }
            } else if (index == 2) {
                if (c.baroInHg != (dir > 0)) e.baroInHg = dir > 0;
            }
            break;
        }
        case PageId::Fuel:
            if (index == 6) {
                size_t i = 0;
                for (size_t j = 0; j < std::size(kFuelUnits); ++j)
                    if (c.fuelUnit == kFuelUnits[j].id) i = j;
                e.fuelUnit = kFuelUnits[(i + std::size(kFuelUnits) + dir) % std::size(kFuelUnits)].id;
            }
            break;
        case PageId::Lights:
            if (index >= 0 && index < static_cast<int>(std::size(kLights))) {
                const Light& l = kLights[index];
                const auto now = get(l.read);
                const bool want = dir > 0;
                if (!now || (*now > 0.5) != want) {
                    e.codes.push_back(k(l.event, want ? 1 : 0));
                    expect(l.read, want ? 1 : 0, c);
                }
            }
            break;
        case PageId::PcAudio:
            if (index == 0) e.volumeDelta = dir * (fast ? 5 : 1);
            else if (index == 1) e.toggleMute = true;
            break;
        case PageId::PcSys:
        case PageId::PcNet:
            break;  // read-only
        case PageId::Fpln: break;
    }
    return e;
}

// ---------------------------------------------------------------- input

void Pages::turnPage(int dir, const Context& c) {
    const auto v = visible(c);
    if (v.empty()) return;
    const auto curIt = std::find(v.begin(), v.end(), page_);
    const long i = curIt != v.end() ? curIt - v.begin() : 0;
    page_ = v[(i + dir + v.size()) % v.size()];
    titleUntil_ = c.now + kTitleFor;
}

void Pages::setSelectMode(bool on) {
    selectMode_ = on;
    held_.clear();  // a key held across the change would repeat in the other mode (a value changed on the confirmed page)
}

Effects Pages::nav(const NavEvent& ev, const Context& c) {
    if (!ev.pressed) {
        held_.erase(ev.nav);
        return {};
    }
    titleUntil_ = {};
    const bool sideways = ev.nav == Nav::Left || ev.nav == Nav::Right;
    if (selectMode_ && sideways) return {};  // not kept as held: select mode never repeats it, and nextDue() would stay in the past
    held_[ev.nav] = {c.now, c.now + kRepeatAfter};
    const auto v = visible(c);
    if (v.empty()) return {};
    if (selectMode_) {
        // page-select mode: up/down moves the highlight
        const long dir = ev.nav == Nav::Down ? 1 : -1;
        selectIdx_ = (selectIdx_ + dir + static_cast<long>(v.size())) % static_cast<long>(v.size());
        return {};
    }
    // find current page in v we already have (avoids a second visible() call)
    const auto curIt = std::find(v.begin(), v.end(), page_);
    const auto p = curIt != v.end() ? std::optional<PageId>(*curIt) : std::optional<PageId>(v.front());
    if (!p) return {};
    auto& [sel, top] = cursor_[*p];
    const auto list = items(*p, c);
    if (ev.nav == Nav::Up || ev.nav == Nav::Down) {
        sel = std::clamp(sel + (ev.nav == Nav::Down ? 1 : -1), 0, std::max(0, static_cast<int>(list.size()) - 1));
        return {};
    }
    if (sel < 0 || sel >= static_cast<int>(list.size()) || list[sel].kind == Kind::Info) return {};
    return turn(*p, sel, ev.nav == Nav::Right ? 1 : -1, false, c);
}

Effects Pages::pageButton(bool pressed, const Context& c) {
    if (pressed) {
        pageDown_ = c.now;
        pageWentBack_ = false;
        return {};
    }
    if (pageDown_ && !pageWentBack_) {
        const auto v = visible(c);
        if (selectMode_) {
            // confirm the highlighted page; the list may have shrunk since (the sim stopped): the last page, as render() shows it
            if (!v.empty()) {
                page_ = v[std::clamp(selectIdx_, 0L, static_cast<long>(v.size()) - 1)];
                titleUntil_ = c.now + kTitleFor;
            }
            setSelectMode(false);
        } else if (!v.empty()) {
            // enter page-select mode, highlighting the current page
            setSelectMode(true);
            const auto cur = current(c);
            const long i = std::find(v.begin(), v.end(), *cur) - v.begin();
            selectIdx_ = i;
        }
    }
    pageDown_.reset();
    return {};
}

Effects Pages::tick(const Context& c) {
    Effects e;
    if (pageDown_ && !pageWentBack_ && c.now - *pageDown_ >= kPageBack) {
        pageWentBack_ = true;
        setSelectMode(false);
        turnPage(-1, c);
    }
    const auto v = visible(c);
    if (v.empty()) return e;
    if (selectMode_) {
        // in select mode, up/down repeats through the page list; items() is not needed
        for (auto& [nav, h] : held_) {
            if (c.now < h.next) continue;
            if (nav == Nav::Up || nav == Nav::Down) {
                const long dir = nav == Nav::Down ? 1 : -1;
                selectIdx_ = (selectIdx_ + dir + static_cast<long>(v.size())) % static_cast<long>(v.size());
                h.next = c.now + kRepeatCursor;
            }
        }
        return e;
    }
    const auto p = current(c);
    if (!p) return e;
    auto& [sel, top] = cursor_[*p];
    const auto list = items(*p, c);  // built once per tick, not per held key
    for (auto& [nav, h] : held_) {
        if (c.now < h.next) continue;
        const bool sideways = nav == Nav::Left || nav == Nav::Right;
        if (!sideways) {
            sel = std::clamp(sel + (nav == Nav::Down ? 1 : -1), 0, std::max(0, static_cast<int>(list.size()) - 1));
            h.next = c.now + kRepeatCursor;
        } else {
            // only a value repeats: an action or a switch acts once per push
            if (sel >= 0 && sel < static_cast<int>(list.size()) && list[sel].kind == Kind::Value)
                e.add(turn(*p, sel, nav == Nav::Right ? 1 : -1, c.now - h.since >= kFastAfter, c));
            h.next = c.now + kRepeatValue;
        }
    }
    return e;
}

std::optional<Clock::time_point> Pages::nextDue() const {
    std::optional<Clock::time_point> due;
    auto take = [&](Clock::time_point t) { due = due ? std::min(*due, t) : t; };
    for (const auto& [nav, h] : held_) take(h.next);
    if (pageDown_ && !pageWentBack_) take(*pageDown_ + kPageBack);
    if (titleUntil_ != Clock::time_point{}) take(titleUntil_);
    return due;
}

std::array<std::string, kLines> Pages::render(const Context& c) {
    std::array<std::string, kLines> out;
    const auto v = visible(c);
    if (v.empty()) {
        out = {"", c.simUp ? "    NO PAGES" : " MSFS COMPANION", c.simUp ? "" : "WAITING FOR MSFS"};
        return out;
    }
    if (selectMode_) {
        // page-select mode: show up to 3 page titles, cursor on the highlighted one
        const long sel = std::clamp(selectIdx_, 0L, static_cast<long>(v.size()) - 1);
        long top = std::clamp(sel - 1, 0L, std::max(0L, static_cast<long>(v.size()) - kLines));
        for (int i = 0; i < kLines; ++i) {
            const long n = top + i;
            if (n < static_cast<long>(v.size())) out[i] = (n == sel ? ">" : " ") + std::string(pageTitle(v[n]), 0, kText);
        }
        return out;
    }
    // current() calls visible() again; find it in v we already have
    const auto curIt = std::find(v.begin(), v.end(), page_);
    const auto p = curIt != v.end() ? std::optional<PageId>(*curIt) : (v.empty() ? std::nullopt : std::optional<PageId>(v.front()));
    if (!p) {
        out = {"", c.simUp ? "    NO PAGES" : " MSFS COMPANION", c.simUp ? "" : "WAITING FOR MSFS"};
        return out;
    }
    if (c.now < titleUntil_) {
        const long i = std::find(v.begin(), v.end(), *p) - v.begin();
        auto centred = [](const std::string& s) { return std::string((kColumns - std::min<size_t>(s.size(), kColumns)) / 2, ' ') + s; };
        out = {"", centred(pageTitle(*p)), centred(format("%ld/%zu", i + 1, v.size()))};
        return out;
    }
    titleUntil_ = {};
    const auto list = items(*p, c);
    auto& [sel, top] = cursor_[*p];
    sel = std::clamp(sel, 0, std::max(0, static_cast<int>(list.size()) - 1));
    top = std::clamp(std::min(std::max(top, sel - (kLines - 1)), sel), 0, std::max(0, static_cast<int>(list.size()) - kLines));
    for (int i = 0; i < kLines; ++i) {
        const int n = top + i;
        if (n < static_cast<int>(list.size())) out[i] = (n == sel ? ">" : " ") + list[n].text;
    }
    return out;
}

}  // namespace lr::x52
