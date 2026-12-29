// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// EFIS › X52: the Saitek X52's MFD (what it shows now), its pages, its clock and its LEDs. Edited in place with the other panels,
// kept by the page's Save.
#include "ui/Ui.hpp"
#include "ui/UiCommon.hpp"

#include <algorithm>
#include <cfloat>
#include <string>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "desktop/DesktopService.hpp"
#include "x52/X52Pages.hpp"
#include "x52/X52Protocol.hpp"
#include "x52/X52Service.hpp"

namespace lr::app {

using namespace uidetail;

int Ui::x52Changes(const desktop::X52Config& a, const desktop::X52Config& b) {
    return (a.enabled != b.enabled) + (a.pagesOff != b.pagesOff) + (a.fuelUnit != b.fuelUnit) + (a.baroInHg != b.baroInHg) +
           (a.zuluClock != b.zuluClock) + (a.vfrSquawk != b.vfrSquawk) + (a.mfdPercent != b.mfdPercent) + (a.ledPercent != b.ledPercent) +
           (a.ledColors != b.ledColors) + (a.ledRules != b.ledRules);
}

namespace {

// The MFD as the unit shows it: three lines of sixteen cells, green on dark
void drawMfd(const x52::ServiceStatus& st, float width) {
    const float fs = ImGui::GetFontSize();
    const float cell = width / x52::kColumns, lineH = fs * 1.5f, pad = fs * 0.6f;
    const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + width + pad * 2, a.y + lineH * x52::kLines + pad * 2);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, IM_COL32(18, 28, 20, 255), fs * 0.3f);
    dl->AddRect(a, b, IM_COL32(70, 90, 70, 255), fs * 0.3f);
    const ImU32 ink = st.deviceOpen ? IM_COL32(150, 235, 140, 255) : IM_COL32(90, 120, 90, 255);
    for (int r = 0; r < x52::kLines; ++r) {
        const std::string& line = st.lines[r];
        for (int c = 0; c < x52::kColumns && c < static_cast<int>(line.size()); ++c) {
            const char text[2] = {line[c], 0};
            const ImVec2 ts = ImGui::CalcTextSize(text);
            dl->AddText(ImVec2(a.x + pad + c * cell + (cell - ts.x) * 0.5f, a.y + pad + r * lineH + (lineH - ts.y) * 0.5f), ink, text);
        }
    }
    if (st.shift) dl->AddText(ImVec2(b.x - pad - ImGui::CalcTextSize("SHIFT").x, a.y + pad * 0.2f), ink, "SHIFT");
    ImGui::Dummy(ImVec2(b.x - a.x, b.y - a.y));
}

const std::pair<const char*, const char*> kFuelUnits[] = {{"gal", "GAL"}, {"l", "L"}, {"kg", "KG"}, {"lb", "LB"}};
const char* const kColorNames[] = {"Default", "Off", "Red", "Amber", "Green"};
const char* const kColorIds[] = {"", "off", "red", "amber", "green"};

int colorIndex(const std::string& id) {
    for (int i = 0; i < 5; ++i)
        if (id == kColorIds[i]) return i;
    return 0;
}

bool colorCombo(const char* id, std::string& value, bool withUnit, float width) {
    bool changed = false;
    ImGui::SetNextItemWidth(width);
    const int cur = colorIndex(value);
    if (ImGui::BeginCombo(id, kColorNames[cur])) {
        for (int i = withUnit ? 0 : 1; i < 5; ++i)
            if (ImGui::Selectable(kColorNames[i], i == cur)) {
                value = kColorIds[i];
                changed = true;
            }
        ImGui::EndCombo();
    }
    return changed;
}

bool validSquawk(const std::string& s) {
    return s.size() == 4 && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '7'; });
}

}  // namespace

void Ui::drawX52Tab() {
    const x52::ServiceStatus st = ctx_.desktop->x52().status();
    desktop::X52Config& cfg = x52Draft_;
    const desktop::X52Config& base = x52Base_;
    auto apply = [&] { previewPanels(); };
    const float fs = ImGui::GetFontSize();
    const bool pro = st.deviceOpen && x52::isPro(st.productId);

    if (st.deviceOpen) pill(kGreen, (std::string("Connected  ") + x52::productLabel(st.productId)).c_str());
    else if (!st.error.empty()) pill(kRed, st.error.c_str());
    else if (!cfg.enabled) pill(kGrey, "Off");
    else pill(kGrey, "Not connected");
    ImGui::SameLine();
    if (st.simOwns) pill(kGreen, ("MSFS  " + std::string(fcu::kindLabel(st.kind))).c_str());
    else pill(kGreen, "Desktop");
    ImGui::Spacing();

    drawMfd(st, std::min(ImGui::GetContentRegionAvail().x - fs * 1.2f, fs * 22));
    ImGui::TextDisabled("Mini stick: up/down to select, left/right to change. Button: choose a page (hold for previous page).");
    ImGui::Spacing();
    tabRow("x52_sub", {"Pages", "Display", "LEDs"}, x52Sub_);
    ImGui::Spacing();
    ImGui::BeginChild("##x52_settings", ImVec2(0, 0));

    if (x52Sub_ == 0) {  // ---------------------------------------------------------------- Pages
        fieldLabel("Enabled");
        if (toggleSwitch("##x52_on", &cfg.enabled)) apply();
        markChanged(cfg.enabled != base.enabled);
        ImGui::Spacing();
        ImGui::TextDisabled("Pages in display order. Without MSFS, only the PC pages are shown.");
        for (x52::PageId p : x52::allPages()) {
            const std::string id = x52::pageId(p);
            bool on = cfg.pageOn(id);
            ImGui::PushID(id.c_str());
            if (ImGui::Checkbox(x52::pageLabel(p), &on)) {
                auto& off = cfg.pagesOff;
                off.erase(std::remove(off.begin(), off.end(), id), off.end());
                if (!on) off.push_back(id);
                apply();
            }
            markChanged(on != base.pageOn(id));
            ImGui::PopID();
        }
    } else if (x52Sub_ == 1) {  // ---------------------------------------------------------------- Display
        if (pro) {  // levels on the Pro (libx52); the X52's backlight is on or off (06a3:0255)
            fieldLabel("MFD brightness");
            if (percentField("x52_mfd", &cfg.mfdPercent, fs * 10)) apply();
        } else {
            fieldLabel("MFD backlight");
            bool lit = cfg.mfdPercent > 0;
            if (toggleSwitch("##x52_mfd", &lit)) {
                cfg.mfdPercent = lit ? 100 : 0;
                apply();
            }
        }
        markChanged(cfg.mfdPercent != base.mfdPercent);
        fieldLabel("UTC on clock 2");
        if (toggleSwitch("##x52_zulu", &cfg.zuluClock)) apply();
        markChanged(cfg.zuluClock != base.zuluClock);
        ImGui::SameLine();
        ImGui::TextDisabled("START/STOP and RESET switch clocks");
        fieldLabel("Fuel unit");
        if (segmented("x52_fuel", kFuelUnits, std::size(kFuelUnits), cfg.fuelUnit)) apply();
        markChanged(cfg.fuelUnit != base.fuelUnit);
        fieldLabel("Baro unit");
        int baro = cfg.baroInHg ? 1 : 0;
        if (segmented("x52_baro", {"hPa", "inHg"}, baro)) {
            cfg.baroInHg = baro == 1;
            apply();
        }
        markChanged(cfg.baroInHg != base.baroInHg);
        fieldLabel("VFR squawk");
        ImGui::SetNextItemWidth(fs * 5);
        std::string sq = cfg.vfrSquawk;
        if (ImGui::InputText("##x52_vfr", &sq, ImGuiInputTextFlags_CharsDecimal) && validSquawk(sq)) {
            cfg.vfrSquawk = sq;
            apply();
        }
        markChanged(cfg.vfrSquawk != base.vfrSquawk);
        ImGui::SameLine();
        ImGui::TextDisabled("4 digits, 0-7 (EU: 7000, US: 1200)");
    } else {  // ---------------------------------------------------------------- LEDs
        if (pro) {  // levels on the Pro (libx52); the X52's LEDs are on or off (06a3:0255)
            fieldLabel("LED brightness");
            if (percentField("x52_led", &cfg.ledPercent, fs * 10)) apply();
        } else {
            fieldLabel("LEDs");
            bool lit = cfg.ledPercent > 0;
            if (toggleSwitch("##x52_led", &lit)) {
                cfg.ledPercent = lit ? 100 : 0;
                apply();
            }
        }
        markChanged(cfg.ledPercent != base.ledPercent);
        ImGui::SameLine();
        ImGui::TextDisabled("When dynamic lights are off");
        // in flight: the URSA MINOR stick's conditions and patterns, drawn with the LEDs' level (all of them at once)
        ImGui::SeparatorText("Dynamic lights");
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("Warning patterns on the i LED are set on the Lights page.");
        ImGui::SameLine();
        if (ImGui::SmallButton("Open Lights")) {
            page_ = "Lights";
            pagePlugin_.clear();
            lightX52_ = true;
        }
        ImGui::SeparatorText("LED colours (X52 Pro)");
        if (st.deviceOpen && !pro) {
            ImGui::TextDisabled("Not supported on this model.");
            ImGui::Spacing();
        }
        ImGui::BeginDisabled(st.deviceOpen && !pro);
        if (ImGui::BeginTable("##x52_leds", 5, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn("LED");
            ImGui::TableSetupColumn("Colour");
            ImGui::TableSetupColumn("Condition", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("When true");
            ImGui::TableSetupColumn("When false");
            ImGui::TableHeadersRow();
            for (const x52::ProLed& l : x52::proLeds()) {
                ImGui::PushID(l.id);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(l.label);
                ImGui::TableNextColumn();
                std::string color = cfg.ledColor(l.id);
                if (colorCombo("##color", color, true, fs * 9)) {
                    auto& list = cfg.ledColors;
                    list.erase(std::remove_if(list.begin(), list.end(), [&](const auto& p) { return p.first == l.id; }), list.end());
                    if (!color.empty()) list.emplace_back(l.id, color);
                    apply();
                }
                markChanged(color != base.ledColor(l.id));
                // the sim rule: one per LED
                auto it = std::find_if(cfg.ledRules.begin(), cfg.ledRules.end(), [&](const auto& r) { return r.led == l.id; });
                desktop::X52Config::LedRule rule = it != cfg.ledRules.end() ? *it : desktop::X52Config::LedRule{l.id, "", "green", "red"};
                const auto bit = std::find_if(base.ledRules.begin(), base.ledRules.end(), [&](const auto& r) { return r.led == l.id; });
                const desktop::X52Config::LedRule was = bit != base.ledRules.end() ? *bit : desktop::X52Config::LedRule{l.id, "", "green", "red"};
                bool edited = false;
                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::InputTextWithHint("##code", "(A:GEAR HANDLE POSITION, Bool)", &rule.code)) edited = true;
                markChanged(rule.code != was.code);
                ImGui::TableNextColumn();
                if (colorCombo("##on", rule.on, false, fs * 6)) edited = true;
                ImGui::TableNextColumn();
                if (colorCombo("##off", rule.off, false, fs * 6)) edited = true;
                if (edited) {
                    if (it != cfg.ledRules.end()) cfg.ledRules.erase(it);
                    if (!rule.code.empty()) cfg.ledRules.push_back(rule);
                    apply();
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::EndDisabled();
    }
    ImGui::EndChild();
}

}  // namespace lr::app
