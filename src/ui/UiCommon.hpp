// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// Colours and small widgets shared by the files that draw the tabs (Ui*.cpp).
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <initializer_list>
#include <utility>
#include <string>
#include <vector>

#include <imgui.h>

#include "ui/Theme.hpp"
#include "ui/Ui.hpp"

namespace lr::app::uidetail {

// the status colours of the theme in use (ui/Theme.hpp sets them)
inline const ImVec4& kGreen = ui::palette::kOk;
inline const ImVec4& kYellow = ui::palette::kWarn;
inline const ImVec4& kRed = ui::palette::kBad;
inline const ImVec4& kGrey = ui::palette::kTextDim;
using ui::palette::kAccent;
using ui::palette::kCode;

inline ImVec4 withAlpha(ImVec4 c, float a) { c.w = a; return c; }

// A switch for a setting that is on or off (bindings active, vibration on). Draws its label to the right.
inline bool toggleSwitch(const char* label, bool* v) {
    const float h = ImGui::GetFrameHeight() * 0.78f, w = h * 1.8f;
    ImGui::PushID(label);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float y = p.y + (ImGui::GetFrameHeight() - h) * 0.5f;
    bool clicked = ImGui::InvisibleButton("##switch", ImVec2(w, ImGui::GetFrameHeight()));
    if (clicked) *v = !*v;
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec4 track = *v ? kAccent : ImGui::GetStyleColorVec4(hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBgActive);
    dl->AddRectFilled(ImVec2(p.x, y), ImVec2(p.x + w, y + h), ImGui::GetColorU32(track), h * 0.5f);
    const float r = h * 0.5f - 2.5f;
    dl->AddCircleFilled(ImVec2(*v ? p.x + w - h * 0.5f : p.x + h * 0.5f, y + h * 0.5f), r, IM_COL32(240, 243, 248, 255), 20);
    const char* end = std::strstr(label, "##");
    if (!end) end = label + std::strlen(label);
    if (end != label) {
        ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label, end);
        if (ImGui::IsItemClicked()) { *v = !*v; clicked = true; }
    }
    ImGui::PopID();
    return clicked;
}

// A rounded badge with a coloured dot: the state of the simulator, MobiFlight, the aircraft. True when hovered.
inline bool pill(const ImVec4& dotColor, const char* text) {
    const float fs = ImGui::GetFontSize(), padX = fs * 0.7f, h = ImGui::GetFrameHeight();
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const float dotD = dotColor.w > 0 ? fs * 0.5f : 0.0f;
    const ImVec2 size(padX * 2 + (dotD > 0 ? dotD + fs * 0.45f : 0) + ts.x, h);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), ImGui::GetColorU32(ui::palette::kSurfaceHi), h * 0.5f);
    float x = p.x + padX;
    if (dotD > 0) {
        dl->AddCircleFilled(ImVec2(x + dotD * 0.5f, p.y + h * 0.5f), dotD * 0.5f, ImGui::GetColorU32(dotColor), 16);
        x += dotD + fs * 0.45f;
    }
    dl->AddText(ImVec2(x, p.y + (h - ts.y) * 0.5f), ImGui::GetColorU32(ImGuiCol_Text), text);
    ImGui::Dummy(size);
    return ImGui::IsItemHovered();
}

// A small square button with three dots, for a menu of the less used commands of a row. True when clicked.
inline bool dotsButton(const char* id) {
    const float h = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(h, h));
    const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hovered || active) dl->AddRectFilled(p, ImVec2(p.x + h, p.y + h), ImGui::GetColorU32(active ? ImGuiCol_ButtonActive : ImGuiCol_ButtonHovered), ImGui::GetStyle().FrameRounding);
    const ImU32 col = ImGui::GetColorU32(hovered ? ImGuiCol_Text : ImGuiCol_TextDisabled);
    for (int i = -1; i <= 1; ++i) dl->AddCircleFilled(ImVec2(p.x + h * 0.5f + i * h * 0.22f, p.y + h * 0.5f), h * 0.07f + 0.6f, col, 8);
    return clicked;
}

// The title of a page, in the large size of the font.
inline void pageTitle(const char* text) {
    ImGui::PushFont(nullptr, ImGui::GetFontSize() * 1.45f);
    ImGui::TextUnformatted(text);
    ImGui::PopFont();
}

// An event or variable name, in the colour of code.
// a catalog note, wrapped (width 0: to the window's edge); the ones that say DANGER or WARNING stand out
inline void noteText(const std::string& note, float width) {
    const bool warns = note.rfind("DANGER", 0) == 0 || note.rfind("WARNING", 0) == 0;
    ImGui::PushTextWrapPos(width > 0 ? ImGui::GetCursorPosX() + width : 0.0f);
    ImGui::TextColored(warns ? kYellow : kGrey, "%s", note.c_str());
    ImGui::PopTextWrapPos();
}

inline void codeText(const char* text) { ImGui::TextColored(kCode, "%s", text); }

inline void dot(const ImVec4& color) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = ImGui::GetTextLineHeight();
    dl->AddCircleFilled(ImVec2(p.x + h * 0.5f, p.y + h * 0.5f), h * 0.3f, ImGui::GetColorU32(color));
    ImGui::Dummy(ImVec2(h, h));
    ImGui::SameLine();
}

inline const char* connStateText(sim::ConnState s) {
    switch (s) {
        case sim::ConnState::Disconnected: return "Disconnected";
        case sim::ConnState::Connecting: return "Connecting";
        case sim::ConnState::Opening: return "Handshaking";
        case sim::ConnState::Connected: return "Connected";
    }
    return "?";
}

inline std::string baseName(const std::string& path) {
    size_t p = path.find_last_of("/\\");
    return p == std::string::npos ? path : path.substr(p + 1);
}

// The words of a search box, lower case: a row matches when every word is somewhere in its text.
inline std::vector<std::string> searchWords(const std::string& text) {
    std::vector<std::string> words;
    std::string word;
    for (unsigned char c : text + ' ') {
        if (c != ' ') {
            word += static_cast<char>(std::tolower(c));
        } else if (!word.empty()) {
            words.push_back(std::move(word));
            word.clear();
        }
    }
    return words;
}

inline bool matchesAll(std::string text, const std::vector<std::string>& words) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return std::all_of(words.begin(), words.end(), [&](const std::string& w) { return text.find(w) != std::string::npos; });
}

// The name a device reports, without a word said twice in a row ("WINCTRL WINCTRL URSA MINOR" -> "WINCTRL URSA MINOR").
inline std::string tidyDeviceName(const std::string& name) {
    std::string out, word, previous;
    for (char c : name + ' ') {
        if (c != ' ') {
            word += c;
            continue;
        }
        if (!word.empty() && word != previous) out += (out.empty() ? "" : " ") + word;
        if (!word.empty()) previous = word;
        word.clear();
    }
    return out;
}

inline std::string formatTime(std::chrono::system_clock::time_point tp) {
    std::time_t t = std::chrono::system_clock::to_time_t(tp);
    std::tm tm{};
    localtime_r(&t, &tm);
    char buf[16];
    strftime(buf, sizeof buf, "%H:%M:%S", &tm);
    return buf;
}

// THE tab row of the program: the names side by side, the picked one in full text over a 2 px accent line, the others muted,
// a 1 px line under the whole row. `greyed`: names drawn dimmer (an unplugged panel), still clickable. True when the pick changed.
inline bool tabRow(const char* id, const std::vector<const char*>& names, int& current, const std::vector<bool>& greyed = {}) {
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float fs = ImGui::GetFontSize(), padX = fs * 0.75f, h = fs * 2.0f;
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float right = start.x + ImGui::GetContentRegionAvail().x;
    bool changed = false;
    ImVec2 lineA{}, lineB{};
    int i = 0;
    for (const char* name : names) {
        if (i) ImGui::SameLine(0, fs * 0.25f);
        const ImVec2 ts = ImGui::CalcTextSize(name, nullptr, true);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("tab", ImVec2(ts.x + padX * 2, h)) && current != i) current = i, changed = true;
        ImGui::PopID();
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        const bool picked = current == i, hovered = ImGui::IsItemHovered();
        const bool dim = static_cast<size_t>(i) < greyed.size() && greyed[static_cast<size_t>(i)];
        ImVec4 col = picked ? ImGui::GetStyleColorVec4(ImGuiCol_Text) : hovered ? withAlpha(ImGui::GetStyleColorVec4(ImGuiCol_Text), 0.85f) : kGrey;
        if (dim) col.w *= 0.55f;
        dl->AddText(ImVec2(a.x + padX, a.y + (h - ts.y) * 0.5f - fs * 0.1f), ImGui::GetColorU32(col), name, std::strstr(name, "##"));
        if (picked) lineA = ImVec2(a.x, b.y - 2), lineB = ImVec2(b.x, b.y);
        ++i;
    }
    dl->AddLine(ImVec2(start.x, start.y + h - 0.5f), ImVec2(right, start.y + h - 0.5f), ImGui::GetColorU32(ImGuiCol_Separator));
    if (lineB.x > lineA.x) dl->AddRectFilled(lineA, lineB, ImGui::GetColorU32(kAccent));
    ImGui::PopID();
    ImGui::Dummy(ImVec2(0, ImGui::GetStyle().ItemSpacing.y * 0.5f));
    return changed;
}

// A frame around the widget just drawn while its value differs from the saved one (settings saved with saveBar()).
inline void markChanged(bool changed) {
    if (!changed) return;
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(), pad(3, 2);
    ImGui::GetWindowDrawList()->AddRect(ImVec2(a.x - pad.x, a.y - pad.y), ImVec2(b.x + pad.x, b.y + pad.y), ImGui::GetColorU32(kAccent), ImGui::GetStyle().FrameRounding, 0, 1.5f);
}

// Save and Revert for settings edited in place, with how many are changed. 1: Save clicked, -1: Revert, 0: neither.
inline int saveBar(const char* id, int changes, bool canSave = true) {
    ImGui::PushID(id);
    int result = 0;
    ImGui::BeginDisabled(changes == 0 || !canSave);
    if (ImGui::Button("Save")) result = 1;
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(changes == 0);
    if (ImGui::Button("Revert")) result = -1;
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (changes) ImGui::TextColored(kYellow, "%d %s", changes, changes == 1 ? "change" : "changes");
    else ImGui::TextDisabled("Saved");
    ImGui::PopID();
    return result;
}

// A label on the left and the widget at a fixed column, so a form reads as a list: call it, then draw the widget.
inline void fieldLabel(const char* text) {
    ImGui::AlignTextToFramePadding();
    const float x = ImGui::GetCursorPosX();
    ImGui::TextUnformatted(text, std::strstr(text, "##"));
    const float column = ImGui::GetFontSize() * ui::labelColumn();
    if (ImGui::GetItemRectSize().x + ImGui::GetStyle().ItemSpacing.x <= column) ImGui::SameLine(x + column);
    else ImGui::SameLine();  // a label longer than the column: the field moves right rather than over it
}

// THE slider: a slider (no text: the number is in the field) and a number field beside it, kept in sync (the field's arrows step
// by `step`), then the unit. `unknown` shows "--" on the slider until the value is moved. Drawn as one group (markChanged() frames all of it). True when it changed.
inline bool sliderField(const char* id, int* v, int lo, int hi, const char* unit = "%", float sliderWidth = 0, int step = 5, bool unknown = false) {
    ImGui::PushID(id);
    ImGui::BeginGroup();
    const float fs = ImGui::GetFontSize();
    ImGui::SetNextItemWidth(sliderWidth > 0 ? sliderWidth : fs * 10);
    bool changed = ImGui::SliderInt("##slider", v, lo, hi, unknown ? "--" : "", ImGuiSliderFlags_AlwaysClamp);  // the number is in the field
    ImGui::SameLine();
    ImGui::SetNextItemWidth(fs * 6.5f);
    if (ImGui::InputInt("##number", v, step, step * 2)) {
        *v = std::clamp(*v, lo, hi);
        changed = true;
    }
    if (unit && *unit) {
        ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(unit);
    }
    ImGui::EndGroup();
    ImGui::PopID();
    return changed;
}

// The same for a decimal value (a gain): the field steps by `step`.
inline bool sliderFieldF(const char* id, float* v, float lo, float hi, const char* fmt = "%.2f", float sliderWidth = 0, float step = 0.05f) {
    ImGui::PushID(id);
    ImGui::BeginGroup();
    const float fs = ImGui::GetFontSize();
    ImGui::SetNextItemWidth(sliderWidth > 0 ? sliderWidth : fs * 10);
    bool changed = ImGui::SliderFloat("##slider", v, lo, hi, "", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat);  // the number is in the field
    ImGui::SameLine();
    ImGui::SetNextItemWidth(fs * 6.5f);
    if (ImGui::InputFloat("##number", v, step, step * 4, fmt)) {
        *v = std::clamp(*v, lo, hi);
        changed = true;
    }
    ImGui::EndGroup();
    ImGui::PopID();
    return changed;
}

// Automatic brightness: three lights' levels against the room light (0..100 %), four points each to drag up or down (UiMcdu.cpp).
// pick: the curve whose points can be dragged; drag: the point held; reset: Reset was clicked (each curve back to `reset`). True when a level changed.
struct BrightnessCurve {
    const char* name;
    std::array<int, 4>* points;
    std::array<int, 4> reset;
    int lowest;
    ImU32 color;
};
inline constexpr ImU32 kCurveBlue = IM_COL32(95, 163, 255, 255), kCurveGreen = IM_COL32(102, 209, 122, 255), kCurveOrange = IM_COL32(224, 133, 90, 255);
bool drawBrightnessCurves(const BrightnessCurve (&curves)[3], int room, int& pick, int& drag, bool& reset, float fs);

// A percentage (0..100), the most common slider.
inline bool percentField(const char* id, int* pct, float sliderWidth, bool unknown = false) {
    return sliderField(id, pct, 0, 100, "%", sliderWidth, 5, unknown);
}

// THE control for 2 to 4 choices: the names side by side in one frame, the picked one raised. True when the pick changed.
// `greyed` (count entries, may be null): choices that cannot be picked now, drawn dim.
inline bool segmented(const char* id, const char* const* names, size_t count, int& current, const bool* greyed = nullptr) {
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImGuiStyle& st = ImGui::GetStyle();
    const float h = ImGui::GetFrameHeight();
    const ImVec2 start = ImGui::GetCursorScreenPos();
    bool changed = false;
    int i = 0;
    float x = start.x;
    const ImVec4 glass = ImGui::GetStyleColorVec4(ImGuiCol_FrameBg);
    const ImVec4 raised = ImGui::GetStyleColorVec4(ImGuiCol_FrameBgActive);
    for (size_t k = 0; k < count; ++k) {
        const char* name = names[k];
        const ImVec2 ts = ImGui::CalcTextSize(name, nullptr, true);
        const float w = ts.x + st.FramePadding.x * 2.4f;
        ImGui::SetCursorScreenPos(ImVec2(x, start.y));
        ImGui::PushID(i);
        const bool grey = greyed && greyed[k];
        if (ImGui::InvisibleButton("seg", ImVec2(w, h)) && current != i && !grey) current = i, changed = true;
        ImGui::PopID();
        const bool picked = current == i, hovered = ImGui::IsItemHovered() && !grey;
        const ImVec4 bg = picked ? raised : hovered ? ImGui::GetStyleColorVec4(ImGuiCol_FrameBgHovered) : glass;
        const ImDrawFlags corners = i == 0 ? ImDrawFlags_RoundCornersLeft : static_cast<size_t>(i) + 1 == count ? ImDrawFlags_RoundCornersRight : ImDrawFlags_RoundCornersNone;
        dl->AddRectFilled(ImVec2(x, start.y), ImVec2(x + w, start.y + h), ImGui::GetColorU32(bg), st.FrameRounding, corners);
        if (picked) dl->AddRectFilled(ImVec2(x + w * 0.2f, start.y + h - 2), ImVec2(x + w * 0.8f, start.y + h), ImGui::GetColorU32(kAccent), 1.0f);
        const ImU32 tc = grey ? ImGui::GetColorU32(ImGuiCol_TextDisabled, 0.45f) : ImGui::GetColorU32(picked ? ImGuiCol_Text : ImGuiCol_TextDisabled);
        dl->AddText(ImVec2(x + (w - ts.x) * 0.5f, start.y + (h - ts.y) * 0.5f), tc, name, std::strstr(name, "##"));
        x += w;
        if (static_cast<size_t>(i) + 1 < count) dl->AddLine(ImVec2(x, start.y + h * 0.2f), ImVec2(x, start.y + h * 0.8f), ImGui::GetColorU32(ImGuiCol_Border));
        ++i;
    }
    dl->AddRect(start, ImVec2(x, start.y + h), ImGui::GetColorU32(ImGuiCol_Border), st.FrameRounding);
    ImGui::SetCursorScreenPos(start);
    ImGui::Dummy(ImVec2(x - start.x, h));  // the whole control is the last item (markChanged, tooltips)
    ImGui::PopID();
    return changed;
}

// The width segmented() takes for these names.
inline float segmentedWidth(const char* const* names, size_t count) {
    float w = 0;
    for (size_t k = 0; k < count; ++k) w += ImGui::CalcTextSize(names[k], nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.4f;
    return w;
}

inline bool segmented(const char* id, std::initializer_list<const char*> names, int& current) {
    return segmented(id, names.begin(), names.size(), current);
}

// The same with the choices kept by id ("list", "bars") in a string.
inline bool segmented(const char* id, const std::pair<const char*, const char*>* options, size_t count, std::string& value) {
    std::vector<const char*> names;
    int current = 0;
    for (size_t i = 0; i < count; ++i) {
        if (value == options[i].first) current = static_cast<int>(i);
        names.push_back(options[i].second);
    }
    if (!segmented(id, names.data(), names.size(), current)) return false;
    value = options[current].first;
    return true;
}
inline bool segmented(const char* id, std::initializer_list<std::pair<const char*, const char*>> options, std::string& value) {
    return segmented(id, options.begin(), options.size(), value);
}

// Nothing to show: one grey line, and the action that fixes it when there is one. True when the action was clicked.
inline bool emptyState(const char* text, const char* action = nullptr) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", text);
    if (!action) return false;
    ImGui::SameLine();
    return ImGui::Button(action);
}

inline bool actionKindCombo(const char* label, ActionKind& kind) {
    static const ActionKind kinds[] = {ActionKind::SimEvent, ActionKind::InputEvent, ActionKind::InputEventToggle, ActionKind::HEvent,
                                       ActionKind::LVarSet, ActionKind::LVarToggle, ActionKind::CalcCode, ActionKind::Delay, ActionKind::Plugin};
    constexpr int n = 9;
    int idx = 0;
    for (int i = 0; i < n; ++i)
        if (kinds[i] == kind) idx = i;
    bool changed = false;
    if (ImGui::BeginCombo(label, actionKindLabel(kind))) {
        for (int i = 0; i < n; ++i) {
            if (ImGui::Selectable(actionKindLabel(kinds[i]), i == idx)) { kind = kinds[i]; changed = true; }
        }
        ImGui::EndCombo();
    }
    return changed;
}

// The little picture of a control in the panel views: 0 push button, 1 knob, 2 selector.
inline void drawControlIcon(ImDrawList* dl, ImVec2 ic, float ir, int style) {
    const ImU32 colDim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    if (style == 0) {  // push button: a lit cap
        dl->AddRectFilled(ImVec2(ic.x - ir, ic.y - ir * 0.8f), ImVec2(ic.x + ir, ic.y + ir * 0.8f), ImGui::GetColorU32(ImVec4(0.75f, 0.78f, 0.85f, 1)), ir * 0.25f);
        dl->AddRectFilled(ImVec2(ic.x - ir * 0.7f, ic.y - ir * 0.55f), ImVec2(ic.x + ir * 0.7f, ic.y - ir * 0.1f), ImGui::GetColorU32(ImVec4(0.30f, 0.62f, 0.95f, 1)), ir * 0.15f);
    } else if (style == 1) {  // knob: a disc with a pointer
        dl->AddCircleFilled(ic, ir, ImGui::GetColorU32(ImVec4(0.92f, 0.62f, 0.20f, 1)), 24);
        dl->AddLine(ic, ImVec2(ic.x + ir * 0.55f, ic.y - ir * 0.75f), ImGui::GetColorU32(ImVec4(0.1f, 0.1f, 0.1f, 1)), 2.0f);
    } else {  // selector: a disc with position ticks
        dl->AddCircleFilled(ic, ir, ImGui::GetColorU32(ImVec4(0.45f, 0.78f, 0.55f, 1)), 24);
        for (int t = -1; t <= 1; ++t) dl->AddCircleFilled(ImVec2(ic.x + t * ir * 0.9f, ic.y - ir * 1.1f), 1.8f, colDim);
        dl->AddLine(ic, ImVec2(ic.x, ic.y - ir * 0.85f), ImGui::GetColorU32(ImVec4(0.1f, 0.1f, 0.1f, 1)), 2.0f);
    }
}

}  // namespace lr::app::uidetail
