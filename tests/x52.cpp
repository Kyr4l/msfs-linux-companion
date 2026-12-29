// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The Saitek X52: the vendor requests (as checked on a unit), the mini stick (a recording of a real one), finding a unit in a fake
// sysfs, and the MFD's pages against made-up sim values. No hardware.
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>

#include "x52/X52Pages.hpp"
#include "x52/X52Protocol.hpp"

using namespace lr::x52;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) { std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; } \
    } while (0)

namespace {
using namespace std::chrono_literals;

struct Sim {
    std::map<std::string, double> v;
    Context ctx(Clock::time_point now) {
        Context c;
        c.now = now;
        c.simUp = true;
        c.read = [this](const std::string& code) -> std::optional<double> {
            const auto it = v.find(code);
            if (it == v.end()) return std::nullopt;
            return it->second;
        };
        c.prevWp = "LFPG", c.nextWp = "EVX";
        return c;
    }
};

void write(const fs::path& p, const std::string& s) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << s << "\n";
}

bool has(const Effects& e, const std::string& code) {
    for (const auto& c : e.codes)
        if (c == code) return true;
    return false;
}

Effects push(Pages& pages, Nav n, const Context& c) {
    Effects e = pages.nav({n, true}, c);
    pages.nav({n, false}, c);
    return e;
}

void toPage(Pages& pages, PageId want, const Context& c) {
    const auto v = pages.visible(c);
    const auto cur = pages.current(c);
    if (!cur || v.empty()) return;
    const long from = static_cast<long>(std::find(v.begin(), v.end(), *cur) - v.begin());
    const long to = static_cast<long>(std::find(v.begin(), v.end(), want) - v.begin());
    if (from >= static_cast<long>(v.size()) || to >= static_cast<long>(v.size())) return;
    if (from == to) return;
    // enter page-select mode, move the highlight, confirm
    pages.pageButton(true, c);
    pages.pageButton(false, c);
    const long diff = (to - from + static_cast<long>(v.size())) % static_cast<long>(v.size());
    for (long i = 0; i < diff; ++i) push(pages, Nav::Down, c);
    pages.pageButton(true, c);
    pages.pageButton(false, c);
}

void toLine(Pages& pages, int line, const Context& c) {
    for (int i = 0; i < 20; ++i) push(pages, Nav::Up, c);
    for (int i = 0; i < line; ++i) push(pages, Nav::Down, c);
}
}  // namespace

int main() {
    // ---------------------------------------------------------------- requests (what the X52 06a3:0255 took on 2026-12-27)
    CHECK(isX52Product(0x0255) && isX52Product(0x075c) && isX52Product(0x0762) && !isX52Product(0x0256));
    CHECK(isPro(0x0762) && !isPro(0x0255));
    {
        const auto l = encodeLine(0, "MSFS COMPANION");
        CHECK(l.size() == 8);  // clear + 7 pairs
        CHECK((l[0] == Command{0xd9, 0}));
        CHECK((l[1] == Command{0xd1, 'S' << 8 | 'M'}));
        CHECK((l.back() == Command{0xd1, 'N' << 8 | 'O'}));
        const auto odd = encodeLine(2, "ABC  ");  // trailing spaces are not sent, an odd length ends with a space
        CHECK(odd.size() == 3 && (odd[0] == Command{0xdc, 0}) && (odd[2] == Command{0xd4, ' ' << 8 | 'C'}));
        CHECK(encodeLine(1, "").size() == 1 && encodeLine(3, "x").empty());
        CHECK(encodeLine(1, std::string(30, 'x')).size() == 9);  // 16 characters at most
    }
    CHECK(mfdText("caf\xc3\xa9 ok") == "caf? ok");
    CHECK((mfdBrightness(100) == Command{0xb1, 128}) && (mfdBrightness(0) == Command{0xb1, 0}) && (ledBrightness(50) == Command{0xb2, 64}));
    CHECK((shiftIndicator(true) == Command{0xfd, 0x51}) && (blink(false) == Command{0xb4, 0x50}));
    CHECK((clock1(17, 55) == Command{0xc0, 0x8000 | 17 << 8 | 55}));
    CHECK((clockOffset(2, -60) == Command{0xc1, 0x8000 | 0x0400 | 60}) && (clockOffset(3, 0) == Command{0xc2, 0x8000}));
    CHECK((date(27, 12) == Command{0xc4, 12 << 8 | 27}) && (year(2026) == Command{0xc8, 26}));
    CHECK((led(2, true) == Command{0xb8, 2 << 8 | 1}));
    {
        const ProLed& a = proLeds()[1];
        const auto amber = ledColor(a, LedColor::Amber), green = ledColor(a, LedColor::Green);
        CHECK(amber.size() == 2 && (amber[0] == led(2, true)) && (amber[1] == led(3, true)));
        CHECK((green[0] == led(2, false)) && (green[1] == led(3, true)));
        CHECK(ledColor(proLeds().back(), LedColor::Red).size() == 1);  // the throttle LED has one colour
        CHECK(colorFromId("amber") == LedColor::Amber && !colorFromId("blue"));
    }

    // ---------------------------------------------------------------- the mini stick: a recording of a real one
    {
        // up, down, left, right, a small diagonal (nothing), then two circles
        const int rec[][2] = {{0x29, 6}, {0x29, 0}, {0x29, 8}, {0x29, 15}, {0x29, 10}, {0x29, 8}, {0x28, 0}, {0x28, 4}, {0x28, 8},
                              {0x28, 12}, {0x28, 15}, {0x28, 13}, {0x28, 8}, {0x29, 9}, {0x29, 10}, {0x28, 9}, {0x28, 10}, {0x28, 12},
                              {0x29, 11}, {0x28, 11}, {0x28, 9}, {0x29, 8}, {0x28, 8}};
        Stick s;
        std::string seen;
        for (const auto& [axis, value] : rec)
            for (const NavEvent& e : s.update(axis, value))
                if (e.pressed) seen += e.nav == Nav::Up ? 'U' : e.nav == Nav::Down ? 'D' : e.nav == Nav::Left ? 'L' : 'R';
        CHECK(seen == "UDLR");
        CHECK(!s.held());
        CHECK(s.update(0x10, 0).empty());  // another axis
    }

    // ---------------------------------------------------------------- finding a unit in a fake sysfs
    {
        const fs::path root = fs::temp_directory_path() / ("x52test" + std::to_string(::getpid()));
        fs::remove_all(root);
        const fs::path dev = root / "devices/pci0000:00/usb1/1-1";
        write(dev / "idVendor", "06a3"), write(dev / "idProduct", "0255"), write(dev / "busnum", "1"), write(dev / "devnum", "6");
        write(root / "devices/pci0000:00/usb1/1-2/idVendor", "046d");  // another device
        fs::create_directories(root / "bus/usb/devices");
        fs::create_directory_symlink(dev, root / "bus/usb/devices/1-1");
        fs::create_directory_symlink(root / "devices/pci0000:00/usb1/1-2", root / "bus/usb/devices/1-2");
        CHECK(!findUnit(root.string()));  // its input node is not there yet
        const fs::path ev = dev / "1-1:1.0/0003:06A3:0255.0003/input/input30/event26";
        fs::create_directories(ev);
        fs::create_directories(root / "class/input");
        fs::create_directory_symlink(ev, root / "class/input/event26");
        const auto u = findUnit(root.string());
        CHECK(u && u->usbPath == "/dev/bus/usb/001/006" && u->eventPath == "/dev/input/event26" && u->productId == 0x0255);
        fs::remove_all(root);
        CHECK(!findUnit(root.string()));
    }

    // ---------------------------------------------------------------- the pages
    const auto t0 = Clock::now();
    Sim sim;
    sim.v["(A:AUTOPILOT AIRSPEED HOLD VAR, knots)"] = 250;
    sim.v["(A:AUTOPILOT HEADING LOCK DIR, degrees)"] = 270;
    sim.v["(A:AUTOPILOT ALTITUDE LOCK VAR, feet)"] = 35000;
    sim.v["(A:AUTOPILOT VERTICAL HOLD VAR, feet per minute)"] = -1500;
    sim.v["(A:AUTOPILOT MASTER, bool)"] = 0;
    Pages pages;
    pages.setPages(allPages());
    Context c = sim.ctx(t0 + 5s);
    {
        const auto lines = pages.render(c);
        CHECK(lines[0] == ">SPD      250 KT");
        CHECK(lines[1] == " HDG         270");
        CHECK(lines[2] == " ALT    35000 FT");
        // the AP line: on to the right (its event toggles), nothing when it is on already
        toLine(pages, 4, c);
        CHECK(pages.render(c)[2] == ">AP          OFF");
        CHECK(pages.render(c)[1] == " V/S       -1500");
        CHECK(has(push(pages, Nav::Right, c), "(>K:AP_MASTER)"));
        CHECK(push(pages, Nav::Left, c).empty());
        sim.v["(A:AUTOPILOT MASTER, bool)"] = 1;
        CHECK(pages.apEngaged(c) && has(push(pages, Nav::Left, c), "(>K:AP_MASTER)"));
        // a knob: one event a push, held it repeats, then five at a time
        toLine(pages, 1, c);
        CHECK(has(push(pages, Nav::Right, c), "(>K:HEADING_BUG_INC)"));
        Effects e = pages.nav({Nav::Left, true}, c);
        CHECK(e.codes.size() == 1 && e.codes[0] == "(>K:HEADING_BUG_DEC)");
        CHECK(pages.nextDue() && *pages.nextDue() == c.now + 400ms);
        Context later = c;
        later.now = c.now + 450ms;
        CHECK(pages.tick(later).codes.size() == 1);
        later.now = c.now + 2s;
        CHECK(pages.tick(later).codes.size() == 5);
        pages.nav({Nav::Left, false}, later);
        CHECK(!pages.nextDue());
        // ALT held long: 1000 ft steps with the standard autopilot
        toLine(pages, 2, c);
        pages.nav({Nav::Right, true}, c);
        later.now = c.now + 2s;
        const Effects alt = pages.tick(later);
        CHECK(alt.codes.size() == 1 && alt.codes[0].find("AP_ALT_VAR_SET_ENGLISH") != std::string::npos);
        pages.nav({Nav::Right, false}, later);
    }
    {  // a page change shows the page's name for a second; the button enters select mode, the stick picks, the button confirms
        pages.pageButton(true, c);
        pages.pageButton(false, c);  // enter select mode (still on AP)
        push(pages, Nav::Down, c);   // highlight FPLN
        pages.pageButton(true, c);
        pages.pageButton(false, c);  // confirm
        CHECK(pages.current(c) == PageId::Fpln);
        const auto title = pages.render(c);
        CHECK(title[1].find("FLIGHT PLAN") != std::string::npos && title[2].find("2/10") != std::string::npos);
        Context after = c;
        after.now = c.now + 1100ms;
        sim.v["(A:GPS IS ACTIVE FLIGHT PLAN, Bool)"] = 1;
        sim.v["(A:GPS WP DISTANCE, Nautical miles)"] = 12.44;
        sim.v["(A:GPS WP ETE, Seconds)"] = 754;
        const auto lines = pages.render(after);
        CHECK(lines[0] == ">TO          EVX");
        CHECK(lines[1] == " DIST    12.4 NM");
        CHECK(lines[2] == " ETE      12m34s");
        // held half a second, the button goes back a page
        pages.pageButton(true, after);
        Context held = after;
        held.now = after.now + 600ms;
        pages.tick(held);
        pages.pageButton(false, held);
        CHECK(pages.current(held) == PageId::Ap);
    }
    {  // page select and a held stick: no repeat left in the past (a busy loop in the service), no value changed by a confirm
        Pages p;
        p.setPages(allPages());
        auto enterOrConfirm = [&](const Context& at) {
            p.pageButton(true, at);
            p.pageButton(false, at);
        };
        enterOrConfirm(c);  // select mode
        p.nav({Nav::Left, true}, c);
        Context later = c;
        later.now = c.now + 500ms;
        CHECK(p.tick(later).empty());
        CHECK(!p.nextDue() || *p.nextDue() > later.now);
        // held Left across the confirm: the confirmed page sees no repeat
        push(p, Nav::Down, later);  // highlight FPLN
        enterOrConfirm(later);
        CHECK(p.current(later) == PageId::Fpln);
        Context after = later;
        after.now = later.now + 2s;
        CHECK(p.tick(after).empty());
        p.nav({Nav::Left, false}, after);
        // Right held on a value, then the button: select mode does not keep it
        toPage(p, PageId::Radios, after);
        toLine(p, 1, after);  // COM1 STBY, a value
        p.nav({Nav::Right, true}, after);
        enterOrConfirm(after);
        Context much = after;
        much.now = after.now + 2s;
        CHECK(p.tick(much).empty());
        CHECK(!p.nextDue() || *p.nextDue() > much.now);
        enterOrConfirm(much);  // confirm RADIOS again, Right still held
        Context last = much;
        last.now = much.now + 2s;
        CHECK(p.tick(last).empty());
        p.nav({Nav::Right, false}, last);
    }
    {  // page select: the list shrinks while a late page is highlighted (the sim stops): confirm takes the last page shown
        Pages p;
        p.setPages(allPages());
        p.pageButton(true, c);
        p.pageButton(false, c);                           // select mode, AP highlighted
        for (int i = 0; i < 6; ++i) push(p, Nav::Down, c);  // LIGHTS (index 6)
        Context desk = c;
        desk.simUp = false;  // 3 PC pages left
        CHECK(p.render(desk)[2].rfind(">PC 3/3", 0) == 0);
        p.pageButton(true, desk);
        p.pageButton(false, desk);
        CHECK(p.current(desk) == PageId::PcNet);
        CHECK(p.render(desk)[1].find("PC 3/3") != std::string::npos);  // with its title
    }
    {  // PC 3/3: a GPU with a load and no temperature
        Pages p;
        p.setPages({PageId::PcNet});
        Context desk = c;
        desk.simUp = false;
        desk.now = c.now + 10s;
        desk.pc.gpuLoadPercent = 45;
        desk.pc.gpuTempC = -1;
        CHECK(p.render(desk)[0] == ">GPU         45%");
        desk.pc.gpuTempC = 61;
        CHECK(p.render(desk)[0] == ">GPU     45% 61C");
    }
    {  // radios: the standby's own step events, big steps when held, the swap once a push
        toPage(pages, PageId::Radios, c);
        toLine(pages, 1, c);
        CHECK(has(push(pages, Nav::Right, c), "(>K:COM_RADIO_FRACT_INC)"));
        pages.nav({Nav::Left, true}, c);
        Context later = c;
        later.now = c.now + 2s;
        CHECK(has(pages.tick(later), "(>K:COM_RADIO_WHOLE_DEC)"));
        pages.nav({Nav::Left, false}, later);
        toLine(pages, 11, c);
        CHECK(has(push(pages, Nav::Left, c), "(>K:NAV2_RADIO_SWAP)"));
        pages.nav({Nav::Right, true}, c);
        CHECK(pages.tick(later).empty());  // an action never repeats
        pages.nav({Nav::Right, false}, later);
    }
    {  // transponder: a digit at a time (0..7 around), what was sent shows until the sim has it
        sim.v["(A:TRANSPONDER CODE:1, Bco16)"] = 0x7000;
        sim.v["(A:TRANSPONDER STATE:1, Number)"] = 4;
        toPage(pages, PageId::Xpdr, c);
        toLine(pages, 1, c);
        Effects e = push(pages, Nav::Right, c);
        CHECK(e.codes.size() == 1 && e.codes[0] == std::to_string(0x0000) + " (>K:XPNDR_SET)");
        CHECK(pages.render(c)[1] == ">SQWK 1   [0]000");
        Context late = c;
        late.now = c.now + 2s;  // the sim never took it: its value again
        CHECK(pages.render(late)[1] == ">SQWK 1   [7]000");
        toLine(pages, 2, c);
        CHECK(push(pages, Nav::Left, c).codes[0] == std::to_string(0x7700) + " (>K:XPNDR_SET)");
        toLine(pages, 0, c);
        CHECK(push(pages, Nav::Left, c).codes[0] == "3 (>A:TRANSPONDER STATE:1, Number)");  // ALT -> ON
        toLine(pages, 6, c);
        c.vfrSquawk = "1200";
        CHECK(push(pages, Nav::Right, c).codes[0] == std::to_string(0x1200) + " (>K:XPNDR_SET)");
        c.vfrSquawk = "7000";
    }
    {  // baro: 1 hPa or 0.01 inHg a push, STD on and off, the unit kept in the settings
        sim.v["(A:KOHLSMAN SETTING MB:1, Millibars)"] = 1013.25;
        sim.v["(A:KOHLSMAN SETTING STD:1, Bool)"] = 0;
        toPage(pages, PageId::Baro, c);
        toLine(pages, 0, c);
        Context baro = c;
        baro.now = c.now + 10s;  // nothing pending
        CHECK(pages.render(baro)[0] == ">BARO   1013 HPA");
        CHECK(push(pages, Nav::Right, baro).codes[0] == "16224 (>K:KOHLSMAN_SET)");  // 1014 x 16
        baro.now += 10s;
        baro.baroInHg = true;
        CHECK(pages.render(baro)[0] == ">BARO   29.92 IN");
        CHECK(push(pages, Nav::Right, baro).codes[0] == std::to_string(std::lround(29.93 * 33.8639 * 16)) + " (>K:KOHLSMAN_SET)");
        baro.now += 10s;
        toLine(pages, 1, baro);
        CHECK(push(pages, Nav::Right, baro).codes[0] == "(>K:BAROMETRIC_STD_PRESSURE)");
        CHECK(pages.render(baro)[0] == " BARO        STD");  // the G1000 shows STD without the sim's flag: set from here at 1013.25
        const Effects off = push(pages, Nav::Left, baro);
        CHECK(has(off, "(>H:AS1000_PFD_BARO_INC)") && has(off, "16212 (>K:KOHLSMAN_SET)"));  // back to the setting before STD
        toLine(pages, 2, baro);
        CHECK(push(pages, Nav::Left, baro).baroInHg == false);
        CHECK(!push(pages, Nav::Right, baro).baroInHg);  // already inHg: nothing
    }
    {  // fuel: in the unit picked, from the sim's gallons
        sim.v["(A:FUEL TOTAL QUANTITY, Gallons)"] = 42.5;
        sim.v["(A:FUEL WEIGHT PER GALLON, Pounds)"] = 6.0;
        sim.v[Pages::fuelFlowCode()] = 10;
        sim.v["(A:GPS ETE, Seconds)"] = 3600;
        sim.v["(A:GPS GROUND SPEED, Knots)"] = 120;
        toPage(pages, PageId::Fuel, c);
        Context f = c;
        f.now = c.now + 10s;
        toLine(pages, 0, f);
        auto lines = pages.render(f);
        CHECK(lines[0] == ">TOTAL  42.5 GAL");
        CHECK(lines[1] == " FLOW   10.0 GPH");
        CHECK(lines[2] == " ENDUR     4h15m");
        f.fuelUnit = "kg";
        CHECK(pages.render(f)[0] == ">TOTAL  115.7 KG");
        toLine(pages, 3, f);
        CHECK(pages.render(f)[2] == ">AT DST  88.5 KG");
        toLine(pages, 4, f);
        CHECK(pages.render(f)[2] == ">RANGE    510 NM");
        toLine(pages, 6, f);
        CHECK(push(pages, Nav::Right, f).fuelUnit == std::string("lb"));
        CHECK(push(pages, Nav::Left, f).fuelUnit == std::string("l"));
    }
    {  // lights: on to the right, off to the left, nothing when it is so already
        sim.v["(A:LIGHT LANDING, Bool)"] = 0;
        toPage(pages, PageId::Lights, c);
        toLine(pages, 0, c);
        CHECK(push(pages, Nav::Right, c).codes[0] == "1 (>K:LANDING_LIGHTS_SET)");
        CHECK(pages.render(c)[0] == ">LANDING      ON");  // shown at once
        CHECK(push(pages, Nav::Right, c).empty());
    }
    {  // without the sim: the PC pages only
        Context desk = c;
        desk.simUp = false;
        desk.pc.cpuPercent = 12, desk.pc.cpuTempC = 54, desk.pc.memUsedGb = 6.2, desk.pc.memTotalGb = 16, desk.pc.volume = 35;
        CHECK(pages.visible(desk).size() == 3 && pages.current(desk) == PageId::PcSys);
        desk.now = c.now + 10s;
        toLine(pages, 0, desk);
        auto lines = pages.render(desk);
        CHECK(lines[0] == ">CPU  12%    54C");
        // volume/mute are on PC 2/3 now: select it via page-select mode
        pages.pageButton(true, desk);
        pages.pageButton(false, desk);  // enter select mode
        push(pages, Nav::Down, desk);   // highlight PC 2/3
        pages.pageButton(true, desk);
        pages.pageButton(false, desk);  // confirm
        CHECK(pages.current(desk) == PageId::PcAudio);
        toLine(pages, 0, desk);
        CHECK(pages.render(desk)[0] == ">VOLUME      35%");
        CHECK(push(pages, Nav::Right, desk).volumeDelta == 1);
        toLine(pages, 1, desk);
        CHECK(push(pages, Nav::Left, desk).toggleMute);
        Pages none;
        none.setPages({PageId::Ap});
        CHECK(!none.current(desk) && none.render(desk)[2].find("WAITING FOR MSFS") != std::string::npos);
    }
    {  // the A32NX: its own FCU events and values, dashes when managed
        Sim fbw;
        fbw.v["L:A32NX_FCU_AFS_DISPLAY_SPD_MACH_DASHES"] = 1;
        fbw.v["L:A32NX_FCU_AFS_DISPLAY_SPD_MACH_MANAGED"] = 1;
        fbw.v["L:A32NX_FCU_AFS_DISPLAY_HDG_TRK_VALUE"] = 90;
        fbw.v["L:A32NX_FCU_AFS_DISPLAY_ALT_VALUE"] = 5000;
        fbw.v["L:A32NX_FCU_AFS_DISPLAY_VS_FPA_DASHES"] = 1;
        fbw.v["L:A32NX_FCU_AP_1_LIGHT_ON"] = 1;
        Context a = fbw.ctx(t0);
        a.kind = lr::fcu::AircraftKind::FlyByWire;
        Pages p;
        p.setPages(allPages());
        auto lines = p.render(a);
        CHECK(lines[0] == ">SPD*        ---");
        CHECK(lines[1] == " HDG         090");
        CHECK(lines[2] == " ALT     5000 FT");
        CHECK(has(push(p, Nav::Right, a), "(>K:A32NX.FCU_SPD_INC)"));
        CHECK(p.apEngaged(a));
        toLine(p, 3, a);
        CHECK(p.render(a)[2] == ">V/S       -----");
    }

    if (failures) std::printf("%d failure(s)\n", failures);
    else std::printf("x52: all checks passed\n");
    return failures ? 1 : 0;
}
