// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// What the two page styles share (McduPages.cpp: the classic pages, McduPagesAirbus.cpp: the Airbus ones). Not for other files.
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <sstream>
#include <string>

#include "mcdu/McduPages.hpp"

namespace lr::mcdu {

namespace pages {
inline constexpr size_t kTypedEcho = 22;
inline constexpr size_t kDisksPerPage = 5;

// Upper case, accented letters as their plain capital ("Café" -> "CAFE"): the unit has no accented letters.
inline std::string upper(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char32_t ch : decodeUtf8(s)) {
        ch = foldToAscii(ch);
        if (ch < 0x80) { out.push_back(static_cast<char>(std::toupper(static_cast<int>(ch)))); continue; }
        if (ch < 0x800) { out.push_back(static_cast<char>(0xc0 | (ch >> 6))); out.push_back(static_cast<char>(0x80 | (ch & 0x3f))); continue; }
        if (ch < 0x10000) { out.push_back(static_cast<char>(0xe0 | (ch >> 12))); }
        else { out.push_back(static_cast<char>(0xf0 | (ch >> 18))); out.push_back(static_cast<char>(0x80 | ((ch >> 12) & 0x3f))); }
        out.push_back(static_cast<char>(0x80 | ((ch >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (ch & 0x3f)));
    }
    return out;
}

inline std::string fit(const std::string& s, size_t width) {
    const std::vector<char32_t> chars = decodeUtf8(s);
    if (chars.size() <= width) return s;
    std::string out;
    for (size_t i = 0; i < width; ++i) out += chars[i] < 0x80 ? static_cast<char>(chars[i]) : '?';
    return out;
}

// A line too long for its place, as a ticker: `step` counts the ticks since it first showed. It rests at its start for kTickerRest
// ticks, then moves left one character a tick, followed by three spaces and its start again, until it is back at its start.
inline constexpr int kTickerRest = 5;
inline constexpr int kTickerMs = 400;
inline std::string ticker(const std::string& s, size_t width, long step) {
    std::vector<char32_t> chars = decodeUtf8(s);
    if (chars.size() <= width) return s;
    chars.insert(chars.end(), {U' ', U' ', U' '});
    const long cycle = kTickerRest + static_cast<long>(chars.size());
    const long t = std::max(step, 0L) % cycle;
    const size_t offset = t < kTickerRest ? 0 : static_cast<size_t>(t - kTickerRest);
    std::string out;
    for (size_t i = 0; i < width; ++i) {
        const char32_t c = chars[(offset + i) % chars.size()];
        out += c < 0x80 ? static_cast<char>(c) : '?';
    }
    return out;
}

inline std::string format(const char* pattern, double v) {
    char buf[32];
    snprintf(buf, sizeof buf, pattern, v);
    return buf;
}

inline std::string two(int v) {
    char buf[16];
    snprintf(buf, sizeof buf, "%02d", v);
    return buf;
}

inline std::string sizeText(double gb) { return gb >= 1024.0 ? format("%.1f TB", gb / 1024.0) : format("%.0f GB", gb); }

inline Color colorNamed(const std::string& name) {
    if (name == "amber") return Color::Amber;
    if (name == "red") return Color::Red;
    if (name == "yellow") return Color::Yellow;
    if (name == "cyan") return Color::Cyan;
    if (name == "white") return Color::White;
    if (name == "magenta") return Color::Magenta;
    return Color::Green;
}

inline std::string barText(int percent, int width) {
    const int filled = std::clamp(static_cast<int>(std::lround(percent * width / 100.0)), 0, width);
    return std::string(static_cast<size_t>(filled), '|') + std::string(static_cast<size_t>(width - filled), '.');
}

// A task without a percentage: a block that goes from one side to the other and back, one character per step.
inline std::string slidingBar(long step, int width) {
    const int block = std::min(5, width), travel = width - block;
    const int at = travel > 0 ? static_cast<int>(step % (2L * travel)) : 0;
    std::string bar(static_cast<size_t>(width), '.');
    bar.replace(static_cast<size_t>(at <= travel ? at : 2 * travel - at), static_cast<size_t>(block), static_cast<size_t>(block), '|');
    return bar;
}

inline std::string taskBar(int percent, int width) {
    if (percent >= 0) return barText(percent, width);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    return slidingBar(static_cast<long>(ms / kTickerMs), width);
}

inline std::string taskPercent(int percent) { return percent < 0 ? "--%" : std::to_string(percent) + "%"; }

// a METAR wrapped between words, small and cyan, from one row to another
inline void putWrapped(Screen& s, const std::string& text, int row, int lastRow) {
    std::string line, word;
    std::istringstream words(text);
    while (words >> word && row <= lastRow) {
        if (!line.empty() && line.size() + 1 + word.size() > static_cast<size_t>(kCols)) {
            s.put(row++, 0, line, Color::Cyan, true);
            line.clear();
        }
        line += (line.empty() ? "" : " ") + word;
    }
    if (row <= lastRow && !line.empty()) s.put(row, 0, line, Color::Cyan, true);
}
}  // namespace pages

struct PageHost::Frame {
    Screen screen;
    SideLabels labels;
    std::array<std::function<void()>, 12> actions;

    void left(int line, const std::string& label, std::function<void()> fn, Color c = Color::Cyan) {
        screen.put(line * 2, 0, "<" + pages::fit(pages::upper(label), 11), c);
        side(line - 1, label, std::move(fn));
    }
    void right(int line, const std::string& label, std::function<void()> fn, Color c = Color::Cyan) {
        screen.putRight(line * 2, pages::fit(pages::upper(label), 11) + ">", c);
        side(line + 5, label, std::move(fn));
    }
    void side(int index, const std::string& label, std::function<void()> fn) {
        labels[static_cast<size_t>(index)] = label;
        actions[static_cast<size_t>(index)] = std::move(fn);
    }
    void tag(int line, const std::string& text) { screen.put(line * 2 - 1, 0, pages::fit(text, 24), Color::White, true); }
};

}  // namespace lr::mcdu
