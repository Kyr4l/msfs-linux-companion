// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The MCDU page: a panel laid out like the real unit, what its side keys do, and the unit's settings.
#include "ui/Ui.hpp"
#include "ui/UiCommon.hpp"
#include "ui/Theme.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <map>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "app/Paths.hpp"
#include "desktop/DesktopService.hpp"
#include "mcdu/GlyphLearn.hpp"
#include "mcdu/McduPages.hpp"

namespace lr::app {

using namespace uidetail;

namespace {
ImU32 cellColor(mcdu::Color c) {
    switch (c) {
        case mcdu::Color::Black: return IM_COL32(60, 60, 60, 255);
        case mcdu::Color::Amber: return IM_COL32(255, 165, 0, 255);
        case mcdu::Color::White: return IM_COL32(240, 240, 240, 255);
        case mcdu::Color::Cyan: return IM_COL32(0, 225, 255, 255);
        case mcdu::Color::Green: return IM_COL32(60, 255, 90, 255);
        case mcdu::Color::Magenta: return IM_COL32(255, 80, 255, 255);
        case mcdu::Color::Red: return IM_COL32(255, 60, 60, 255);
        case mcdu::Color::Yellow: return IM_COL32(255, 240, 60, 255);
        case mcdu::Color::Brown: return IM_COL32(170, 110, 60, 255);
        case mcdu::Color::Grey: return IM_COL32(140, 140, 140, 255);
        case mcdu::Color::Khaki: return IM_COL32(190, 180, 120, 255);
    }
    return IM_COL32_WHITE;
}

// Automatic brightness: the screen, keys and lights levels against the room light, four points each to drag up or down.
// pick: the curve whose points can be dragged; drag: the point held; reset: Reset was clicked. True when a level changed.
bool drawBrightnessCurves(desktop::McduConfig& cfg, int room, int& pick, int& drag, bool& reset, float fs) {
    struct Curve { const char* name; std::array<int, 4>* points; int lowest; ImU32 color; };
    const Curve curves[3] = {{"Screen", &cfg.autoScreen, 5, IM_COL32(95, 163, 255, 255)},
                             {"Keys", &cfg.autoKeys, 0, IM_COL32(102, 209, 122, 255)},
                             {"Lights", &cfg.autoLeds, 0, IM_COL32(224, 133, 90, 255)}};
    pick = std::clamp(pick, 0, 2);
    bool changed = false;
    for (int i = 0; i < 3; ++i) {
        const Curve& c = curves[i];
        char label[48];
        if (room >= 0) std::snprintf(label, sizeof label, "%s  %d %%##curve%d", c.name, desktop::curveAt(*c.points, room), i);
        else std::snprintf(label, sizeof label, "%s##curve%d", c.name, i);
        if (i) ImGui::SameLine();
        ImVec4 col = ImGui::ColorConvertU32ToFloat4(c.color);
        ImGui::PushStyleColor(ImGuiCol_Button, pick == i ? ImVec4(col.x, col.y, col.z, 0.30f) : ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(col.x, col.y, col.z, 0.45f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(col.x, col.y, col.z, 0.60f));
        ImGui::PushStyleColor(ImGuiCol_Text, pick == i ? ImGui::GetStyleColorVec4(ImGuiCol_Text) : col);  // the legend
        if (ImGui::Button(label)) pick = i;
        ImGui::PopStyleColor(4);
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset##curves")) {
        const desktop::McduConfig d;
        cfg.autoScreen = d.autoScreen;
        cfg.autoKeys = d.autoKeys;
        cfg.autoLeds = d.autoLeds;
        changed = reset = true;
    }

    const float width = std::min(ImGui::GetContentRegionAvail().x, fs * 32), height = fs * 12;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##curves", ImVec2(width, height));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float left = origin.x + fs * 3, right = origin.x + width - fs, top = origin.y + fs * 0.8f, bottom = origin.y + height - fs * 1.8f;
    auto px = [&](int i) { return left + (right - left) * i / (desktop::kCurvePoints - 1); };
    auto py = [&](int v) { return bottom - (bottom - top) * v / 100.f; };
    const ImU32 grid = IM_COL32(255, 255, 255, 18), ink = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    dl->AddRectFilled(origin, ImVec2(origin.x + width, origin.y + height), IM_COL32(0, 0, 0, 70), fs * 0.5f);
    for (int v = 0; v <= 100; v += 25) dl->AddLine(ImVec2(left, py(v)), ImVec2(right, py(v)), grid);
    for (int v : {0, 50, 100}) {
        char t[8];
        std::snprintf(t, sizeof t, "%d%%", v);
        dl->AddText(ImVec2(left - ImGui::CalcTextSize(t).x - fs * 0.4f, py(v) - fs * 0.5f), ink, t);
    }
    const char* rooms[4] = {"Dark", "Dim", "Lit", "Bright"};
    for (int i = 0; i < 4; ++i) {
        const float w = ImGui::CalcTextSize(rooms[i]).x;
        const float x = i == 0 ? px(i) : i == 3 ? px(i) - w : px(i) - w / 2;
        dl->AddText(ImVec2(x, bottom + fs * 0.4f), ink, rooms[i]);
    }
    if (room >= 0) {  // the room light now, dashed
        const float x = left + (right - left) * std::clamp(room, 0, 100) / 100.f;
        for (float y = top; y < bottom; y += fs * 0.6f) dl->AddLine(ImVec2(x, y), ImVec2(x, std::min(y + fs * 0.3f, bottom)), IM_COL32(229, 199, 107, 255), 1.5f);
    }
    for (int k = 0; k < 3; ++k) {  // the picked curve last, on top
        const int i = (pick + 1 + k) % 3;
        ImVec2 pts[4];
        for (int j = 0; j < 4; ++j) pts[j] = ImVec2(px(j), py((*curves[i].points)[j]));
        dl->AddPolyline(pts, 4, curves[i].color, ImDrawFlags_None, i == pick ? 3.5f : 1.5f);
    }

    // the point under the mouse: of the picked curve first, else of any curve (which picks it)
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    auto near = [&](int i) {
        int best = -1;
        float bestD = fs * 0.9f;
        for (int j = 0; j < 4; ++j) {
            const float d = std::hypot(mouse.x - px(j), mouse.y - py((*curves[i].points)[j]));
            if (d < bestD) { bestD = d; best = j; }
        }
        return best;
    };
    int hoverCurve = pick, hoverPoint = ImGui::IsItemHovered() ? near(pick) : -1;
    for (int i = 0; i < 3 && hoverPoint < 0 && ImGui::IsItemHovered(); ++i)
        if (i != pick && (hoverPoint = near(i)) >= 0) hoverCurve = i;
    if (ImGui::IsItemActivated()) {
        drag = hoverPoint;
        if (hoverPoint >= 0) pick = hoverCurve;
    }
    if (!ImGui::IsItemActive()) drag = -1;
    if (drag >= 0) {
        const Curve& c = curves[pick];
        const int v = std::clamp(static_cast<int>(std::lround((bottom - mouse.y) / (bottom - top) * 100.f)), c.lowest, 100);
        if ((*c.points)[drag] != v) { (*c.points)[drag] = v; changed = true; }
    }
    if (drag >= 0 || hoverPoint >= 0) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        const int i = drag >= 0 ? pick : hoverCurve, j = drag >= 0 ? drag : hoverPoint;
        ImGui::SetTooltip("%s  %s  %d %%", curves[i].name, rooms[j], (*curves[i].points)[j]);
    }
    for (int j = 0; j < 4; ++j) {
        const ImVec2 p(px(j), py((*curves[pick].points)[j]));
        dl->AddCircleFilled(p, fs * 0.45f, IM_COL32(15, 18, 23, 255));
        dl->AddCircleFilled(p, fs * (drag == j ? 0.38f : 0.32f), curves[pick].color);
    }
    return changed;
}

// The UI font has no arrows or box: the same symbols in plain characters.
std::string cellText(char32_t ch) {
    switch (ch) {
        case 0x2190: return "<";
        case 0x2192: return ">";
        case 0x2191: return "^";
        case 0x2193: return "v";
        case 0x2610: return "#";
        case 0xb0: return "\xc2\xb0";
        default: return ch >= 0x20 && ch < 0x7f ? std::string(1, static_cast<char>(ch)) : std::string("?");
    }
}

enum class KeyShape { Side, Page, Letter, Digit };

struct PanelKey {
    mcdu::Key key;
    const char* label;
    float x, y, w, h;  // millimetres from the top left of the keypad, as in data/a32nx_keypads.json
    KeyShape shape;
};

using K = mcdu::Key;
constexpr float kSideW = 10.1f, kSideH = 6.5f, kPageW = 17.3f, kPageH = 8.9f, kAlphaW = 11.3f, kAlphaH = 10.9f, kDigit = 10.4f;
// Where the keys are on the unit. BRT, DIM and the two blank keys are not in the aircraft's data: they sit where the order of the keys in the USB report puts them.
const PanelKey kPanelKeys[] = {
    {K::L1, "", 0, 0, kSideW, kSideH, KeyShape::Side}, {K::L2, "", 0, 12.6f, kSideW, kSideH, KeyShape::Side}, {K::L3, "", 0, 25.9f, kSideW, kSideH, KeyShape::Side},
    {K::L4, "", 0, 39.2f, kSideW, kSideH, KeyShape::Side}, {K::L5, "", 0, 52.4f, kSideW, kSideH, KeyShape::Side}, {K::L6, "", 0, 66.5f, kSideW, kSideH, KeyShape::Side},
    {K::R1, "", 146.1f, 0, kSideW, kSideH, KeyShape::Side}, {K::R2, "", 146.1f, 12.6f, kSideW, kSideH, KeyShape::Side}, {K::R3, "", 146.1f, 25.9f, kSideW, kSideH, KeyShape::Side},
    {K::R4, "", 146.1f, 39.2f, kSideW, kSideH, KeyShape::Side}, {K::R5, "", 146.1f, 52.4f, kSideW, kSideH, KeyShape::Side}, {K::R6, "", 146.1f, 66.5f, kSideW, kSideH, KeyShape::Side},
    {K::Dir, "DIR", 15.1f, 92.3f, kPageW, kPageH, KeyShape::Page}, {K::Prog, "PROG", 34.2f, 92.3f, kPageW, kPageH, KeyShape::Page}, {K::Perf, "PERF", 53.4f, 92.3f, kPageW, kPageH, KeyShape::Page},
    {K::Init, "INIT", 72.5f, 92.3f, kPageW, kPageH, KeyShape::Page}, {K::Data, "DATA", 91.7f, 92.3f, kPageW, kPageH, KeyShape::Page}, {K::Blank1, "", 110.8f, 92.3f, kPageW, kPageH, KeyShape::Page},
    {K::Brt, "BRT", 129.7f, 92.3f, kPageW, kPageH, KeyShape::Page},
    {K::Fpln, "F-PLN", 15.1f, 105.5f, kPageW, kPageH, KeyShape::Page}, {K::Rad, "RAD\nNAV", 34.2f, 105.5f, kPageW, kPageH, KeyShape::Page}, {K::Fuel, "FUEL\nPRED", 53.4f, 105.5f, kPageW, kPageH, KeyShape::Page},
    {K::Sec, "SEC\nF-PLN", 72.5f, 105.5f, kPageW, kPageH, KeyShape::Page}, {K::Atc, "ATC\nCOMM", 91.7f, 105.5f, kPageW, kPageH, KeyShape::Page}, {K::Menu, "MCDU\nMENU", 110.8f, 105.5f, kPageW, kPageH, KeyShape::Page},
    {K::Dim, "DIM", 129.7f, 105.5f, kPageW, kPageH, KeyShape::Page},
    {K::Airport, "AIR\nPORT", 15.1f, 118.4f, kPageW, kPageH, KeyShape::Page}, {K::Blank2, "", 34.2f, 118.4f, kPageW, kPageH, KeyShape::Page},
    {K::LeftArrow, "<", 15.1f, 132.0f, kPageW, kPageH, KeyShape::Page}, {K::UpArrow, "^", 34.2f, 131.9f, kPageW, kPageH, KeyShape::Page},
    {K::RightArrow, ">", 15.1f, 144.9f, kPageW, kPageH, KeyShape::Page}, {K::DownArrow, "v", 34.2f, 144.9f, kPageW, kPageH, KeyShape::Page},
    {K::A, "A", 65.9f, 124.2f, kAlphaW, kAlphaH, KeyShape::Letter}, {K::B, "B", 81.9f, 124.2f, kAlphaW, kAlphaH, KeyShape::Letter}, {K::C, "C", 97.9f, 124.2f, kAlphaW, kAlphaH, KeyShape::Letter},
    {K::D, "D", 113.8f, 124.2f, kAlphaW, kAlphaH, KeyShape::Letter}, {K::E, "E", 129.7f, 124.2f, kAlphaW, kAlphaH, KeyShape::Letter},
    {K::F, "F", 65.9f, 138.9f, kAlphaW, kAlphaH, KeyShape::Letter}, {K::G, "G", 81.9f, 138.9f, kAlphaW, kAlphaH, KeyShape::Letter}, {K::H, "H", 97.9f, 138.9f, kAlphaW, kAlphaH, KeyShape::Letter},
    {K::I, "I", 113.8f, 138.9f, kAlphaW, kAlphaH, KeyShape::Letter}, {K::J, "J", 129.7f, 138.9f, kAlphaW, kAlphaH, KeyShape::Letter},
    {K::K, "K", 65.9f, 155.5f, kAlphaW, kAlphaH, KeyShape::Letter}, {K::L, "L", 81.9f, 155.5f, kAlphaW, kAlphaH, KeyShape::Letter}, {K::M, "M", 97.9f, 155.5f, kAlphaW, kAlphaH, KeyShape::Letter},
    {K::N, "N", 113.8f, 155.5f, kAlphaW, kAlphaH, KeyShape::Letter}, {K::O, "O", 129.7f, 155.5f, kAlphaW, kAlphaH, KeyShape::Letter},
    {K::P, "P", 65.9f, 171.6f, kAlphaW, kAlphaH, KeyShape::Letter}, {K::Q, "Q", 81.9f, 171.6f, kAlphaW, kAlphaH, KeyShape::Letter}, {K::R, "R", 97.9f, 171.6f, kAlphaW, kAlphaH, KeyShape::Letter},
    {K::S, "S", 113.8f, 171.6f, kAlphaW, kAlphaH, KeyShape::Letter}, {K::T, "T", 129.7f, 171.6f, kAlphaW, kAlphaH, KeyShape::Letter},
    {K::U, "U", 65.9f, 187.7f, kAlphaW, kAlphaH, KeyShape::Letter}, {K::V, "V", 81.9f, 187.7f, kAlphaW, kAlphaH, KeyShape::Letter}, {K::W, "W", 97.9f, 187.7f, kAlphaW, kAlphaH, KeyShape::Letter},
    {K::X, "X", 113.8f, 187.7f, kAlphaW, kAlphaH, KeyShape::Letter}, {K::Y, "Y", 129.7f, 187.7f, kAlphaW, kAlphaH, KeyShape::Letter},
    {K::Z, "Z", 65.9f, 203.8f, kAlphaW, kAlphaH, KeyShape::Letter}, {K::Slash, "/", 81.9f, 203.8f, kAlphaW, kAlphaH, KeyShape::Letter}, {K::Space, "SP", 97.9f, 203.8f, kAlphaW, kAlphaH, KeyShape::Letter},
    {K::Ovfy, "OVFY", 113.8f, 203.8f, kAlphaW, kAlphaH, KeyShape::Letter}, {K::Clr, "CLR", 129.7f, 203.8f, kAlphaW, kAlphaH, KeyShape::Letter},
    {K::D1, "1", 17.9f, 161.7f, kDigit, kDigit, KeyShape::Digit}, {K::D2, "2", 33.8f, 161.7f, kDigit, kDigit, KeyShape::Digit}, {K::D3, "3", 49.8f, 161.7f, kDigit, kDigit, KeyShape::Digit},
    {K::D4, "4", 17.9f, 175.9f, kDigit, kDigit, KeyShape::Digit}, {K::D5, "5", 33.8f, 175.9f, kDigit, kDigit, KeyShape::Digit}, {K::D6, "6", 49.8f, 175.9f, kDigit, kDigit, KeyShape::Digit},
    {K::D7, "7", 17.9f, 190.2f, kDigit, kDigit, KeyShape::Digit}, {K::D8, "8", 33.8f, 190.2f, kDigit, kDigit, KeyShape::Digit}, {K::D9, "9", 49.8f, 190.2f, kDigit, kDigit, KeyShape::Digit},
    {K::Dot, ".", 17.9f, 204.0f, kDigit, kDigit, KeyShape::Digit}, {K::D0, "0", 33.8f, 204.0f, kDigit, kDigit, KeyShape::Digit}, {K::PlusMinus, "+/-", 49.8f, 204.0f, kDigit, kDigit, KeyShape::Digit},
};

// the lamps, in the order of mcdu::kLamps; "" = the blank one. Their places are approximate.
struct PanelLamp { size_t index; const char* label; float x, y; };
const PanelLamp kPanelLamps[] = {{0, "FAIL", -6.0f, 130}, {2, "MCDU\nMENU", -6.0f, 144}, {1, "FM", -6.0f, 158}, {4, "FM1", 146.0f, 130}, {5, "IND", 146.0f, 144}, {6, "RDY", 146.0f, 158}, {7, "", 146.0f, 172}, {8, "FM2", 146.0f, 186}};

constexpr float kMarginX = 8.0f, kMarginTop = 18.0f, kMarginBottom = 10.0f, kPadW = 156.2f, kPadH = 214.7f;
constexpr float kScreenX = 14.0f, kScreenY = -13.25f, kScreenW = 128.0f, kRowH = 6.6f;

void drawCentered(ImDrawList* dl, ImFont* font, float size, ImVec2 a, ImVec2 b, ImU32 color, const char* text) {
    // line by line: ImGui would keep the lines of a block aligned to the left
    int lines = 1;
    for (const char* c = text; *c; ++c) lines += *c == '\n';
    float y = (a.y + b.y - size * static_cast<float>(lines)) * 0.5f;
    for (const char* start = text;;) {
        const char* end = start;
        while (*end && *end != '\n') ++end;
        const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, start, end);
        dl->AddText(font, size, ImVec2((a.x + b.x - ts.x) * 0.5f, y), color, start, end);
        y += size;
        if (!*end) break;
        start = end + 1;
    }
}
// A character of an MCDU in a cell, as the grid of the Fix page window shows it: the font's own glyph, or a drawn one for the
// symbols the UI font does not have (arrows, the empty box, the delta, the CJ4's diamond).
void drawMcduGlyph(ImDrawList* dl, ImFont* font, float size, ImVec2 a, ImVec2 b, ImU32 color, char32_t ch) {
    const ImVec2 c((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    const float h = size * 0.34f, t = std::max(1.0f, size * 0.09f);
    switch (ch) {
        case 0x2190: case 0x2192: {  // left, right arrow
            const float d = ch == 0x2190 ? -1.f : 1.f;
            dl->AddLine(ImVec2(c.x - d * h, c.y), ImVec2(c.x + d * h, c.y), color, t);
            dl->AddTriangleFilled(ImVec2(c.x + d * h * 1.2f, c.y), ImVec2(c.x + d * h * 0.4f, c.y - h * 0.55f), ImVec2(c.x + d * h * 0.4f, c.y + h * 0.55f), color);
            return;
        }
        case 0x2191: case 0x2193: {  // up, down arrow
            const float d = ch == 0x2191 ? -1.f : 1.f;
            dl->AddLine(ImVec2(c.x, c.y - d * h), ImVec2(c.x, c.y + d * h), color, t);
            dl->AddTriangleFilled(ImVec2(c.x, c.y + d * h * 1.2f), ImVec2(c.x - h * 0.55f, c.y + d * h * 0.4f), ImVec2(c.x + h * 0.55f, c.y + d * h * 0.4f), color);
            return;
        }
        case 0x2610: case 0x25A1:  // the empty box
            dl->AddRect(ImVec2(c.x - h, c.y - h), ImVec2(c.x + h, c.y + h), color, 0.0f, 0, t);
            return;
        case 0x0394:  // delta
            dl->AddTriangle(ImVec2(c.x, c.y - h * 1.1f), ImVec2(c.x - h, c.y + h), ImVec2(c.x + h, c.y + h), color, t);
            return;
        case 0x2B21:  // the CJ4's diamond (TCAS)
            dl->AddQuad(ImVec2(c.x, c.y - h), ImVec2(c.x + h, c.y), ImVec2(c.x, c.y + h), ImVec2(c.x - h, c.y), color, t);
            return;
        default: break;
    }
    const std::string text = mcdu::toUtf8(std::u32string(1, ch));
    const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str());
    dl->AddText(font, size, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), color, text.c_str());
}
}  // namespace

void Ui::drawMcduPanel(float width) {
    mcdu::McduService& svc = ctx_.desktop->mcdu();
    const mcdu::ServiceStatus st = svc.status();
    const float scale = width / (kPadW + kMarginX * 2.0f);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float height = (kPadH + kMarginTop + kMarginBottom) * scale;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    auto at = [&](float x, float y) { return ImVec2(origin.x + (x + kMarginX) * scale, origin.y + (y + kMarginTop) * scale); };

    dl->AddRectFilled(origin, ImVec2(origin.x + width, origin.y + height), IM_COL32(43, 46, 51, 255), 4.0f * scale);
    dl->AddRect(origin, ImVec2(origin.x + width, origin.y + height), IM_COL32(68, 72, 78, 255), 4.0f * scale);

    // the screen
    const ImVec2 sa = at(kScreenX, kScreenY), sb = at(kScreenX + kScreenW, kScreenY + kRowH * mcdu::kRows);
    dl->AddRectFilled(sa, sb, IM_COL32(5, 6, 8, 255), 1.5f * scale);
    const mcdu::Screen screen = svc.screen();
    const float cellW = kScreenW * scale / mcdu::kCols, cellH = kRowH * scale;
    for (int r = 0; r < mcdu::kRows; ++r)
        for (int c = 0; c < mcdu::kCols; ++c) {
            const mcdu::Cell& cell = screen.at(r, c);
            if (cell.ch == U' ') continue;
            const std::string text = cellText(cell.ch);
            const float size = cellH * (cell.small ? 0.72f : 0.95f);
            const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str());
            dl->AddText(font, size, ImVec2(sa.x + c * cellW + (cellW - ts.x) * 0.5f, sa.y + r * cellH + (cellH - ts.y) * 0.5f), cellColor(cell.color), text.c_str());
        }

    // the lamps
    for (const PanelLamp& l : kPanelLamps) {
        const ImVec2 a = at(l.x, l.y), b = at(l.x + 12.5f, l.y + 7.5f);
        const bool lit = st.lamps[l.index];
        dl->AddRectFilled(a, b, lit ? IM_COL32(46, 107, 58, 255) : IM_COL32(38, 41, 45, 255), 1.0f);
        if (*l.label) drawCentered(dl, font, 2.9f * scale, a, b, lit ? IM_COL32(191, 245, 201, 255) : IM_COL32(142, 152, 168, 255), l.label);
    }

    // the keys
    const ImVec2 cursor = ImGui::GetCursorPos();
    for (const PanelKey& k : kPanelKeys) {
        const int index = static_cast<int>(k.key);
        const ImVec2 a = at(k.x, k.y), b = at(k.x + k.w, k.y + k.h);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(index);
        if (ImGui::InvisibleButton("key", ImVec2(b.x - a.x, b.y - a.y))) svc.pressKey(k.key);
        const bool held = ImGui::IsItemActive(), hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        bool live = false;
        if (k.shape == KeyShape::Side) live = !st.sideLabels[static_cast<size_t>(index)].empty();
        const ImU32 fill = held ? IM_COL32(95, 100, 108, 255) : live ? IM_COL32(14, 74, 87, 255) : hovered ? IM_COL32(74, 78, 85, 255) : IM_COL32(59, 63, 69, 255);
        const ImU32 edge = live ? IM_COL32(0, 225, 255, 255) : IM_COL32(85, 89, 95, 255);
        const float round = k.shape == KeyShape::Digit ? (b.x - a.x) * 0.5f : 1.2f * scale;
        dl->AddRectFilled(a, b, fill, round);
        dl->AddRect(a, b, edge, round);
        if (*k.label) {
            const size_t length = std::char_traits<char>::length(k.label);
            const float size = (k.shape == KeyShape::Page ? (length > 5 ? 3.2f : 3.8f) : length > 2 ? 3.2f : 5.2f) * scale;
            drawCentered(dl, font, size, a, b, IM_COL32(242, 243, 244, 255), k.label);
        }
    }
    ImGui::SetCursorPos(cursor);
    ImGui::Dummy(ImVec2(width, height));
}

// "Screen reading": an MCDU read off its pop-out (an iniBuilds Airbus, the CJ4) is read with samples of its characters learned
// on this machine (mcdu/GlyphLearn.hpp). Shown only while such an MCDU is read.
void Ui::drawMcduLearn() {
    mcdu::McduService& svc = ctx_.desktop->mcdu();
    const std::string aircraft = svc.screenReading();
    if (aircraft.empty()) {
        if (mcduFix_.open) svc.releasePage();
        mcduFix_ = McduFix{};
        return;
    }
    const mcdu::SampleFileInfo file = svc.sampleFile();
    const mcdu::McduService::TypingLearn typing = svc.typingLearn();
    if (auto report = svc.takeLearnReport()) {
        auto summary = [&] {
            const int n = report->added + report->replaced;
            return n > 0 ? std::to_string(n) + (n == 1 ? " sample added" : " samples added") : std::string("No new samples");
        };
        if (mcduAsked_ == McduAsked::Undo) {
            mcduLearnResult_ = report->error.empty() ? "Last change undone" : report->error;
            mcduLearnResultOk_ = report->error.empty();
        } else if (mcduAsked_ == McduAsked::Page) {
            McduFix& f = mcduFix_;
            f.waiting = false;
            std::vector<std::u32string> rows;
            if (svc.heldRows(rows)) {  // read again with the new samples
                std::string still;
                for (size_t r = 0; r < rows.size() && r < f.now.size(); ++r) {
                    auto bare = [](const std::u32string& t) { std::u32string o; for (char32_t c : t) if (c != U' ') o += c; return o; };
                    if (bare(f.now[r]) != bare(f.read[r]) && bare(rows[r]) != bare(f.now[r]) && still.empty())
                        still = "Row " + std::to_string(r + 1) + " still reads " + mcdu::toUtf8(rows[r]);
                }
                f.read = f.now = rows;
                f.result = report->error.empty() ? (still.empty() ? summary() : summary() + ". " + still) : report->error;
                f.resultOk = report->error.empty() && still.empty();
            } else {
                f.result = report->error.empty() ? summary() : report->error;
                f.resultOk = report->error.empty();
            }
            if (!report->skipped.empty()) f.result += ". " + report->skipped.front() + (report->skipped.size() > 1 ? " ..." : "");
        }
        mcduAsked_ = McduAsked::None;
    }

    const float fs = ImGui::GetFontSize();
    ImGui::SeparatorText("Screen reading");
    fieldLabel("Samples");
    if (file.known) ImGui::Text("%zu", file.samples);
    else ImGui::TextDisabled("...");
    ImGui::SameLine();
    ImGui::TextDisabled("%s", aircraft.c_str());
    ImGui::SameLine();
    ImGui::BeginDisabled(!file.canUndo || typing.running || mcduAsked_ != McduAsked::None);
    if (ImGui::Button("Undo##learn")) {
        svc.undoLearn();
        mcduAsked_ = McduAsked::Undo;
        mcduLearnResult_.clear();
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Back to the samples before the last change");

    // nothing learned yet for this aircraft: the program learns its letters and digits by typing them in the scratchpad
    if ((file.known && file.samples == 0) || typing.running) {
        fieldLabel("Font");
        if (typing.running) {
            const float progress = typing.steps > 0 ? static_cast<float>(typing.step) / static_cast<float>(typing.steps) : 0.0f;
            const std::string label = typing.steps > 0 ? typing.status + " (" + std::to_string(typing.step + 1) + "/" + std::to_string(typing.steps) + ")" : typing.status;
            ImGui::ProgressBar(progress, ImVec2(fs * 12, 0), label.c_str());
            ImGui::SameLine();
            if (ImGui::Button("Cancel##learnfont")) svc.cancelTypingLearn();
        } else {
            if (ImGui::Button("Learn font")) {
                svc.startTypingLearn();
                mcduLearnResult_.clear();
            }
            ImGui::SameLine();
            ImGui::TextDisabled("Types A-Z, 0-9 in the scratchpad");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Parked, with the MCDU popped out and its scratchpad empty.\nOnly scratchpad keys and CLR are pressed.");
        }
    }
    if (typing.running) mcduTypingSeen_ = true;
    else if (mcduTypingSeen_) {  // it just ended: its last word, once
        mcduTypingSeen_ = false;
        mcduLearnResult_ = typing.status;
        mcduLearnResultOk_ = !typing.failed;
    }

    fieldLabel("Page");
    ImGui::BeginDisabled(typing.running);
    if (ImGui::Button("Fix page")) {
        svc.holdPage();
        mcduFix_ = McduFix{};
        mcduFix_.open = true;
        mcduFix_.openedAt = ImGui::GetTime();
        ImGui::OpenPopup("Fix page");
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("Correct misread text");
    if (!mcduLearnResult_.empty()) {
        fieldLabel("");
        ImGui::TextColored(mcduLearnResultOk_ ? kGreen : kRed, "%s", mcduLearnResult_.c_str());
    }
    drawMcduFixPage();
}

void Ui::drawMcduFixPage() {
    mcdu::McduService& svc = ctx_.desktop->mcdu();
    McduFix& f = mcduFix_;
    bool open = true;
    if (!ImGui::BeginPopupModal("Fix page", &open, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (f.open) {  // closed (Escape, the title bar's cross): the kept picture goes
            svc.releasePage();
            f = McduFix{};
        }
        return;
    }
    const float fs = ImGui::GetFontSize();
    if (!f.rowsIn) {
        std::vector<std::u32string> rows;
        if (svc.heldRows(rows)) {
            f.read = f.now = rows;
            f.rowsIn = true;
            for (size_t r = 0; r < rows.size() && f.row < 0; ++r)
                for (size_t c = 0; c < rows[r].size(); ++c)
                    if (rows[r][c] == U'?') { f.row = static_cast<int>(r), f.col = static_cast<int>(c); break; }  // the first unknown
        }
    }
    if (!f.rowsIn) {
        ImGui::TextDisabled(ImGui::GetTime() - f.openedAt > 3.0 ? "No MCDU pop-out" : "Reading...");
    } else {
        ImGui::TextDisabled("Click a wrong character and type. ? = unknown");
        // the rows with text, a cell per character
        std::vector<int> listed;
        for (size_t r = 0; r < f.read.size(); ++r)
            if (f.read[r].find_first_not_of(U' ') != std::u32string::npos || (r < f.now.size() && f.now[r].find_first_not_of(U' ') != std::u32string::npos))
                listed.push_back(static_cast<int>(r));
        if (f.row < 0 && !listed.empty()) f.row = listed.front(), f.col = 0;
        size_t cols = 0;
        for (const auto& t : f.read) cols = std::max(cols, t.size());
        const float cw = std::round(fs * 0.95f), ch = std::round(fs * 1.35f), gap = 1.0f, labelW = fs * 1.6f;
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const ImVec2 size(labelW + static_cast<float>(cols) * (cw + gap), static_cast<float>(listed.size()) * (ch + gap));
        ImGui::InvisibleButton("##grid", size);
        if (ImGui::IsItemClicked()) {
            const ImVec2 m = ImGui::GetMousePos();
            const int c = static_cast<int>((m.x - origin.x - labelW) / (cw + gap)), i = static_cast<int>((m.y - origin.y) / (ch + gap));
            if (c >= 0 && c < static_cast<int>(cols) && i >= 0 && i < static_cast<int>(listed.size())) f.row = listed[static_cast<size_t>(i)], f.col = c;
        }
        // typing: a character replaces the one at the cursor and moves on; arrows move; Backspace blanks and moves back
        auto setCell = [&](char32_t c) {
            if (f.row < 0 || f.row >= static_cast<int>(f.now.size())) return;
            std::u32string& t = f.now[static_cast<size_t>(f.row)];
            if (f.col >= 0 && f.col < static_cast<int>(t.size())) t[static_cast<size_t>(f.col)] = c;
        };
        auto move = [&](int dc, int dr) {
            f.col = std::clamp(f.col + dc, 0, static_cast<int>(cols) - 1);
            if (dr == 0) return;
            auto it = std::find(listed.begin(), listed.end(), f.row);
            if (it == listed.end()) return;
            const long i = std::clamp<long>((it - listed.begin()) + dr, 0, static_cast<long>(listed.size()) - 1);
            f.row = listed[static_cast<size_t>(i)];
        };
        if (!f.waiting && !ImGui::IsAnyItemActive()) {
            ImGuiIO& io = ImGui::GetIO();
            for (ImWchar w : io.InputQueueCharacters) {
                char32_t c = static_cast<char32_t>(w);
                if (c >= U'a' && c <= U'z') c -= 32;  // the MCDU has capitals only
                if (c < 0x20 || c == 0x7f) continue;
                setCell(c);
                move(1, 0);
            }
            io.InputQueueCharacters.resize(0);
            if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) move(-1, 0);
            if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) move(1, 0);
            if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) move(0, -1);
            if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) move(0, 1);
            if (ImGui::IsKeyPressed(ImGuiKey_Backspace)) { setCell(U' '); move(-1, 0); }
            if (ImGui::IsKeyPressed(ImGuiKey_Delete)) setCell(U' ');
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImFont* font = ImGui::GetFont();
        const ImU32 frame = ImGui::GetColorU32(ImGuiCol_FrameBg), text = ImGui::GetColorU32(ImGuiCol_Text), dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
        const ImU32 changedBg = ImGui::GetColorU32(ImVec4(kYellow.x, kYellow.y, kYellow.z, 0.30f)), unknown = ImGui::GetColorU32(kRed), cursor = ImGui::GetColorU32(kAccent);
        for (size_t i = 0; i < listed.size(); ++i) {
            const int r = listed[i];
            const float y = origin.y + static_cast<float>(i) * (ch + gap);
            char num[16];
            std::snprintf(num, sizeof num, "%d", r + 1);
            const ImVec2 ns = ImGui::CalcTextSize(num);
            dl->AddText(ImVec2(origin.x + labelW - fs * 0.4f - ns.x, y + (ch - ns.y) * 0.5f), dim, num);
            const std::u32string& was = f.read[static_cast<size_t>(r)];
            const std::u32string& is = f.now[static_cast<size_t>(r)];
            for (size_t c = 0; c < cols; ++c) {
                const ImVec2 a(origin.x + labelW + static_cast<float>(c) * (cw + gap), y), b(a.x + cw, a.y + ch);
                const char32_t now = c < is.size() ? is[c] : U' ', before = c < was.size() ? was[c] : U' ';
                dl->AddRectFilled(a, b, now != before ? changedBg : frame, 2.0f);
                if (now == U' ') dl->AddCircleFilled(ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f), 1.2f, dim);
                else drawMcduGlyph(dl, font, fs * 1.05f, a, b, now == U'?' ? unknown : text, now);
                if (r == f.row && static_cast<int>(c) == f.col) dl->AddRect(a, b, cursor, 2.0f, 0, 2.0f);
            }
        }
        // the symbols the keyboard does not have
        ImGui::TextDisabled("Symbols");
        static const char32_t kSymbols[] = {U'☐', U'°', U'←', U'→', U'↑', U'↓', U'Δ', U'⬡'};
        for (size_t i = 0; i < std::size(kSymbols); ++i) {
            ImGui::SameLine();
            ImGui::PushID(static_cast<int>(i));
            const ImVec2 a = ImGui::GetCursorScreenPos();
            if (ImGui::Button("##sym", ImVec2(cw + 6, ch)) && !f.waiting) { setCell(kSymbols[i]); move(1, 0); }
            drawMcduGlyph(dl, font, fs * 1.05f, a, ImVec2(a.x + cw + 6, a.y + ch), text, kSymbols[i]);
            ImGui::PopID();
        }
        if (!f.result.empty()) ImGui::TextColored(f.resultOk ? kGreen : kYellow, "%s", f.result.c_str());
        ImGui::BeginDisabled(f.waiting);
        if (ImGui::Button(f.waiting ? "Learning...##fix" : "Learn##fix")) {
            std::map<int, std::u32string> rows;
            for (int r : listed) rows[r] = f.now[static_cast<size_t>(r)];
            svc.learnPage(std::move(rows));
            mcduAsked_ = McduAsked::Page;
            f.waiting = true;
            f.result.clear();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
    }
    if (ImGui::Button("Close##fix") || !open) {
        svc.releasePage();
        f = McduFix{};
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void Ui::drawMcduTab() {
    if (!ctx_.desktop) return;
    mcduPanelDrawn_ = true;
    mcdu::McduService& svc = ctx_.desktop->mcdu();
    svc.setPanelOpen(true);
    const mcdu::ServiceStatus st = svc.status();
    desktop::McduConfig& cfg = mcduDraft_;  // edited in place, kept by the page's Save (drawPanelsTab)
    const desktop::McduConfig& base = mcduBase_;
    auto apply = [&] { previewPanels(); };

    if (st.deviceOpen) pill(kGreen, ("Connected  " + st.seat).c_str());
    else if (!st.error.empty()) pill(kRed, st.error.c_str());
    else pill(kGrey, "Not connected");
    ImGui::SameLine();
    if (st.simMode) pill(st.simScreen ? kGreen : kYellow, st.simScreen ? "Aircraft screen" : "MSFS running");
    else pill(kGreen, st.owner.empty() ? "Desktop" : st.owner.c_str());
    if (st.sleeping) { ImGui::SameLine(); pill(kGrey, "Asleep"); }
    ImGui::Spacing();

    const float fs = ImGui::GetFontSize();
    const float panelW = std::min(fs * 31, ImGui::GetContentRegionAvail().x * 0.5f);
    ImGui::BeginChild("##mcdu_panel", ImVec2(panelW, 0), ImGuiChildFlags_None);
    drawMcduPanel(panelW - ImGui::GetStyle().ScrollbarSize);
    ImGui::EndChild();
    ImGui::SameLine(0, fs);
    ImGui::BeginChild("##mcdu_settings", ImVec2(0, 0));

    auto choice = [&](const char* label, std::string& value, const std::string& was, std::initializer_list<std::pair<const char*, const char*>> options) {
        fieldLabel(label);
        if (options.size() <= 4) {  // a few choices: side by side
            if (segmented(label, options, value)) apply();
            markChanged(value != was);
            return;
        }
        const char* preview = options.begin()->second;
        for (const auto& [id, text] : options)
            if (value == id) preview = text;
        ImGui::SetNextItemWidth(fs * 14);
        const bool open = ImGui::BeginCombo((std::string("##") + label).c_str(), preview);
        markChanged(value != was);
        if (!open) return;
        for (const auto& [id, text] : options)
            if (ImGui::Selectable(text, value == id)) {
                value = id;
                apply();
            }
        ImGui::EndCombo();
    };
    auto percent = [&](const char* label, int& value, int was, int lowest) {
        fieldLabel(label);
        ImGui::BeginGroup();
        const bool changed = percentField(label, &value, fs * 10);
        ImGui::EndGroup();
        if (changed) {
            value = std::max(value, lowest);
            apply();
        }
        markChanged(value != was);
    };

    tabRow("mcdu_sub", {"Desktop pages", "Flight", "Keys", "Brightness"}, mcduSub_);
    ImGui::Spacing();

    if (mcduSub_ == 0) {  // ---------------------------------------------------------------- Desktop pages
        choice("Style", cfg.pageStyle, base.pageStyle, {{"classic", "Classic"}, {"airbus", "Airbus"}});
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Airbus: laid out like the aircraft's MCDU, with a scratchpad for typing");
        fieldLabel("Font");
        ImGui::SetNextItemWidth(fs * 14);
        const bool fontOpen = ImGui::BeginCombo("##font", cfg.font == "b612" ? "B612" : cfg.font == "aircraft" ? "Aircraft" : "Built-in");
        markChanged(cfg.font != base.font);
        if (fontOpen) {
            if (ImGui::Selectable("Built-in", cfg.font == "built-in")) { cfg.font = "built-in"; apply(); }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("After unplugging the unit");
            if (ImGui::Selectable("B612", cfg.font == "b612")) { cfg.font = "b612"; apply(); }
            const bool made = !app::listDataFiles("aircraft-font-21x31.json").empty();  // made on this machine from captures
            ImGui::BeginDisabled(!made);
            if (ImGui::Selectable("Aircraft", cfg.font == "aircraft")) { cfg.font = "aircraft"; apply(); }
            ImGui::EndDisabled();
            if (!made && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Not made yet");
            ImGui::EndCombo();
        }

        ImGui::SeparatorText("System page");
        choice("Look", cfg.systemLook, base.systemLook, {{"list", "List"}, {"bars", "Bars"}});
        choice("GPUs", cfg.gpuView, base.gpuView, {{"both", "Both shown"}, {"switch", "Switch key"}, {"page", "Own page"}});
        choice("Disks", cfg.diskView, base.diskView, {{"switch", "Switch key"}, {"pick", "Pick from list"}, {"page", "All on a page"}});
        {   // the colour of CPU, memory, GPU and disk loads
            desktop::LoadColors& lc = cfg.loadColors;
            const desktop::LoadColors& lb = base.loadColors;
            auto swatch = [](const std::string& name) {
                static const std::pair<const char*, ImVec4> colors[] = {
                    {"green", ImVec4(0.30f, 0.90f, 0.40f, 1)}, {"amber", ImVec4(1.00f, 0.62f, 0.10f, 1)}, {"red", ImVec4(1.00f, 0.30f, 0.30f, 1)},
                    {"yellow", ImVec4(1.00f, 0.90f, 0.20f, 1)}, {"cyan", ImVec4(0.30f, 0.85f, 1.00f, 1)}, {"white", ImVec4(1, 1, 1, 1)}, {"magenta", ImVec4(1.00f, 0.40f, 1.00f, 1)}};
                for (const auto& [n, c] : colors)
                    if (name == n) return c;
                return colors[0].second;
            };
            auto label = [](const std::string& name) { std::string s = name; if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0]))); return s; };
            auto colorPick = [&](const char* id, std::string& value, const std::string& was) {
                ImGui::SetNextItemWidth(fs * 7);
                ImGui::PushStyleColor(ImGuiCol_Text, swatch(value));
                const bool open = ImGui::BeginCombo(id, label(value).c_str());
                ImGui::PopStyleColor();
                markChanged(value != was);
                if (!open) return;
                for (const char* n : desktop::kLoadColorNames) {
                    ImGui::PushStyleColor(ImGuiCol_Text, swatch(n));
                    if (ImGui::Selectable(label(n).c_str(), value == n)) { value = n; apply(); }
                    ImGui::PopStyleColor();
                }
                ImGui::EndCombo();
            };
            auto stage = [&](const char* name, desktop::LoadStage& st, const desktop::LoadStage& was) {
                fieldLabel(name);
                ImGui::PushID(name);
                if (toggleSwitch("##on", &st.on)) apply();
                markChanged(st.on != was.on);
                ImGui::BeginDisabled(!st.on);
                ImGui::SameLine();
                ImGui::AlignTextToFramePadding();
                ImGui::TextDisabled("Above");
                ImGui::SameLine();
                if (sliderField("above", &st.above, 1, 99, "%", fs * 7)) apply();
                markChanged(st.above != was.above);
                ImGui::SameLine();
                colorPick("##color", st.color, was.color);
                ImGui::EndDisabled();
                ImGui::PopID();
            };
            fieldLabel("Load colours");
            if (toggleSwitch("##load_colors", &lc.on)) apply();
            markChanged(lc.on != lb.on);
            ImGui::BeginDisabled(!lc.on);
            fieldLabel("Normal");
            colorPick("##load_normal", lc.normal, lb.normal);
            stage("Warning", lc.warn, lb.warn);
            stage("Alert", lc.alert, lb.alert);
            ImGui::EndDisabled();
            if (!lc.on) { fieldLabel(""); ImGui::TextDisabled("All loads in the normal colour"); }
        }

        ImGui::SeparatorText("Type page");
        std::string layout = cfg.keyboardLayout == "azerty" ? "azerty" : "qwerty";
        choice("Keyboard", layout, base.keyboardLayout, {{"qwerty", "QWERTY"}, {"azerty", "AZERTY"}});
        if (layout != cfg.keyboardLayout) cfg.keyboardLayout = layout;

        ImGui::SeparatorText("Weather page");
        {
            std::string airport = cfg.homeAirport;
            fieldLabel("Airport");
            ImGui::SetNextItemWidth(fs * 6);
            if (ImGui::InputText("##airport", &airport, ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_CharsNoBlank)) {
                if (airport.size() > 4) airport.resize(4);
                if (airport.empty() || mcdu::validAirportCode(airport)) {
                    cfg.homeAirport = airport;
                    apply();
                }
            }
            markChanged(cfg.homeAirport != base.homeAirport);
        }

        ImGui::SeparatorText("Direct To page");
        {
            std::vector<std::string> apps = cfg.directApps.empty() ? mcdu::defaultDirectApps() : cfg.directApps;
            std::vector<std::string> wasApps = base.directApps.empty() ? mcdu::defaultDirectApps() : base.directApps;
            apps.resize(static_cast<size_t>(desktop::kDirectApps));
            wasApps.resize(static_cast<size_t>(desktop::kDirectApps));
            bool appsChanged = false;
            for (int i = 0; i < desktop::kDirectApps; ++i) {
                ImGui::PushID(i);
                char label[8];
                snprintf(label, sizeof label, "L%d", i + 1);
                fieldLabel(label);
                ImGui::SetNextItemWidth(fs * 14);
                appsChanged |= ImGui::InputText("##direct_app", &apps[static_cast<size_t>(i)]);
                markChanged(apps[static_cast<size_t>(i)] != wasApps[static_cast<size_t>(i)]);
                ImGui::PopID();
            }
            if (appsChanged) {
                cfg.directApps = apps;
                apply();
            }
            // the right side keys: web searches, %s standing for the text typed
            std::vector<desktop::WebSearch> searches = cfg.webSearches.empty() ? mcdu::defaultWebSearches() : cfg.webSearches;
            std::vector<desktop::WebSearch> wasSearches = base.webSearches.empty() ? mcdu::defaultWebSearches() : base.webSearches;
            searches.resize(static_cast<size_t>(desktop::kWebSearches));
            wasSearches.resize(static_cast<size_t>(desktop::kWebSearches));
            bool searchesChanged = false;
            for (int i = 0; i < desktop::kWebSearches; ++i) {
                ImGui::PushID(100 + i);
                char label[8];
                snprintf(label, sizeof label, "R%d", i + 1);
                fieldLabel(label);
                desktop::WebSearch& w = searches[static_cast<size_t>(i)];
                const desktop::WebSearch& was = wasSearches[static_cast<size_t>(i)];
                ImGui::SetNextItemWidth(fs * 8);
                searchesChanged |= ImGui::InputTextWithHint("##search_name", "Name", &w.name);
                markChanged(w.name != was.name);
                ImGui::SameLine();
                ImGui::SetNextItemWidth(fs * 26);
                searchesChanged |= ImGui::InputTextWithHint("##search_address", "https://...?q=%s", &w.address);
                markChanged(w.address != was.address);
                ImGui::PopID();
            }
            ImGui::TextDisabled("%%s is the text typed on the MCDU");
            ImGui::SameLine();
            ImGui::BeginDisabled(cfg.webSearches.empty());
            if (ImGui::SmallButton("Default sites")) {
                cfg.webSearches.clear();
                apply();
            }
            ImGui::EndDisabled();
            if (searchesChanged) {
                cfg.webSearches = searches;
                apply();
            }
        }

        ImGui::SeparatorText("Comms page");
        fieldLabel("Voice app");
        ImGui::SetNextItemWidth(fs * 14);
        if (ImGui::InputText("##voice_app", &cfg.commsApp)) apply();
        markChanged(cfg.commsApp != base.commsApp);
    } else if (mcduSub_ == 1) {  // ---------------------------------------------------------------- Flight
        ImGui::SeparatorText("Avionics pages");
        choice("Temperatures", cfg.avionicsTemp, base.avionicsTemp, {{"aircraft", "Aircraft default"}, {"c", "Celsius"}, {"f", "Fahrenheit"}, {"both", "Both"}});
        choice("Fuel", cfg.avionicsFuel, base.avionicsFuel, {{"gal", "Gallons"}, {"l", "Litres"}, {"kg", "Kilograms"}, {"gal_kg", "Gallons + kg"}, {"l_kg", "Litres + kg"}});
        drawMcduLearn();
    } else if (mcduSub_ == 2) {  // ---------------------------------------------------------------- Keys
        ImGui::SeparatorText("Side keys");
        if (ImGui::BeginTable("mcdu_side", 4, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn("##l", ImGuiTableColumnFlags_WidthFixed, fs * 2);
            ImGui::TableSetupColumn("##lt", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("##rt", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("##r", ImGuiTableColumnFlags_WidthFixed, fs * 2);
            for (size_t i = 0; i < 6; ++i) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextDisabled("L%zu", i + 1);
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(st.sideLabels[i].empty() ? "-" : st.sideLabels[i].c_str());
                ImGui::TableSetColumnIndex(2);
                const std::string& right = st.sideLabels[i + 6];
                const char* rightText = right.empty() ? "-" : right.c_str();
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(rightText).x));
                ImGui::TextUnformatted(rightText);
                ImGui::TableSetColumnIndex(3);
                ImGui::TextDisabled("R%zu", i + 1);
            }
            ImGui::EndTable();
        }

        ImGui::SeparatorText("Mode switch");
        if (const int bound = svc.takeBoundKey()) {
            cfg.switchKey = bound;
            apply();
        }
        fieldLabel("Key");
        const std::string text = st.bindingKey ? std::string("Press a key") : mcdu::keyNumberName(cfg.switchKey);
        if (ImGui::Button((text + "##switchkey").c_str(), ImVec2(fs * 14, 0))) svc.bindKey(!st.bindingKey);
        markChanged(cfg.switchKey != base.switchKey);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip(st.bindingKey ? "Click to cancel" : "Click, then press a key on the MCDU");
        if (cfg.switchKey && !st.bindingKey) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Clear##switchkey")) {
                cfg.switchKey = 0;
                apply();
            }
        }
        // a key with a job is always held, so that its short press keeps it
        if (const auto key = mcdu::keyFromNumber(cfg.switchKey); key && mcdu::keyIsFree(*key)) {
            std::string press = cfg.switchHold ? "hold" : "press";
            choice("Trigger", press, base.switchHold ? "hold" : "press", {{"hold", "Hold"}, {"press", "Press"}});
            if (cfg.switchHold != (press == "hold")) {
                cfg.switchHold = press == "hold";
                apply();
            }
        }

        ImGui::SeparatorText("Shortcuts");
        static const char* const kLists[] = {"Keys", "Keys 2", "Comms"};
        fieldLabel("Page");
        ImGui::SetNextItemWidth(fs * 14);
        ImGui::Combo("##shortcut_page", &mcduKeysList_, kLists, 3);
        const bool azerty = cfg.keyboardLayout == "azerty";
        std::vector<desktop::Shortcut>& target = mcduKeysList_ == 0 ? cfg.shortcuts : mcduKeysList_ == 1 ? cfg.shortcuts2 : cfg.commsShortcuts;
        const std::vector<desktop::Shortcut>& saved = mcduKeysList_ == 0 ? base.shortcuts : mcduKeysList_ == 1 ? base.shortcuts2 : base.commsShortcuts;
        const std::vector<desktop::Shortcut> defaults = mcduKeysList_ == 0 ? mcdu::defaultShortcuts() : mcduKeysList_ == 1 ? mcdu::defaultShortcuts2(azerty) : mcdu::defaultCommsShortcuts();
        const int slots = mcduKeysList_ == 2 ? desktop::kCommsSlots : desktop::kShortcutSlots;
        const auto& keys = shortcutKeyChoices();
        auto keyName = [&](int code) -> const char* {
            for (const auto& k : keys)
                if (k.code == code) return k.label;
            return code ? "Other" : "None";
        };
        std::vector<desktop::Shortcut> shown = target.empty() ? defaults : target;
        std::vector<desktop::Shortcut> was = saved.empty() ? defaults : saved;
        shown.resize(static_cast<size_t>(slots));
        was.resize(static_cast<size_t>(slots));
        bool changed = false;
        if (ImGui::BeginTable("mcdu_keys", 5, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn("Key", ImGuiTableColumnFlags_WidthFixed, fs * 2.5f);
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthStretch, 1.2f);
            ImGui::TableSetupColumn("Hold", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("Hold##2", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("Press", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableHeadersRow();
            for (int i = 0; i < slots; ++i) {
                desktop::Shortcut& sc = shown[static_cast<size_t>(i)];
                const desktop::Shortcut& old = was[static_cast<size_t>(i)];
                ImGui::PushID(i);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                if (mcduKeysList_ == 2) ImGui::TextUnformatted("L4");
                else ImGui::Text("%c%d", i < 6 ? 'L' : 'R', i % 6 + 1);
                ImGui::TableSetColumnIndex(1);
                ImGui::SetNextItemWidth(-1);
                changed |= ImGui::InputText("##label", &sc.label);
                markChanged(sc.label != old.label);
                const int hold1 = sc.keys.size() >= 2 ? sc.keys[0] : 0;
                const int hold2 = sc.keys.size() >= 3 ? sc.keys[1] : 0;
                const int press = sc.keys.empty() ? 0 : sc.keys.back();
                int newHold1 = hold1, newHold2 = hold2, newPress = press;
                auto picker = [&](const char* id, int& code) {
                    ImGui::SetNextItemWidth(-1);
                    if (!ImGui::BeginCombo(id, keyName(code))) return;
                    if (ImGui::Selectable("None", code == 0)) code = 0;
                    for (const auto& k : keys)
                        if (ImGui::Selectable(k.label, k.code == code)) code = k.code;
                    ImGui::EndCombo();
                };
                ImGui::TableSetColumnIndex(2);
                picker("##hold1", newHold1);
                ImGui::TableSetColumnIndex(3);
                picker("##hold2", newHold2);
                ImGui::TableSetColumnIndex(4);
                picker("##press", newPress);
                markChanged(sc.keys != old.keys);
                if (newHold1 != hold1 || newHold2 != hold2 || newPress != press) {
                    sc.keys.clear();
                    for (int code : {newHold1, newHold2, newPress})
                        if (code) sc.keys.push_back(code);
                    changed = true;
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (changed) {
            target = shown;
            apply();
        }
        if (!target.empty() && ImGui::Button("Reset keys")) {
            target.clear();
            apply();
        }
    } else {  // ---------------------------------------------------------------- Brightness
        fieldLabel("Automatic");
        if (toggleSwitch("##auto_brightness", &cfg.autoBrightness)) apply();
        markChanged(cfg.autoBrightness != base.autoBrightness);
        if (st.brightnessOffset) {
            ImGui::SameLine();
            ImGui::Text("   BRT/DIM %+d %%", st.brightnessOffset);
        }
        if (cfg.autoBrightness) {
            ImGui::SameLine();
            if (st.ambientPercent >= 0) ImGui::Text("   Room light %d %%", st.ambientPercent);
            else ImGui::TextDisabled("   Room light: no unit");
            bool reset = false;
            if (drawBrightnessCurves(cfg, st.ambientPercent, mcduCurve_, mcduCurveDrag_, reset, fs)) apply();
            markChanged(cfg.autoScreen != base.autoScreen || cfg.autoKeys != base.autoKeys || cfg.autoLeds != base.autoLeds);
            if (reset) svc.clearBrightnessOffset();  // even when the curves were the default ones
        } else {
            percent("Screen", cfg.screenPercent, base.screenPercent, 10);
            percent("Keys", cfg.keysPercent, base.keysPercent, 0);
            percent("Lights", cfg.ledPercent, base.ledPercent, 0);
        }
        fieldLabel("Sleep after");
        ImGui::SetNextItemWidth(fs * 14);
        if (ImGui::SliderInt("##sleep_after", &cfg.sleepMinutes, 0, 120, cfg.sleepMinutes ? "%d min" : "Never")) apply();
        markChanged(cfg.sleepMinutes != base.sleepMinutes);
    }
    ImGui::EndChild();
}

}  // namespace lr::app
