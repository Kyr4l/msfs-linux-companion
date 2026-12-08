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

// ---------------------------------------------------------------- Vibration

namespace {
bool sameRule(const haptics::HapticsConfig& a, const haptics::HapticsConfig& b, const std::string& id) {
    const haptics::RuleConfig x = a.rule(id), y = b.rule(id);
    return x.enabled == y.enabled && std::fabs(x.gain - y.gain) < 1e-4f;
}
const haptics::DeviceConfig* deviceIn(const haptics::HapticsConfig& c, const std::string& key) {
    auto it = c.devices.find(key);
    return it == c.devices.end() ? nullptr : &it->second;
}
}  // namespace

int Ui::vibChanges() const {
    int n = (vibDraft_.enabled != vibBase_.enabled) + (std::fabs(vibDraft_.master - vibBase_.master) > 1e-4f);
    for (const auto& info : ctx_.haptics.rules()) n += !sameRule(vibDraft_, vibBase_, info.id);
    for (const auto& [key, dc] : vibDraft_.devices) {
        const haptics::DeviceConfig* b = deviceIn(vibBase_, key);
        n += !b || !(*b == dc);
    }
    return n;
}

void Ui::drawVibrationToolbar() {
    const haptics::HapticsStatus hs = ctx_.haptics.status();
    const bool on = vibInit_ ? vibDraft_.enabled : ctx_.settings.haptics.enabled;
    if (on) {
        if (hs.telemetryFresh) pill(kGreen, "Live");
        else pill(kYellow, status_.state != sim::ConnState::Connected ? "No simulator" : hs.flying ? "Waiting for data" : "Not flying");
        ImGui::SameLine();
    }
    if (!ctx_.winwing.devices().empty()) {  // none: the empty line has it
        if (ImGui::Button("Rescan")) ctx_.winwing.rescan();
        ImGui::SameLine();
    }
    if (ImGui::Button("Stop")) ctx_.haptics.stopAll();
}

void Ui::drawVibrationTab() {
    vibDrawn_ = true;
    const haptics::HapticsConfig& saved = ctx_.settings.haptics;
    if (!vibInit_) {
        vibDraft_ = vibBase_ = saved;
        vibInit_ = true;
    }
    haptics::HapticsConfig& cfg = vibDraft_;
    const haptics::HapticsStatus hs = ctx_.haptics.status();
    const float fs = ImGui::GetFontSize();
    bool changed = false;
    const float bar = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y * 2;
    ImGui::BeginChild("##vibration_body", ImVec2(0, -bar));

    ImGui::SeparatorText("General");
    fieldLabel("Vibration");
    changed |= toggleSwitch("##vib_on", &cfg.enabled);
    markChanged(cfg.enabled != vibBase_.enabled);
    fieldLabel("Strength");
    changed |= sliderFieldF("strength", &cfg.master, 0.0f, 1.5f);
    markChanged(std::fabs(cfg.master - vibBase_.master) > 1e-4f);
    fieldLabel("Motors");
    ImGui::ProgressBar(hs.left, ImVec2(fs * 10, 0), "Left");
    ImGui::SameLine();
    ImGui::ProgressBar(hs.right, ImVec2(fs * 10, 0), "Right");

    ImGui::SeparatorText("Devices");
    const auto devices = ctx_.winwing.devices();
    if (devices.empty() && emptyState("No WINCTRL devices", "Rescan")) ctx_.winwing.rescan();
    for (const auto& d : devices) {
        ImGui::PushID(d.key.c_str());
        haptics::DeviceConfig& dc = cfg.devices[d.key];
        if (!dc.identity.known()) {  // the built-in address: not an edit
            dc.identity = d.identity;
            vibBase_.devices[d.key].identity = d.identity;
            if (!deviceIn(saved, d.key)) vibBase_.devices[d.key].enabled = dc.enabled;
        }
        const haptics::DeviceConfig& db = vibBase_.devices[d.key];
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(d.name.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("%s  %04x%s", d.path.c_str(), d.pid, d.open ? "" : ("  Not open: " + d.error).c_str());
        fieldLabel("Vibrate");
        changed |= toggleSwitch("##vibrate", &dc.enabled);
        markChanged(dc.enabled != db.enabled);
        const bool single = dc.identity.singleMotor();
        fieldLabel("Test");
        if (single) {
            if (ImGui::Button("Test")) ctx_.haptics.pulse(d.key, 0.6f, 0.6f, 500);
        } else {
            if (ImGui::Button("Left")) ctx_.haptics.pulse(d.key, 0.6f, 0.0f, 500);
            ImGui::SameLine();
            if (ImGui::Button("Right")) ctx_.haptics.pulse(d.key, 0.0f, 0.6f, 500);
            ImGui::SameLine();
            if (ImGui::Button("Both")) ctx_.haptics.pulse(d.key, 0.6f, 0.6f, 500);
        }
        ImGui::SameLine();
        if (ImGui::Button("Discover")) ctx_.winwing.discover(d.key);

        if (ImGui::TreeNode("Motors")) {
            for (const auto& c : d.controllers) {
                ImGui::PushID(c.device);
                fieldLabel(("Controller " + std::to_string(c.device)).c_str());
                ImGui::TextDisabled("0x%02x  family %d  %s", c.device, c.family, c.name.c_str());
                ImGui::SameLine();
                if (single) {
                    if (ImGui::SmallButton("Use")) { dc.identity.family = c.family; dc.identity.left = dc.identity.right = {c.device, dc.identity.left.index}; changed = true; }
                } else {
                    if (ImGui::SmallButton("Left")) { dc.identity.family = c.family; dc.identity.left.device = c.device; changed = true; }
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Right")) { dc.identity.family = c.family; dc.identity.right.device = c.device; changed = true; }
                }
                ImGui::PopID();
            }
            bool two = !single;
            fieldLabel("Two motors");
            if (toggleSwitch("##two_motors", &two)) {
                if (two) { dc.identity.right = dc.identity.left; dc.identity.right.index++; }
                else dc.identity.right = dc.identity.left;
                changed = true;
            }
            auto number = [&](const char* label, int& v) {
                fieldLabel(label);
                ImGui::SetNextItemWidth(fs * 6);
                changed |= ImGui::InputInt((std::string("##") + label).c_str(), &v, 0, 0);
            };
            number("Family", dc.identity.family);
            number(single ? "Device" : "Left device", dc.identity.left.device);
            number(single ? "Index" : "Left index", dc.identity.left.index);
            if (single) {
                dc.identity.right = dc.identity.left;
            } else {
                number("Right device", dc.identity.right.device);
                number("Right index", dc.identity.right.index);
            }
            fieldLabel("");
            ImGui::TextDisabled("%s", dc.identity == db.identity ? (d.identityIsDefault ? "Default" : "Custom") : "Changed");
            ImGui::TreePop();
        }
        ImGui::PopID();
    }

    ImGui::SeparatorText("Rules");
    if (ImGui::BeginTable("rules", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_WidthFixed, fs * 2);
        ImGui::TableSetupColumn("Rule", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Gain", ImGuiTableColumnFlags_WidthFixed, fs * 15);
        ImGui::TableSetupColumn("Level", ImGuiTableColumnFlags_WidthFixed, fs * 7);
        ImGui::TableHeadersRow();
        for (const auto& info : ctx_.haptics.rules()) {
            ImGui::PushID(info.id);
            haptics::RuleConfig& rc = cfg.rules[info.id];
            const haptics::RuleConfig rb = vibBase_.rule(info.id);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            changed |= ImGui::Checkbox("##on", &rc.enabled);
            markChanged(rc.enabled != rb.enabled);
            ImGui::TableSetColumnIndex(1);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(info.label);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", info.description);
            ImGui::TableSetColumnIndex(2);
            changed |= sliderFieldF("gain", &rc.gain, 0.0f, 2.0f, "%.2f", fs * 7);
            markChanged(std::fabs(rc.gain - rb.gain) > 1e-4f);
            ImGui::TableSetColumnIndex(3);
            auto it = hs.contrib.find(info.id);
            ImGui::ProgressBar(it == hs.contrib.end() ? 0.f : it->second, ImVec2(-1, 0), "");
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    ImGui::SeparatorText("Telemetry");
    {
        const sim::Telemetry& t = hs.telemetry;
        if (!t.valid) emptyState("No data");
        else
            ImGui::TextDisabled("On ground %d  GS %.0f kt  IAS %.0f kt  AGL %.0f ft  G %.2f  VS %.0f fpm\nStall %d  Overspeed %d  Gear %.2f  Flaps %.2f  Spoilers %.2f (has %d)  N1 %.0f/%.0f  Torque %.0f/%.0f  Engine type %.0f  Camera %.0f  Reverse %.2f/%.2f  Brakes %.2f/%.2f  Rotor %.0f%%  Collective %.0f%%",
                                t.onGround > 0.5, t.groundSpeedKt, t.iasKt, t.altAgl, t.gForce, t.verticalSpeedFpm, t.stallWarning > 0.5, t.overspeedWarning > 0.5,
                                t.gearPct, t.flapsPct, t.spoilersHandle, t.spoilerAvailable > 0.5, t.n1Eng1, t.n1Eng2, t.torqueEng1, t.torqueEng2, t.engineType, t.cameraState, t.reverse1, t.reverse2, t.brakeLeft, t.brakeRight, t.rotorRpmPct * 100.0, t.collective * 100.0);
    }
    ImGui::EndChild();

    if (changed) {  // felt at once
        ctx_.haptics.setConfig(cfg);
        vibPreview_ = true;
    } else if (!vibPreview_ && vibChanges()) {  // back on the page with edits
        ctx_.haptics.setConfig(cfg);
        vibPreview_ = true;
    }
    ImGui::Separator();
    switch (saveBar("vibration", vibChanges())) {
        case 1:
            ctx_.settings.haptics = cfg;
            vibBase_ = cfg;
            ctx_.pushHapticsConfig();
            ctx_.save();
            vibPreview_ = false;
            break;
        case -1:
            vibDraft_ = vibBase_;
            ctx_.pushHapticsConfig();
            vibPreview_ = false;
            break;
        default: break;
    }
}

}  // namespace lr::app
