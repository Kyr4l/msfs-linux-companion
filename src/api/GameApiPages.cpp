// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "api/GameApiPages.hpp"

#include <algorithm>
#include <cctype>

namespace lr::api {

using json = nlohmann::json;
using mcdu::Color;
using mcdu::Key;

bool parseColor(const std::string& name, Color& out) {
    static const std::pair<const char*, Color> kNames[] = {
        {"w", Color::White},   {"white", Color::White}, {"c", Color::Cyan},     {"cyan", Color::Cyan},       {"g", Color::Green},
        {"green", Color::Green}, {"a", Color::Amber},   {"amber", Color::Amber}, {"m", Color::Magenta},      {"magenta", Color::Magenta},
        {"r", Color::Red},     {"red", Color::Red},     {"y", Color::Yellow},   {"yellow", Color::Yellow},   {"grey", Color::Grey},
        {"gray", Color::Grey}, {"khaki", Color::Khaki}, {"brown", Color::Brown}};
    for (const auto& [n, c] : kNames)
        if (name == n) {
            out = c;
            return true;
        }
    return false;
}

namespace {

bool goodName(const std::string& s) { return !s.empty() && s.size() <= kMaxNameBytes; }

// Text as the screen can take it: cut at kMaxTextBytes on a character boundary, control characters as spaces.
std::string cleanText(const std::string& s) {
    std::string out = s.substr(0, kMaxTextBytes);
    while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) out.pop_back();  // a cut sequence
    if (!out.empty() && static_cast<unsigned char>(out.back()) >= 0xC0) out.pop_back();
    for (char& c : out)
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) c = ' ';
    return out;
}

bool parseSegment(const json& j, Segment& s, std::string& err) {
    if (!j.is_object()) return err = "a segment is not an object", false;
    const auto num = [&](const char* key, int lo, int hi, int fallback, int& out) {
        const auto it = j.find(key);
        if (it == j.end()) return out = fallback, true;
        if (!it->is_number_integer()) return err = std::string("\"") + key + "\" is not a whole number", false;
        out = std::clamp(it->get<int>(), lo, hi);
        return true;
    };
    if (!num("r", 0, mcdu::kRows - 1, 0, s.row) || !num("x", 0, mcdu::kCols - 1, -1, s.col) || !num("w", 0, mcdu::kCols, 0, s.width)) return false;
    const std::string align = j.value("a", std::string("l"));
    s.align = align == "r" ? Align::Right : align == "c" ? Align::Center : Align::Left;
    if (s.col < 0) s.col = s.align == Align::Right ? mcdu::kCols - 1 : 0;
    s.small = j.value("s", false);
    if (const auto c = j.find("c"); c != j.end()) {
        if (!c->is_string() || !parseColor(c->get<std::string>(), s.color)) return err = "unknown colour", false;
    }
    if (const auto t = j.find("t"); t != j.end() && t->is_string()) s.text = cleanText(t->get<std::string>());
    if (const auto f = j.find("f"); f != j.end()) {
        if (!f->is_string() || !goodName(f->get<std::string>())) return err = "a field name must be 1 to 32 characters", false;
        s.field = f->get<std::string>();
    }
    return true;
}

}  // namespace

bool parsePage(const json& msg, Page& page, std::string& err) {
    const auto rows = msg.find("rows");
    if (rows == msg.end() || !rows->is_array()) return err = "\"rows\" is missing", false;
    if (rows->size() > kMaxSegments) return err = "more than 256 segments", false;
    std::vector<Segment> segments;
    segments.reserve(rows->size());
    for (const auto& j : *rows) {
        Segment s;
        if (!parseSegment(j, s, err)) return false;
        segments.push_back(std::move(s));
    }
    page.segments = std::move(segments);
    return true;
}

bool applyFields(const json& fields, Page& page, std::string& err) {
    if (!fields.is_object()) return err = "\"f\" is not an object", false;
    for (const auto& [name, v] : fields.items()) {
        if (!goodName(name)) return err = "a field name must be 1 to 32 characters", false;
        FieldValue value;
        if (v.is_string()) {
            value.text = cleanText(v.get<std::string>());
        } else if (v.is_number()) {
            value.text = v.is_number_integer() ? std::to_string(v.get<long long>()) : cleanText(v.dump());
        } else if (v.is_array() && !v.empty() && v.size() <= 2 && v[0].is_string()) {
            value.text = cleanText(v[0].get<std::string>());
            Color c;
            if (v.size() == 2) {
                if (!v[1].is_string() || !parseColor(v[1].get<std::string>(), c)) return err = "unknown colour", false;
                value.color = c;
            }
        } else {
            return err = "a field's value is a text, a number or [text, colour]", false;
        }
        const auto it = page.fields.find(name);
        if (it == page.fields.end() && page.fields.size() >= kMaxFields) return err = "more than 256 fields", false;
        page.fields[name] = std::move(value);
    }
    return true;
}

void renderPage(const Page& page, mcdu::Screen& out) {
    out.clear();
    for (const Segment& s : page.segments) {
        std::string text = s.text;
        Color color = s.color;
        if (!s.field.empty()) {
            const auto it = page.fields.find(s.field);
            if (it == page.fields.end()) continue;
            text = it->second.text;
            if (it->second.color) color = *it->second.color;
        }
        std::vector<char32_t> chars = mcdu::decodeUtf8(text);
        if (s.width > 0 && chars.size() > static_cast<size_t>(s.width)) chars.resize(static_cast<size_t>(s.width));
        const int len = static_cast<int>(chars.size());
        int col = s.col;
        if (s.align == Align::Right) col = s.col - len + 1;
        else if (s.align == Align::Center) col = (mcdu::kCols - len) / 2;
        for (int i = 0; i < len; ++i) {
            const int c = col + i;
            if (c < 0 || c >= mcdu::kCols) continue;
            mcdu::Cell& cell = out.at(s.row, c);
            cell.ch = chars[static_cast<size_t>(i)];
            cell.color = color;
            cell.small = s.small;
        }
    }
}

const char* apiKeyName(Key key) {
    static const char* const kLetters[] = {"A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
                                           "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z"};
    static const char* const kDigits[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9"};
    static const char* const kLines[] = {"L1", "L2", "L3", "L4", "L5", "L6", "R1", "R2", "R3", "R4", "R5", "R6"};
    const int k = static_cast<int>(key);
    if (k <= static_cast<int>(Key::R6)) return kLines[k];
    if (key >= Key::A && key <= Key::Z) return kLetters[k - static_cast<int>(Key::A)];
    if (key >= Key::D1 && key <= Key::D9) return kDigits[k - static_cast<int>(Key::D1)];
    switch (key) {
        case Key::Dir: return "DIR";
        case Key::Prog: return "PROG";
        case Key::Perf: return "PERF";
        case Key::Init: return "INIT";
        case Key::Data: return "DATA";
        case Key::Blank1: return "BLANK1";
        case Key::Fpln: return "FPLN";
        case Key::Rad: return "RAD";
        case Key::Fuel: return "FUEL";
        case Key::Sec: return "SEC";
        case Key::Atc: return "ATC";
        case Key::Airport: return "AIRPORT";
        case Key::Blank2: return "BLANK2";
        case Key::LeftArrow: return "LEFT";
        case Key::UpArrow: return "UP";
        case Key::RightArrow: return "RIGHT";
        case Key::DownArrow: return "DOWN";
        case Key::Dot: return ".";
        case Key::D0: return "0";
        case Key::PlusMinus: return "+/-";
        case Key::Slash: return "/";
        case Key::Space: return "SP";
        case Key::Ovfy: return "OVFY";
        case Key::Clr: return "CLR";
        default: return "";  // BRT, DIM, MCDU MENU
    }
}

std::string cleanAppName(const std::string& name) {
    std::string out;
    for (char c : name) {
        if (out.size() >= 24) break;
        if (c >= 0x20 && c < 0x7f) out += c;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    return out;
}

bool parseFcu(const nlohmann::json& msg, std::optional<fcu::AppView>& out, std::string& err) {
    if (msg.value("off", false)) {
        out.reset();
        return true;
    }
    fcu::AppView v;
    const struct {
        const char* key;
        size_t width;
        std::string fcu::AppView::*field;
    } displays[] = {{"spd", 3, &fcu::AppView::spd}, {"hdg", 3, &fcu::AppView::hdg}, {"alt", 5, &fcu::AppView::alt}, {"vs", 4, &fcu::AppView::vs}};
    for (const auto& d : displays) {
        const std::string text = msg.value(d.key, std::string());
        if (text.size() > d.width) {
            err = std::string("\"") + d.key + "\" is longer than " + std::to_string(d.width) + " characters";
            return false;
        }
        for (char c : text)
            if (c != ' ' && !fcu::segmentsOf(static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c))) {
                err = std::string("\"") + d.key + "\" has a character the FCU cannot show";
                return false;
            }
        v.*d.field = fcu::appText(text, d.width);
    }
    const std::string sign = msg.value("sign", std::string());
    if (sign != "" && sign != "+" && sign != "-") {
        err = "\"sign\" is \"+\", \"-\" or \"\"";
        return false;
    }
    v.vsSign = sign == "+" ? 1 : sign == "-" ? -1 : 0;
    for (const char* list : {"lamps", "flash"}) {
        const nlohmann::json names = msg.value(list, nlohmann::json::array());
        if (!names.is_array()) throw nlohmann::json::type_error::create(302, std::string(list) + " must be an array", nullptr);
        uint8_t bits = 0;
        for (const auto& n : names) {
            const uint8_t bit = fcu::appLampBit(n.get<std::string>());
            if (!bit) {
                err = std::string("unknown lamp in \"") + list + "\" (loc, ap1, ap2, athr, exped, appr)";
                return false;
            }
            bits |= bit;
        }
        (std::string(list) == "lamps" ? v.lamps : v.flash) = bits;
    }
    out = v;
    return true;
}

}  // namespace lr::api
