// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "fcu/FcuProtocol.hpp"

#include <cctype>
#include <vector>

namespace lr::fcu {

bool isFcuProduct(uint16_t p) { return p == 0xbb10 || p == 0xbc1d || p == 0xbc1e || p == 0xba01; }
bool hasEfisLeft(uint16_t p) { return p == 0xbc1d || p == 0xba01; }
bool hasEfisRight(uint16_t p) { return p == 0xbc1e || p == 0xba01; }

namespace {
struct ButtonName {
    const char* label;
    const char* id;
};
constexpr ButtonName kButtons[kButtonCount] = {
    {"SPD/MACH", "spd_mach"}, {"LOC", "loc"}, {"HDG-TRK", "hdg_trk"}, {"AP1", "ap1"}, {"AP2", "ap2"}, {"A/THR", "athr"},
    {"EXPED", "exped"}, {"METRIC ALT", "metric"}, {"APPR", "appr"},
    {"SPD knob left", "spd_dec"}, {"SPD knob right", "spd_inc"}, {"SPD knob push", "spd_push"}, {"SPD knob pull", "spd_pull"},
    {"HDG knob left", "hdg_dec"}, {"HDG knob right", "hdg_inc"}, {"HDG knob push", "hdg_push"}, {"HDG knob pull", "hdg_pull"},
    {"ALT knob left", "alt_dec"}, {"ALT knob right", "alt_inc"}, {"ALT knob push", "alt_push"}, {"ALT knob pull", "alt_pull"},
    {"V/S knob left", "vs_dec"}, {"V/S knob right", "vs_inc"}, {"V/S knob push", "vs_push"}, {"V/S knob pull", "vs_pull"},
    {"ALT 100", "alt_100"}, {"ALT 1000", "alt_1000"},
};
}  // namespace

const char* buttonLabel(Button b) { return static_cast<int>(b) < kButtonCount ? kButtons[static_cast<int>(b)].label : ""; }
const char* buttonId(Button b) { return static_cast<int>(b) < kButtonCount ? kButtons[static_cast<int>(b)].id : ""; }
bool buttonFromId(const std::string& id, Button& out) {
    for (int i = 0; i < kButtonCount; ++i)
        if (id == kButtons[i].id) {
            out = static_cast<Button>(i);
            return true;
        }
    return false;
}

bool parseButtons(const uint8_t* r, size_t n, uint32_t& bits) {
    if (n < 5 || r[0] != 1) return false;
    bits = static_cast<uint32_t>(r[1]) | static_cast<uint32_t>(r[2]) << 8 | static_cast<uint32_t>(r[3]) << 16 | static_cast<uint32_t>(r[4]) << 24;
    return true;
}

Frame encodeLed(Led led, uint8_t value) {
    return Frame{0x02, kDevice, kFamily, 0x00, 0x00, 0x03, 0x49, static_cast<uint8_t>(led), value, 0, 0, 0, 0, 0};
}

uint8_t segmentsOf(char c) {
    switch (std::toupper(static_cast<unsigned char>(c))) {
        case '0': case 'O': return 0xFA;
        case '1': case 'I': return 0x60;
        case '2': case 'Z': return 0xD6;
        case '3': return 0xF4;
        case '4': return 0x6C;
        case '5': case 'S': return 0xBC;
        case '6': case 'G': return 0xBE;
        case '7': return 0xE0;
        case '8': case 'B': return 0xFE;
        case '9': return 0xFC;
        case 'A': return 0xEE;
        case 'C': return 0x9A;
        case 'D': return 0x76;
        case 'E': return 0x9E;
        case 'F': return 0x8E;
        case 'H': case 'X': return 0x6E;
        case 'J': return 0x70;
        case 'L': return 0x1A;
        case 'N': return 0x26;
        case 'P': return 0xCE;
        case 'R': return 0x06;
        case 'T': return 0x1E;
        case 'U': return 0x7A;
        case 'Y': return 0x7C;
        case '-': return 0x04;
        case '#': return 0x36;  // the small "o" of the hundreds ("+15oo")
        default: return 0x00;
    }
}

namespace {
// Right-aligned into n places (spaces in front; a longer text keeps its last n characters).
std::string fit(const std::string& s, size_t n) {
    if (s.size() >= n) return s.substr(s.size() - n);
    return std::string(n - s.size(), ' ') + s;
}

// The digits as the speed window takes them: the last character first.
std::vector<uint8_t> encodePlain(size_t n, const std::string& text) {
    const std::string s = fit(text, n);
    std::vector<uint8_t> out(n, 0);
    for (size_t i = 0; i < n; ++i) out[n - 1 - i] = segmentsOf(s[i]);
    return out;
}

// The other windows are wired differently: each digit's two halves land in neighbouring bytes (n + 1 bytes for n digits).
std::vector<uint8_t> encodeSwapped(size_t n, const std::string& text) {
    std::vector<uint8_t> d = encodePlain(n, text);
    d.push_back(0);
    for (uint8_t& b : d) b = static_cast<uint8_t>((b & 0x0F) << 4 | (b & 0xF0) >> 4);
    for (size_t i = 0; i < n; ++i) {
        d[n - i] = static_cast<uint8_t>((d[n - i] & 0x0F) | (d[n - 1 - i] & 0xF0));
        d[n - 1 - i] = static_cast<uint8_t>(d[n - 1 - i] & 0x0F);
    }
    return d;
}

Report header(uint8_t seq, uint8_t length, uint8_t function) {
    Report r{};
    const uint8_t head[] = {0xF0, 0x00, seq, length, kDevice, kFamily, 0x00, 0x00, function, 0x01, 0x00, 0x00, 0xFF, 0xFF, 0x02, 0x00};
    for (size_t i = 0; i < sizeof head; ++i) r[i] = head[i];
    return r;
}
}  // namespace

Report encodeDisplay(const Display& d, uint8_t seq) {
    const auto spd = encodePlain(3, d.spd);
    const auto hdg = encodeSwapped(3, d.hdg);
    const auto alt = encodeSwapped(5, d.alt);
    const auto vs = encodeSwapped(4, d.vs);
    // the flag bits, by the byte they share with a digit (names of the reference driver)
    uint8_t h0 = 0, h3 = 0, s1 = 0, a0 = 0, a1 = 0, a2 = 0, a3 = 0, a4 = 0, a5 = 0, v0 = 0, v1 = 0, v2 = 0, v3 = 0;
    if (d.machLabel) h3 |= 0x04;
    if (d.spdLabel) h3 |= 0x08;
    if (d.spdDot) h3 |= 0x02;
    if (d.machComma) s1 |= 0x01;
    if (d.hdgLabel) h0 |= 0x80;
    if (d.trkLabel) h0 |= 0x40;
    if (d.latLabel) h0 |= 0x20;
    if (d.hdgDot) h0 |= 0x10;
    if (d.hdgVsLabel) a5 |= 0x08 | 0x04;   // HDG and V/S
    if (d.trkFpaLabel) a5 |= 0x02 | 0x01;  // TRK and FPA
    if (d.altLabel) a4 |= 0x10;
    if (d.altDot) v1 |= 0x10;
    if (d.lvlChLabel) a2 |= 0x10, a3 |= 0x10, a1 |= 0x10;
    if (d.vsLabel) v0 |= 0x40;
    if (d.fpaLabel) v0 |= 0x80;
    if (d.fpaComma) v3 |= 0x10;
    if (d.vsPlus || d.vsMinus) a0 |= 0x10;  // the bar of the sign
    if (d.vsPlus) v2 |= 0x10 | 0x20;        // and its upright: a plus

    Report r = header(seq, 0x31, 0x02);
    r[17] = 0x20;  // 32 bytes of data follow (4 zero bytes, then the windows)
    size_t i = 25;
    r[i++] = spd[2];
    r[i++] = static_cast<uint8_t>(spd[1] | s1);
    r[i++] = spd[0];
    r[i++] = static_cast<uint8_t>(hdg[3] | h3);
    r[i++] = hdg[2];
    r[i++] = hdg[1];
    r[i++] = static_cast<uint8_t>(hdg[0] | h0);
    r[i++] = static_cast<uint8_t>(alt[5] | a5);
    r[i++] = static_cast<uint8_t>(alt[4] | a4);
    r[i++] = static_cast<uint8_t>(alt[3] | a3);
    r[i++] = static_cast<uint8_t>(alt[2] | a2);
    r[i++] = static_cast<uint8_t>(alt[1] | a1);
    r[i++] = static_cast<uint8_t>(alt[0] | vs[4] | a0);
    r[i++] = static_cast<uint8_t>(vs[3] | v3);
    r[i++] = static_cast<uint8_t>(vs[2] | v2);
    r[i++] = static_cast<uint8_t>(vs[1] | v1);
    r[i++] = static_cast<uint8_t>(vs[0] | v0);
    return r;
}

Report encodeCommit(uint8_t seq) { return header(seq, 0x11, 0x03); }

Report encodeInit() {
    Report r{};
    r[0] = 0xF0;
    r[1] = 0x02;
    return r;
}

}  // namespace lr::fcu
