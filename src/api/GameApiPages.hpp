// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The pages a program shows on the MCDU through the Game API: a template sent once (text at places on the 24 x 14 screen, some of it
// fields), then only the fields' values when they change. Plain logic, no sockets: GameApi.cpp feeds it, tests/game_api.cpp checks it.
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "fcu/FcuApp.hpp"
#include "mcdu/McduProtocol.hpp"

namespace lr::api {

inline constexpr size_t kMaxPages = 32;          // per program
inline constexpr size_t kMaxSegments = 256;      // per page
inline constexpr size_t kMaxFields = 256;        // per page
inline constexpr size_t kMaxNameBytes = 32;      // a page or field name
inline constexpr size_t kMaxTextBytes = 96;      // a text or a field's value (UTF-8; the screen is 24 characters wide anyway)

enum class Align { Left, Right, Center };

struct Segment {
    int row = 0, col = 0;  // Right: the column it ends at (default the last one); Center: col is ignored
    Align align = Align::Left;
    bool small = false;
    mcdu::Color color = mcdu::Color::White;
    int width = 0;         // at most this many characters (0: up to the edge)
    std::string text;      // shown as it is, or
    std::string field;     // the value of this field
};

struct FieldValue {
    std::string text;
    std::optional<mcdu::Color> color;  // replaces the segment's colour
};

struct Page {
    std::vector<Segment> segments;
    std::map<std::string, FieldValue> fields;
};

// "w" white, "c" cyan, "g" green, "a" amber, "m" magenta, "r" red, "y" yellow, and "grey", "khaki", "brown" (whole names work too).
bool parseColor(const std::string& name, mcdu::Color& out);
// {"t":"page","id":..,"rows":[segment, ...]}: the template (its fields keep the values they had). False and `err` when malformed.
bool parsePage(const nlohmann::json& msg, Page& page, std::string& err);
// {"t":"set","page":..,"f":{"name":"text" | ["text","colour"], ...}}: the values. False and `err` when malformed.
bool applyFields(const nlohmann::json& fields, Page& page, std::string& err);
void renderPage(const Page& page, mcdu::Screen& out);
// {"t":"fcu","spd":..,"hdg":..,"alt":..,"vs":..,"sign":"+"|"-","lamps":[..],"flash":[..]}, or {"t":"fcu","off":true} (nullopt):
// what the program shows on the FCU. False and `err` when malformed.
bool parseFcu(const nlohmann::json& msg, std::optional<fcu::AppView>& out, std::string& err);

// The key's name in the protocol ("L1", "DIR", "A", "CLR" ...); "" for BRT and DIM (the companion's own) and MCDU MENU.
const char* apiKeyName(mcdu::Key key);
// What a program may call itself: printable ASCII, at most 24 characters, never empty ("" when nothing is left).
std::string cleanAppName(const std::string& name);

}  // namespace lr::api
