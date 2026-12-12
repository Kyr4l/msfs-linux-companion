// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The Gamepad page: the profiles on the left, the Xbox pad in the middle (a front view, the shoulders seen from the top, the controls
// grouped in panels with what drives them), what the part picked does on the right. Edits wait for one Save; the pad runs them meanwhile.
#include "ui/Ui.hpp"
#include "ui/UiCommon.hpp"
#include "ui/Theme.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <optional>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "desktop/DesktopService.hpp"

namespace lr::app {

using namespace uidetail;
using desktop::PadBinding;
using desktop::PadControl;

namespace {

ImU32 col(const ImVec4& c, float alpha = 1.0f) { return ImGui::GetColorU32(withAlpha(c, c.w * alpha)); }

// The parts of the pad one can click: a stick is its two axes, the D-pad its four directions.
enum class Part { LS, L3, RS, R3, DPad, A, B, X, Y, LB, RB, LT, RT, View, Menu, Guide, Share, Count };
constexpr int kParts = static_cast<int>(Part::Count);
struct PartInfo { const char* name; const char* glyph; float x, y, r; };  // where it is on the 650 x 440 board, the ring's radius
constexpr PartInfo kPartInfo[kParts] = {
    {"Left stick", "L", 248, 80, 25}, {"L3", "L3", 248, 80, 16}, {"Right stick", "R", 366, 121, 25}, {"R3", "R3", 366, 121, 16},
    {"D-pad", "+", 285, 124, 23}, {"A", "A", 403, 96, 13}, {"B", "B", 424.5f, 77, 13}, {"X", "X", 382.5f, 75.5f, 13}, {"Y", "Y", 404, 55, 13},
    {"LB", "LB", 250, 321, 13}, {"RB", "RB", 400, 321, 13}, {"LT", "LT", 249, 296, 13}, {"RT", "RT", 401, 296, 13},
    {"View", "V", 303, 75.5f, 10}, {"Menu", "M", 346.5f, 75.5f, 10}, {"Guide", "G", 325, 46.5f, 15}, {"Share", "S", 325, 91, 10},
};

std::vector<PadControl> controlsOf(Part p) {
    switch (p) {
        case Part::LS: return {PadControl::LeftX, PadControl::LeftY};
        case Part::RS: return {PadControl::RightX, PadControl::RightY};
        case Part::DPad: return {PadControl::DpadUp, PadControl::DpadRight, PadControl::DpadDown, PadControl::DpadLeft};
        case Part::L3: return {PadControl::L3};
        case Part::R3: return {PadControl::R3};
        case Part::A: return {PadControl::A};
        case Part::B: return {PadControl::B};
        case Part::X: return {PadControl::X};
        case Part::Y: return {PadControl::Y};
        case Part::LB: return {PadControl::LB};
        case Part::RB: return {PadControl::RB};
        case Part::LT: return {PadControl::LT};
        case Part::RT: return {PadControl::RT};
        case Part::View: return {PadControl::View};
        case Part::Menu: return {PadControl::Menu};
        case Part::Guide: return {PadControl::Guide};
        case Part::Share: return {PadControl::Share};
        default: return {};
    }
}

// The outline of the pad, from the mockup's drawing (absolute M, L, C, Q and Z only), into the draw list's path.
void svgPath(ImDrawList* dl, const char* d, ImVec2 origin, float scale) {
    auto P = [&](float x, float y) { return ImVec2(origin.x + x * scale, origin.y + y * scale); };
    char cmd = 'M';
    const char* s = d;
    auto number = [&](float& out) {
        while (*s == ' ' || *s == ',') ++s;
        char* end = nullptr;
        out = std::strtof(s, &end);
        const bool ok = end != s;
        s = end;
        return ok;
    };
    while (*s) {
        while (*s == ' ') ++s;
        if (!*s) break;
        if (std::strchr("MLCQZ", *s)) cmd = *s++;
        float v[6];
        if (cmd == 'Z') break;
        const int n = cmd == 'C' ? 6 : cmd == 'Q' ? 4 : 2;
        for (int i = 0; i < n; ++i)
            if (!number(v[i])) return;
        if (cmd == 'C') dl->PathBezierCubicCurveTo(P(v[0], v[1]), P(v[2], v[3]), P(v[4], v[5]));
        else if (cmd == 'Q') dl->PathBezierQuadraticCurveTo(P(v[0], v[1]), P(v[2], v[3]));
        else dl->PathLineTo(P(v[0], v[1]));
    }
}
void svgShape(ImDrawList* dl, const char* d, ImVec2 origin, float scale, ImU32 fill, ImU32 stroke, float thick) {
    if (fill) { svgPath(dl, d, origin, scale); dl->PathFillConcave(fill); }
    svgPath(dl, d, origin, scale);
    dl->PathStroke(stroke, ImDrawFlags_Closed, thick);
}

// the front view: 600 x 420 drawn at (175, 18) of the board at half size; the top view: 600 x 260 at (175, 276), half size
constexpr const char* kBody = "M150 40 C200 22 400 22 450 40 C520 50 560 90 575 170 C590 250 600 330 585 380 C570 415 520 418 495 385 C470 350 440 300 400 295 L200 295 C160 300 130 350 105 385 C80 418 30 415 15 380 C0 330 10 250 25 170 C40 90 80 50 150 40 Z";
constexpr const char* kFrontLB = "M110 42 C133 20 190 12 228 15 L227 26 C190 23 140 30 118 48 Z";
constexpr const char* kFrontRB = "M490 42 C467 20 410 12 372 15 L373 26 C410 23 460 30 482 48 Z";
constexpr const char* kFrontLT = "M142 30 C152 10 196 4 214 9 L212 20 C192 16 162 21 150 34 Z";
constexpr const char* kFrontRT = "M458 30 C448 10 404 4 386 9 L388 20 C408 16 438 21 450 34 Z";
constexpr const char* kTopLT = "M110 76 L114 22 Q117 6 136 6 L160 6 Q178 6 181 24 L186 76 Z";
constexpr const char* kTopRT = "M490 76 L486 22 Q483 6 464 6 L440 6 Q422 6 419 24 L414 76 Z";
constexpr const char* kTopBody = "M60 125 C60 85 115 72 165 72 L435 72 C485 72 540 85 540 125 L540 228 C540 244 530 250 514 250 L86 250 C70 250 60 244 60 228 Z";
constexpr const char* kTopLB = "M72 112 Q78 84 132 80 L218 78 L218 100 L82 116 Z";
constexpr const char* kTopRB = "M528 112 Q522 84 468 80 L382 78 L382 100 L518 116 Z";

// the panels around the pad: where they are on the board and their rows (the parts)
struct Panel { float x, y; bool right; std::vector<Part> rows; };
const std::vector<Panel>& panels() {
    static const std::vector<Panel> list = {
        {4, 2, false, {Part::Menu, Part::View}}, {4, 64, false, {Part::LS, Part::L3}}, {4, 154, false, {Part::DPad, Part::Guide, Part::Share}},
        {4, 270, false, {Part::LT}}, {4, 312, false, {Part::LB}},
        {500, 22, true, {Part::X, Part::Y, Part::B, Part::A}}, {500, 154, true, {Part::RS, Part::R3}}, {500, 270, true, {Part::RT}}, {500, 312, true, {Part::RB}},
    };
    return list;
}
constexpr float kBoardW = 650, kBoardH = 440, kPanelW = 146, kRowH = 24;

const char* dirName(PadControl c) {
    switch (c) {
        case PadControl::LeftX: case PadControl::RightX: return "X";
        case PadControl::LeftY: case PadControl::RightY: return "Y";
        case PadControl::DpadUp: return "Up";
        case PadControl::DpadRight: return "Right";
        case PadControl::DpadDown: return "Down";
        case PadControl::DpadLeft: return "Left";
        default: return "";
    }
}

// A binding that drives nothing and has every setting at its default is the same as none: dropped, so it is never "a change".
void dropEmpty(desktop::GamepadProfile& p) {
    p.bindings.erase(std::remove_if(p.bindings.begin(), p.bindings.end(), [](const PadBinding& b) { return b == PadBinding{b.control, {}}; }), p.bindings.end());
}
PadBinding orDefault(const desktop::GamepadProfile* p, PadControl c) {
    const PadBinding* b = p ? p->find(c) : nullptr;
    return b ? *b : PadBinding{c, {}};
}

}  // namespace

std::string Ui::padSourceText(const input::InputId& id) const {
    if (id.device.empty()) return {};
    return ctx_.input.describe(id);
}

// Profile list changes (new, rename, duplicate, delete) are made at once, in the saved settings and in the page's copies alike.
void Ui::padForAll(const std::function<void(desktop::GamepadConfig&)>& fn) {
    fn(ctx_.settings.gamepad);
    fn(padDraft_);
    fn(padBase_);
    ctx_.pushDesktopConfig();
    ctx_.markDirty();
}

void Ui::drawGamepadToolbar() {
    const auto st = ctx_.desktop ? ctx_.desktop->status() : desktop::ServiceStatus{};
    const bool simUp = ctx_.simRunning();
    if (!st.gamepadError.empty() && ctx_.settings.gamepad.enabled && !simUp) {
        if (pill(kRed, "Pad error")) ImGui::SetTooltip("%s", st.gamepadError.c_str());
    } else {
        pill(st.gamepadActive ? kGreen : kGrey, st.gamepadActive ? "Pad on" : simUp ? "MSFS running" : "Pad off");
    }
    ImGui::SameLine();
    if (ImGui::Button("New")) {
        if (ctx_.settings.gamepad.profiles.size() < desktop::kMaxPadProfiles) {
            std::string name;
            for (int n = 1;; ++n) {
                name = n == 1 ? "Profile" : "Profile " + std::to_string(n);
                const auto& list = ctx_.settings.gamepad.profiles;
                if (std::none_of(list.begin(), list.end(), [&](const desktop::GamepadProfile& p) { return p.name == name; })) break;
            }
            padForAll([&](desktop::GamepadConfig& g) { g.profiles.push_back({name, {}}); g.active = name; });
        }
    }
}

void Ui::drawGamepadTab() {
    padDrawn_ = true;
    const float fs = ImGui::GetFontSize();
    desktop::GamepadConfig& saved = ctx_.settings.gamepad;
    if (!padInit_) {
        padDraft_ = padBase_ = saved;
        padInit_ = true;
    } else if (saved.profiles != padBase_.profiles) {  // changed elsewhere (a renamed device): taken in when not being edited
        if (padDraft_.profiles == padBase_.profiles) padDraft_.profiles = saved.profiles;
        padBase_.profiles = saved.profiles;
    }
    for (auto& p : padDraft_.profiles) dropEmpty(p);
    padDraft_.enabled = padBase_.enabled = saved.enabled;  // on / off and the profile in use are never part of the edits
    padDraft_.active = padBase_.active = saved.active;

    if (saved.profiles.empty()) {
        if (emptyState("No gamepad profile", "New")) padForAll([](desktop::GamepadConfig& g) { g.profiles.push_back({"Profile", {}}); g.active = "Profile"; });
        return;
    }
    const desktop::GamepadProfile* activeSaved = saved.activeProfile();
    const std::string activeName = activeSaved ? activeSaved->name : std::string();

    // the pad runs the edits while they are not saved (and the saved profile again once they are, or are thrown away)
    {
        std::optional<desktop::GamepadConfig> want;
        if (padDraft_.profiles != padBase_.profiles) want = padDraft_;
        if (want != ctx_.gamepadPreview) {
            ctx_.gamepadPreview = want;
            ctx_.pushDesktopConfig();
        }
    }

    const float bar = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y * 2;
    ImGui::BeginChild("##pad_body", ImVec2(0, -bar));

    // ---- the profiles
    const float listW = fs * 11;
    ImGui::BeginChild("##pad_profiles", ImVec2(listW, 0));
    ImGui::TextDisabled("Profiles");
    std::string useName, deleteName;
    for (size_t i = 0; i < saved.profiles.size(); ++i) {
        const std::string name = saved.profiles[i].name;
        ImGui::PushID(static_cast<int>(i));
        const bool inUse = name == activeName;
        const float dotsW = ImGui::GetFrameHeight();
        if (padRenaming_ == static_cast<int>(i)) {
            ImGui::SetNextItemWidth(listW - dotsW - ImGui::GetStyle().ItemSpacing.x);
            if (padRenameFocus_) { ImGui::SetKeyboardFocusHere(); padRenameFocus_ = false; }
            const bool done = ImGui::InputText("##rename", &padRenameText_, ImGuiInputTextFlags_EnterReturnsTrue);
            const bool taken = std::any_of(saved.profiles.begin(), saved.profiles.end(), [&](const desktop::GamepadProfile& p) { return p.name == padRenameText_ && p.name != name; });
            if (done || ImGui::IsItemDeactivated()) {
                if (!padRenameText_.empty() && !taken && padRenameText_ != name) {
                    const std::string to = padRenameText_;
                    padForAll([&](desktop::GamepadConfig& g) {
                        for (auto& p : g.profiles) if (p.name == name) p.name = to;
                        if (g.active == name) g.active = to;
                    });
                }
                padRenaming_ = -1;
            }
        } else {
            const ImVec2 rowStart = ImGui::GetCursorPos();
            if (ImGui::Selectable("##row", inUse, 0, ImVec2(listW - dotsW - ImGui::GetStyle().ItemSpacing.x, ImGui::GetFrameHeight())) && !inUse) useName = name;
            ImGui::SetCursorPos(ImVec2(rowStart.x + ImGui::GetStyle().FramePadding.x, rowStart.y + ImGui::GetStyle().FramePadding.y));
            ImGui::TextUnformatted(name.c_str());
            if (inUse) {
                ImGui::SameLine();
                ImGui::TextDisabled("in use");
            }
            ImGui::SetCursorPos(ImVec2(listW - dotsW, rowStart.y));
            if (dotsButton("##menu")) ImGui::OpenPopup("row_menu");
            if (ImGui::BeginPopup("row_menu")) {
                if (ImGui::MenuItem("Rename")) { padRenaming_ = static_cast<int>(i); padRenameText_ = name; padRenameFocus_ = true; }
                if (ImGui::MenuItem("Duplicate", nullptr, false, saved.profiles.size() < desktop::kMaxPadProfiles)) {
                    std::string copy = name + " copy";
                    for (int n = 2; std::any_of(saved.profiles.begin(), saved.profiles.end(), [&](const desktop::GamepadProfile& p) { return p.name == copy; }); ++n)
                        copy = name + " copy " + std::to_string(n);
                    // the copy takes the profile as it is on the page, unsaved edits included (they stay unsaved in the original)
                    desktop::GamepadProfile draftCopy;
                    for (const auto& p : padDraft_.profiles) if (p.name == name) draftCopy = p;
                    draftCopy.name = copy;
                    padForAll([&](desktop::GamepadConfig& g) { g.profiles.push_back(draftCopy); });
                }
                if (ImGui::MenuItem("Delete")) deleteName = name;
                ImGui::EndPopup();
            }
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (!useName.empty()) ctx_.useGamepadProfile(useName);
    if (!deleteName.empty()) {
        padDeleteName_ = deleteName;
        ImGui::OpenPopup("Delete profile?");
    }
    if (ImGui::BeginPopupModal("Delete profile?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("%s", padDeleteName_.c_str());
        if (ImGui::Button("Delete")) {
            const std::string gone = padDeleteName_;
            padForAll([&](desktop::GamepadConfig& g) {
                g.profiles.erase(std::remove_if(g.profiles.begin(), g.profiles.end(), [&](const desktop::GamepadProfile& p) { return p.name == gone; }), g.profiles.end());
                if (g.active == gone) g.active = g.profiles.empty() ? std::string() : g.profiles.front().name;
            });
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::SameLine();

    // the profile edited: the one in use, found after the list (its menu may have added, renamed or deleted profiles)
    desktop::GamepadProfile* prof = nullptr;
    const desktop::GamepadProfile* base = nullptr;
    if (const desktop::GamepadProfile* now = saved.activeProfile()) {
        for (auto& p : padDraft_.profiles) if (p.name == now->name) prof = &p;
        for (auto& p : padBase_.profiles) if (p.name == now->name) base = &p;
    }
    if (!prof || !base) {
        ImGui::EndChild();
        return;
    }

    // ---- the pad
    const float cardW = fs * 17;
    const float padAvail = std::max(fs * 10, ImGui::GetContentRegionAvail().x - cardW - ImGui::GetStyle().ItemSpacing.x);
    const float k = std::min(padAvail / kBoardW, std::max(fs * 10, ImGui::GetContentRegionAvail().y) / kBoardH);
    ImGui::BeginChild("##pad_picture", ImVec2(kBoardW * k, kBoardH * k), 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const ImVec2 o = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto B = [&](float x, float y) { return ImVec2(o.x + x * k, o.y + y * k); };
    const desktop::PadState live = ctx_.desktop ? ctx_.desktop->gamepadState() : desktop::PadState{};
    auto pressed = [&](PadControl c) { return live.pressed[static_cast<size_t>(c)]; };
    auto value = [&](PadControl c) { return live.value[static_cast<size_t>(c)]; };

    const ImU32 body = col(ui::palette::kSurfaceHi), stroke = col(ui::palette::kTextDim), btn = col(ui::palette::kBorder), line = col(kAccent, 0.85f);
    const ImU32 on = col(kAccent);
    const float thick = std::max(1.0f, 2.2f * k);
    const ImVec2 front = B(175, 18), top = B(175, 276);
    const float fk = 0.5f * k;
    svgShape(dl, kFrontLT, front, fk, value(PadControl::LT) > 0 ? on : btn, stroke, thick);
    svgShape(dl, kFrontRT, front, fk, value(PadControl::RT) > 0 ? on : btn, stroke, thick);
    svgShape(dl, kFrontLB, front, fk, pressed(PadControl::LB) ? on : btn, stroke, thick);
    svgShape(dl, kFrontRB, front, fk, pressed(PadControl::RB) ? on : btn, stroke, thick);
    svgShape(dl, kBody, front, fk, body, stroke, thick);
    auto F = [&](float x, float y) { return ImVec2(front.x + x * fk, front.y + y * fk); };
    auto stick = [&](float x, float y, PadControl cx, PadControl cy, PadControl click) {
        dl->AddCircleFilled(F(x, y), 40 * fk, btn, 32);
        dl->AddCircle(F(x, y), 40 * fk, stroke, 32, thick);
        const float dx = value(cx) / 32767.0f * 14, dy = value(cy) / 32767.0f * 14;
        dl->AddCircleFilled(F(x + dx, y + dy), 25 * fk, pressed(click) ? on : body, 32);
        dl->AddCircle(F(x + dx, y + dy), 25 * fk, stroke, 32, thick);
    };
    stick(146, 125, PadControl::LeftX, PadControl::LeftY, PadControl::L3);
    stick(381, 206, PadControl::RightX, PadControl::RightY, PadControl::R3);
    {   // the D-pad: a cross, the pressed arms lit
        const ImVec2 c = F(220, 213);
        const float l = 34 * fk, w = 11 * fk;
        dl->AddRectFilled(ImVec2(c.x - w, c.y - l), ImVec2(c.x + w, c.y + l), btn);
        dl->AddRectFilled(ImVec2(c.x - l, c.y - w), ImVec2(c.x + l, c.y + w), btn);
        if (pressed(PadControl::DpadUp)) dl->AddRectFilled(ImVec2(c.x - w, c.y - l), ImVec2(c.x + w, c.y - w), on);
        if (pressed(PadControl::DpadDown)) dl->AddRectFilled(ImVec2(c.x - w, c.y + w), ImVec2(c.x + w, c.y + l), on);
        if (pressed(PadControl::DpadLeft)) dl->AddRectFilled(ImVec2(c.x - l, c.y - w), ImVec2(c.x - w, c.y + w), on);
        if (pressed(PadControl::DpadRight)) dl->AddRectFilled(ImVec2(c.x + w, c.y - w), ImVec2(c.x + l, c.y + w), on);
        const ImVec2 cross[] = {ImVec2(c.x - w, c.y - l), ImVec2(c.x + w, c.y - l), ImVec2(c.x + w, c.y - w), ImVec2(c.x + l, c.y - w), ImVec2(c.x + l, c.y + w), ImVec2(c.x + w, c.y + w),
                                ImVec2(c.x + w, c.y + l), ImVec2(c.x - w, c.y + l), ImVec2(c.x - w, c.y + w), ImVec2(c.x - l, c.y + w), ImVec2(c.x - l, c.y - w), ImVec2(c.x - w, c.y - w)};
        dl->AddPolyline(cross, 12, stroke, ImDrawFlags_Closed, thick);
    }
    auto roundButton = [&](float x, float y, float r, PadControl c, const char* text) {
        dl->AddCircleFilled(F(x, y), r * fk, pressed(c) ? on : btn, 24);
        dl->AddCircle(F(x, y), r * fk, stroke, 24, thick);
        if (text && r * fk > fs * 0.4f) {
            ImGui::PushFont(nullptr, std::max(8.0f, r * fk * 1.1f));
            const ImVec2 ts = ImGui::CalcTextSize(text);
            dl->AddText(ImVec2(F(x, y).x - ts.x * 0.5f, F(x, y).y - ts.y * 0.5f), col(ui::palette::kText), text);
            ImGui::PopFont();
        }
    };
    roundButton(458, 74, 19, PadControl::Y, "Y");
    roundButton(415, 115, 19, PadControl::X, "X");
    roundButton(499, 118, 19, PadControl::B, "B");
    roundButton(456, 156, 19, PadControl::A, "A");
    roundButton(256, 115, 12, PadControl::View, nullptr);
    roundButton(343, 115, 12, PadControl::Menu, nullptr);
    roundButton(300, 57, 21, PadControl::Guide, nullptr);
    dl->AddRectFilled(F(290, 140), F(310, 152), pressed(PadControl::Share) ? on : btn, 6 * fk);
    dl->AddRect(F(290, 140), F(310, 152), stroke, 6 * fk, 0, thick);
    // the top view: the triggers fill as far as they are pressed
    svgShape(dl, kTopLT, top, fk, btn, stroke, thick);
    svgShape(dl, kTopRT, top, fk, btn, stroke, thick);
    for (auto [path, c] : {std::pair{kTopLT, PadControl::LT}, std::pair{kTopRT, PadControl::RT}})
        if (const float v = value(c) / static_cast<float>(desktop::kPadTriggerMax); v > 0) {
            svgPath(dl, path, top, fk);
            dl->PathFillConcave(col(kAccent, v));
        }
    svgShape(dl, kTopBody, top, fk, body, stroke, thick);
    svgShape(dl, kTopLB, top, fk, pressed(PadControl::LB) ? on : btn, stroke, thick);
    svgShape(dl, kTopRB, top, fk, pressed(PadControl::RB) ? on : btn, stroke, thick);

    // the groups and the lines to their panels
    auto diamond = [&](float x, float y, float r) {
        const ImVec2 pts[] = {B(x, y - r), B(x + r, y), B(x, y + r), B(x - r, y)};
        dl->AddPolyline(pts, 4, line, ImDrawFlags_Closed, std::max(1.0f, 2.0f * k));
    };
    diamond(403, 76, 42);
    diamond(285, 124, 28);
    dl->AddRect(B(291, 66), B(359, 86), line, 10 * k, 0, std::max(1.0f, 2.0f * k));
    const float lt = std::max(1.0f, 1.5f * k);
    auto poly = [&](std::initializer_list<ImVec2> pts) {
        std::vector<ImVec2> v;
        for (const auto& p : pts) v.push_back(B(p.x, p.y));
        dl->AddPolyline(v.data(), static_cast<int>(v.size()), line, 0, lt);
    };
    poly({{310, 66}, {310, 30}, {152, 30}});
    poly({{248, 80}, {152, 80}});
    poly({{285, 152}, {285, 178}, {152, 178}});
    poly({{446, 76}, {498, 76}});
    poly({{366, 121}, {366, 178}, {498, 178}});
    poly({{249, 296}, {152, 296}});
    poly({{247, 323}, {152, 323}});
    poly({{401, 296}, {498, 296}});
    poly({{402, 323}, {498, 323}});
    dl->AddCircleFilled(B(248, 80), 3 * k, line);
    dl->AddCircleFilled(B(366, 121), 3 * k, line);

    // the panels: one row per part, what drives it, click to pick it
    const Part selected = static_cast<Part>(std::clamp(padSel_, 0, kParts - 1));
    ImGui::PushFont(nullptr, std::max(9.0f, std::min(fs, 13.0f * k)));
    const float rowFs = ImGui::GetFontSize();
    for (const auto& pn : panels()) {
        const ImVec2 a = B(pn.x, pn.y), b = B(pn.x + kPanelW, pn.y + pn.rows.size() * kRowH + 8);
        dl->AddRectFilled(a, b, col(ui::palette::kSurface), 8 * k);
        dl->AddRect(a, b, col(ui::palette::kBorder), 8 * k);
        for (size_t r = 0; r < pn.rows.size(); ++r) {
            const Part part = pn.rows[r];
            const ImVec2 ra = B(pn.x + 4, pn.y + 4 + r * kRowH), rb = B(pn.x + kPanelW - 4, pn.y + 4 + (r + 1) * kRowH);
            ImGui::SetCursorScreenPos(ra);
            ImGui::PushID(static_cast<int>(part));
            if (ImGui::InvisibleButton("part", ImVec2(rb.x - ra.x, rb.y - ra.y))) padSel_ = static_cast<int>(part);
            const bool hov = ImGui::IsItemHovered();
            ImGui::PopID();
            const bool sel = part == selected;
            if (sel || hov) dl->AddRectFilled(ra, rb, col(sel ? ui::palette::kAccentSoft : ImGui::GetStyleColorVec4(ImGuiCol_FrameBgHovered)), 5 * k);
            // the glyph: a round badge (sticks, buttons) or a rounded one (shoulders, clicks)
            const PartInfo& info = kPartInfo[static_cast<int>(part)];
            const ImVec2 gs = ImGui::CalcTextSize(info.glyph);
            const float gw = std::max(rowFs * 1.3f, gs.x + rowFs * 0.5f), gh = rowFs * 1.3f;
            const float gx = pn.right ? ra.x + 4 * k : rb.x - 4 * k - gw, gy = (ra.y + rb.y) * 0.5f - gh * 0.5f;
            bool any = false;
            for (PadControl c : controlsOf(part)) any = any || (c == PadControl::LT || c == PadControl::RT ? value(c) > 0 : desktop::padIsStick(c) ? std::abs(value(c)) > 2000 : pressed(c));
            dl->AddRectFilled(ImVec2(gx, gy), ImVec2(gx + gw, gy + gh), any ? on : col(ui::palette::kText), gh * 0.5f);
            dl->AddText(ImVec2(gx + (gw - gs.x) * 0.5f, gy + (gh - gs.y) * 0.5f), col(ImVec4(0.09f, 0.1f, 0.12f, 1)), info.glyph);
            // what drives it
            std::string text;
            for (PadControl c : controlsOf(part)) {
                const PadBinding* pb = prof->find(c);
                const std::string t = pb ? padSourceText(pb->input) : std::string();
                if (t.empty()) continue;
                if (!text.empty()) text += " / ";
                text += t;
            }
            const bool bound = !text.empty();
            if (!bound) text = "Bind";
            const ImVec2 ts = ImGui::CalcTextSize(text.c_str());
            const float tx0 = pn.right ? gx + gw + 6 * k : ra.x + 4 * k, tx1 = pn.right ? rb.x - 4 * k : gx - 6 * k;
            const float tx = pn.right ? tx0 : std::max(tx0, tx1 - ts.x);
            dl->PushClipRect(ImVec2(tx0, ra.y), ImVec2(tx1, rb.y), true);
            dl->AddText(ImVec2(tx, (ra.y + rb.y) * 0.5f - ts.y * 0.5f), bound ? col(ui::palette::kText) : col(kCode), text.c_str());
            dl->PopClipRect();
            bool changedHere = false;
            for (PadControl c : controlsOf(part)) changedHere = changedHere || !(orDefault(prof, c) == orDefault(base, c));
            if (changedHere) dl->AddRect(ra, rb, on, 5 * k, 0, 1.5f);
        }
    }
    ImGui::PopFont();
    {   // the ring around the part picked
        const PartInfo& info = kPartInfo[static_cast<int>(selected)];
        dl->AddCircleFilled(B(info.x, info.y), info.r * k, col(kAccent, 0.25f), 32);
        dl->AddCircle(B(info.x, info.y), info.r * k, col(kAccent), 32, std::max(1.5f, 3.0f * k));
    }
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(kBoardW * k, kBoardH * k));
    ImGui::EndChild();
    ImGui::SameLine();

    // ---- what the part picked does
    ImGui::BeginChild("##pad_card", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
    const std::vector<PadControl> controls = controlsOf(selected);
    const PadControl first = controls.empty() ? PadControl::A : controls.front();
    const bool isStick = desktop::padIsStick(first), isTrigger = desktop::padIsTrigger(first), isDpad = selected == Part::DPad;
    ImGui::TextUnformatted(kPartInfo[static_cast<int>(selected)].name);
    if (!isDpad) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", isStick ? "Stick" : isTrigger ? "Trigger" : "Button");
    }
    ImGui::Spacing();

    // the learning of an input: the next one moved or pressed (a stick takes only an axis)
    if (padLearn_ >= 0) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ctx_.engine.cancelCapture();
            padLearn_ = -1;
        } else if (auto cap = ctx_.engine.takeCaptured()) {
            const PadControl c = static_cast<PadControl>(padLearn_);
            if (desktop::padIsStick(c) && cap->kind != input::InputKind::Axis) {
                ctx_.engine.beginCapture();  // not an axis: keep listening
                padLearnHint_ = true;
            } else {
                prof->at(c).input = *cap;
                // a hat direction on the D-pad: the other directions of that hat too, where nothing is bound yet
                if (cap->kind == input::InputKind::Hat && c >= PadControl::DpadUp && c <= PadControl::DpadLeft) {
                    for (int d = 0; d < 4; ++d) {
                        const PadControl other = static_cast<PadControl>(static_cast<int>(PadControl::DpadUp) + d);
                        PadBinding& ob = prof->at(other);
                        if (other != c && ob.input.device.empty()) { ob.input = *cap; ob.input.dir = d; }
                    }
                }
                padLearn_ = -1;
                padLearnHint_ = false;
            }
        }
    }

    auto baseOf = [&](PadControl c) { return orDefault(base, c); };
    for (PadControl c : controls) {
        ImGui::PushID(static_cast<int>(c));
        const PadBinding* pb = prof->find(c);
        const std::string src = pb ? padSourceText(pb->input) : std::string();
        if (controls.size() > 1) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(dirName(c));
            ImGui::SameLine(fs * 3.2f);
        } else {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("From");
            ImGui::SameLine(fs * 3.2f);
        }
        const bool learning = padLearn_ == static_cast<int>(c);
        const float clearW = ImGui::GetFrameHeight();
        const std::string label = learning ? (desktop::padIsStick(c) ? (padLearnHint_ ? "Axis only: move one" : "Move an axis") : "Press or move")
                                           : src.empty() ? "Bind" : src;
        ImGui::PushStyleColor(ImGuiCol_Text, learning || src.empty() ? kCode : ui::palette::kText);
        if (ImGui::Button(label.c_str(), ImVec2(ImGui::GetContentRegionAvail().x - clearW - ImGui::GetStyle().ItemSpacing.x, 0))) {
            if (learning) {
                ctx_.engine.cancelCapture();
                padLearn_ = -1;
            } else {
                ctx_.engine.beginCapture();
                padLearn_ = static_cast<int>(c);
                padLearnHint_ = false;
            }
        }
        ImGui::PopStyleColor();
        const PadBinding bb = baseOf(c);
        markChanged(!(pb ? pb->input == bb.input : bb.input.device.empty()));
        if (ImGui::IsItemHovered() && pb && !pb->input.device.empty()) {
            std::string dev = pb->input.device;
            for (const auto& d : devices_) if (d.key == dev) dev = tidyDeviceName(d.name);
            ImGui::SetTooltip("%s", dev.c_str());
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(!pb || pb->input.device.empty());
        if (ImGui::Button("x", ImVec2(clearW, 0)) && pb) prof->at(c).input = input::InputId{};
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Clear");
        ImGui::PopID();
    }
    ImGui::Spacing();

    // a label over each slider: the card is narrow
    auto label = [](const char* text) { ImGui::TextUnformatted(text); };
    const float sliderW = std::max(fs * 4, ImGui::GetContentRegionAvail().x - fs * 6.5f - ImGui::CalcTextSize("%").x - ImGui::GetStyle().ItemSpacing.x - ImGui::GetStyle().ItemInnerSpacing.x - 2);
    auto pct = [](double v) { return static_cast<int>(std::lround(v * 100)); };
    if (isStick) {
        for (PadControl c : controls) {
            bool inv = orDefault(prof, c).invert;
            if (ImGui::Checkbox(c == controls.front() ? "Invert X" : "Invert Y", &inv)) prof->at(c).invert = inv;
            markChanged(inv != baseOf(c).invert);
            if (c == controls.front()) ImGui::SameLine(fs * 6);
        }
        label("Deadzone");
        int dz = pct(orDefault(prof, controls.front()).deadZone);
        if (sliderField("deadzone", &dz, 0, 50, "%", sliderW, 5))
            for (PadControl c : controls) prof->at(c).deadZone = dz / 100.0;
        markChanged(dz != pct(baseOf(controls.front()).deadZone));
        ImGui::TextDisabled("X %d %%   Y %d %%", static_cast<int>(std::lround(value(controls[0]) / 327.67)), static_cast<int>(std::lround(value(controls[1]) / 327.67)));
    } else if (!controls.empty()) {
        PadBinding* pb = nullptr;
        for (auto& b : prof->bindings) if (b.control == first) pb = &b;
        const bool axisSource = pb && !pb->input.device.empty() && pb->input.kind == input::InputKind::Axis;
        if (axisSource && isTrigger) {
            int s = pct(pb->start), e = pct(pb->end);
            label("Start");
            if (sliderField("start", &s, 0, 100, "%", sliderW, 5)) pb->start = std::min(s, e - 1) / 100.0;
            markChanged(s != pct(baseOf(first).start));
            label("End");
            if (sliderField("end", &e, 0, 100, "%", sliderW, 5)) pb->end = std::max(e, s + 1) / 100.0;
            markChanged(e != pct(baseOf(first).end));
        } else if (axisSource && !isDpad) {
            int at = pct(pb->pressAt);
            label("Press at");
            if (sliderField("press_at", &at, 5, 100, "%", sliderW, 5)) pb->pressAt = at / 100.0;
            markChanged(at != pct(baseOf(first).pressAt));
        }
        if (axisSource && !isDpad) {
            bool inv = pb->invert;
            if (ImGui::Checkbox("Invert", &inv)) pb->invert = inv;
            markChanged(inv != baseOf(first).invert);
        }
        if (isTrigger) ImGui::TextDisabled("%d %%", static_cast<int>(std::lround(value(first) * 100.0 / desktop::kPadTriggerMax)));
        else if (!isDpad) ImGui::TextDisabled("%s", pressed(first) ? "Pressed" : "Released");
    }
    ImGui::EndChild();
    ImGui::EndChild();  // ##pad_body

    // ---- one Save for the page
    ImGui::Separator();
    int changes = 0;
    for (auto& p : padDraft_.profiles) {
        dropEmpty(p);
        const desktop::GamepadProfile* b = nullptr;
        for (const auto& q : padBase_.profiles) if (q.name == p.name) b = &q;
        for (int i = 0; i < desktop::kPadControls; ++i)
            changes += !(orDefault(&p, static_cast<PadControl>(i)) == orDefault(b, static_cast<PadControl>(i)));
    }
    switch (saveBar("gamepad", changes)) {
        case 1:
            saved.profiles = padDraft_.profiles;
            padBase_.profiles = padDraft_.profiles;
            ctx_.gamepadPreview.reset();
            ctx_.pushDesktopConfig();
            ctx_.save();
            break;
        case -1:
            padDraft_.profiles = padBase_.profiles;
            ctx_.gamepadPreview.reset();
            ctx_.pushDesktopConfig();
            break;
        default: break;
    }
}

}  // namespace lr::app
