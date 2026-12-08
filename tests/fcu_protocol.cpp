// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The WINCTRL FCU: every frame the service writes must pass the WINCTRL lists (haptics/WinwingHid.hpp); the display encoding, the
// input report and what the controls do in an aircraft. No hardware.
#include <cstdio>
#include <string>

#include "fcu/FcuAircraft.hpp"
#include "fcu/FcuProtocol.hpp"
#include "haptics/WinwingHid.hpp"

using namespace lr::fcu;

static int failures = 0;
#define CHECK(cond)                                                                                     \
    do {                                                                                                \
        if (!(cond)) { std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; }      \
    } while (0)

int main() {
    // products
    CHECK(isFcuProduct(0xbb10) && isFcuProduct(0xba01) && !isFcuProduct(0xbb36));
    CHECK(hasEfisLeft(0xbc1d) && !hasEfisRight(0xbc1d) && hasEfisLeft(0xba01) && hasEfisRight(0xba01));

    // lights: SET_LEDX to the FCU's controller, allowed by the list
    for (Led l : {Led::Backlight, Led::Screen, Led::Lights, Led::Loc, Led::Ap1, Led::Ap2, Led::Athr, Led::Exped, Led::Appr}) {
        const Frame f = encodeLed(l, 200);
        CHECK(lr::haptics::winwingFrameAllowed(f.data()));
        CHECK(f[1] == 0x10 && f[2] == 0xBB && f[6] == 0x49 && f[7] == static_cast<uint8_t>(l) && f[8] == 200);
    }
    CHECK(percentToLevel(0) == 0 && percentToLevel(100) == 255 && percentToLevel(50) == 128 && percentToLevel(-5) == 0);

    // displays: function 258 then 259, both allowed to the FCU and to no other controller
    Display d;
    d.spd = "123", d.hdg = "270", d.alt = "10000", d.vs = "15##";
    d.spdLabel = d.hdgLabel = d.altLabel = d.vsLabel = d.lvlChLabel = d.vsPlus = true;
    const Report r = encodeDisplay(d, 7), c = encodeCommit(7);
    CHECK(lr::haptics::winwingLiveReportAllowed(r.data(), 0x10, 0xBB));
    CHECK(lr::haptics::winwingLiveReportAllowed(c.data(), 0x10, 0xBB));
    CHECK(!lr::haptics::winwingLiveReportAllowed(r.data(), 0x01, 0xBB));
    CHECK(r[0] == 0xF0 && r[2] == 7 && r[3] == 0x31 && r[8] == 0x02 && r[17] == 0x20);
    CHECK(c[3] == 0x11 && c[8] == 0x03);
    CHECK(r[25] == segmentsOf('1') && r[26] == segmentsOf('2') && r[27] == segmentsOf('3'));  // the speed window, plain
    CHECK(r.size() == 64);
    for (size_t i = 25 + 17; i < r.size(); ++i) CHECK(r[i] == 0);  // nothing past the windows
    const Report blank = encodeDisplay(Display{}, 1);
    for (size_t i = 25; i < blank.size(); ++i) CHECK(blank[i] == 0);  // an empty display lights nothing
    const Report init = encodeInit();
    CHECK(init[0] == 0xF0 && init[1] == 0x02 && init[2] == 0 && init[63] == 0);

    // segments
    CHECK(segmentsOf('8') == 0xFE && segmentsOf('0') == 0xFA && segmentsOf(' ') == 0 && segmentsOf('-') == 0x04);

    // the input report: report 1, bytes 1 to 4
    const uint8_t in[] = {1, 0x08, 0x00, 0x00, 0x04, 0, 0, 0, 0};  // AP1 (bit 3), ALT 1000 (bit 26)
    uint32_t bits = 0;
    CHECK(parseButtons(in, sizeof in, bits));
    CHECK(bits & (1u << static_cast<unsigned>(Button::Ap1)));
    CHECK(bits & (1u << static_cast<unsigned>(Button::Alt1000)));
    const uint8_t other[] = {2, 0xFF, 0xFF, 0xFF, 0xFF};
    CHECK(!parseButtons(other, sizeof other, bits));

    // ids round trip
    for (int i = 0; i < kButtonCount; ++i) {
        Button b{};
        CHECK(buttonFromId(buttonId(static_cast<Button>(i)), b) && b == static_cast<Button>(i));
    }

    // what the controls do
    CHECK(!actionCode(AircraftKind::FlyByWire, Button::Ap1, false).empty());
    CHECK(!actionCode(AircraftKind::Generic, Button::Ap1, false).empty());
    CHECK(!actionCode(AircraftKind::IniBuilds, Button::AltInc, false).empty());
    CHECK(actionCode(AircraftKind::Generic, Button::AltInc, true) != actionCode(AircraftKind::Generic, Button::AltInc, false));
    CHECK(actionCode(AircraftKind::Generic, Button::Alt100, false).empty());
    CHECK(!watchedCodes(AircraftKind::FlyByWire).empty() && !watchedCodes(AircraftKind::Generic).empty());

    // vertical speed
    bool plus = false, minus = false;
    CHECK(formatVs(1500, plus, minus) == "15##" && plus && !minus);
    CHECK(formatVs(-700, plus, minus) == "07##" && minus && !plus);
    CHECK(formatVs(-750, plus, minus) == "0750" && minus);

    // a display built from the aircraft's values
    const Display fbw = aircraftDisplay(AircraftKind::FlyByWire, [](const std::string& code) -> std::optional<double> {
        if (code == "L:A32NX_FCU_AFS_DISPLAY_SPD_MACH_VALUE") return 250;
        if (code == "L:A32NX_FCU_AFS_DISPLAY_HDG_TRK_VALUE") return 90;
        if (code == "L:A32NX_FCU_AFS_DISPLAY_ALT_VALUE") return 5000;
        return 0.0;
    });
    CHECK(fbw.spd == "250" && fbw.hdg == "090" && fbw.alt == "05000");

    if (failures) std::printf("fcu_protocol: %d failed\n", failures);
    else std::printf("fcu_protocol: all passed\n");
    return failures ? 1 : 0;
}
