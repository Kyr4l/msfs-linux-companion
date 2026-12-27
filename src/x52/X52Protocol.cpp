// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "x52/X52Protocol.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace lr::x52 {

namespace fs = std::filesystem;

bool isX52Product(uint16_t productId) { return productId == 0x0255 || productId == 0x075c || productId == 0x0762; }
bool isPro(uint16_t productId) { return productId == 0x0762; }
const char* productLabel(uint16_t productId) { return isPro(productId) ? "X52 Pro" : "X52"; }

namespace {
// libx52's commands (docs/specs/vendor_api.md)
constexpr uint16_t kMfdBrightness = 0xb1, kLedBrightness = 0xb2, kBlink = 0xb4, kLed = 0xb8;
constexpr uint16_t kClock1 = 0xc0, kClock2 = 0xc1, kClock3 = 0xc2, kDate = 0xc4, kYear = 0xc8;
constexpr uint16_t kShift = 0xfd, kOn = 0x51, kOff = 0x50;
constexpr uint16_t kLineAddr[kLines] = {0xd1, 0xd2, 0xd4}, kClearLine = 0x08;
constexpr uint16_t k24h = 0x8000, kNegative = 0x0400;

uint16_t level(int percent) { return static_cast<uint16_t>((std::clamp(percent, 0, 100) * 128 + 50) / 100); }
}  // namespace

std::string mfdText(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size() && out.size() < static_cast<size_t>(kColumns); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c >= 0x20 && c < 0x7f) out += static_cast<char>(c);
        else if (c >= 0xc0) out += '?';  // the first byte of a UTF-8 character: one '?' for all of it
        else if (c < 0x80) out += ' ';   // a control character
    }
    return out;
}

std::vector<Command> encodeLine(int line, const std::string& text) {
    std::vector<Command> out;
    if (line < 0 || line >= kLines) return out;
    std::string t = mfdText(text);
    while (!t.empty() && t.back() == ' ') t.pop_back();
    if (t.size() % 2) t += ' ';
    out.push_back({static_cast<uint16_t>(kLineAddr[line] | kClearLine), 0});
    for (size_t i = 0; i < t.size(); i += 2)
        out.push_back({kLineAddr[line], static_cast<uint16_t>(static_cast<unsigned char>(t[i + 1]) << 8 | static_cast<unsigned char>(t[i]))});
    return out;
}

Command mfdBrightness(int percent) { return {kMfdBrightness, level(percent)}; }
Command ledBrightness(int percent) { return {kLedBrightness, level(percent)}; }
Command shiftIndicator(bool on) { return {kShift, on ? kOn : kOff}; }
Command blink(bool on) { return {kBlink, on ? kOn : kOff}; }

Command clock1(int hour, int minute) {
    return {kClock1, static_cast<uint16_t>(k24h | (std::clamp(hour, 0, 23) << 8) | std::clamp(minute, 0, 59))};
}

Command clockOffset(int which, int minutes) {
    const int m = std::clamp(minutes, -1023, 1023);
    return {which == 3 ? kClock3 : kClock2, static_cast<uint16_t>(k24h | (m < 0 ? kNegative : 0) | std::abs(m))};
}

Command date(int day, int month) { return {kDate, static_cast<uint16_t>(std::clamp(month, 1, 12) << 8 | std::clamp(day, 1, 31))}; }
Command year(int y) { return {kYear, static_cast<uint16_t>(((y % 100) + 100) % 100)}; }

Command led(int number, bool on) { return {kLed, static_cast<uint16_t>(std::clamp(number, 1, 20) << 8 | (on ? 1 : 0))}; }

const std::vector<ProLed>& proLeds() {
    static const std::vector<ProLed> leds = {
        {"fire", "FIRE", 1, 0},        {"a", "A", 2, 3},     {"b", "B", 4, 5},     {"d", "D", 6, 7},   {"e", "E", 8, 9},
        {"t1", "T1/T2", 10, 11},       {"t2", "T3/T4", 12, 13}, {"t3", "T5/T6", 14, 15}, {"pov", "POV 2", 16, 17},
        {"clutch", "Clutch (i)", 18, 19}, {"throttle", "Throttle", 20, 0},
    };
    return leds;
}

std::vector<Command> ledColor(const ProLed& l, LedColor c) {
    if (!l.green) return {led(l.red, c != LedColor::Off)};
    const bool red = c == LedColor::Red || c == LedColor::Amber, green = c == LedColor::Green || c == LedColor::Amber;
    return {led(l.red, red), led(l.green, green)};
}

const char* colorId(LedColor c) {
    switch (c) {
        case LedColor::Red: return "red";
        case LedColor::Amber: return "amber";
        case LedColor::Green: return "green";
        default: return "off";
    }
}

std::optional<LedColor> colorFromId(const std::string& id) {
    for (LedColor c : {LedColor::Off, LedColor::Red, LedColor::Amber, LedColor::Green})
        if (id == colorId(c)) return c;
    return std::nullopt;
}

// ---------------------------------------------------------------- the mini stick

namespace {
constexpr int kOnLow = 3, kOnHigh = 13, kOffLow = 6, kOffHigh = 10;
}

std::vector<NavEvent> Stick::update(int axis, int value) {
    if (axis == kAbsStickX) x_ = value;
    else if (axis == kAbsStickY) y_ = value;
    else return {};
    std::vector<NavEvent> out;
    if (held_) {
        const bool sideways = *held_ == Nav::Left || *held_ == Nav::Right;
        const int v = sideways ? x_ : y_;
        if (v < kOffLow || v > kOffHigh) return out;  // still pushed
        out.push_back({*held_, false});
        held_.reset();
    }
    const int dx = x_ <= kOnLow || x_ >= kOnHigh ? x_ - 8 : 0;
    const int dy = y_ <= kOnLow || y_ >= kOnHigh ? y_ - 8 : 0;
    if (!dx && !dy) return out;
    if (std::abs(dy) >= std::abs(dx)) held_ = dy < 0 ? Nav::Up : Nav::Down;
    else held_ = dx < 0 ? Nav::Left : Nav::Right;
    out.push_back({*held_, true});
    return out;
}

// ---------------------------------------------------------------- finding a unit

namespace {
std::string readLine(const fs::path& p) {
    std::ifstream f(p);
    std::string s;
    std::getline(f, s);
    return s;
}
}  // namespace

std::optional<Unit> findUnit(const std::string& sysRoot) {
    const fs::path root = sysRoot.empty() ? fs::path("/sys") : fs::path(sysRoot);
    std::error_code ec;
    std::vector<fs::path> devices;
    for (const auto& e : fs::directory_iterator(root / "bus/usb/devices", ec)) devices.push_back(e.path());
    std::sort(devices.begin(), devices.end());
    for (const fs::path& d : devices) {
        const std::string vendor = readLine(d / "idVendor"), product = readLine(d / "idProduct");
        if (vendor.empty() || product.empty()) continue;
        const unsigned long v = std::strtoul(vendor.c_str(), nullptr, 16), p = std::strtoul(product.c_str(), nullptr, 16);
        if (v != kVendorId || !isX52Product(static_cast<uint16_t>(p))) continue;
        const int bus = std::atoi(readLine(d / "busnum").c_str()), dev = std::atoi(readLine(d / "devnum").c_str());
        if (bus <= 0 || dev <= 0) continue;
        Unit u;
        char path[64];
        std::snprintf(path, sizeof path, "/dev/bus/usb/%03d/%03d", bus, dev);
        u.usbPath = path;
        u.productId = static_cast<uint16_t>(p);
        // its joystick's event node: the input device whose sysfs path goes through this USB device
        const std::string name = "/" + d.filename().string() + "/";
        std::vector<fs::path> events;
        for (const auto& e : fs::directory_iterator(root / "class/input", ec))
            if (e.path().filename().string().rfind("event", 0) == 0) events.push_back(e.path());
        std::sort(events.begin(), events.end());
        for (const fs::path& e : events) {
            const std::string real = fs::weakly_canonical(e, ec).string();
            if (real.find(name) != std::string::npos) {
                u.eventPath = "/dev/input/" + e.filename().string();
                break;
            }
        }
        if (u.eventPath.empty()) continue;  // not ready yet (the input node comes a moment after the USB device)
        return u;
    }
    return std::nullopt;
}

}  // namespace lr::x52
