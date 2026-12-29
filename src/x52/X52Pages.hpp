// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The pages of the X52's MFD: three lines of 16 characters, a cursor ('>') on one line, the mini stick and its button.
//
//   stick up / down     the cursor (a page longer than three lines scrolls); held, it repeats
//   stick left / right  the line under the cursor, like a knob: a value changes at once (held, it repeats, and after 1.5 s in big
//                       steps); an action line (swap, ident, a light ...) acts once per push; an on/off line is on to the right
//   button              page select: a short press lists the pages (stick up / down picks one), a second short press shows it;
//                       held half a second, the previous page
//
// In flight: AP, flight plan, radios, transponder, baro, fuel, lights, then the PC pages. Without the sim: the PC pages only.
// Values are read as calculator code (through the MobiFlight module, like the FCU's); a change is calculator code too: the FCU's
// own knob events for the autopilot (fcu/FcuAircraft.hpp: A32NX, iniBuilds, standard), standard K: events for the rest.
// Pure logic: the service gives it the time, the sim's values and the PC's, and sends what it returns.
#include <array>
#include <chrono>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "fcu/FcuAircraft.hpp"
#include "x52/X52Protocol.hpp"

namespace lr::x52 {

enum class PageId { Ap, Fpln, Radios, Xpdr, Baro, Fuel, Lights, PcSys, PcAudio, PcNet };
const std::vector<PageId>& allPages();
const char* pageId(PageId p);     // "ap", "fpln" ... (the settings file)
const char* pageTitle(PageId p);  // "AUTOPILOT", "FLIGHT PLAN" ...
const char* pageLabel(PageId p);  // for the settings page
bool isFlightPage(PageId p);
struct PcInfo {
    int cpuPercent = -1, cpuTempC = -1;
    double memUsedGb = 0, memTotalGb = 0;
    double swapUsedGb = 0, swapTotalGb = 0;
    long uptimeSeconds = 0;
    int volume = -1;  // -1: the sound server did not answer
    bool muted = false;
    // PC 3/3
    int gpuLoadPercent = -1, gpuTempC = -1;
    double gpuMemUsedGb = -1, gpuMemTotalGb = -1;
    double diskFreeGb = -1, diskTotalGb = -1;
    double netDownMbps = -1, netUpMbps = -1;
};

using Clock = std::chrono::steady_clock;

struct Context {
    Clock::time_point now{};
    bool simUp = false;
    fcu::AircraftKind kind = fcu::AircraftKind::Generic;
    std::function<std::optional<double>(const std::string&)> read = [](const std::string&) { return std::optional<double>{}; };  // a watched code's value
    std::string prevWp, nextWp;                                     // the GPS's waypoints (FROM, TO)
    PcInfo pc;
    std::string fuelUnit = "gal";
    bool baroInHg = false;
    std::string vfrSquawk = "7000";
};

// What an input asks for.
struct Effects {
    std::vector<std::string> codes;     // calculator code for the sim, in order
    int volumeDelta = 0;                // the PC's output volume, in percent
    bool toggleMute = false;
    std::optional<std::string> fuelUnit;  // a unit changed on the unit: kept in the settings
    std::optional<bool> baroInHg;
    bool empty() const { return codes.empty() && !volumeDelta && !toggleMute && !fuelUnit && !baroInHg; }
    void add(Effects e);
};

class Pages {
public:
    // Every code the flight pages read in this aircraft.
    static std::vector<std::string> codes(fcu::AircraftKind kind);
    static std::string fuelFlowCode();  // the engines' fuel flow added up (calculator code)

    void setPages(std::vector<PageId> on) { enabled_ = std::move(on); }  // in the order of allPages()
    // The pages shown now: the flight pages only while the sim runs.
    std::vector<PageId> visible(const Context& c) const;
    std::optional<PageId> current(const Context& c) const;

    std::array<std::string, kLines> render(const Context& c);
    bool apEngaged(const Context& c) const;  // the shift indicator

    Effects nav(const NavEvent& e, const Context& c);
    Effects pageButton(bool pressed, const Context& c);
    Effects tick(const Context& c);                    // held keys repeat, the held page button goes back
    std::optional<Clock::time_point> nextDue() const;  // when tick() has something to do (a held key), nullopt: nothing
    bool pcShown(const Context& c) const;              // any PC sub-page is shown

private:
    enum class Kind { Info, Value, Action, Toggle };
    struct Item {
        Kind kind = Kind::Info;
        std::string text;  // 15 characters, after the cursor column
    };
    std::vector<Item> items(PageId p, const Context& c);
    Effects turn(PageId p, int index, int dir, bool fast, const Context& c);
    void turnPage(int dir, const Context& c);
    void setSelectMode(bool on);
    std::optional<double> value(const std::string& code, const Context& c);  // what was sent last, until the sim shows it
    void expect(const std::string& code, double v, const Context& c);

    std::vector<PageId> enabled_;
    PageId page_ = PageId::Ap;
    std::map<PageId, std::pair<int, int>> cursor_;  // selected line, first line shown
    Clock::time_point titleUntil_{};
    struct Held {
        Clock::time_point since{}, next{};
    };
    std::map<Nav, Held> held_;
    std::optional<Clock::time_point> pageDown_;
    bool pageWentBack_ = false;
    bool selectMode_ = false;                        // the page button entered page-select mode: the stick picks a page
    long selectIdx_ = 0;                             // index in visible() of the highlighted page
    std::map<std::string, std::pair<double, Clock::time_point>> pending_;
    bool stdByUs_ = false;  // STD set from the BARO page while the setting reads 1013.25 (the G1000 shows STD without the flag)
    std::optional<double> qnhBeforeStd_;
};

}  // namespace lr::x52
