// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "ui/Ui.hpp"
#include "ui/UiCommon.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>
#include <filesystem>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "app/Paths.hpp"
#include "util/Log.hpp"

namespace lr::app {

using namespace uidetail;

// ---------------------------------------------------------------- Devices

void Ui::drawDevicesToolbar() {
    if (auto last = ctx_.engine.lastInput()) {
        ImGui::AlignTextToFramePadding();
        if (last->id.kind == input::InputKind::Axis)
            ImGui::TextDisabled("Last: %s (%s) %d%%", ctx_.input.describe(last->id).c_str(), deviceDisplayName(last->id.device).c_str(), static_cast<int>(last->axis * 100 + 0.5f));
        else
            ImGui::TextDisabled("Last: %s (%s) %s", ctx_.input.describe(last->id).c_str(), deviceDisplayName(last->id.device).c_str(), last->pressed ? "pressed" : "released");
        ImGui::SameLine();
    }
    if (ImGui::Button("Rescan")) ctx_.input.rescan();
}

void Ui::drawDevicesTab() {
    if (devices_.empty() && emptyState("No devices", "Rescan")) ctx_.input.rescan();
    const float fs = ImGui::GetFontSize();
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    // Stays on the current line when an item of this width still fits before the right edge, else starts a new line.
    auto sameLineIfFits = [right](float width) {
        const float next = ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x;
        if (next + width <= right) ImGui::SameLine();
    };
    for (const auto& d : devices_) {
        ImGui::PushID(d.key.c_str());
        if (ImGui::CollapsingHeader(d.name.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("%s  %04x:%04x  %zu buttons, %d hats, %d axes", d.path.c_str(), d.vendor, d.product, d.buttonCodes.size(), d.hatCount, d.axisCount);
            ImGui::PopStyleColor();
            const float cell = ImGui::GetTextLineHeight() * 1.9f;
            // key caps in the theme's own colours: released like a field (with an edge, light themes have white on white),
            // pressed in its "ok" colour with black or white text, whichever reads
            const ImVec4 okC = ui::palette::kOk;
            const bool okIsLight = 0.2126f * okC.x + 0.7152f * okC.y + 0.0722f * okC.z > 0.5f;
            const ImVec4 okInk = okIsLight ? ImVec4(0.05f, 0.07f, 0.06f, 1) : ImVec4(1, 1, 1, 1);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
            for (size_t i = 0; i < d.buttonCodes.size(); ++i) {
                if (i != 0) sameLineIfFits(cell);
                const bool on = d.buttonState[i];
                const ImGuiStyle& st = ImGui::GetStyle();
                ImGui::PushStyleColor(ImGuiCol_Button, on ? okC : st.Colors[ImGuiCol_FrameBg]);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, on ? okC : st.Colors[ImGuiCol_FrameBgHovered]);
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, on ? okC : st.Colors[ImGuiCol_FrameBgActive]);
                ImGui::PushStyleColor(ImGuiCol_Border, on ? okC : ui::palette::kBorder);
                ImGui::PushStyleColor(ImGuiCol_Text, on ? okInk : ui::palette::kText);
                char label[32];
                snprintf(label, sizeof label, "%zu", i + 1);
                ImGui::Button(label, ImVec2(cell, cell));
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Button %zu (code %d)", i + 1, d.buttonCodes[i]);
                ImGui::PopStyleColor(5);
            }
            ImGui::PopStyleVar();
            for (size_t a = 0; a < d.axisCodes.size(); ++a) {
                char label[64], overlay[16];
                snprintf(label, sizeof label, "Axis %zu (%s)", a + 1, input::axisName(d.axisCodes[a]));
                snprintf(overlay, sizeof overlay, "%d%%", static_cast<int>(d.axisValue[a] * 100 + 0.5f));
                ImGui::PushID(static_cast<int>(a));
                const float labelX = ImGui::GetCursorPosX();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(label);
                ImGui::SameLine(labelX + std::max(fs * 10, ImGui::GetItemRectSize().x + ImGui::GetStyle().ItemSpacing.x));
                const float barWidth = std::clamp(ImGui::GetContentRegionAvail().x, fs * 6, fs * 22);
                ImGui::ProgressBar(d.axisValue[a], ImVec2(barWidth, 0), overlay);
                const input::InputId axisId{d.key, input::InputKind::Axis, d.axisCodes[a], 0};
                const AxisCalibration* cal = ctx_.settings.calibrationFor(axisId);
                sameLineIfFits(ImGui::CalcTextSize("Calibrate").x + ImGui::GetStyle().FramePadding.x * 2);
                if (ImGui::SmallButton("Calibrate")) openCalibration(axisId);
                if (cal) {
                    sameLineIfFits(fs * 8);
                    if (cal->valid()) {
                        std::string gates;
                        const int codes[4] = {cal->cutoffBtn, cal->idleBtn, cal->milBtn, cal->abBtn};
                        const char* names[4] = {"cut-off", "idle", "max", "afterburner"};
                        for (int g = 0; g < 4; ++g)
                            if (codes[g] >= 0) gates += std::string(gates.empty() ? "" : ", ") + names[g] + " " + ctx_.input.describe({d.key, input::InputKind::Button, codes[g], 0});
                        ImGui::PushStyleColor(ImGuiCol_Text, kGreen);
                        ImGui::TextWrapped("Calibrated%s%s", gates.empty() ? "" : ": ", gates.c_str());
                        ImGui::PopStyleColor();
                    }
                    else ImGui::TextColored(kYellow, "Invalid calibration");
                }
                ImGui::PopID();
            }
            for (int h = 0; h < d.hatCount; ++h) {
                auto [x, y] = d.hats[static_cast<size_t>(h)];
                ImGui::Text("Hat %d: x=%d y=%d  %s%s%s%s", h + 1, x, y, y < 0 ? "Up " : "", x > 0 ? "Right " : "", y > 0 ? "Down " : "", x < 0 ? "Left" : "");
            }
        }
        ImGui::PopID();
    }
}

}  // namespace lr::app
