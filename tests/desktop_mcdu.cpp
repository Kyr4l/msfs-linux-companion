// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The parts of the desktop controls and the MCDU that need no hardware: the USB packets, the antiMicroX import, the mouse maths, the pages.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <unistd.h>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <thread>

#include <linux/input-event-codes.h>

#include "desktop/AmgpImport.hpp"
#include "desktop/DesktopEngine.hpp"
#include "desktop/DesktopLauncher.hpp"
#include "desktop/ProgressTracker.hpp"
#include "app/DynamicLights.hpp"
#include "haptics/WinwingHid.hpp"
#include "mcdu/AvionicsPages.hpp"
#include "mcdu/GlyphLearn.hpp"
#include "mcdu/McduPages.hpp"
#include "mcdu/McduPagesInternal.hpp"
#include "mcdu/McduProtocol.hpp"
#include "mcdu/McduSimLink.hpp"
#include "mcdu/ScreenReader.hpp"
#include "app/Lights.hpp"
#include "mcdu/McduFont.hpp"
#include <nlohmann/json.hpp>

using namespace lr;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

// ---------------------------------------------------------------- MCDU protocol

static void testScreenEncoding() {
    using namespace mcdu;
    Screen s;
    const auto reports = encodeScreen(s);
    CHECK(reports.size() == 16);  // 336 cells of 3 bytes in reports with 63 bytes of payload
    for (const auto& r : reports) CHECK(r[0] == 0xf2);
    // white is 2 * 0x21; the first cell is marked with +1, the last with +2
    CHECK(reports[0][1] == 0x43 && reports[0][2] == 0x00 && reports[0][3] == ' ');
    CHECK(reports[0][4] == 0x42 && reports[0][5] == 0x00 && reports[0][6] == ' ');
    CHECK(reports[15][1 + (1008 - 15 * 63) - 3] == 0x44);

    Screen t;
    t.put(0, 1, "A", Color::Amber, true);  // amber small: 0x21 + 0x16b = 0x18c
    const auto r2 = encodeScreen(t);
    CHECK(r2[0][4] == 0x8c && r2[0][5] == 0x01 && r2[0][6] == 'A');

    Screen u;
    u.put(0, 1, "\xe2\x86\x90");  // a symbol takes three bytes
    const auto r3 = encodeScreen(u);
    CHECK(r3[0][6] == 0xe2 && r3[0][7] == 0x86 && r3[0][8] == 0x90);
    CHECK(glyphBytes(U'€') == "?");  // not in the panel's font
    CHECK(glyphBytes(U'Δ') == "Δ" && glyphBytes(U'□') == "☐" && glyphBytes(U'▲') == "?");  // as the unit shows them (firmware 1.09)
    // accented letters: the plain letter, not "?"
    CHECK(glyphBytes(U'é') == "e" && glyphBytes(U'à') == "a" && glyphBytes(U'È') == "E" && glyphBytes(U'ç') == "c" && glyphBytes(U'ñ') == "n");
    CHECK(foldToAscii(U'Œ') == U'O' && foldToAscii(U'ß') == U's' && foldToAscii(U'ž') == U'z' && foldToAscii(U'€') == U'€' && foldToAscii(U'A') == U'A');
}

static void testInitAndLights() {
    using namespace mcdu;
    const auto init = initReports();
    CHECK(init.size() == 17);
    for (size_t i = 0; i < init.size(); ++i) {
        CHECK(init[i][0] == 0xf0 && init[i][1] == 0x00);
        CHECK(init[i][2] == i + 1);  // numbered in order
    }
    CHECK(init[0][4] == 0x32 && init[0][5] == 0xbb);
    const auto l = encodeLight(Light::Screen, 200);
    const uint8_t expected[14] = {0x02, 0x32, 0xbb, 0, 0, 0x03, 0x49, 0x01, 200, 0, 0, 0, 0, 0};
    CHECK(std::memcmp(l.data(), expected, 14) == 0);
    CHECK(static_cast<int>(Light::Fm2) == 0x10);
}

static void testKeys() {
    using namespace mcdu;
    // the positions two independent sources give
    CHECK(static_cast<int>(Key::L1) == 0);
    CHECK(static_cast<int>(Key::R1) == 6);
    CHECK(static_cast<int>(Key::Dir) == 12);
    CHECK(static_cast<int>(Key::Menu) == 24);
    CHECK(static_cast<int>(Key::D1) == 32);
    CHECK(static_cast<int>(Key::D0) == 42);
    CHECK(static_cast<int>(Key::A) == 44);
    CHECK(static_cast<int>(Key::Slash) == 70);
    CHECK(static_cast<int>(Key::Clr) == 73);
    CHECK(std::strcmp(keyId(Key::Fpln), "FPLN") == 0);
    CHECK(std::strcmp(keyId(Key::Space), "SP") == 0);
    CHECK(keyId(Key::Brt)[0] == 0);

    uint8_t report[25] = {1};
    report[1 + 73 / 8] |= 1 << (73 % 8);  // CLR
    report[17] = 0x34; report[18] = 0x02; report[19] = 0x78; report[20] = 0x01;
    InputState st;
    CHECK(parseInputReport(report, sizeof report, st));
    CHECK(st.keys.test(static_cast<size_t>(Key::Clr)) && st.keys.count() == 1);
    CHECK(st.lightLeft == 0x234 && st.lightRight == 0x178);
    report[0] = 2;
    CHECK(!parseInputReport(report, sizeof report, st));
    report[0] = 1;
    CHECK(!parseInputReport(report, 14, st));
    CHECK(isMcduProduct(0xbb36) && isMcduProduct(0xbb3e) && isMcduProduct(0xbb3a) && !isMcduProduct(0xb970));
}

// ---------------------------------------------------------------- the aircraft's page

static void testIniBuildsKeys() {
    using namespace mcdu;
    CHECK(iniBuildsKeyCode(Key::Data, 0xbb36) == "1 (>L:INI_MCDU1_DATA)");     // pressed in the A320neo V2 and the A330
    CHECK(iniBuildsKeyCode(Key::L1, 0xbb36) == "1 (>L:INI_MCDU1_LSK1L)");
    CHECK(iniBuildsKeyCode(Key::R6, 0xbb36) == "1 (>L:INI_MCDU1_LSK6R)");
    CHECK(iniBuildsKeyCode(Key::T, 0xbb36) == "1 (>L:INI_MCDU1_T)");
    CHECK(iniBuildsKeyCode(Key::D1, 0xbb36) == "1 (>L:INI_MCDU1_1)");
    CHECK(iniBuildsKeyCode(Key::Clr, 0xbb36) == "1 (>L:INI_MCDU1_CLR)");
    CHECK(iniBuildsKeyCode(Key::Fpln, 0xbb3a) == "1 (>L:INI_MCDU1_FPLAN)");    // the observer's unit works the captain's side
    CHECK(iniBuildsKeyCode(Key::Data, 0xbb3e) == "1 (>L:INI_MCDU2_DATA)");     // the first officer's the other one
    for (Key k : {Key::Brt, Key::Dim, Key::Blank1, Key::Blank2}) CHECK(iniBuildsKeyCode(k, 0xbb36).empty());
    // the CJ4 FMC (pressed in the aircraft 2026-11-24: letters, digits, page keys, CLR)
    CHECK(wt21KeyEvent(Key::A, 0xbb36) == "WT21_FMC_1_BTN_A" && wt21KeyEvent(Key::D7, 0xbb36) == "WT21_FMC_1_BTN_7");
    CHECK(wt21KeyEvent(Key::Init, 0xbb36) == "WT21_FMC_1_BTN_IDX" && wt21KeyEvent(Key::Prog, 0xbb36) == "WT21_FMC_1_BTN_LEGS");
    CHECK(wt21KeyEvent(Key::R6, 0xbb3e) == "WT21_FMC_2_BTN_R6" && wt21KeyEvent(Key::Ovfy, 0xbb36) == "WT21_FMC_1_BTN_EXEC");
    CHECK(wt21KeyEvent(Key::DownArrow, 0xbb36) == "WT21_FMC_1_BTN_NEXTPAGE" && wt21KeyEvent(Key::Slash, 0xbb36) == "WT21_FMC_1_BTN_DIV");
    for (Key k : {Key::Brt, Key::Dim, Key::Blank1, Key::Blank2}) CHECK(wt21KeyEvent(k, 0xbb36).empty());
    std::map<std::string, int> seen;                                            // every other key has a name of its own
    for (int i = 0; i < kKeyCount; ++i) {
        const std::string code = iniBuildsKeyCode(static_cast<Key>(i), 0xbb36);
        if (!code.empty()) ++seen[code];
    }
    CHECK(seen.size() == static_cast<size_t>(kKeyCount - 4));
}

// A made-up "font" of three shapes, drawn on the grid of the pop-out, read back.
static void testScreenReader() {
    using namespace mcdu;
    struct Shape { char32_t ch; int w, h; bool hollow; };
    const Shape shapes[] = {{U'A', 10, 16, false}, {U'B', 10, 16, true}, {U'C', 3, 16, false}};
    auto on = [](const Shape& s, int x, int y) { return !s.hollow || x < 2 || y < 2 || x >= s.w - 2 || y >= s.h - 2; };
    GlyphBank bank;
    for (const Shape& sh : shapes) {
        GlyphSample g;
        g.ch = sh.ch;
        g.geo = {static_cast<float>(sh.h), static_cast<float>(sh.w), -8.f};
        const int oy = (kGlyphH - sh.h) / 2, ox = (kGlyphW - sh.w) / 2;
        for (int y = 0; y < sh.h; ++y)
            for (int x = 0; x < sh.w; ++x) g.pix[static_cast<size_t>((oy + y) * kGlyphW + ox + x)] = on(sh, x, y) ? 255 : 0;
        bank.add(g);
    }
    char path[] = "/tmp/mcdu-glyphs-XXXXXX";
    const int fd = mkstemp(path);
    CHECK(fd >= 0);
    if (fd >= 0) ::close(fd);
    std::string err;
    CHECK(bank.save(path, err));
    GlyphBank loaded;
    CHECK(loaded.load(path, err) && loaded.samples().size() == 3 && loaded.samples()[1].ch == U'B' && loaded.samples()[1].pix == bank.samples()[1].pix);
    std::remove(path);
    GlyphBank missing;
    CHECK(!missing.load("/nonexistent/glyphs.bin", err) && missing.empty());

    const ScreenLayout& AL = airbusLayout();
    const int W = AL.refW, H = AL.refH;
    std::vector<uint8_t> img(static_cast<size_t>(W) * H * 4, 0);  // as the simulator draws it: a dark screen inside a black border
    for (int y = 4; y <= 361; ++y)
        for (int x = 20; x <= 420; ++x) std::memset(&img[(static_cast<size_t>(y) * W + x) * 4], 8, 3);
    auto draw = [&](const Shape& sh, int r, int c, uint8_t red, uint8_t green, uint8_t blue) {
        const int cx = static_cast<int>(std::lround(AL.x0 + c * AL.pitchX)), cy = static_cast<int>(std::lround(AL.rowY[static_cast<size_t>(r)]));
        for (int y = 0; y < sh.h; ++y)
            for (int x = 0; x < sh.w; ++x)
                if (on(sh, x, y)) {
                    uint8_t* px = &img[(static_cast<size_t>(cy - 8 + y) * W + cx - sh.w / 2 + x) * 4];
                    px[0] = blue, px[1] = green, px[2] = red;
                }
    };
    draw(shapes[0], 0, 0, 240, 240, 240);
    draw(shapes[1], 2, 5, 80, 200, 240);
    draw(shapes[2], 13, 24, 200, 160, 80);  // the 25th column of the scratchpad: the row moves left by one
    draw(shapes[0], 13, 0, 80, 160, 80);
    ScreenReader reader(loaded);
    ReadResult r = reader.read(img.data(), W, H, W * 4);
    CHECK(r.glyphs == 4 && r.unsure == 0);
    CHECK(r.screen.at(0, 0).ch == U'A' && r.screen.at(0, 0).color == Color::White);
    CHECK(r.screen.at(2, 5).ch == U'B' && r.screen.at(2, 5).color == Color::Cyan);
    CHECK(r.screen.at(13, 23).ch == U'C' && r.screen.at(13, 23).color == Color::Amber);
    CHECK(r.screen.at(1, 1).ch == U' ');
    const Screen first = r.screen;
    CHECK(reader.read(img.data(), W, H, W * 4).screen == first);  // read again from what it remembers
    // a pop-out opened twice as big
    std::vector<uint8_t> big(static_cast<size_t>(W) * H * 16);
    for (int y = 0; y < H * 2; ++y)
        for (int x = 0; x < W * 2; ++x) std::memcpy(&big[(static_cast<size_t>(y) * W * 2 + x) * 4], &img[(static_cast<size_t>(y / 2) * W + x / 2) * 4], 4);
    ScreenReader reader2(loaded);
    r = reader2.read(big.data(), W * 2, H * 2, W * 8);
    CHECK(r.screen.at(0, 0).ch == U'A' && r.screen.at(2, 5).ch == U'B' && r.screen.at(13, 23).ch == U'C');
    CHECK(reader2.read(nullptr, W, H, W * 4).glyphs == 0);
    // a resized pop-out with a frame of 1 pixel lines a few pixels outside the screen (seen at 510 x 430): the frame is not the screen
    {
        std::vector<uint8_t> framed = big;
        const int bw = W * 2, bh = H * 2;
        auto line = [&](int x, int y) { std::memset(&framed[(static_cast<size_t>(y) * bw + x) * 4], 60, 3); };
        for (int x = 26; x <= bw - 14; ++x) line(x, 0);
        for (int y = 0; y < bh; ++y) line(26, y), line(bw - 14, y);
        ScreenReader reader3(loaded);
        r = reader3.read(framed.data(), bw, bh, bw * 4);
        CHECK(std::fabs(r.scale - 2.f) < 0.01f);  // the screen's own width, not the frame's (2.107)
        CHECK(r.glyphs == 4 && r.unsure == 0);
        CHECK(r.screen.at(0, 0).ch == U'A' && r.screen.at(2, 5).ch == U'B' && r.screen.at(13, 23).ch == U'C');
    }

    // The CJ4 FMC: 15 rows, the message line under the scratchpad goes on the unit's last row while the scratchpad is empty
    {
        const ScreenLayout& WL = wt21Layout();
        const int w = WL.refW, h = WL.refH;
        std::vector<uint8_t> pic(static_cast<size_t>(w) * h * 4, 0);
        for (int y = 0; y < h; ++y)
            for (int x = 59; x <= 465; ++x) std::memset(&pic[(static_cast<size_t>(y) * w + x) * 4], 14, 3);
        auto put = [&](const Shape& sh, int r, int c) {
            const int cx = static_cast<int>(std::lround(WL.x0 + c * WL.pitchX)), cy = static_cast<int>(std::lround(WL.rowY[static_cast<size_t>(r)]));
            for (int y = 0; y < sh.h; ++y)
                for (int x = 0; x < sh.w; ++x)
                    if (on(sh, x, y)) std::memset(&pic[(static_cast<size_t>(cy - 8 + y) * w + cx - sh.w / 2 + x) * 4], 230, 3);
        };
        put(shapes[0], 0, 3);
        put(shapes[2], 13, 0), put(shapes[2], 13, 23);  // the scratchpad's brackets
        put(shapes[1], 14, 0);  // a message
        ScreenReader wr(loaded, WL);
        ReadResult m = wr.read(pic.data(), w, h, w * 4);
        CHECK(m.screen.at(0, 3).ch == U'A' && m.screen.at(13, 0).ch == U'B' && m.screen.at(13, 23).ch == U' ');
        put(shapes[0], 13, 5);  // typed: the scratchpad wins
        ScreenReader wr2(loaded, WL);
        m = wr2.read(pic.data(), w, h, w * 4);
        CHECK(m.screen.at(13, 0).ch == U'C' && m.screen.at(13, 5).ch == U'A' && m.screen.at(13, 23).ch == U'C');
    }
    CHECK(classifyColor(80, 80, 80) == Color::Grey && classifyColor(200, 200, 200) == Color::White && classifyColor(80, 160, 80) == Color::Green &&
          classifyColor(240, 120, 0) == Color::Amber && classifyColor(80, 200, 200) == Color::Cyan);
}

// The throttle's light file as shipped, and how stored bytes become colours.
// The frames the companion may send to a Winwing device: a whitelist. Boot mode, firmware update, calibration and parameters are refused.
static void testWinwingWhitelist() {
    auto frame = [](int dev, int fam, int len, int op) {
        std::array<uint8_t, 14> f{};
        f[0] = 0x02; f[1] = static_cast<uint8_t>(dev); f[2] = static_cast<uint8_t>(fam); f[5] = static_cast<uint8_t>(len); f[6] = static_cast<uint8_t>(op);
        return f;
    };
    using haptics::winwingFrameAllowed;
    CHECK(winwingFrameAllowed(frame(0x40, 0xb9, 4, 0x05).data()) && winwingFrameAllowed(frame(0x40, 0xb9, 8, 0x06).data()));
    CHECK(winwingFrameAllowed(frame(0x20, 0xbb, 3, 0x49).data()) && winwingFrameAllowed(frame(0x01, 0x00, 1, 0x01).data()));
    CHECK(winwingFrameAllowed(frame(0x01, 0x00, 1, 0x04).data()));  // restart, as SimAppPro sends it: the whole device, no data
    CHECK(!winwingFrameAllowed(frame(0x40, 0xb9, 1, 0x04).data()) && !winwingFrameAllowed(frame(0x01, 0x00, 2, 0x04).data()));
    CHECK(!winwingFrameAllowed(frame(0x01, 0x00, 1, 0x40).data()));  // ENTER_UPDATA_MODE: boot mode, one byte away from the restart
    for (int op : {0x02, 0x03, 0x07, 0x18, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x4a, 0x4b, 0x4c, 0x55, 0x56, 0x57, 0x00, 0xff})
        CHECK(!winwingFrameAllowed(frame(0x40, 0xb9, 1, op).data()) && !winwingFrameAllowed(frame(0x01, 0x00, 1, op).data()));
    // the light mode only (parameter 0x0A, values 0 to 3), read or written; other parameters, and saving one, are refused
    auto param = [&](int op, int len, int offset, int value) {
        auto f = frame(0x40, 0xb9, len, op);
        f[7] = static_cast<uint8_t>(offset);
        f[10] = static_cast<uint8_t>(value);
        return f;
    };
    CHECK(winwingFrameAllowed(param(0x55, 4, 0x0a, 0).data()) && winwingFrameAllowed(param(0x56, 8, 0x0a, 3).data()) && winwingFrameAllowed(param(0x56, 8, 0x0a, 1).data()));
    CHECK(!winwingFrameAllowed(param(0x56, 8, 0x0a, 4).data()) && !winwingFrameAllowed(param(0x56, 8, 0x0b, 3).data()) && !winwingFrameAllowed(param(0x55, 4, 0x13c & 0xff, 0).data()));
    CHECK(!winwingFrameAllowed(param(0x57, 4, 0x0a, 0).data()) && !winwingFrameAllowed(param(0x57, 1, 0, 0).data()));
    // the live colour report: functions 258 and 259 only, to the controller named
    auto live = [](uint32_t target, uint32_t function, std::vector<uint8_t> data) {
        std::array<uint8_t, 64> f{};
        f[0] = 0xf0; f[2] = 0xff; f[3] = static_cast<uint8_t>(17 + data.size());
        std::memcpy(f.data() + 4, &target, 4);
        std::memcpy(f.data() + 8, &function, 4);
        f[16] = 1;
        const uint32_t len = static_cast<uint32_t>(data.size());
        std::memcpy(f.data() + 17, &len, 4);
        std::memcpy(f.data() + 21, data.data(), data.size());
        return f;
    };
    using haptics::winwingLiveReportAllowed;
    CHECK(winwingLiveReportAllowed(live(0xB940, 258, {0x24, 0, 0, 0, 0, 0, 255, 0xe6}).data(), 0x40, 0xb9));  // as sent on the throttle
    CHECK(winwingLiveReportAllowed(live(0xB940, 259, {}).data(), 0x40, 0xb9));
    CHECK(!winwingLiveReportAllowed(live(0xB940, 289, {0x24, 0, 0, 0, 4, 0, 0}).data(), 0x40, 0xb9));
    CHECK(!winwingLiveReportAllowed(live(0xB940, 260, {1}).data(), 0x40, 0xb9) && !winwingLiveReportAllowed(live(0xB908, 258, {}).data(), 0x40, 0xb9));
    auto other = frame(0x40, 0xb9, 4, 0x05);
    other[0] = 0xf0;  // another report
    CHECK(!winwingFrameAllowed(other.data()));
}

static void testLights() {
    using namespace app;
    std::ifstream f(std::string(COMPANION_TEST_FIXTURES) + "/../../data/winctrl_ursa_minor_combat_throttle_lights.json");
    std::stringstream ss;
    ss << f.rdbuf();
    LightDevice d;
    std::string err;
    CHECK(parseLightDevice(ss.str(), d, err));
    CHECK(d.vendor == 0x4098 && d.product == 0xb970 && d.driver == "winwing" && d.device == 0x40 && d.family == 0xb9);
    CHECK(d.states.size() == 3 && d.states[0].offset == 0x210 && d.states[2].offset == 0x270 && d.leds.size() == 12);
    for (const auto& p : d.parts) CHECK(p.x >= 0 && p.y >= 0 && p.x + p.w <= 1.001f && p.y + p.h <= 1.001f && p.textLed <= 12 && p.barLed <= 12);
    // the user's Normal state as read from the throttle (0x240): white, orange x 9, green, white
    std::vector<uint8_t> bytes = {0xff, 0xff, 0xff, 0xb3, 0xd6, 0x7e, 0x2c, 0xcc};
    for (int i = 0; i < 8; ++i) bytes.insert(bytes.end(), {0xd6, 0x7e, 0x2c, 0xe6});
    bytes.insert(bytes.end(), {0x73, 0xff, 0x00, 0xe6, 0xff, 0xff, 0xff, 0x99});
    const auto c = decodeLightState(d, bytes);
    CHECK(c.size() == 12 && c[0].r == 0xff && c[0].level == 0xb3 && c[2].g == 0x7e && c[10].g == 0xff && c[11].level == 0x99);
    CHECK(decodeLightState(d, {1, 2, 3}).empty());
    CHECK(!parseLightDevice("{\"name\":\"x\"}", d, err) && !parseLightDevice("not json", d, err));
    // the throttle's key / axis / both inputs (SimAppPro: 1 key, 2 axis, 3 both), as read from the user's throttle
    CHECK(d.settings.size() == 3 && d.settings[0].offset == 0xEC && d.settings[1].byte == 1 && d.settings[2].device == 0x08);
    // colours may be saved; each LED's word: the state's offset plus 4 per LED (B1's bar in Normal = 0x264, checked on the throttle)
    CHECK(d.saveColors && d.states[2].name == "Game" && lightLedOffset(d, 1, 9) == 0x264 && lightLedOffset(d, 0, 9) == 0x234 && lightLedOffset(d, 2, 11) == 0x29C);
    // the live level: index 3 dims every LED of the base
    CHECK(d.levels.size() == 1 && d.levels[0].index == 3 && d.levels[0].device == 0x40 && d.levels[0].setting.empty());
    // the picture: the eight keys with their bars (B1 = LED 10 ... B8 = LED 3), the mode diamonds, upright labels
    int keys = 0, diamonds = 0, vertical = 0;
    for (const auto& p : d.parts) {
        if (p.shape == "key") CHECK(p.barLed == 10 - keys++ && p.textLed == 1);
        diamonds += p.shape == "diamond";
        vertical += p.vertical;
    }
    CHECK(keys == 8 && diamonds == 3 && vertical == 6 && d.aspect < 1.f);
    // colours saved only for a winwing device, inside the stored words
    const std::string farColors = R"({"name":"x","usb":"4098:1","driver":"winwing","winwing":{"device":"0x40","family":"0xb9"},"save_colors":true,"states":[{"name":"a","offset":"0xFF8"}],"leds":[{"id":1,"name":"a"},{"id":2,"name":"b"},{"id":3,"name":"c"}]})";
    LightDevice scratch;
    CHECK(!parseLightDevice(farColors, scratch, err));
    const std::string oddColors = R"({"name":"x","usb":"4098:1","driver":"winwing","save_colors":true,"states":[{"name":"a","offset":"0x212"}],"leds":[{"id":1,"name":"a"}]})";
    CHECK(!parseLightDevice(oddColors, scratch, err));
    // a colour save reads the whole stored area of the base before and after; the plug-in counter is left out of the check
    CHECK(d.checkEnd == 0x300 && d.counters.size() == 1 && d.counters[0] == 0xC0);
    CHECK(d.liveColors && d.normalState == 1);  // live colours, and the state the throttle shows normally: Normal
    // the B keys: button 1 lights B1's bar (LED 10) ... button 8 B8's (LED 3)
    CHECK(d.keys.size() == 8 && d.keys[0].name == "B1" && d.keys[0].button == 1 && d.keys[0].led == 10 && d.keys[7].button == 8 && d.keys[7].led == 3);
    // presets: the bound state last, colours from the palette
    for (const auto& pr : lightPresets()) {
        CHECK(!pr.states.empty() && pr.states.back().bound);
        for (const auto& s : pr.states) CHECK(lightSwatch(s.colour) != nullptr);
    }
    {  // a dynamic light: the first true state gives the colour; none: otherwise
        DynamicLights::Led led;
        led.states = {{"AVAIL", "AV", false, 0, 255, 40, 230}, {"ON", "ON", false, 0, 80, 255, 230}};
        const LightRgb saved{1, 2, 3, 4};
        CHECK(DynamicLights::colourFor(led, saved, {}).level == 0);  // off
        CHECK(DynamicLights::colourFor(led, saved, {{"ON", 1}}).b == 255);
        CHECK(DynamicLights::colourFor(led, saved, {{"ON", 1}, {"AV", 1}}).g == 255);  // AVAIL first
        led.otherwise = "saved";
        CHECK(DynamicLights::colourFor(led, saved, {{"ON", 0}}).r == 1);
        led.states = {{"OFF", "BAT", true, 255, 255, 255, 230}};  // white while the battery is off
        CHECK(DynamicLights::colourFor(led, saved, {{"BAT", 0}}).r == 255 && DynamicLights::colourFor(led, saved, {{"BAT", 1}}).r == 1);
    }
    {  // the stick's light: the first true condition, its pattern, the panel lights (never below Lowest), alerts at full
        LevelLights l;  // as the defaults: stall, overspeed fast flash; strobes strobe; landing steady; otherwise off; follow panel, lowest 10
        l.rules = {{true, "Stall warning", "(A:STALL WARNING, Bool)", "stall_airbus", 100}, {true, "Overspeed", "(A:OVERSPEED WARNING, Bool)", "warning_airbus", 100},
                   {true, "Strobes", "(A:LIGHT STROBE, Bool)", "strobe", 100}, {true, "Landing lights", "(A:LIGHT LANDING, Bool)", "steady", 100}};
        const std::string panel = DynamicLights::kPanelLights, on = DynamicLights::kPanelOn;
        CHECK(DynamicLights::levelFor(l, {}, 0.0) == 0);
        CHECK(DynamicLights::levelFor(l, {{"(A:LIGHT LANDING, Bool)", 1}}, 0.0) == 255);
        CHECK(DynamicLights::levelFor(l, {{"(A:LIGHT LANDING, Bool)", 1}, {on, 1}, {panel, 50}}, 0.0) == 128);
        CHECK(DynamicLights::levelFor(l, {{"(A:LIGHT LANDING, Bool)", 1}, {on, 1}, {panel, 0}}, 0.0) == 26);  // Lowest 10 %
        CHECK(DynamicLights::levelFor(l, {{"(A:LIGHT LANDING, Bool)", 1}, {on, 0}, {panel, 0}}, 0.0) == 255);  // panel lights off (day): as set
        CHECK(DynamicLights::levelFor(l, {{"(A:STALL WARNING, Bool)", 1}, {on, 1}, {panel, 0}}, 0.0) == 255);  // an alert ignores the panel lights
        CHECK(DynamicLights::levelFor(l, {{"(A:STALL WARNING, Bool)", 1}}, 0.5) == 0);               // ... between the two STALLs: dark
        // the Airbus rhythms, as measured: STALL at 0 and 0.62 s, the cricket from 1.37 s (8.3 Hz), every 2.75 s; the chime every 0.25 s
        CHECK(DynamicLights::patternAt("stall_airbus", 0.0) == 1.0 && DynamicLights::patternAt("stall_airbus", 0.62) == 1.0 && DynamicLights::patternAt("stall_airbus", 0.45) == 0.0);
        CHECK(DynamicLights::patternAt("stall_airbus", 1.40) == 1.0 && DynamicLights::patternAt("stall_airbus", 1.37 + 0.09) == 0.15 && DynamicLights::patternAt("stall_airbus", 2.5) == 0.0);
        CHECK(DynamicLights::patternAt("stall_airbus", 2.75) == 1.0);
        CHECK(DynamicLights::patternAt("warning_airbus", 0.0) == 1.0 && DynamicLights::patternAt("warning_airbus", 0.24) < 0.3 && DynamicLights::patternAt("warning_airbus", 0.26) > 0.9);
        std::string why;
        DynamicLights::levelFor(l, {{"(A:LIGHT STROBE, Bool)", 1}, {"(A:LIGHT LANDING, Bool)", 1}}, 0.0, &why);
        CHECK(why == "Strobes");  // the first true one
        CHECK(DynamicLights::patternAt("strobe", 0.03) == 1.0 && DynamicLights::patternAt("strobe", 0.1) == 0.0 && DynamicLights::patternAt("strobe", 0.19) == 1.0);
        CHECK(DynamicLights::patternAt("strobe_single", 0.03) == 1.0 && DynamicLights::patternAt("strobe_single", 0.19) == 0.0);  // one flash
        CHECK(DynamicLights::patternAt("strobe_single", 60.0 / 45 + 0.03, 45) == 1.0 && DynamicLights::patternAt("strobe_single", 1.0, 45) == 0.0);  // 45 a minute
        CHECK(DynamicLights::patternAt("strobe_single", 0.6 + 0.03, 300) == 1.0);  // above 100 a minute: held at 100 (a flash every 0.6 s)
        CHECK(DynamicLights::patternAt("breathing", 0.0) < 0.01 && DynamicLights::patternAt("breathing", 1.5) > 0.99);
    }
    const std::string shortCheck = R"({"name":"x","usb":"4098:1","driver":"winwing","save_colors":true,"save_check":{"end":"0x220"},"states":[{"name":"a","offset":"0x210"}],"leds":[{"id":1,"name":"a"},{"id":2,"name":"b"},{"id":3,"name":"c"},{"id":4,"name":"d"},{"id":5,"name":"e"}]})";
    CHECK(!parseLightDevice(shortCheck, scratch, err));  // does not reach the last LED
    const std::string counterInColors = R"({"name":"x","usb":"4098:1","driver":"winwing","save_colors":true,"save_check":{"end":"0x300","counters":["0x214"]},"states":[{"name":"a","offset":"0x210"}],"leds":[{"id":1,"name":"a"},{"id":2,"name":"b"}]})";
    CHECK(!parseLightDevice(counterInColors, scratch, err));

    // light profiles: written and read back the same; a broken file is refused whole
    LightProfile lp{"Night red", "4098:b970", {{{0x80, 0, 0, 0x40}, {0xff, 0x10, 0x00, 0xff}}, {{1, 2, 3, 4}, {5, 6, 7, 8}}}};
    std::vector<LightProfile> back;
    CHECK(parseLightProfiles(lightProfilesJson({lp}), back, err));
    CHECK(back.size() == 1 && back[0].name == "Night red" && back[0].device == "4098:b970" && back[0].states.size() == 2);
    CHECK(back[0].states[0][1].r == 0xff && back[0].states[0][1].g == 0x10 && back[0].states[0][0].level == 0x40 && back[0].states[1][1].b == 7);
    CHECK(!parseLightProfiles(R"({"profiles":[{"name":"x","device":"4098:b970","states":[[{"color":"red","level":3}]]}]})", back, err));
    CHECK(!parseLightProfiles(R"({"profiles":[{"name":"x","device":"4098:b970","states":[[{"color":"#ff0000","level":300}]]}]})", back, err));
    CHECK(back.size() == 1);  // left as it was
    CHECK(describeLightSetting(d.settings[0], 3) == "Both" && describeLightSetting(d.settings[2], 2) == "Axis" && describeLightSetting(d.settings[0], 9) == "?");

    // the stick: no stored colours, two stored settings and one live light (SimAppPro2's definition of the Fighter Stick R)
    std::ifstream g(std::string(COMPANION_TEST_FIXTURES) + "/../../data/winctrl_ursa_minor_fighter_stick_r_lights.json");
    std::stringstream gs;
    gs << g.rdbuf();
    LightDevice stick;
    CHECK(parseLightDevice(gs.str(), stick, err));
    CHECK(stick.product == 0xbc2a && stick.states.empty() && stick.settings.size() == 2 && stick.levels.size() == 1);
    CHECK(stick.settings[0].device == 0x20 && stick.settings[0].family == 0xbb && stick.settings[0].offset == 0xEC && stick.levels[0].index == 0);
    CHECK(describeLightSetting(stick.settings[0], 128) == "50%" && describeLightSetting(stick.settings[0], 255) == "100%");
    CHECK(describeLightSetting(stick.settings[1], 0) == "On" && describeLightSetting(stick.settings[1], 1) == "Off");  // inverted, as SimAppPro writes it
    // a setting outside the stored words, or of an unknown kind, is refused
    const std::string bad = R"({"name":"x","usb":"4098:1","driver":"winwing","settings":[{"name":"a","kind":"percent","device":"0x20","family":"0xbb","offset":"0x2000"}]})";
    CHECK(!parseLightDevice(bad, stick, err));
    const std::string odd = R"({"name":"x","usb":"4098:1","driver":"winwing","settings":[{"name":"a","kind":"write","device":"0x20","family":"0xbb","offset":"0xEC"}]})";
    CHECK(!parseLightDevice(odd, stick, err));
    // saving: the stick's two light settings may be saved; key / axis modes may not be marked so
    CHECK(parseLightDevice(gs.str(), stick, err) && stick.settings[0].save && stick.settings[1].save && !d.settings[0].save);
    const std::string mode = R"({"name":"x","usb":"4098:1","driver":"winwing","settings":[{"name":"a","kind":"key_axis","device":"0x40","family":"0xb9","offset":"0xEC","save":true}]})";
    CHECK(!parseLightDevice(mode, stick, err));
}

// B612 for the unit: the shipped font file and packet map make the series SimAppPro sends, with the glyphs in their places.
static void testCurves() {
    const desktop::McduConfig d;
    CHECK(desktop::curveAt(d.autoScreen, 0) == 35);
    CHECK(desktop::curveAt(d.autoScreen, 100) == 90);
    CHECK(desktop::curveAt(d.autoKeys, 200) == 0);
    CHECK(desktop::curveAt(d.autoKeys, -5) == 50);
    CHECK(desktop::curveAt({0, 30, 60, 90}, 50) == 45);  // halfway between the dim and lit points
    // the room light from the sensors: a dark room read 0 on one sensor and 0 or 14 on the other (2026-12-14): dark either way
    CHECK(desktop::roomLight(0, 0) == 0);
    CHECK(desktop::roomLight(0, 14) == 0);
    CHECK(desktop::roomLight(14, 14) == 0);
    CHECK(desktop::roomLight(20, 20) > 0 && desktop::roomLight(20, 20) < 20);
    CHECK(desktop::roomLight(60, 60) == 49);      // an evening room: as before
    CHECK(desktop::roomLight(2700, 2700) == 95);  // afternoon light: as before
    CHECK(desktop::roomLight(4095, 4095) == 100);
    for (int r = 0; r < 4095; r += 7) CHECK(desktop::roomLight(r, r) <= desktop::roomLight(r + 7, r + 7));  // never falls as the light grows

    // BRT / DIM: an offset that comes back to 0 after as many presses the other way, however long the key was held at an end
    using desktop::stepOffset;
    int o = 0;
    for (int i = 0; i < 20; ++i) o = stepOffset(33, o, false, 10, 5);
    CHECK(o == -30);
    for (int i = 0; i < 3; ++i) o = stepOffset(33, o, true, 10, 5);
    CHECK(o == 0);
    for (int i = 0; i < 20; ++i) o = stepOffset(85, o, true, 10, 5);
    CHECK(o == 20);
    CHECK(stepOffset(85, stepOffset(85, o, false, 10, 5), false, 10, 5) == 0);
    CHECK(stepOffset(100, 0, true, 10, 5) == 0);
    CHECK(stepOffset(5, 0, false, 10, 5) == 0);
    CHECK(stepOffset(35, -90, true, 10, 5) == -20);  // dimmed in a bright room, then a dark one: the first BRT already shows
    CHECK(stepOffset(90, 70, false, 10, 5) == 0);    // and the other way round
}

static void testFont() {
    using namespace mcdu;
    auto slurp = [](const std::string& rel) {
        std::ifstream f(std::string(COMPANION_TEST_FIXTURES) + "/../../data/mcdu_" + rel, std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        return ss.str();
    };
    const std::string font = slurp("b612-font-21x31.json"), map = slurp("WinWingFontPacketMap-3x31.json");
    FontUpload up;
    std::string err;
    CHECK(buildFontUpload(font, map, 0xcc, up, err));
    CHECK(up.name == "B612" && up.glyphWidth == 23 && up.glyphHeight == 31 && up.packets.size() == 604);
    bool sizes = true, prefix = true;
    for (const auto& p : up.packets) {
        sizes = sizes && (p.size() == 14 || p.size() == 64);
        prefix = prefix && (p[0] == 0xf0 || p[0] == 0x02 || p.size() == 14);
    }
    CHECK(sizes);
    // the large "A": its first lit row must be in the series where the map puts that glyph
    const auto fj = nlohmann::json::parse(font), mj = nlohmann::json::parse(map);
    std::vector<uint8_t> blob;
    for (const auto& p : up.packets) blob.insert(blob.end(), p.begin(), p.end());
    CHECK(blob.size() > static_cast<size_t>(mj.at("DisplayBrightnessOffset").get<int>()) && blob[mj.at("DisplayBrightnessOffset").get<size_t>()] == 0xcc);
    CHECK(blob[mj.at("XOffsetOffset").get<size_t>()] == 0x24 + 16 && blob[mj.at("YOffsetOffset").get<size_t>()] == 0x14);
    int lit = 0;
    for (const auto& g : fj.at("LargeGlyphs"))
        if (g.at("Character") == "A")
            for (const auto& row : g.at("BitArray")) {
                const std::string bits = row.get<std::string>();
                lit += static_cast<int>(std::count(bits.begin(), bits.end(), 'X') + std::count(bits.begin(), bits.end(), '1'));
            }
    CHECK(lit > 20);  // the bitmap is not empty
    CHECK(!buildFontUpload(font, "{\"GlyphHeight\": 29, \"GlyphWidth\": 23, \"Packets\": []}", 0, up, err));
    CHECK(!buildFontUpload("not json", map, 0, up, err));
}

static void testMarkup() {
    using namespace mcdu;
    auto cells = parseMarkup("{green}FL{small}350{end}{end}X", false);
    CHECK(cells.size() == 6);
    CHECK(cells[0].ch == U'F' && cells[0].color == Color::Green && !cells[0].small);
    CHECK(cells[2].ch == U'3' && cells[2].color == Color::Green && cells[2].small);
    CHECK(cells[5].ch == U'X' && cells[5].color == Color::White);
    CHECK(parseMarkup("{sp}{sp}A", false).size() == 3);
    CHECK(parseMarkup("{unknown}", false).size() == 9);  // not markup: shown as it is

    const char* update =
        R"({"left":{"title":"{cyan}INIT{end}","titleLeft":"","page":"{small}1/2{end}","scratchpad":"{amber}HELLO{end}",)"
        R"("arrows":[true,false,true,false],"annunciators":{"fail":true,"fmgc":false,"mcdu_menu":true,"fm1":false,"ind":false,"rdy":true,"blank":false,"fm2":false},)"
        R"("lines":[["{small}CO RTE{end}","FROM/TO",""],["{amber}__{end}","{cyan}ABCD/EFGH{end}",""]]}})";
    Screen s;
    LampState lamps{};
    CHECK(parseSimBridgeUpdate(update, s, lamps));
    CHECK(s.at(0, 10).ch == U'I' && s.at(0, 10).color == Color::Cyan);
    CHECK(s.at(0, 23).ch == U'2' && s.at(0, 23).small);
    CHECK(s.at(1, 0).ch == U'C' && s.at(1, 0).small);
    CHECK(s.at(1, 23).ch == U'O' && s.at(1, 23).small);      // labels default to the small font
    CHECK(s.at(2, 23).ch == U'H' && s.at(2, 23).color == Color::Cyan && !s.at(2, 23).small);
    CHECK(s.at(13, 0).ch == U'H' && s.at(13, 0).color == Color::Amber);
    CHECK(s.at(13, 23).ch == 0x2191);
    CHECK(lamps[0] && lamps[2] && lamps[3] && lamps[6] && !lamps[1]);
    CHECK(!parseSimBridgeUpdate("not json", s, lamps));
    CHECK(!parseSimBridgeUpdate("{\"right\":{}}", s, lamps));
}

// ---------------------------------------------------------------- antiMicroX import

static std::vector<input::DeviceSnapshot> throttle() {
    input::DeviceSnapshot d;
    d.key = "4098:b970:WINCTRL WINCTRL URSA MINOR Combat Throttle Metal.EX";
    d.name = "WINCTRL WINCTRL URSA MINOR Combat Throttle Metal.EX";
    d.vendor = 0x4098;
    d.product = 0xb970;
    for (int c = BTN_JOYSTICK; c < BTN_JOYSTICK + 16; ++c) d.buttonCodes.push_back(c);      // as the real device reports them
    for (int c = BTN_TRIGGER_HAPPY; c < BTN_TRIGGER_HAPPY + 64; ++c) d.buttonCodes.push_back(c);
    for (int a = 0; a < 8; ++a) d.axisCodes.push_back(a);
    d.axisValue.assign(8, 0.5f);
    d.buttonState.assign(d.buttonCodes.size(), false);
    return {d};
}

static const desktop::Binding* find(const desktop::ImportResult& r, input::InputKind kind, int code, int side) {
    for (const auto& b : r.bindings)
        if (b.input.kind == kind && b.input.code == code && b.side == side) return &b;
    return nullptr;
}

static void testImport() {
    using namespace desktop;
    std::ifstream in(std::string(COMPANION_TEST_FIXTURES) + "/desktop.joystick.amgp");
    std::stringstream text;
    text << in.rdbuf();
    CHECK(!text.str().empty());
    const ImportResult r = importAmgp(text.str(), throttle());
    CHECK(r.ok);
    CHECK(r.notes.empty());
    CHECK(r.bindings.size() == 9);

    // button 27 is the 11th of the second block of the device: left click
    const Binding* click = find(r, input::InputKind::Button, BTN_TRIGGER_HAPPY + 10, 0);
    CHECK(click && click->outputs.size() == 1 && click->outputs[0] == (Output{OutputKind::MouseButton, BTN_LEFT}));
    const Binding* up = find(r, input::InputKind::Button, BTN_TRIGGER_HAPPY + 60, 0);    // button 77
    CHECK(up && up->outputs[0] == (Output{OutputKind::Key, KEY_VOLUMEUP}));
    const Binding* down = find(r, input::InputKind::Button, BTN_TRIGGER_HAPPY + 58, 0);  // button 75
    CHECK(down && down->outputs[0] == (Output{OutputKind::Key, KEY_VOLUMEDOWN}));

    // axis 3: the wheel, with a dead zone of 1000
    const Binding* wheelDown = find(r, input::InputKind::Axis, 2, -1);
    CHECK(wheelDown && wheelDown->outputs[0] == (Output{OutputKind::Wheel, static_cast<int>(Direction::Down)}));
    CHECK(wheelDown && std::fabs(wheelDown->deadZone - 1000.0 / 32767.0) < 1e-9);
    const Binding* wheelUp = find(r, input::InputKind::Axis, 2, 1);
    CHECK(wheelUp && wheelUp->outputs[0] == (Output{OutputKind::Wheel, static_cast<int>(Direction::Up)}));

    // axes 8 and 7: the pointer, dead zone 1200
    const Binding* mouseUp = find(r, input::InputKind::Axis, 7, -1);
    CHECK(mouseUp && mouseUp->outputs[0] == (Output{OutputKind::MouseMove, static_cast<int>(Direction::Up)}));
    CHECK(mouseUp && std::fabs(mouseUp->deadZone - 1200.0 / 32767.0) < 1e-9 && mouseUp->mouseSpeed == 50);
    const Binding* mouseRight = find(r, input::InputKind::Axis, 6, 1);
    CHECK(mouseRight && mouseRight->outputs[0] == (Output{OutputKind::MouseMove, static_cast<int>(Direction::Right)}));

    CHECK(!importAmgp(text.str(), {}).ok);                  // the device has to be there
    CHECK(!importAmgp("<notaprofile/>", throttle()).ok);
    CHECK(!importAmgp("<joystick><sets", throttle()).ok);
    std::string deep;
    for (int i = 0; i < 5000; ++i) deep += "<a>";
    CHECK(!importAmgp(deep, throttle()).ok);                // a damaged file costs nothing

    const std::string turbo =
        "<joystick><uniqueID>0300d09f9840000070b90000110100001653647472</uniqueID><sets><set index=\"1\"><button index=\"1\"><turbo>true</turbo>"
        "<slots><slot><code>0x41</code><mode>keyboard</mode></slot><slot><code>5</code><mode>pause</mode></slot></slots></button></set></sets></joystick>";
    const ImportResult t = importAmgp(turbo, throttle());
    CHECK(t.ok && t.bindings.size() == 1 && t.bindings[0].outputs[0].code == KEY_A);
    CHECK(t.notes.size() == 2);  // what could not be taken over is said
    CHECK(qtKeyToLinux(0x01000072) == KEY_VOLUMEUP && qtKeyToLinux(0x01000030) == KEY_F1 && qtKeyToLinux(0x12345678) == 0);
}

// ---------------------------------------------------------------- desktop engine

namespace {
struct FakeSink final : desktop::OutputSink {
    bool opened = false;
    std::map<int, bool> keys;
    int presses = 0, x = 0, y = 0, wheelV = 0, wheelH = 0, wheelEvents = 0, largestStep = 0;
    bool open(std::string&) override { opened = true; return true; }
    void close() override { opened = false; }
    void key(int code, bool down) override { keys[code] = down; presses += down; }
    void move(int dx, int dy) override { x += dx; y += dy; }
    void wheel(int v, int h) override {
        wheelV += v;
        wheelH += h;
        ++wheelEvents;
        largestStep = std::max({largestStep, std::abs(v), std::abs(h)});
    }
    void flush() override {}
};

input::InputEvent axisEvent(const input::InputId& id, float v) {
    input::InputEvent e;
    e.id = id;
    e.axis = v;
    return e;
}
input::InputEvent buttonEvent(const input::InputId& id, bool down) {
    input::InputEvent e;
    e.id = id;
    e.pressed = down;
    return e;
}
}  // namespace

static void testEngine() {
    using namespace desktop;
    CHECK(std::fabs(enhancedPrecision(0.4) - 0.148) < 1e-9);
    CHECK(std::fabs(enhancedPrecision(0.75) - 0.498) < 1e-9);
    CHECK(std::fabs(enhancedPrecision(1.0) - 1.0) < 1e-9);

    FakeSink sink;
    DesktopEngine e(sink);
    const input::InputId btn{"dev", input::InputKind::Button, 300, 0}, ax{"dev", input::InputKind::Axis, 7, 0}, wh{"dev", input::InputKind::Axis, 2, 0};
    Binding click; click.input = btn; click.outputs = {{OutputKind::Key, KEY_VOLUMEUP}};
    Binding same; same.input = btn; same.outputs = {{OutputKind::Key, KEY_VOLUMEUP}};
    Binding mouse; mouse.input = ax; mouse.side = 1; mouse.deadZone = 0.1; mouse.outputs = {{OutputKind::MouseMove, static_cast<int>(Direction::Down)}};
    Binding wheel; wheel.input = wh; wheel.side = 1; wheel.deadZone = 0.1; wheel.outputs = {{OutputKind::Wheel, static_cast<int>(Direction::Up)}};
    e.setBindings({click, same, mouse, wheel});

    e.onInput(buttonEvent(btn, true));       // inactive: nothing happens
    CHECK(sink.presses == 0);
    CHECK(e.tick() == -1);
    CHECK(e.setActive(true) && sink.opened);
    CHECK(e.tick() == -1);                   // at rest it asks for no wake-up at all

    e.onInput(buttonEvent(btn, true));
    CHECK(sink.keys[KEY_VOLUMEUP] && sink.presses == 1);  // two bindings on one key press it once
    e.onInput(buttonEvent(btn, false));
    CHECK(!sink.keys[KEY_VOLUMEUP]);

    // inside the dead zone nothing moves
    e.onInput(axisEvent(ax, 0.52f));
    CHECK(e.tick() == -1);
    // full deflection: 50 * 20 = 1000 pixels a second
    e.onInput(axisEvent(ax, 1.0f));
    CHECK(e.tick() > 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    e.tick();
    CHECK(sink.y >= 30 && sink.y <= 80);
    CHECK(sink.x == 0);
    e.onInput(axisEvent(ax, 0.5f));
    const int stopped = sink.y;
    CHECK(e.tick() == -1);
    CHECK(sink.y == stopped);

    // an axis on the wheel starts from rest and stops with the axis
    e.onInput(axisEvent(wh, 1.0f));
    CHECK(sink.wheelV == 0);
    CHECK(e.tick() == 8);
    e.onInput(axisEvent(wh, 0.5f));
    CHECK(e.tick() == -1);

    // whatever is held is let go when the simulator takes over
    e.onInput(buttonEvent(btn, true));
    CHECK(sink.keys[KEY_VOLUMEUP]);
    e.setActive(false);
    CHECK(!sink.keys[KEY_VOLUMEUP] && !sink.opened);
    e.onInput(buttonEvent(btn, true));
    CHECK(!sink.keys[KEY_VOLUMEUP]);

    // an axis already pushed when the controls start counts at once
    FakeSink sink2;
    DesktopEngine e2(sink2);
    e2.setAxisProbe([](const std::string&, int) { return 1.0f; });
    e2.setBindings({wheel});
    e2.setActive(true);
    CHECK(sink2.wheelV == 0 && e2.tick() == 8);
}

static void testHighResolutionWheel() {
    using namespace desktop;
    WheelNotches notches;
    CHECK(notches.feed(40) == 0 && notches.feed(40) == 0 && notches.feed(40) == 1);  // three thirds of a notch
    CHECK(notches.feed(100) == 0 && notches.feed(-20) == 0 && notches.feed(-100) == -1);  // turning back starts the count again
    notches.reset();
    CHECK(notches.feed(250) == 2 && notches.feed(-1) == 0);

    const input::InputId ax{"dev", input::InputKind::Axis, 2, 0}, btn{"dev", input::InputKind::Button, 300, 0};
    Binding up;
    up.input = ax; up.side = 1; up.deadZone = 0; up.maxZone = 1.0; up.curve = MouseCurve::Linear; up.wheelSpeed = 10;
    up.outputs = {{OutputKind::Wheel, static_cast<int>(Direction::Up)}};
    auto scroll = [&](const Binding& binding, float position) {
        FakeSink sink;
        DesktopEngine e(sink);
        e.setBindings({binding});
        e.setActive(true);
        e.onInput(axisEvent(binding.input, position));
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(320);
        while (std::chrono::steady_clock::now() < end) {
            e.tick();
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
        return std::array<int, 4>{sink.wheelV, sink.wheelH, sink.wheelEvents, sink.largestStep};
    };
    // 10 notches a second at full travel: 1200 units a second, in many small steps
    const auto full = scroll(up, 1.0f);
    CHECK(full[0] > 200 && full[0] < 480);
    CHECK(full[2] >= 10 && full[3] < kWheelNotch);
    // the speed follows the axis
    const auto half = scroll(up, 0.75f);
    CHECK(half[0] > full[0] * 0.3 && half[0] < full[0] * 0.7);
    const auto slow = scroll(up, 0.55f);
    CHECK(slow[0] > 0 && slow[0] < half[0] * 0.5);
    // the other directions
    Binding down = up, right = up;
    down.outputs = {{OutputKind::Wheel, static_cast<int>(Direction::Down)}};
    right.outputs = {{OutputKind::Wheel, static_cast<int>(Direction::Right)}};
    CHECK(scroll(down, 1.0f)[0] < -200);
    const auto sideways = scroll(right, 1.0f);
    CHECK(sideways[1] > 200 && sideways[0] == 0);

    // a button still turns the wheel notch by notch
    Binding button;
    button.input = btn; button.wheelSpeed = 20;
    button.outputs = {{OutputKind::Wheel, static_cast<int>(Direction::Up)}};
    FakeSink sink;
    DesktopEngine e(sink);
    e.setBindings({button});
    e.setActive(true);
    e.onInput(buttonEvent(btn, true));
    CHECK(sink.wheelV == kWheelNotch);
    const int wait = e.tick();
    CHECK(wait > 8 && wait <= 51);
}

// ---------------------------------------------------------------- pages

namespace {
struct FakeActions final : mcdu::PageActions {
    std::vector<std::vector<int>> taps;
    std::vector<desktop::MediaCommand> commands;
    int slept = 0;
    void tapKeys(const std::vector<int>& keys) override { taps.push_back(keys); }
    void media(desktop::MediaCommand c) override { commands.push_back(c); }
    void sleepScreen() override { ++slept; }
    std::vector<std::string> typed;  // to the terminal
    int restarts = 0;
    void terminalInput(const std::string& bytes) override { typed.push_back(bytes); }
    void terminalRestart() override { ++restarts; }
    std::vector<std::string> queries, urls, dismissed;
    bool runnerWorks = true;
    bool runnerQuery(const std::string& text) override { queries.push_back(text); return runnerWorks; }
    bool openUrl(const std::string& url) override { urls.push_back(url); return true; }
    void dismissTask(const std::string& key) override { dismissed.push_back(key); }
    std::vector<std::string> discordKeys;
    void discord(const std::string& action) override { discordKeys.push_back(action); }
};
std::string rowText(const mcdu::Screen& s, int row) {
    std::string out;
    for (int c = 0; c < mcdu::kCols; ++c) out += s.at(row, c).ch < 0x80 ? static_cast<char>(s.at(row, c).ch) : '?';
    return out;
}
mcdu::SystemSample sampleSystem() {
    mcdu::SystemSample v;
    v.cpuPercent = 34; v.cpuTempC = 68; v.memUsedGb = 15.2; v.memAvailableGb = 15.8; v.memTotalGb = 31; v.uptimeSeconds = 7 * 3600 + 48 * 60;
    mcdu::GpuSample a, b;
    a.name = "RX 9070"; a.loadPercent = 32; a.tempC = 53; a.memUsedGb = 3.1; a.memTotalGb = 16;
    b.name = "GTX 1660 SUPER";  // no driver: no numbers
    v.gpus = {a, b};
    for (const char* n : {"SYSTEM", "HOME", "SSD DATA 0"}) {
        mcdu::DiskSample d;
        d.name = n; d.mount = std::string("/") + n; d.freeGb = 324; d.totalGb = 492; d.usedPercent = 31;
        v.disks.push_back(d);
    }
    return v;
}
}  // namespace

static void testAvionics() {
    using namespace mcdu;
    using A = AvionicsPages;
    CHECK(A::frequencyHz("11830", false) == 118300000);
    CHECK(A::frequencyHz("118.3", false) == 118300000);
    CHECK(A::frequencyHz("118.305", false) == 118305000);
    CHECK(A::frequencyHz("121.5", false) == 121500000);
    CHECK(!A::frequencyHz("108.00", false));  // a NAV frequency for a COM
    CHECK(A::frequencyHz("1135", true) == 113500000);
    CHECK(A::frequencyHz("110.55", true) == 110550000);
    CHECK(!A::frequencyHz("12A", false));
    CHECK(A::squawkBco16("7000") == 0x7000);
    CHECK(A::squawkBco16("1200") == 0x1200);
    CHECK(!A::squawkBco16("1280"));
    CHECK(!A::squawkBco16("700"));
    CHECK(std::fabs(*A::baroMillibars("2992") - 1013.2) < 0.1);
    CHECK(std::fabs(*A::baroMillibars("29.92") - 1013.2) < 0.1);
    CHECK(A::baroMillibars("1013") == 1013.0);
    CHECK(!A::baroMillibars("500"));

    std::map<std::string, double> sim = {{"(A:COM ACTIVE FREQUENCY:1, MHz)", 118.3}, {"(A:COM STANDBY FREQUENCY:1, MHz)", 121.5},
                                         {"(A:TRANSPONDER CODE:1, Bco16)", 0x1200}, {"(A:TRANSPONDER STATE:1, Number)", 4},
                                         {"(A:AUTOPILOT HEADING LOCK DIR, Degrees)", 270}, {"(A:AUTOPILOT HEADING LOCK, Bool)", 1}};
    const A::Read read = [&](const std::string& c) -> std::optional<double> {
        const auto it = sim.find(c);
        if (it == sim.end()) return std::nullopt;
        return it->second;
    };
    for (const auto& [code, v] : sim) CHECK(std::find(A::codes().begin(), A::codes().end(), code) != A::codes().end());
    A pages;
    Screen s;
    pages.render(s, read);
    CHECK(rowText(s, 0).find("MCDU MENU") != std::string::npos && rowText(s, 2).find("<AVIONICS") != std::string::npos);
    // RAD NAV: RADIO COMM, then RADIO NAV
    CHECK(pages.onKey(Key::Rad, read).empty());
    CHECK(pages.page() == AvionicsPage::Comm);
    pages.render(s, read);
    CHECK(rowText(s, 2).find("118.300") != std::string::npos && rowText(s, 4).find("121.500") != std::string::npos);
    CHECK(rowText(s, 2).find("---") != std::string::npos);  // COM2 not read yet
    // an empty scratchpad: the line key copies the field there
    pages.onKey(Key::L1, read);
    pages.render(s, read);
    CHECK(rowText(s, 13).find("118.300") != std::string::npos);
    for (int i = 0; i < 7; ++i) pages.onKey(Key::Clr, read);
    // type 122.80 into COM1 standby, then swap
    for (Key k : {Key::D1, Key::D2, Key::D2, Key::D8, Key::D0}) pages.onKey(k, read);
    auto out = pages.onKey(Key::L2, read);
    CHECK(out.size() == 1 && out[0] == "122800000 (>K:COM_STBY_RADIO_SET_HZ)");
    out = pages.onKey(Key::L3, read);
    CHECK(out.size() == 1 && out[0] == "(>K:COM_STBY_RADIO_SWAP)");
    for (Key k : {Key::D9, Key::D9}) pages.onKey(k, read);
    CHECK(pages.onKey(Key::L2, read).empty());  // 99: not a frequency, kept with a message
    pages.render(s, read);
    CHECK(rowText(s, 13).find("ENTRY OUT OF RANGE") != std::string::npos);
    pages.onKey(Key::Clr, read);  // CLR takes the message away first
    pages.render(s, read);
    CHECK(rowText(s, 13).find("99") != std::string::npos);
    pages.onKey(Key::Clr, read);
    pages.onKey(Key::Clr, read);
    pages.onKey(Key::RightArrow, read);
    CHECK(pages.page() == AvionicsPage::Nav);
    // ATC COMM: the transponder
    pages.onKey(Key::Atc, read);
    CHECK(pages.page() == AvionicsPage::Xpdr);
    pages.render(s, read);
    CHECK(rowText(s, 2).find("1200") != std::string::npos && rowText(s, 6).find("ALT") != std::string::npos && rowText(s, 2).find("STBY>") != std::string::npos);
    for (Key k : {Key::D7, Key::D0, Key::D0, Key::D0}) pages.onKey(k, read);
    out = pages.onKey(Key::L1, read);
    CHECK(out.size() == 1 && out[0] == "28672 (>K:XPNDR_SET)");
    out = pages.onKey(Key::R1, read);  // STBY
    CHECK(out.size() == 1 && out[0] == "1 (>A:TRANSPONDER STATE:1, Number)");
    for (Key k : {Key::D2, Key::D9, Key::D9, Key::D2}) pages.onKey(k, read);
    out = pages.onKey(Key::L4, read);
    CHECK(out.size() == 1 && out[0] == "16211 (>K:KOHLSMAN_SET)");
    // PERF: the FCU; a target with a value, the mode key, V/S below zero
    pages.onKey(Key::Perf, read);
    CHECK(pages.page() == AvionicsPage::Fcu);
    pages.render(s, read);
    CHECK(rowText(s, 2).find("270") != std::string::npos);
    CHECK(rowText(s, 11).find("HDG") != std::string::npos);  // the mode line
    for (Key k : {Key::D5, Key::D0, Key::D0, Key::PlusMinus}) pages.onKey(k, read);
    out = pages.onKey(Key::R2, read);
    CHECK(out.size() == 1 && out[0] == "500 neg (>K:AP_VS_VAR_SET_ENGLISH)");
    out = pages.onKey(Key::L3, read);
    CHECK(out.size() == 1 && out[0] == "(>K:AP_PANEL_HEADING_HOLD)");
    // MCDU MENU: AVIONICS goes back to the last page; the G1000 PFD and MFD
    pages.onKey(Key::Menu, read);
    pages.onKey(Key::L1, read);
    CHECK(pages.page() == AvionicsPage::Fcu);
    pages.onKey(Key::Menu, read);
    pages.onKey(Key::L2, read);
    CHECK(pages.page() == AvionicsPage::Pfd);
    out = pages.onKey(Key::L1, read);  // the functions by name
    CHECK(out.size() == 1 && out[0] == "(>H:AS1000_PFD_DIRECTTO)");
    pages.render(s, read);
    CHECK(rowText(s, 2).find("<DIRECT TO") == 0 && rowText(s, 13).find("SENT DIRECT TO") == 0);
    out = pages.onKey(Key::L4, read);
    CHECK(out.size() == 1 && out[0] == "(>H:AS1000_PFD_FMS_Upper_INC)");
    pages.onKey(Key::PlusMinus, read);  // +/- then the knob: one click back
    out = pages.onKey(Key::L4, read);
    CHECK(out.size() == 1 && out[0] == "(>H:AS1000_PFD_FMS_Upper_DEC)");
    out = pages.onKey(Key::L6, read);
    CHECK(out.size() == 1 && out[0] == "(>H:AS1000_PFD_FMS_Upper_PUSH)");
    CHECK(pages.onKey(Key::R6, read).empty() && pages.page() == AvionicsPage::PfdKeys);  // SOFTKEYS>
    out = pages.onKey(Key::R6, read);
    CHECK(out.size() == 1 && out[0] == "(>H:AS1000_PFD_SOFTKEYS_12)");
    pages.onKey(Key::RightArrow, read);  // PFD SOFTKEYS -> MFD -> MFD SOFTKEYS -> PFD
    CHECK(pages.page() == AvionicsPage::Mfd);
    pages.onKey(Key::RightArrow, read);
    out = pages.onKey(Key::L1, read);
    CHECK(pages.page() == AvionicsPage::MfdKeys && out.size() == 1 && out[0] == "(>H:AS1000_MFD_SOFTKEYS_1)");
    pages.onKey(Key::RightArrow, read);
    CHECK(pages.page() == AvionicsPage::Pfd);
    pages.onKey(Key::Atc, read);  // the other function keys still open their pages
    CHECK(pages.page() == AvionicsPage::Xpdr);
    pages.onKey(Key::Menu, read);
    pages.onKey(Key::L3, read);
    out = pages.onKey(Key::Ovfy, read);
    CHECK(out.size() == 1 && out[0] == "(>H:AS1000_MFD_ENT_Push)");
    out = pages.onKey(Key::UpArrow, read);
    CHECK(out.size() == 1 && out[0] == "(>H:AS1000_MFD_FMS_Lower_INC)");
    out = pages.onKey(Key::Perf, read);
    CHECK(out.size() == 1 && out[0] == "(>H:AS1000_MFD_PROC_Push)");
    pages.render(s, read);
    CHECK(rowText(s, 0).find("G1000 MFD") != std::string::npos);
    pages.onKey(Key::Menu, read);
    CHECK(pages.page() == AvionicsPage::Menu);
}

// The Airbus style: same function keys, a scratchpad, the slew keys, and the load colours of the settings.
static void testAirbusPages() {
    using namespace mcdu;
    FakeActions a;
    PageHost p(a);
    desktop::McduConfig cfg;
    cfg.pageStyle = "airbus";
    p.configure(cfg);
    p.setSystem(sampleSystem());
    std::tm now{};
    now.tm_hour = 9; now.tm_min = 5; now.tm_sec = 7; now.tm_mday = 18; now.tm_mon = 10; now.tm_year = 126; now.tm_wday = 3;
    Screen s;
    p.render(s, now);
    CHECK(rowText(s, 0).find("MCDU MENU") != std::string::npos && rowText(s, 2).find("<DESKTOP") == 0);
    CHECK(rowText(s, 13).find("SELECT DESIRED SYSTEM") == 0);

    p.onKey(Key::Data);
    p.render(s, now);
    CHECK(p.page() == PageId::DataIndex && rowText(s, 0).find("DATA INDEX") != std::string::npos);
    p.onKey(Key::L1);  // PC status
    p.render(s, now);
    CHECK(p.page() == PageId::System && rowText(s, 0).find("PC STATUS") != std::string::npos);
    CHECK(rowText(s, 2).find("34%") != std::string::npos && rowText(s, 12).find("<RETURN") == 0);
    CHECK(s.at(2, 2).color == Color::Green);  // 34 %: below the warning stage
    p.onKey(Key::RightArrow);
    CHECK(p.page() == PageId::Cpu);
    p.onKey(Key::RightArrow);
    p.render(s, now);
    CHECK(p.page() == PageId::Cpu && rowText(s, 0).find("CPU CORES") != std::string::npos);
    p.onKey(Key::LeftArrow);
    p.onKey(Key::LeftArrow);
    CHECK(p.page() == PageId::System);
    p.onKey(Key::LeftArrow);  // round to the last one
    CHECK(p.page() == PageId::Power);
    {  // POWER with two GPUs (fans) and many sensors: nothing may run into the REFRESH line (rows 11 and 12)
        SystemSample full = sampleSystem();
        full.gpus[0].fanRpm = 1200;
        full.gpus[1].fanPercent = 40;
        for (const char* n : {"nvme", "acpitz", "ram", "wifi", "board", "vrm", "chipset", "ssd"}) full.sensors.push_back({n, 45});
        p.setSystem(full);
        p.render(s, now);
        if (std::getenv("SHOW_POWER")) for (int r = 0; r < 14; ++r) std::printf("%2d|%s|\n", r, rowText(s, r).c_str());
        const size_t refresh = rowText(s, 11).find("REFRESH");
        CHECK(refresh != std::string::npos);
        for (size_t c = 0; c < refresh; ++c) CHECK(s.at(11, static_cast<int>(c)).ch == U' ');  // the sensors stop before the REFRESH label row
        CHECK(rowText(s, 4).find("RX 9070") == 0 && rowText(s, 6).find("GTX 1660") == 0);  // both GPU lines intact
        p.setSystem(sampleSystem());
    }

    // the load colours follow the settings
    cfg.loadColors.warn.above = 30;
    p.configure(cfg);
    p.onKey(Key::Data);
    p.onKey(Key::L1);
    p.render(s, now);
    CHECK(s.at(2, 2).color == Color::Amber);  // 34 % is above 30
    cfg.loadColors.on = false;
    p.configure(cfg);
    p.render(s, now);
    CHECK(s.at(2, 2).color == Color::Green);

    // the scratchpad and a field: the home airport on INIT
    p.onKey(Key::Init);
    p.render(s, now);
    CHECK(rowText(s, 0).find("INIT") != std::string::npos && s.at(10, 0).color == Color::Amber);  // boxes until set
    for (Key k : {Key::L, Key::F}) p.onKey(k);
    p.onKey(Key::L5);
    p.render(s, now);
    CHECK(rowText(s, 13).find("FORMAT ERROR") == 0);
    p.onKey(Key::Clr);  // the message goes first
    for (Key k : {Key::P, Key::G}) p.onKey(k);
    p.onKey(Key::L5);
    p.render(s, now);
    CHECK(rowText(s, 10).find("LFPG") == 0 && p.homeAirport() == "LFPG" && p.takeWeatherRequest());
    p.onKey(Key::L5);  // empty scratchpad: the field is copied into it
    p.render(s, now);
    CHECK(rowText(s, 13).find("LFPG") == 0);

    // F-PLN: each shortcut with its keys above it
    p.onKey(Key::Fpln);
    p.render(s, now);
    CHECK(rowText(s, 0).find("KEYS") != std::string::npos && rowText(s, 2).find("<VOL UP") == 0 && rowText(s, 1).find("VOL+") != std::string::npos);
    CHECK(rowText(s, 9).find("CTRL+C") != std::string::npos);
    a.taps.clear();
    p.onKey(Key::R5);
    CHECK(a.taps.size() == 1 && a.taps[0] == std::vector<int>({KEY_LEFTCTRL, KEY_C}));

    // DIR TO: the scratchpad runs, OVFY too
    p.onKey(Key::Dir);
    p.onKey(Key::Clr);
    for (int i = 0; i < 4; ++i) p.onKey(Key::Clr);
    for (Key k : {Key::K, Key::A, Key::T, Key::E}) p.onKey(k);
    p.onKey(Key::Ovfy);
    CHECK(!a.queries.empty() && a.queries.back() == "KATE");

    // PERF: one page per player (← →), ↑ ↓ on the player's program or the PC (R1), MUTE on the same
    {
        using C = desktop::MediaCommand;
        p.onKey(Key::Perf);
        desktop::MediaInfo m;
        m.present = true; m.playing = true; m.players = 3; m.page = 1; m.player = "Firefox"; m.title = "Plane snaps";
        m.appVolume = 68; m.pcVolume = 45;
        p.setMedia(m);
        p.render(s, now);
        CHECK(rowText(s, 0).find("1/3") == 18 && rowText(s, 1).find("VOLUME 68%") == 14 && rowText(s, 2).find("FIREFOX") == 0 && rowText(s, 2).find("APP/ALL") == 17);
        CHECK(s.at(2, 17).color == Color::Green && s.at(2, 21).small);  // APP chosen
        a.taps.clear();
        p.onKey(Key::UpArrow);
        CHECK(a.commands.back() == C::AppVolumeUp && a.taps.empty());
        p.onKey(Key::RightArrow);
        CHECK(a.commands.back() == C::NextPlayer);
        p.onKey(Key::LeftArrow);
        CHECK(a.commands.back() == C::PrevPlayer);
        p.onKey(Key::R5);
        CHECK(a.commands.back() == C::Mute);
        p.onKey(Key::R1);  // ALL
        CHECK(p.takePrefsChanged());
        desktop::McduConfig saved;
        p.exportPrefs(saved);
        CHECK(saved.mediaVolumeAll);
        p.render(s, now);
        CHECK(rowText(s, 1).find("VOLUME 45%") == 14 && s.at(2, 21).color == Color::Green && !s.at(2, 21).small);
        p.onKey(Key::DownArrow);
        CHECK(a.commands.back() == C::PcVolumeDown);
        p.onKey(Key::R5);
        CHECK(a.commands.back() == C::PcMute);
        m.pcMuted = true; m.players = 1;
        p.setMedia(m);
        p.render(s, now);
        CHECK(rowText(s, 10).find("UNMUTE>") != std::string::npos && rowText(s, 0).find("1/1") == std::string::npos);  // one player: no page number
        p.onKey(Key::R1);  // back to APP
    }

    // back to the classic pages
    cfg.pageStyle = "classic";
    p.configure(cfg);
    p.onKey(Key::Data);
    CHECK(p.page() == PageId::System);
}

// the Vision Jet's G3000: MCDU MENU offers the touch controllers, whose softkeys and knobs are the aircraft's input events
// STD on a G1000 that does not raise the sim's STD flag (the C400): the page remembers it set STD, and one knob click leaves it
// F-PLN: the leg the GPS flies, and on a G1000 with a control pad (the Corvalis) the MCDU's keys type into it
static void testFpln() {
    using namespace mcdu;
    AvionicsPages p;
    const AvionicsPages::Read read = [](const std::string& code) -> std::optional<double> {
        if (code.find("GPS IS ACTIVE FLIGHT PLAN") != std::string::npos) return 1.0;
        if (code.find("WP COUNT") != std::string::npos) return 9.0;
        if (code.find("WP INDEX") != std::string::npos) return 4.0;
        if (code.find("GPS WP DISTANCE") != std::string::npos) return 12.3;
        if (code.find("GPS WP BEARING") != std::string::npos) return 87.0;
        return std::nullopt;
    };
    p.onKey(Key::Fpln, read);
    CHECK(p.page() == AvionicsPage::Fpln);
    p.setWaypoints("KSEA", "SUMMA");
    Screen s;
    p.render(s, read);
    CHECK(rowText(s, 2).find("KSEA") == 0 && rowText(s, 4).find("SUMMA") == 0 && rowText(s, 4).find("087?/12.3NM") != std::string::npos);
    CHECK(rowText(s, 0).find("4/9") != std::string::npos && rowText(s, 12).find("ON") == std::string::npos);  // no control pad
    auto out = p.onKey(Key::L5, read);
    CHECK(out.size() == 1 && out[0] == "(>H:AS1000_MFD_FPL_Push)");
    CHECK(p.onKey(Key::K, read).empty());  // without a pad the letters stay on the MCDU
    p.setControlPad(true);
    p.onKey(Key::L6, read);  // KEYS TO G1000 on
    CHECK(p.keysToG1000());
    out = p.onKey(Key::K, read);
    CHECK(out.size() == 1 && out[0] == "1 (>B:INSTRUMENT_AS1000_CONTROLPAD_K_Set)");
    out = p.onKey(Key::Ovfy, read);
    CHECK(out.size() == 1 && out[0] == "1 (>B:INSTRUMENT_AS1000_CONTROLPAD_PUSH_ENTER_Set)");
    out = p.onKey(Key::UpArrow, read);
    CHECK(out.size() == 1 && out[0] == "(>H:AS1000_MFD_FMS_Lower_INC)");
    p.onKey(Key::Prog, read);  // the function keys still open their pages
    CHECK(p.page() == AvionicsPage::Prog);
}

static void testFuelUnits() {
    using namespace mcdu;
    AvionicsPages p;
    const AvionicsPages::Read read = [](const std::string& code) -> std::optional<double> {
        if (code.find("FUEL TOTAL QUANTITY") != std::string::npos) return 50.0;  // gallons
        if (code.find("FUEL WEIGHT PER GALLON") != std::string::npos) return 6.0;  // avgas, pounds
        if (code.find("FUEL FLOW GPH") != std::string::npos) return 10.0;
        return std::nullopt;
    };
    p.onKey(Key::Fuel, read);
    Screen s;
    p.render(s, read);
    CHECK(rowText(s, 4).find("50.0GAL") == 0 && rowText(s, 4).find("10.0GPH") != std::string::npos);
    p.setFuelUnit("l");
    p.render(s, read);
    CHECK(rowText(s, 4).find("189L") == 0 && rowText(s, 4).find("37.9L/H") != std::string::npos);
    p.setFuelUnit("kg");
    p.render(s, read);
    CHECK(rowText(s, 4).find("136KG") == 0 && rowText(s, 4).find("27KG/H") != std::string::npos);  // 50 gal x 6 lb x 0.4536
    p.setFuelUnit("gal_kg");
    p.render(s, read);
    CHECK(rowText(s, 4).find("50.0GAL") == 0 && rowText(s, 3).find("FOB 136KG") != std::string::npos);
}

static void testBaroStd() {
    using namespace mcdu;
    AvionicsPages p;
    double mb = 1009.0;
    const AvionicsPages::Read read = [&mb](const std::string& code) -> std::optional<double> {
        if (code.find("KOHLSMAN SETTING STD") != std::string::npos) return 0.0;  // never raised
        if (code.find("KOHLSMAN SETTING MB") != std::string::npos) return mb;
        if (code.find("KOHLSMAN SETTING HG") != std::string::npos) return mb / 33.8639;
        return std::nullopt;
    };
    Screen s;
    p.onKey(Key::Atc, read);
    p.render(s, read);
    CHECK(rowText(s, 8).find("STD>") != std::string::npos);
    auto out = p.onKey(Key::R4, read);
    CHECK(out.size() == 1 && out[0] == "(>K:BAROMETRIC_STD_PRESSURE)");
    mb = 1013.19;  // the G1000 went to STD
    p.render(s, read);
    CHECK(rowText(s, 8).find("STD") == 0 && rowText(s, 8).find("QNH>") != std::string::npos);
    for (Key k : {Key::D1, Key::D0, Key::D1, Key::D0}) p.onKey(k, read);
    CHECK(p.onKey(Key::L4, read).empty());  // a typed value in STD: QNH> first
    p.render(s, read);
    CHECK(rowText(s, 13).find("NOT ALLOWED") == 0);
    for (int i = 0; i < 4; ++i) p.onKey(Key::Clr, read);
    out = p.onKey(Key::R4, read);
    CHECK(out.size() == 1 && out[0] == "(>H:AS1000_PFD_BARO_INC)");  // one click: leaves STD, back to the local setting
}

static void testGtc() {
    using namespace mcdu;
    AvionicsPages p;
    p.setG3000(true);
    const AvionicsPages::Read read = [](const std::string&) -> std::optional<double> { return std::nullopt; };
    Screen s;
    p.render(s, read);
    CHECK(rowText(s, 4).find("<GTC") == 0 && rowText(s, 6).find("G1000") == std::string::npos);
    p.onKey(Key::L2, read);
    CHECK(p.page() == AvionicsPage::Gtc);
    auto out = p.onKey(Key::L1, read);
    CHECK(out.size() == 1 && out[0] == "1 (>B:AS3000_TSC_1_SOFTKEY_1_Set)");
    p.onKey(Key::RightArrow, read);  // GTC 2
    CHECK(p.gtc() == 2);
    out = p.onKey(Key::R1, read);
    CHECK(out.size() == 1 && out[0] == "1 (>B:AS3000_TSC_2_FREQUENCY_KNOB_MHZ_Set)");
    p.onKey(Key::PlusMinus, read);  // then one click back
    out = p.onKey(Key::R1, read);
    CHECK(out.size() == 1 && out[0] == "1 neg (>B:AS3000_TSC_2_FREQUENCY_KNOB_MHZ_Set)");
    p.onKey(Key::LeftArrow, read);
    p.onKey(Key::LeftArrow, read);  // round to GTC 3
    CHECK(p.gtc() == 3);
    p.render(s, read);
    CHECK(rowText(s, 0).find("GTC 3") != std::string::npos && rowText(s, 13).find("SENT INNER") == std::string::npos);
    CHECK(p.onKey(Key::A, read).empty());  // no scratchpad here
    p.onKey(Key::Rad, read);  // the function keys still open their pages
    CHECK(p.page() == AvionicsPage::Comm);
}

// The key that gives the unit to the desktop pages in flight
static void testSwitchKey() {
    using namespace mcdu;
    using A = SwitchKey::Action;
    const auto t0 = SwitchKey::Clock::now();
    SwitchKey k;
    k.configure(Key::Blank1, true);
    CHECK(k.is(Key::Blank1) && !k.is(Key::Menu));
    CHECK(k.down(t0) == A::None && k.due() && k.tick(t0 + std::chrono::milliseconds(500)) == A::None);
    CHECK(k.tick(t0 + SwitchKey::kHold) == A::Toggle && !k.due());       // held: switches once, while still down
    CHECK(k.tick(t0 + std::chrono::seconds(5)) == A::None && k.up() == A::None);  // and letting go does nothing more
    CHECK(k.down(t0) == A::None && k.up() == A::Press);                    // let go early: an ordinary press
    k.configure(Key::Blank2, false);                                       // a short press
    CHECK(k.down(t0) == A::Toggle && k.up() == A::None);
    k.configure(Key::Menu, false);                                         // MCDU MENU is always held
    CHECK(k.down(t0) == A::None && k.up() == A::Press);
    k.configure(Key::L1, false);                                           // any key with a job too
    CHECK(k.down(t0) == A::None && k.up() == A::Press);
    k.configure(std::nullopt, true);
    CHECK(!k.is(Key::Blank1) && !k.is(Key::Menu));
    CHECK(keyNumberName(18) == "Key 18" && keyNumberName(25) == "Key 25 (MCDU MENU)" && keyNumberName(1) == "Key 1 (L1)" && keyNumberName(0) == "None");
    CHECK(keyFromNumber(28) == Key::Blank2 && !keyFromNumber(kKeyCount + 1) && keyIsFree(Key::Blank1) && !keyIsFree(Key::Brt) && !keyIsFree(Key::A));
}

// The ES-30: two vertical touch controllers, three knobs each, and its batteries on FUEL PRED
static void testGtcVertical() {
    using namespace mcdu;
    AvionicsPages p;
    p.setG3000(false, true);
    p.setElectric(true);
    const AvionicsPages::Read read = [](const std::string& code) -> std::optional<double> {
        if (code.find("ESTIMATED CAPACITY PCT:3") != std::string::npos) return 99.5;
        if (code.find("BATTERY VOLTAGE:1") != std::string::npos) return 28.04;
        return std::nullopt;
    };
    p.onKey(Key::L2, read);
    CHECK(p.page() == AvionicsPage::Gtc);
    Screen s;
    p.render(s, read);
    CHECK(rowText(s, 0).find("LEFT GTC") != std::string::npos);
    auto out = p.onKey(Key::R1, read);  // checked: COM1 standby +1 MHz
    CHECK(out.size() == 1 && out[0] == "1 (>B:INSTRUMENT_G5000_CONTROL_3_G5000_SECONDARY_SCREEN_LEFT_Set)");
    p.onKey(Key::PlusMinus, read);
    out = p.onKey(Key::R2, read);
    CHECK(out.size() == 1 && out[0] == "1 neg (>B:INSTRUMENT_G5000_CONTROL_3_INNER_G5000_SECONDARY_SCREEN_LEFT_Set)");
    p.onKey(Key::RightArrow, read);
    CHECK(p.gtc() == 2);
    out = p.onKey(Key::R3, read);  // the name as the sim lists it, cut at 63 characters
    CHECK(out.size() == 1 && out[0] == "1 (>B:INSTRUMENT_G5000_CONTROL_3_INNER_PUSH_G5000_SECONDARY_SCREEN_RI_Set)");
    out = p.onKey(Key::L4, read);
    CHECK(out.size() == 1 && out[0] == "1 (>B:INSTRUMENT_G5000_CONTROL_2_PUSH_G5000_SECONDARY_SCREEN_RIGHT_Set)");
    p.onKey(Key::RightArrow, read);  // two controllers: back to the left one
    CHECK(p.gtc() == 1);
    p.onKey(Key::Fuel, read);
    p.render(s, read);
    CHECK(rowText(s, 9).find("HV BATT") != std::string::npos && rowText(s, 10).find("100%") == 0 && rowText(s, 10).find("28.0V") != std::string::npos);
}

static void testAvionicsTemperatures() {
    using namespace mcdu;
    AvionicsPages p;
    const AvionicsPages::Read read = [](const std::string& code) -> std::optional<double> {
        if (code.find("OIL TEMPERATURE") != std::string::npos) return 212.0;  // read in °F
        if (code.find("ENGINE TYPE") != std::string::npos) return 0.0;      // piston
        return std::nullopt;
    };
    p.onKey(Key::Data, read);  // ENGINE
    Screen s;
    p.render(s, read);
    CHECK(rowText(s, 4).find("212?F") == 0);  // as the aircraft: engine in °F
    p.setTemperatures("c");
    p.render(s, read);
    CHECK(rowText(s, 4).find("100?C") == 0);
    p.setTemperatures("both");
    p.render(s, read);
    CHECK(rowText(s, 4).find("100?C") == 0 && rowText(s, 3).find("OIL T 212?F") != std::string::npos);
}

static void testPages() {
    using namespace mcdu;
    FakeActions a;
    PageHost p(a);
    std::tm now{};
    now.tm_hour = 9; now.tm_min = 5; now.tm_sec = 7; now.tm_mday = 18; now.tm_mon = 10; now.tm_year = 126; now.tm_wday = 3;
    Screen s;
    p.render(s, now);
    CHECK(rowText(s, 0).find("MCDU MENU") != std::string::npos);
    CHECK(p.refreshMs() == 0);  // a page that does not change costs nothing
    for (size_t i : {0u, 1u, 2u, 3u, 4u, 6u, 7u, 8u, 10u}) CHECK(!p.sideLabels()[i].empty());  // the side keys do something here
    CHECK(p.sideLabels()[9].empty());  // R4: free (mute is on the media page)

    p.onKey(Key::L1);
    CHECK(p.page() == PageId::Clock && p.refreshMs() == 1000);
    p.render(s, now);
    CHECK(rowText(s, 2).find("09:05:07") != std::string::npos);
    CHECK(rowText(s, 4).find("WED 18 NOV 2026") != std::string::npos);
    p.onKey(Key::R1);  // 12 hours
    p.render(s, now);
    CHECK(rowText(s, 2).find("09:05:07 AM") != std::string::npos);
    CHECK(p.takePrefsChanged());
    p.onKey(Key::L4);
    p.render(s, now);
    CHECK(rowText(s, 8).find("<STOP") == 0);
    p.onKey(Key::R4);
    p.render(s, now);
    CHECK(rowText(s, 8).find("<START") == 0);

    p.onKey(Key::Perf);
    CHECK(p.page() == PageId::Media);
    p.onKey(Key::L2);
    CHECK(a.commands.size() == 1 && a.commands[0] == desktop::MediaCommand::PlayPause);
    p.onKey(Key::R1);
    CHECK(a.taps.back() == std::vector<int>{KEY_VOLUMEUP});
    {
        desktop::MediaInfo list;  // shuffle shows only for a player that has it
        list.present = true; list.canNext = list.hasShuffle = true;
        p.setMedia(list);
    }
    p.onKey(Key::R4);
    CHECK(a.commands.back() == desktop::MediaCommand::Shuffle);
    p.onKey(Key::L4);
    CHECK(a.commands.back() == desktop::MediaCommand::NextPlayer);
    desktop::MediaInfo m;
    m.present = true; m.playing = true; m.player = "spotify"; m.title = "Déjà vu à Noël"; m.artist = "Someone";
    p.setMedia(m);
    p.render(s, now);
    CHECK(rowText(s, 3).find(" DEJA VU A NOEL") == 0);  // accents as plain capitals
    m.title = "A very long track title that does not fit";
    p.setMedia(m);
    p.render(s, now);
    CHECK(rowText(s, 3).find(" A VERY LONG TRACK TITL") == 0);  // a long title starts at its start, then scrolls
    CHECK(p.refreshMs() == mcdu::pages::kTickerMs);
    // the ticker: rests at the start, moves one character a tick, three spaces, then its start again
    {
        using mcdu::pages::ticker;
        using mcdu::pages::kTickerRest;
        CHECK(ticker("ABC", 5, 99) == "ABC");
        CHECK(ticker("ABCDEFGH", 5, 0) == "ABCDE" && ticker("ABCDEFGH", 5, kTickerRest - 1) == "ABCDE");
        CHECK(ticker("ABCDEFGH", 5, kTickerRest + 1) == "BCDEF");
        CHECK(ticker("ABCDEFGH", 5, kTickerRest + 7) == "H   A");
        CHECK(ticker("ABCDEFGH", 5, kTickerRest + 11) == "ABCDE");  // a whole turn: 8 letters and 3 spaces
        CHECK(ticker("ABCDEFGH", 5, -3) == "ABCDE");
    }
    CHECK(rowText(s, 4).find("<PAUSE") == 0);
    CHECK(rowText(s, 2).find("<PREV") == std::string::npos && rowText(s, 8).find("SHUFFLE") == std::string::npos);  // a player that cannot skip
    m.canPrevious = m.canNext = m.hasShuffle = m.hasRepeat = true;  // a playlist
    p.setMedia(m);
    p.render(s, now);
    CHECK(rowText(s, 2).find("<PREV") == 0 && rowText(s, 8).find("SHUFFLE OFF>") != std::string::npos);
    // Mute: the player's program only (the sound server), not the PC's mute key
    const size_t tapsBefore = a.taps.size();
    p.onKey(Key::R3);
    CHECK(a.commands.back() == desktop::MediaCommand::Mute && a.taps.size() == tapsBefore);
    m.muted = true;
    m.appVolume = 60;  // the player makes sound: its own mute state shows
    p.setMedia(m);
    p.render(s, now);
    CHECK(rowText(s, 6).find("UNMUTE>") != std::string::npos);
    m.appVolume = -1;  // no sound from the player: MUTE falls back to the PC, and so does the label
    p.setMedia(m);
    p.render(s, now);
    CHECK(rowText(s, 6).find("MUTE>") != std::string::npos && rowText(s, 6).find("UNMUTE>") == std::string::npos);

    p.onKey(Key::Fpln);
    CHECK(p.page() == PageId::Keys);
    p.onKey(Key::R1);  // the seventh slot
    CHECK(a.taps.back() == (std::vector<int>{KEY_LEFTALT, KEY_TAB}));
    p.render(s, now);
    CHECK(rowText(s, 2).find("<VOL UP") == 0);

    p.onKey(Key::Rad);
    CHECK(p.page() == PageId::Type);
    p.onKey(Key::A);
    CHECK(a.taps.back() == std::vector<int>{KEY_A});
    p.onKey(Key::D5);
    p.onKey(Key::Clr);
    CHECK(a.taps.back() == std::vector<int>{KEY_BACKSPACE});
    p.render(s, now);
    CHECK(rowText(s, 13).find("A ") == 0);
    p.onKey(Key::L1);  // shift
    p.onKey(Key::B);
    CHECK(a.taps.back() == (std::vector<int>{KEY_LEFTSHIFT, KEY_B}));
    p.onKey(Key::L1);
    p.onKey(Key::R1);
    CHECK(a.taps.back() == (std::vector<int>{KEY_LEFTCTRL, KEY_C}));

    desktop::McduConfig cfg;
    cfg.keyboardLayout = "azerty";
    p.configure(cfg);
    p.onKey(Key::A);
    CHECK(a.taps.back() == std::vector<int>{KEY_Q});
    p.onKey(Key::D5);
    CHECK(a.taps.back() == (std::vector<int>{KEY_LEFTSHIFT, KEY_5}));
    CHECK(defaultShortcuts().size() == static_cast<size_t>(desktop::kShortcutSlots));

    p.onKey(Key::Menu);
    p.onKey(Key::R5);
    CHECK(a.slept == 1);
}

static void testSystemPage() {
    using namespace mcdu;
    FakeActions a;
    PageHost p(a);
    std::tm now{};
    Screen s;
    desktop::McduConfig cfg;
    p.configure(cfg);
    p.setSystem(sampleSystem());
    p.onKey(Key::Data);
    CHECK(p.wantsSystem() && p.refreshMs() == 2000);

    // both GPUs on the page; a card without a driver shows no numbers instead of made-up ones
    p.render(s, now);
    CHECK(rowText(s, 5).find("RX 9070") == 0);
    CHECK(rowText(s, 6).find("<32 %") == 0);
    CHECK(rowText(s, 7).find("GTX 1660 SUPER") == 0);
    CHECK(rowText(s, 8).find("<--") == 0);
    CHECK(rowText(s, 0).find("7H48") != std::string::npos);

    // the disk changes with the side key next to it, and is remembered
    CHECK(rowText(s, 9).find("DISK 1/3 SYSTEM") == 0);
    p.onKey(Key::L5);
    p.render(s, now);
    CHECK(rowText(s, 9).find("DISK 2/3 HOME") == 0);
    CHECK(p.takePrefsChanged());
    desktop::McduConfig saved;
    p.exportPrefs(saved);
    CHECK(saved.diskMount == "/HOME");
    p.onKey(Key::R6);
    CHECK(p.refreshMs() == 5000);

    // bars
    cfg.systemLook = "bars"; cfg.diskMount = "/HOME";
    p.configure(cfg);
    p.render(s, now);
    CHECK(rowText(s, 2).find("<||||........") == 0);

    // one GPU at a time, changed with the key
    cfg.gpuView = "switch";
    p.configure(cfg);
    p.render(s, now);
    CHECK(rowText(s, 5).find("GPU 1/2 RX 9070") == 0);
    p.onKey(Key::L3);
    p.render(s, now);
    CHECK(rowText(s, 5).find("GPU 2/2 GTX 1660 SUPER") == 0);

    // the GPUs on their own page
    cfg.gpuView = "page"; cfg.gpuIndex = 0;
    p.configure(cfg);
    p.onKey(Key::L3);
    CHECK(p.page() == PageId::Gpus);
    p.render(s, now);
    CHECK(rowText(s, 2).find("<32 %") == 0);
    CHECK(rowText(s, 3).find(" VRAM 3.1/16 GB") == 0);
    p.onKey(Key::L6);
    CHECK(p.page() == PageId::System);

    // the disk picked from a list goes back to the page
    cfg.diskView = "pick";
    p.configure(cfg);
    p.onKey(Key::L5);
    CHECK(p.page() == PageId::Disks);
    p.onKey(Key::L3);
    CHECK(p.page() == PageId::System);
    p.render(s, now);
    CHECK(rowText(s, 9).find("DISK SSD DATA 0") == 0);

    // all disks on a page of their own
    cfg.diskView = "page";
    p.configure(cfg);
    p.render(s, now);
    CHECK(rowText(s, 10).find("<3 MOUNTED") == 0);
}

static void testMetar() {
    using namespace mcdu;
    MetarReport m = parseMetar("METAR LFPG 182330Z 18013KT 9999 SCT013TCU BKN013 BKN020 11/10 Q0990 NOSIG\n");
    CHECK(m.station == "LFPG" && m.time == "2330Z" && m.wind == "180/13KT" && m.visibility == "10 KM+");
    CHECK(m.temperature == "11" && m.dewpoint == "10" && m.pressure == "990 HPA");
    CHECK(m.raw == "METAR LFPG 182330Z 18013KT 9999 SCT013TCU BKN013 BKN020 11/10 Q0990 NOSIG");
    m = parseMetar("KJFK 182351Z 31008G16KT 10SM FEW250 M02/M10 A3012 RMK AO2 SLP199");
    CHECK(m.wind == "310/08G16KT" && m.visibility == "10SM" && m.temperature == "-2" && m.dewpoint == "-10" && m.pressure == "30.12 IN");
    m = parseMetar("EGLL 010000Z 00000KT CAVOK 05/03 Q1030 TEMPO 4000 BR");
    CHECK(m.wind == "CALM" && m.visibility == "CAVOK" && m.temperature == "5" && m.dewpoint == "3");
    CHECK(parseMetar("").station.empty());
    CHECK(validAirportCode("LFPG") && validAirportCode("K1G4") && !validAirportCode("LFP") && !validAirportCode("lfpg") && !validAirportCode("LF&G"));
}

static void testNewPages() {
    using namespace mcdu;
    FakeActions a;
    PageHost p(a);
    std::tm now{};
    Screen s;
    SystemSample v = sampleSystem();
    v.gpus[0].powerWatts = 64; v.gpus[0].fanRpm = 1450;
    v.sensors = {{"CPU", 68}, {"NVME1", 31}, {"GPU 1", 90}};
    v.downBytesPerSecond = 2.5e6; v.upBytesPerSecond = 120e3;
    p.setSystem(v);

    p.onKey(Key::Fuel);
    CHECK(p.page() == PageId::Power && p.wantsSystem());
    p.render(s, now);
    CHECK(rowText(s, 2).find("64 W") == 0 && rowText(s, 2).find("1450 RPM") != std::string::npos);
    CHECK(rowText(s, 4).find("--") == 0);  // the card without a driver
    CHECK(rowText(s, 6).find("CPU") == 0 && rowText(s, 6).find("NVME1") == 13);
    CHECK(s.at(7, 7).color == Color::Red);  // 90 degrees

    // ATC COMM: Discord's keybinds through GoofCord; the call as the sound server sees it, the outcome on the scratchpad row
    p.onKey(Key::Atc);
    CHECK(p.page() == PageId::Discord && p.wantsDiscord() && p.refreshMs() == 1000);
    p.render(s, now);
    CHECK(rowText(s, 0).find("DISCORD") != std::string::npos && rowText(s, 2).find("<MUTE") == 0 && rowText(s, 4).find("<DEAFEN") == 0);
    CHECK(rowText(s, 2).find("--") != std::string::npos);  // the sound server not read yet
    p.onKey(Key::L1);
    p.onKey(Key::L2);
    CHECK(a.discordKeys == (std::vector<std::string>{"TOGGLE_MUTE", "TOGGLE_DEAFEN"}));
    p.setDiscord({true, true, "GOOFCORD NOT OPEN"});
    p.render(s, now);
    CHECK(rowText(s, 2).find("IN CALL") != std::string::npos && rowText(s, 13).find("GOOFCORD NOT OPEN") == 0);
    p.onKey(Key::L6);
    CHECK(p.page() == PageId::Menu);

    // SEC F-PLN: the terminal. Keys go to the shell as a terminal sends them; the page keys still open their pages
    p.onKey(Key::Sec);
    CHECK(p.page() == PageId::Terminal && p.wantsTerminal() && !p.wantsSystem() && p.refreshMs() == 0);
    TermView tv;  // no shell yet
    p.setTerminal(tv);
    p.onKey(Key::A);
    CHECK(a.typed.empty());
    p.render(s, now);
    CHECK(rowText(s, 13).find("NO SHELL  OVFY NEW") == 0);
    p.onKey(Key::Ovfy);
    CHECK(a.restarts == 1);
    TermEmulator emu;
    emu.feed("~$ ls\r\n\x1b[32mgreen\x1b[0m\r\n~$ ");
    tv = emu.view();
    tv.running = true;
    p.setTerminal(tv);
    p.render(s, now);
    CHECK(rowText(s, 0).find("~$ ls") == 0 && rowText(s, 1).find("green") == 0 && s.at(1, 0).color == Color::Green);
    CHECK(s.at(2, 3).ch == U'_' && s.at(2, 3).color == Color::Amber);  // the cursor
    CHECK(rowText(s, 13).find("SEC F-PLN KEYS") != std::string::npos);
    auto typedText = [&a] {
        std::string out;
        for (const auto& t : a.typed) out += t;
        return out;
    };
    for (Key k : {Key::L, Key::S, Key::Space, Key::PlusMinus, Key::A, Key::Ovfy, Key::Clr, Key::UpArrow, Key::D1, Key::Dot, Key::Slash, Key::D0}) p.onKey(k);
    CHECK(typedText() == "ls -a\r\x7f\x1b[A1./0");
    a.typed.clear();
    for (Key k : {Key::L1, Key::L2, Key::R1, Key::Blank2}) p.onKey(k);  // Tab, Ctrl+C, '|', and key 28 as Tab
    CHECK(typedText() == "\t\x03|\t");
    p.onKey(Key::L5);  // Shift
    p.onKey(Key::A);
    CHECK(a.typed.back() == "A");
    p.render(s, now);
    CHECK(rowText(s, 13).find("SHIFT") == 0);
    p.onKey(Key::L5);
    // the legend: SEC F-PLN again; the arrows go through three sets; a side key types and closes it
    p.onKey(Key::Sec);
    CHECK(p.page() == PageId::Terminal);
    p.render(s, now);
    CHECK(rowText(s, 0).find("TERMINAL KEYS 1/3") != std::string::npos && rowText(s, 2).find("<TAB") == 0 && rowText(s, 2).find("|>") != std::string::npos);
    p.onKey(Key::RightArrow);
    p.render(s, now);
    CHECK(rowText(s, 0).find("2/3") != std::string::npos);
    a.typed.clear();
    p.onKey(Key::L1);
    CHECK(typedText() == "&");
    p.render(s, now);
    CHECK(rowText(s, 0).find("~$ ls") == 0);  // closed again
    p.onKey(Key::Sec);
    p.onKey(Key::LeftArrow);
    p.onKey(Key::R6);  // the third set: Ctrl+Z
    CHECK(a.typed.back() == "\x1a");
    p.onKey(Key::Menu);
    CHECK(p.page() == PageId::Menu);

    // the airport goes through the scratchpad, as on the real unit
    p.onKey(Key::Airport);
    CHECK(p.page() == PageId::Weather && p.wantsWeather() && p.refreshMs() == 0);
    p.render(s, now);
    CHECK(rowText(s, 7).find("TYPE AIRPORT THEN 1L") != std::string::npos);
    p.onKey(Key::L1);  // nothing typed yet
    CHECK(!p.takeWeatherRequest() && p.homeAirport().empty());
    for (Key k : {Key::L, Key::F, Key::P, Key::Q, Key::Clr, Key::G, Key::A}) p.onKey(k);  // the fifth letter does not fit
    p.render(s, now);
    CHECK(rowText(s, 13).find("LFPG") == 0);
    p.onKey(Key::L1);
    CHECK(p.homeAirport() == "LFPG" && p.takeWeatherRequest() && p.takePrefsChanged());
    desktop::McduConfig saved;
    p.exportPrefs(saved);
    CHECK(saved.homeAirport == "LFPG");
    WeatherResult w;
    w.status = WeatherStatus::Ok;
    w.report = parseMetar("METAR LFPG 182330Z 18013KT 9999 SCT013TCU BKN013 BKN020 11/10 Q0990 NOSIG");
    p.setWeather(w);
    p.render(s, now);
    CHECK(rowText(s, 2).find("<LFPG") == 0);
    CHECK(rowText(s, 4).find("180/13KT") == 0 && rowText(s, 4).find("10 KM+") == 13);
    CHECK(rowText(s, 6).find("11/10") == 0 && rowText(s, 6).find("990 HPA") == 13);
    CHECK(rowText(s, 8).find("METAR LFPG 182330Z") == 0);
    CHECK(rowText(s, 10).find("BKN013 BKN020 11/10") == 0 && rowText(s, 11).find("Q0990 NOSIG") == 0);  // wrapped between words
    p.onKey(Key::R1);
    CHECK(p.takeWeatherRequest());
    w.status = WeatherStatus::Offline;
    p.setWeather(w);
    p.render(s, now);
    CHECK(rowText(s, 7).find("NO CONNECTION") != std::string::npos);
}

static void testProgressTracker() {
    using namespace desktop;
    using Clock = ProgressTracker::Clock;
    using std::chrono::seconds;
    CHECK(applicationName("application://org.kde.dolphin.desktop") == "DOLPHIN");
    CHECK(applicationName("firefox.desktop") == "FIREFOX");
    CHECK(applicationName("io.github.milkshiift.GoofCord") == "GOOFCORD");
    CHECK(applicationName("") == "TASK");
    {
        ProgressTracker names;  // titles as programs write them: special spaces, accents, quotes, marks that show nothing
        const auto name = [&names](const std::string& title) {
            names.jobServerGone();
            names.jobRequested(":0.1", "org.kde.ark", title, -1, Clock::now());
            return names.tasks(Clock::now()).at(0).name;
        };
        CHECK(name("Extracting 41\xe2\x80\xaf" "086 files") == "EXTRACTING 41 086 FILES");  // Ark: U+202F, 23 characters
        CHECK(name("Extracting 41\xc2\xa0" "086 files") == "EXTRACTING 41 086 FILES");
        CHECK(name("T\xc3\xa9l\xc3\xa9" "chargement\xe2\x80\xa6") == "TELECHARGEMENT.");
        CHECK(name("L\xe2\x80\x99" "archive \xe2\x80\x94 \xe2\x81\xa8" "e\xcc\x81t\xc3\xa9\xe2\x81\xa9") == "L'ARCHIVE - ETE");
        CHECK(name("\xe6\x97\xa5\xe6\x9c\xac") == "??");                // one "?" for each character, not for each byte
        CHECK(name("a\xff" "b\xe2\x80") == "A?B??");                       // broken text
        CHECK(name("\xe2\x80\x8b") == "ARK");                             // nothing left to show: the program
    }

    ProgressTracker t;
    const auto now = Clock::now();
    CHECK(t.tasks(now).empty());
    t.jobRequested(":1.5", "org.kde.dolphin", "", -1, now);
    t.jobUpdate(":1.5", "/JobView/1", "", 10, now);
    auto list = t.tasks(now);
    CHECK(list.size() == 1 && list[0].name == "DOLPHIN" && list[0].percent == 10);
    t.jobUpdate(":1.5", "/JobView/1", "Copying", -1, now);       // an update without a percentage keeps the last one
    t.jobUpdate(":1.5", "/JobView/1", "", 40, now);              // and one without a title keeps the title
    list = t.tasks(now);
    CHECK(list.size() == 1 && list[0].name == "COPYING" && list[0].percent == 40);

    t.notification(":1.9", "Updater", 55, now);
    t.notification(":1.9", "Updater", 60, now);                  // the same task, not a second one
    t.launcher(":1.7", "application://firefox.desktop", 0.25, true, now);
    list = t.tasks(now);
    CHECK(list.size() == 3 && list[1].name == "UPDATER" && list[1].percent == 60 && list[2].name == "FIREFOX" && list[2].percent == 25);

    t.launcher(":1.7", "application://firefox.desktop", -1, false, now);  // the icon's bar went away
    t.jobEnded(":1.5", "/JobView/1");
    list = t.tasks(now);
    CHECK(list.size() == 1 && list[0].name == "UPDATER");

    t.dismiss(list[0].key);                                       // hidden, and it stays hidden while it goes on
    t.notification(":1.9", "Updater", 70, now);
    CHECK(t.tasks(now).empty());

    t.notification(":2.0", "Backup", 100, now);                   // finished: shown for a moment, then gone
    CHECK(t.tasks(now + seconds(3)).size() == 1);
    CHECK(t.tasks(now + seconds(7)).empty());
    t.notification(":2.1", "Stuck", 20, now);                     // a program that stopped reporting
    CHECK(t.tasks(now + seconds(60)).size() == 1);
    CHECK(t.tasks(now + seconds(120)).empty());

    // one program, one piece of work, reported in several ways: one bar
    ProgressTracker once;
    once.jobRequested(":4.1", "org.kde.dolphin", "", -1, now);
    once.jobUpdate(":4.1", "/JobView/7", "Copying", 30, now);
    once.launcher(":4.1", "application://org.kde.dolphin.desktop", 0.30, true, now);
    once.notification(":4.1", "Dolphin", 30, now);
    list = once.tasks(now);
    CHECK(list.size() == 1 && list[0].name == "COPYING");
    once.jobEnded(":4.1", "/JobView/7");                          // the other reports take over when the job view is gone
    list = once.tasks(now);
    CHECK(list.size() == 1 && list[0].name == "DOLPHIN");
    ProgressTracker portal;                                       // through the Flatpak portal the sender differs, the program does not
    portal.notification(":5.1", "Firefox", 40, now);
    portal.launcher(":5.2", "application://org.mozilla.firefox.desktop", 0.40, true, now);
    CHECK(portal.tasks(now).size() == 1);
    ProgressTracker two;                                          // two real copies stay two bars
    two.jobRequested(":6.1", "org.kde.dolphin", "", -1, now);
    two.jobUpdate(":6.1", "/JobView/1", "Copying", 10, now);
    two.jobUpdate(":6.1", "/JobView/2", "Moving", 20, now);
    CHECK(two.tasks(now).size() == 2);
    ProgressTracker others;                                       // different programs are never merged
    others.notification(":7.1", "Updater", 10, now);
    others.launcher(":7.2", "application://firefox.desktop", 0.5, true, now);
    CHECK(others.tasks(now).size() == 2);

    // a job is listed as soon as it starts, without a percentage (-1) until it has one, and it can be silent for long
    ProgressTracker early;
    early.jobRequested(":8.1", "org.kde.ark", "Extracting", -1, now);
    list = early.tasks(now + seconds(600));
    CHECK(list.size() == 1 && list[0].name == "EXTRACTING" && list[0].percent == -1);
    early.jobUpdate(":8.1", "/JobView/1", "", 0, now);             // its first update is the same task; 0 % is no progress yet
    list = early.tasks(now);
    CHECK(list.size() == 1 && list[0].name == "EXTRACTING" && list[0].percent == -1);
    early.jobUpdate(":8.1", "/JobView/1", "", 30, now);
    list = early.tasks(now);
    CHECK(list.size() == 1 && list[0].percent == 30);
    early.jobUpdate(":8.1", "/JobView/1", "", 100, now);          // done: gone after a moment, and a late update does not list it again
    CHECK(early.tasks(now + seconds(7)).empty());
    early.jobUpdate(":8.1", "/JobView/1", "Extracting", -1, now + seconds(8));
    CHECK(early.tasks(now + seconds(8)).empty());
    early.jobEnded(":8.1", "/JobView/1");
    early.jobRequested(":8.1", "org.kde.ark", "", -1, now);       // ended before its first update
    early.jobEnded(":8.1", "/JobView/2");
    CHECK(early.tasks(now).empty());
    early.jobRequested(":8.1", "org.kde.ark", "", -1, now);       // hidden before its first update: it stays hidden
    early.dismiss(early.tasks(now)[0].key);
    early.jobUpdate(":8.1", "/JobView/3", "", 10, now);
    CHECK(early.tasks(now).empty());
    early.jobRequested(":8.2", "org.kde.dolphin", "", -1, now);   // the program is gone: so is its job, and only its own
    early.jobRequested(":8.3", "org.kde.discover", "", -1, now);
    early.senderGone(":8.2");
    list = early.tasks(now);
    CHECK(list.size() == 1 && list[0].name == "DISCOVER");
    early.connectionLost();                                       // its end may have been missed: not kept for ever
    CHECK(early.tasks(now + seconds(60)).size() == 1 && early.tasks(now + seconds(120)).empty());
    early.launcher(":8.4", "application://firefox.desktop", -1, true, now);
    list = early.tasks(now);
    CHECK(list.size() == 1 && list[0].percent == -1);

    // jobs that were there before the companion listened: only their paths are known
    const std::string jobs = "/org/kde/notificationmanager/jobs/JobView_";
    CHECK(jobPaths("<node><interface name=\"x\"/><node name=\"JobView_10\"/><node name=\"JobView_6\"/><node name=\"JobView_x\"/></node>") == (std::vector<std::string>{jobs + "6", jobs + "10"}));
    CHECK(jobPaths("").empty() && jobPaths("<node name=\"JobView_").empty());
    ProgressTracker late;
    late.jobsListed({jobs + "6", jobs + "7"}, true, now);
    list = late.tasks(now + seconds(600));
    CHECK(list.size() == 2 && list[0].name == "TASK" && list[0].percent == -1 && late.hasFoundJobs());
    late.jobUpdate(":10.1", jobs + "6", "Extracting", 20, now);     // its first message says whose it is
    list = late.tasks(now);
    CHECK(list.size() == 2 && list[0].name == "EXTRACTING" && list[0].percent == 20);
    late.jobsListed({jobs + "6"}, false, now);                      // the other one is gone
    CHECK(late.tasks(now).size() == 1 && !late.hasFoundJobs());
    late.jobsListed({}, false, now);                                // a job heard of ends with its own message only
    CHECK(late.tasks(now).size() == 1);
    late.connectionLost();                                          // connected again: still there, however silent
    late.jobsListed({jobs + "6"}, true, now + seconds(60));
    CHECK(late.tasks(now + seconds(600)).size() == 1);
    late.connectionLost();                                          // and once more: it ended meanwhile
    late.jobsListed({}, true, now);
    CHECK(late.tasks(now).empty());
    late.jobRequested(":10.2", "org.kde.ark", "", -1, now);         // one that just started is not listed twice
    late.jobsListed({jobs + "8", jobs + "9"}, true, now);
    CHECK(late.tasks(now).size() == 2);
    late.jobUpdate(":10.2", jobs + "9", "", 5, now);
    late.jobEnded(":10.3", jobs + "8");                             // an unknown program ends a found job
    list = late.tasks(now);
    CHECK(list.size() == 1 && list[0].name == "ARK" && list[0].percent == 5 && !late.hasFoundJobs());
    late.jobServerGone();                                           // Plasma restarts
    CHECK(late.tasks(now).empty());

    ProgressTracker many;                                         // whatever a program sends, the list stays small
    for (int i = 0; i < 500; ++i) many.notification(":3." + std::to_string(i), "App" + std::to_string(i), 5, now + seconds(i % 3));
    for (int i = 0; i < 500; ++i) many.jobRequested(":9." + std::to_string(i), "App", "", -1, now + seconds(4));
    CHECK(many.tasks(now + seconds(5)).size() <= 32);
}

static void testDirectAndProgressPages() {
    using namespace mcdu;
    FakeActions a;
    PageHost p(a);
    std::tm now{};
    Screen s;
    p.onKey(Key::Dir);
    CHECK(p.page() == PageId::Direct);
    p.render(s, now);
    CHECK(rowText(s, 2).find("<FIREFOX") == 0 && rowText(s, 2).find("GOOGLE>") != std::string::npos);
    CHECK(rowText(s, 12).find("<KONSOLE") == 0 && rowText(s, 12).find("RUN>") != std::string::npos);

    // the first press shows it, only the second one presses Enter
    p.onKey(Key::L1);
    CHECK(a.queries == std::vector<std::string>{"Firefox"} && a.taps.empty());
    p.render(s, now);
    CHECK(rowText(s, 13).find("PRESS AGAIN TO OPEN") == 0);
    p.onKey(Key::L1);
    CHECK(a.queries.size() == 1 && a.taps.size() == 1 && a.taps.back() == std::vector<int>{KEY_ENTER});
    p.onKey(Key::L2);                                  // another app starts over
    p.onKey(Key::L1);
    CHECK(a.taps.size() == 1 && a.queries.size() == 3);
    p.onKey(Key::Menu);                                // leaving the page forgets the first press
    p.onKey(Key::Dir);
    p.onKey(Key::L1);
    CHECK(a.taps.size() == 1 && a.queries.size() == 4);
    a.runnerWorks = false;                             // without KRunner nothing is ever pressed
    p.onKey(Key::L3);
    p.onKey(Key::L3);
    CHECK(a.taps.size() == 1);
    p.render(s, now);
    CHECK(rowText(s, 13).find("KRUNNER UNAVAILABLE") == 0);
    a.runnerWorks = true;

    // searches use what was typed
    p.onKey(Key::R1);
    CHECK(a.urls.empty());
    for (Key k : {Key::L, Key::F, Key::P, Key::G}) p.onKey(k);
    p.render(s, now);
    CHECK(rowText(s, 13).find("LFPG") == 0);
    p.onKey(Key::R4);
    CHECK(a.urls.back() == "https://skyvector.com/airport/LFPG");
    p.onKey(Key::Space);
    p.onKey(Key::A);
    p.onKey(Key::R1);                                  // the text as typed, made safe for an address
    CHECK(a.urls.size() == 2 && a.urls.back() == "https://www.google.com/search?q=LFPG%20A");
    p.onKey(Key::Ovfy);
    CHECK(a.queries.back() == "LFPG A");
    CHECK(desktop::searchAddress("https://www.youtube.com/results?search_query=%s", "A&B") == "https://www.youtube.com/results?search_query=A%26B");
    CHECK(desktop::searchAddress("https://skyvector.com/airport/%s", "LFPG") == "https://skyvector.com/airport/LFPG");
    CHECK(desktop::searchAddress("https://example.org/?q=", "a b") == "https://example.org/?q=a%20b");      // no %s: at the end
    CHECK(desktop::searchAddress("https://x.org/%s/%s", "a") == "https://x.org/a/a");
    {  // Discord through GoofCord: never `flatpak run` alone (it would start GoofCord); from the Flatpak through the host
        const auto cmd = desktop::goofcordCommand("TOGGLE_MUTE", true);
        CHECK(cmd.size() == 8 && cmd[0] == "flatpak-spawn" && cmd[1] == "--host" && cmd[2] == "sh" && cmd[3] == "-c");
        CHECK(cmd[4].find("flatpak ps") == 0 && cmd[4].find("exit 3") != std::string::npos && cmd[4].find("--keybind=") != std::string::npos);
        CHECK(cmd[6] == desktop::kGoofCordId && cmd[7] == "TOGGLE_MUTE");
        CHECK(desktop::goofcordCommand("TOGGLE_DEAFEN", false)[0] == "sh");
    }
    CHECK(desktop::searchAddress("https://x.org/100%", "a") == "https://x.org/100%a");                    // a lone % stays
    {
        const auto d = mcdu::defaultWebSearches();
        CHECK(d.size() == static_cast<size_t>(desktop::kWebSearches) && d[3].name == "SkyVector" && d[4].address.rfind("steam://openurl/", 0) == 0);
    }

    p.onKey(Key::Prog);
    CHECK(p.page() == PageId::Progress && p.wantsTasks() && p.refreshMs() == 1000);
    p.render(s, now);
    CHECK(rowText(s, 6).find("NOT AVAILABLE") != std::string::npos);
    p.setTasks({}, true);
    p.render(s, now);
    CHECK(rowText(s, 6).find("NO ACTIVE TASKS") != std::string::npos);
    p.setTasks({{"k1", "COPYING", 50}, {"k2", "BACKUP", 100}}, true);
    p.render(s, now);
    CHECK(rowText(s, 1).find("COPYING") == 0 && rowText(s, 2).find("<|||||||||") == 0 && rowText(s, 2).find("50%") == 21);
    CHECK(s.at(2, 18).ch == U'>' && s.at(4, 18).ch == U'>' && s.at(4, 19).ch == U' ');  // the bar is closed, clear of "100%"
    {
        PageHost airbus(a);
        desktop::McduConfig style;
        style.pageStyle = "airbus";
        airbus.configure(style);
        airbus.onKey(Key::Prog);
        airbus.setTasks({{"k1", "EXTRACTING 41 086 FILES", -1}, {"k2", "BACKUP", 100}}, true);
        Screen as;
        airbus.render(as, now);
        CHECK(rowText(as, 1).find("EXTRACTING 41 086 FILES") == 1 && as.at(2, 0).ch == U'<' && as.at(2, 18).ch == U'>' && rowText(as, 2).find("--%") == 21);
        CHECK(as.at(4, 18).ch == U'>' && as.at(4, 19).ch == U' ' && rowText(as, 4).find("DONE") == 20);
    }
    CHECK(rowText(s, 4).find("100%") == 20 && s.at(4, 1).color == Color::Green);
    p.onKey(Key::L2);
    CHECK(a.dismissed == std::vector<std::string>{"k2"});
    p.setTasks({{"k3", "EXTRACTING", -1}}, true);  // no percentage yet: a sliding block, redrawn more often
    p.render(s, now);
    CHECK(rowText(s, 2).find("|||||") != std::string::npos && rowText(s, 2).find("||||||") == std::string::npos && rowText(s, 2).find("--%") == 21 && p.refreshMs() == 400);
    CHECK(pages::slidingBar(0, 8) == "|||||..." && pages::slidingBar(2, 8) == "..|||||." && pages::slidingBar(3, 8) == "...|||||" && pages::slidingBar(4, 8) == "..|||||." && pages::slidingBar(6, 8) == "|||||...");
}

static void testTerminal() {
    using namespace mcdu;
    auto row = [](const TermView& v, int r) {
        std::string out;
        for (int c = 0; c < kTermCols; ++c) out += v.at(r, c).ch < 0x80 ? static_cast<char>(v.at(r, c).ch) : '?';
        while (!out.empty() && out.back() == ' ') out.pop_back();
        return out;
    };
    {  // a line longer than the screen wraps; lines past the bottom scroll the top away
        TermEmulator e;
        e.feed(std::string(25, 'x'));
        CHECK(row(e.view(), 0) == std::string(24, 'x') && row(e.view(), 1) == "x" && e.view().row == 1 && e.view().col == 1);
        TermEmulator f;
        for (int i = 1; i <= 14; ++i) f.feed(std::to_string(i) + (i < 14 ? "\r\n" : ""));
        CHECK(row(f.view(), 0) == "2" && row(f.view(), 12) == "14");
    }
    {  // cursor moves, erasing, inserting and deleting characters
        TermEmulator e;
        e.feed("\x1b[2J\x1b[5;3Hab");
        CHECK(e.view().at(4, 2).ch == U'a' && e.view().row == 4 && e.view().col == 4);
        e.feed("\r\x1b[Kabc\x1b[2D\x1b[K");
        CHECK(row(e.view(), 4) == "a");
        e.feed("\rhello\r\x1b[2@");
        CHECK(row(e.view(), 4) == "  hello");
        e.feed("\x1b[3P");
        CHECK(row(e.view(), 4) == "ello");
        e.feed("\x1b[H\x1b[J");
        for (int r = 0; r < kTermRows; ++r) CHECK(row(e.view(), r).empty());
    }
    {  // colours as the unit's; titles read past; a background is not a foreground
        TermEmulator e;
        e.feed("\x1b]0;my title\x07" "a\x1b[38;5;196mR\x1b[38;2;0;200;0mG\x1b[1;34mB\x1b[48;5;21mW\x1b[0mx");
        const TermView& v = e.view();
        CHECK(row(v, 0) == "aRGBWx" && v.at(0, 0).color == Color::White && v.at(0, 1).color == Color::Red && v.at(0, 2).color == Color::Green);
        CHECK(v.at(0, 3).color == Color::Cyan && v.at(0, 4).color == Color::Cyan && v.at(0, 5).color == Color::White);
    }
    {  // a full-screen program's own screen, and back
        TermEmulator e;
        e.feed("main\x1b[?1049h");
        CHECK(row(e.view(), 0).empty());
        e.feed("alt\x1b[?1049l");
        CHECK(row(e.view(), 0) == "main" && e.view().col == 4);
        e.feed("\x1b[?1h\x1b[?25l");
        CHECK(e.view().appCursor && !e.view().cursorShown && terminalBytes(Key::UpArrow, false, true) == "\x1bOA");
    }
    {  // the scrolling region: a line feed at its bottom scrolls only inside it
        TermEmulator e;
        e.feed("top\x1b[2;4r\x1b[2;1Ha\r\nb\r\nc\r\nd");
        CHECK(row(e.view(), 0) == "top" && row(e.view(), 1) == "b" && row(e.view(), 2) == "c" && row(e.view(), 3) == "d" && row(e.view(), 4).empty());
    }
    {  // answers to the program, UTF-8, lines drawn with box characters
        TermEmulator e;
        e.feed("ab\x1b[6n");
        CHECK(e.takeReplies() == "\x1b[1;3R" && e.takeReplies().empty());
        e.feed("\r\xc3\xa9\xe2\x94\x80\xe2\x94\x82\xe2\x94\x8c\xff");
        CHECK(e.view().at(0, 0).ch == 0xe9 && row(e.view(), 0).substr(1) == "-|+?");
        e.feed("\x1b" "c");
        CHECK(row(e.view(), 0).empty() && e.view().row == 0);
    }
    {  // the keys
        CHECK(terminalBytes(Key::Q, false, false) == "q" && terminalBytes(Key::Q, true, false) == "Q");
        CHECK(terminalBytes(Key::Dot, false, false) == "." && terminalBytes(Key::D0, false, false) == "0" && terminalBytes(Key::L1, false, false).empty());
        CHECK(terminalBytes(Key::LeftArrow, false, false) == "\x1b[D" && terminalBytes(Key::Clr, false, false) == "\x7f");
    }
    {  // a real shell on this machine: a command's answer comes back, exit ends it
        const std::string rc = (std::filesystem::temp_directory_path() / ("mcdu-term-test-" + std::to_string(::getpid()))).string();
        {
            std::ofstream out(rc);
            out << "PS1='$ '\n";  // not the user's ~/.bashrc
        }
        Terminal t;
        CHECK(t.start(rc) && t.running() && t.fd() >= 0);
        auto waitFor = [&](const std::string& text) {
            for (int i = 0; i < 300; ++i) {
                t.read();
                const TermView v = t.view();
                for (int r = 0; r < kTermRows; ++r)
                    if (row(v, r).find(text) != std::string::npos) return true;
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            return false;
        };
        t.write("echo $((6*7))x\r");
        CHECK(waitFor("42x"));
        t.write("stty size\r");
        CHECK(waitFor("13 24"));
        t.write("exit\r");
        for (int i = 0; i < 300 && t.running(); ++i) {
            t.read();
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        CHECK(!t.running() && t.ended() && t.view().status == "SHELL ENDED");
        std::filesystem::remove(rc);
    }
}

static void testAudioStreams() {
    using namespace desktop;
    const std::string list =
        R"([{"index":6656,"mute":true,"properties":{"application.name":"goofcord","application.process.binary":"goofcord"}},)"
        R"({"index":7000,"mute":false,"properties":{"application.name":"Firefox"}},)"
        R"({"index":7100,"mute":true,"properties":{"application.name":"WEBRTC VoiceEngine","pipewire.access.portal.app_id":"io.github.milkshiift.GoofCord"}}])";
    StreamSummary s = summarizeStreams(list, "GoofCord");
    CHECK(s.indexes == (std::vector<int>{6656, 7100}) && s.allMuted);     // whatever name the stream gives itself, the Flatpak's id tells whose it is
    s = summarizeStreams(list, "firefox");
    CHECK(s.indexes == std::vector<int>{7000} && !s.allMuted);
    CHECK(summarizeStreams(list, "discord").indexes.empty());
    CHECK(summarizeStreams("not json", "goofcord").indexes.empty());
    CHECK(!summarizeStreams("[]", "goofcord").allMuted);
    const std::string withVolume = R"([{"index":12173,"mute":false,"volume":{"front-left":{"value":44564,"value_percent":"68%"},"front-right":{"value":45875,"value_percent":"70%"}},)"
                                   R"("properties":{"application.name":"Firefox","application.process.binary":"firefox"}}])";
    CHECK(summarizeStreams(withVolume, "firefox").volume == 70 && summarizeStreams(list, "firefox").volume == -1);
    CHECK(parseVolumePercent("Volume: front-left: 45875 /  70% / -9.29 dB,   front-right: 45875 /  70% / -9.29 dB") == 70);
    CHECK(parseVolumePercent("Mute: no") == -1 && parseVolumePercent("100%") == 100);
    setenv("PULSE_SERVER", "unix:/nonexistent/pulse", 1);  // a test run never reaches the real sound server
    AudioControl control;
    const AudioState st = control.read("goofcord");
    unsetenv("PULSE_SERVER");
    CHECK(st.known && !st.available);
}

static void testMounts() {
    using namespace mcdu;
    // what the Flatpak really sees on this machine: its own root is no disk at all
    const std::string sandbox =
        "1 0 0:50 / / rw - tmpfs tmpfs rw\n"
        "2 1 259:3 /x /usr ro - ext4 /dev/nvme0n1p3 ro\n"
        "3 1 259:2 /etc/machine-id /etc/machine-id ro - btrfs /dev/nvme0n1p2 ro\n"
        "4 1 259:3 /pilot/.local/share/Steam /home/pilot/.local/share/Steam ro - ext4 /dev/nvme0n1p3 ro\n"
        "5 1 259:3 /pilot/Documents /home/pilot/Documents ro - ext4 /dev/nvme0n1p3 ro\n"
        "6 1 259:2 /mnt /mnt ro - btrfs /dev/nvme0n1p2 ro\n"
        "7 6 8:1 / /mnt/ssd-datastore0 ro - ext4 /dev/sda1 ro\n"
        "8 6 259:5 / /mnt/ssd-datastore1 ro - ext4 /dev/nvme1n1p1 ro\n"
        "9 6 8:18 / /mnt/hdd-datastore0 ro - ext4 /dev/sdb2 ro\n";
    auto d = parseMounts(sandbox, "/home/pilot", true);
    CHECK(d.size() == 5);
    CHECK(d.size() == 5 && d[0].name == "SYSTEM" && d[0].path == "/etc/machine-id");
    CHECK(d.size() == 5 && d[1].name == "HOME" && d[1].path.rfind("/home/pilot", 0) == 0);
    CHECK(d.size() == 5 && d[2].name == "HDD DATASTORE0" && d[3].name == "SSD DATASTORE0" && d[4].name == "SSD DATASTORE1");

    const std::string host =
        "1 0 0:30 /@ / rw - btrfs /dev/nvme0n1p2 rw\n"
        "2 1 0:30 /@/var /var rw - btrfs /dev/nvme0n1p2 rw\n"
        "3 1 259:1 / /boot/efi rw - vfat /dev/nvme0n1p1 rw\n"
        "4 1 259:3 / /home rw - ext4 /dev/nvme0n1p3 rw\n"
        "5 1 0:40 / /tmp rw - tmpfs tmpfs rw\n"
        "6 1 8:1 / /mnt/my\\040disk rw - ext4 /dev/sda1 rw\n";
    d = parseMounts(host, "/home/pilot", false);
    CHECK(d.size() == 3);
    CHECK(d.size() == 3 && d[0].path == "/" && d[1].path == "/home" && d[2].name == "MY DISK" && d[2].path == "/mnt/my disk");

    CHECK(shortGpuName("Navi 48 [Radeon RX 9070/9070 XT/9070 GRE]") == "RX 9070");
    CHECK(shortGpuName("TU116 [GeForce GTX 1660 SUPER]") == "GTX 1660 SUPER");
}

static void testAxisModes() {
    using namespace desktop;
    CHECK(axisReading(AxisMode::Normal, 1.0) == 1.0 && axisReading(AxisMode::Normal, 0.0) == -1.0);
    CHECK(axisReading(AxisMode::Positive, 0.0) == 0.0 && axisReading(AxisMode::Positive, 1.0) == 1.0);
    CHECK(axisReading(AxisMode::Negative, 1.0) == 0.0 && axisReading(AxisMode::Negative, 0.0) == -1.0);
    CHECK(axisReading(AxisMode::PositiveHalf, 0.0) == 1.0 && axisReading(AxisMode::NegativeHalf, 1.0) == -1.0);
    CHECK(applyCurve(MouseCurve::Linear, 0.5, 1) == 0.5);
    CHECK(applyCurve(MouseCurve::Cubic, 0.5, 1) == 0.125);
    CHECK(applyCurve(MouseCurve::QuadraticExtreme, 1.0, 1) == 1.5);
    CHECK(std::fabs(applyCurve(MouseCurve::Power, 0.25, 2.0) - 0.5) < 1e-9);

    const std::string amgp =
        "<joystick><uniqueID>0300d09f9840000070b90000110100001653647472</uniqueID><sets><set index=\"1\"><axis index=\"1\"><throttle>positivehalf</throttle>"
        "<axisbutton index=\"2\"><mouseacceleration>cubic</mouseacceleration><slots><slot><code>4</code><mode>mousemovement</mode></slot></slots></axisbutton></axis></set></sets></joystick>";
    const ImportResult r = importAmgp(amgp, throttle());
    CHECK(r.ok && r.notes.empty() && r.bindings.size() == 1);
    CHECK(r.bindings.size() == 1 && r.bindings[0].mode == AxisMode::PositiveHalf && r.bindings[0].curve == MouseCurve::Cubic);
}

// Learning characters (mcdu/GlyphLearn.hpp): a row is learned only when its characters and cells agree, a known picture is not added
// twice, a corrected character takes the place of the sample that read it wrong, small samples are made from large ones, undo works.
static void testGlyphLearn() {
    using namespace lr::mcdu;
    auto cell = [](int row, int col, int seed, float height = 18.f) {
        DumpedCell d;
        d.row = row, d.col = col;
        d.sample.geo = {height, 12.f, -8.f};
        for (size_t k = 0; k < d.sample.pix.size(); ++k) d.sample.pix[k] = static_cast<uint8_t>(((k * 7 + static_cast<size_t>(seed) * 131) % 5 == 0) ? 255 : 0);
        return d;
    };
    GlyphBank bank;
    std::vector<DumpedCell> cells = {cell(13, 3, 1), cell(13, 1, 2), cell(2, 0, 3)};
    // columns come in screen order whatever the dump's order: col 1 is "A", col 3 is "B"
    LearnReport r = learnRows(bank, cells, {{13, U"A B"}, {2, U"XY"}}, false);
    CHECK(r.rowsUsed == 1 && r.added == 2 && r.skipped.size() == 1);
    CHECK(bank.samples().size() == 2 && bank.samples()[0].ch == U'A' && bank.samples()[1].ch == U'B');
    CHECK(bank.samples()[0].pix == cells[1].sample.pix);
    // the same picture again: known, not added
    r = learnRows(bank, cells, {{13, U"AB"}}, false);
    CHECK(r.added == 0 && r.known == 2 && bank.samples().size() == 2);
    // a '?' left in the text is not learned
    r = learnRows(bank, {cell(5, 0, 4)}, {{5, U"?"}}, false);
    CHECK(r.added == 0 && bank.samples().size() == 2);
    // RW1A -> RW14: the picture that was learned as 'B' is really '4': the 'B' sample goes, a '4' comes
    r = learnRows(bank, {cell(7, 0, 1)}, {{7, U"4"}}, false);
    CHECK(r.added == 1 && r.removed == 1);
    CHECK(bank.samples().size() == 2 && bank.samples()[0].ch == U'A' && bank.samples()[1].ch == U'4');
    // a small sample made from a large one when the character has none
    GlyphBank fresh;
    r = learnRows(fresh, {cell(13, 0, 6)}, {{13, U"M"}}, true);
    CHECK(r.added == 2 && r.smaller == 1 && fresh.samples().size() == 2);
    if (fresh.samples().size() == 2) {
        const GlyphSample& sm = fresh.samples()[1];
        CHECK(sm.small && sm.ch == U'M' && std::fabs(sm.geo[0] - 14.f) < 0.6f && std::fabs(sm.geo[1] - 10.f) < 0.6f);
        CHECK(*std::max_element(sm.pix.begin(), sm.pix.end()) == 255);
    }
    r = learnRows(fresh, {cell(13, 0, 7)}, {{13, U"M"}}, true);  // M has a small one now: none made
    CHECK(r.smaller == 0);
    // a character at its maximum: the closest sample makes room, the file does not grow
    GlyphBank full;
    for (size_t i = 0; i < kPerCharacter; ++i) {
        GlyphSample s;
        s.ch = U'E';
        s.geo = {18.f, 12.f, -8.f};
        for (size_t k = 0; k < s.pix.size(); ++k) s.pix[k] = static_cast<uint8_t>(k == i || k == i + 200 ? 255 : 0);
        full.add(s);
    }
    r = learnRows(full, {cell(0, 0, 9)}, {{0, U"E"}}, false);
    CHECK(r.replaced == 1 && full.samples().size() == kPerCharacter);
    // saved with a copy of what was there; undo puts it back; undo of the first save removes the file
    const std::string dir = "/tmp/lr-glyph-learn-test";
    std::filesystem::remove_all(dir);
    const std::string path = dir + "/sub/glyphs.bin";
    std::string err;
    CHECK(saveBankWithBackup(bank, path, err));
    CHECK(hasBankBackup(path) && std::filesystem::file_size(path + ".bak") == 0);
    CHECK(saveBankWithBackup(fresh, path, err));
    GlyphBank back;
    CHECK(back.load(path, err) && back.samples().size() == fresh.samples().size());
    CHECK(restoreBankBackup(path, err) && back.load(path, err) && back.samples().size() == bank.samples().size());
    CHECK(!hasBankBackup(path) && !restoreBankBackup(path, err));
    CHECK(saveBankWithBackup(bank, path, err) && restoreBankBackup(path, err) && std::filesystem::exists(path));
    std::filesystem::remove_all(dir);
    CHECK(toUtf8(toU32("RW14 °☐")) == "RW14 °☐");
}

int main() {
    testScreenEncoding();
    testInitAndLights();
    testKeys();
    testIniBuildsKeys();
    testScreenReader();
    testGlyphLearn();
    testWinwingWhitelist();
    testLights();
    testCurves();
    testAvionics();
    testFont();
    testMarkup();
    testImport();
    testEngine();
    testHighResolutionWheel();
    testPages();
    testAirbusPages();
    testAvionicsTemperatures();
    testGtc();
    testGtcVertical();
    testSwitchKey();
    testBaroStd();
    testFuelUnits();
    testFpln();
    testSystemPage();
    testMetar();
    testNewPages();
    testProgressTracker();
    testDirectAndProgressPages();
    testTerminal();
    testAudioStreams();
    testMounts();
    testAxisModes();
    if (failures) { std::printf("%d check(s) failed\n", failures); return 1; }
    std::puts("desktop_mcdu: all checks passed");
    return 0;
}
