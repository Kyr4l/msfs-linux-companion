// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The EFIS page: one tab per WINCTRL panel (MCDU, FCU). Their settings are edited in place (the panels show them at once while the
// page is shown), changed ones framed, and kept together by one Save.
#include "ui/Ui.hpp"
#include "ui/UiCommon.hpp"
#include "ui/Theme.hpp"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <string>
#include <tuple>
#include <utility>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "desktop/AudioControl.hpp"
#include "desktop/DesktopService.hpp"
#include "fcu/FcuAircraft.hpp"
#include "fcu/FcuProtocol.hpp"
#include "fcu/FcuService.hpp"

namespace lr::app {

using namespace uidetail;

namespace {

int mcduChanges(const desktop::McduConfig& a, const desktop::McduConfig& b) {
    return (a.screenPercent != b.screenPercent) + (a.keysPercent != b.keysPercent) + (a.ledPercent != b.ledPercent) + (a.autoBrightness != b.autoBrightness) +
           (a.autoScreen != b.autoScreen || a.autoKeys != b.autoKeys || a.autoLeds != b.autoLeds) + (a.sleepMinutes != b.sleepMinutes) +
           (a.keyboardLayout != b.keyboardLayout) + (a.shortcuts != b.shortcuts) +
           (a.directApps != b.directApps) + (a.webSearches != b.webSearches) + (a.homeAirport != b.homeAirport) +
           (a.systemLook != b.systemLook) + (a.gpuView != b.gpuView) + (a.diskView != b.diskView) + (a.font != b.font) + (a.loadColors != b.loadColors) +
           (a.avionicsFuel != b.avionicsFuel) + (a.avionicsTemp != b.avionicsTemp) + (a.pageStyle != b.pageStyle) + (a.switchKey != b.switchKey) +
           (a.switchHold != b.switchHold);
}

// What the MCDU's own pages change while they are used (the disk shown, the clock ...): taken into the edits as they come.
void takeRuntimePrefs(desktop::McduConfig& to, const desktop::McduConfig& from) {
    to.diskMount = from.diskMount;
    to.gpuIndex = from.gpuIndex;
    to.refreshSeconds = from.refreshSeconds;
    to.clockUtc = from.clockUtc;
    to.clock12h = from.clock12h;
    to.mediaVolumeAll = from.mediaVolumeAll;
    to.homeAirport = from.homeAirport;
    to.netBits = from.netBits;
}

const fcu::Button kFcuButtons[] = {fcu::Button::SpdMach, fcu::Button::Loc, fcu::Button::HdgTrk, fcu::Button::Ap1, fcu::Button::Ap2,
                                   fcu::Button::Athr, fcu::Button::Exped, fcu::Button::Metric, fcu::Button::Appr};
const fcu::Button kFcuControls[] = {
    fcu::Button::SpdDec, fcu::Button::SpdInc, fcu::Button::SpdPush, fcu::Button::SpdPull, fcu::Button::HdgDec, fcu::Button::HdgInc,
    fcu::Button::HdgPush, fcu::Button::HdgPull, fcu::Button::AltDec, fcu::Button::AltInc, fcu::Button::AltPush, fcu::Button::AltPull,
    fcu::Button::VsDec, fcu::Button::VsInc, fcu::Button::VsPush, fcu::Button::VsPull, fcu::Button::SpdMach, fcu::Button::Loc,
    fcu::Button::HdgTrk, fcu::Button::Ap1, fcu::Button::Ap2, fcu::Button::Athr, fcu::Button::Exped, fcu::Button::Metric, fcu::Button::Appr};

int fcuChanges(const desktop::FcuConfig& a, const desktop::FcuConfig& b) {
    int n = (a.flightDisplays != b.flightDisplays) + (a.aircraftLighting != b.aircraftLighting) + (a.spdShows != b.spdShows) + (a.hdgShows != b.hdgShows) + (a.altShows != b.altShows) +
            (a.vsShows != b.vsShows) + (a.spdKnob != b.spdKnob) + (a.hdgKnob != b.hdgKnob) + (a.altKnob != b.altKnob) + (a.vsKnob != b.vsKnob) +
            (a.autoBrightness != b.autoBrightness) + (a.autoBacklight != b.autoBacklight || a.autoScreen != b.autoScreen || a.autoLights != b.autoLights) +
            (a.backlightPercent != b.backlightPercent) + (a.screenPercent != b.screenPercent) +
            (a.lightsPercent != b.lightsPercent) + (a.switchButton != b.switchButton) + (a.switchHold != b.switchHold) +
            (a.pingHost != b.pingHost) + (a.outputLit != b.outputLit) + (a.outputUnlit != b.outputUnlit) + (a.voiceDb != b.voiceDb) + (a.voiceSource != b.voiceSource) + (a.voiceApp != b.voiceApp);
    for (fcu::Button bt : kFcuButtons) n += a.buttonFunction(fcu::buttonId(bt)) != b.buttonFunction(fcu::buttonId(bt));
    for (fcu::Button bt : kFcuControls) {
        const std::string id = fcu::buttonId(bt);
        const bool offA = std::find(a.flightOff.begin(), a.flightOff.end(), id) != a.flightOff.end();
        const bool offB = std::find(b.flightOff.begin(), b.flightOff.end(), id) != b.flightOff.end();
        n += offA != offB;
    }
    return n;
}

// ---------------------------------------------------------------- the FCU's picture

// Drawn on an 840 x 296 grid, after a photo of the unit (the mockup's drawing).
constexpr float kFcuW = 840, kFcuH = 296;
struct FcuRect { fcu::Button button; float x, y, w, h; const char* label; float lampY, lampH; };
const FcuRect kFcuSquare[] = {
    {fcu::Button::Ap1, 365, 156, 50, 38, "AP1", 160, 3},   {fcu::Button::Ap2, 435, 156, 50, 38, "AP2", 160, 3},
    {fcu::Button::Athr, 398, 224, 54, 44, "A/THR", 229, 4}, {fcu::Button::Loc, 242, 236, 56, 32, "LOC", 240, 3},
    {fcu::Button::Exped, 540, 236, 56, 32, "EXPED", 240, 3}, {fcu::Button::Appr, 705, 236, 56, 32, "APPR", 240, 3},
};
struct FcuRound { fcu::Button button; float x, y, r; const char* top; const char* bottom; float labelY; };
const FcuRound kFcuRound[] = {
    {fcu::Button::SpdMach, 45, 122, 19, "SPD", "MACH", 160},
    {fcu::Button::HdgTrk, 424, 128, 18, "", "", 0},
    {fcu::Button::Metric, 648, 124, 19, "METRIC", "ALT", 161},
};
struct FcuKnob { fcu::Button dec, inc, push, pull; float x, y, r; bool dark; };
const FcuKnob kFcuKnobs[] = {
    {fcu::Button::SpdDec, fcu::Button::SpdInc, fcu::Button::SpdPush, fcu::Button::SpdPull, 137, 157, 40, false},
    {fcu::Button::HdgDec, fcu::Button::HdgInc, fcu::Button::HdgPush, fcu::Button::HdgPull, 277, 157, 40, false},
    {fcu::Button::AltDec, fcu::Button::AltInc, fcu::Button::AltPush, fcu::Button::AltPull, 567, 162, 34, true},
    {fcu::Button::VsDec, fcu::Button::VsInc, fcu::Button::VsPush, fcu::Button::VsPull, 735, 160, 40, false},
};

bool lampOf(const fcu::Lamps& l, fcu::Button b) {
    switch (b) {
        case fcu::Button::Loc: return l.loc;
        case fcu::Button::Ap1: return l.ap1;
        case fcu::Button::Ap2: return l.ap2;
        case fcu::Button::Athr: return l.athr;
        case fcu::Button::Exped: return l.exped;
        case fcu::Button::Appr: return l.appr;
        default: return false;
    }
}

// What a display window shows on the page: '#' is the unit's small "o" of the hundreds
std::string shownText(const std::string& s) {
    std::string out = s;
    std::replace(out.begin(), out.end(), '#', 'o');
    return out;
}

const std::pair<const char*, const char*> kShows[] = {{"none", "None"}, {"cpu", "CPU load"}, {"cpu_temp", "CPU temperature"},
                                                      {"gpu", "GPU load"}, {"gpu_temp", "GPU temperature"}, {"ram", "Memory"},
                                                      {"clock", "Clock"}, {"timer", "Timer"}, {"ping", "Ping"},
                                                      {"net_down", "Download"}, {"net_up", "Upload"}, {"progress", "Progress"}};
const std::pair<const char*, const char*> kKnobs[] = {{"none", "None"}, {"timer", "Timer"}, {"mcdu_scroll", "Scroll MCDU"}};
const std::pair<const char*, const char*> kButtonFns[] = {{"none", "None"}, {"mic", "Mute mic"}, {"deafen", "Deafen"}, {"timer", "Timer"},
                                                          {"play_pause", "Play/Pause"}, {"next", "Next track"}, {"previous", "Previous track"},
                                                          {"output", "Audio output"}, {"voice", "Voice (TX)"}, {"progress", "Progress"}};

// The sound outputs for "Audio output", asked of the sound server when a list opens (at most every 3 s): the UI thread waits for pactl
struct OutputList {
    bool inputs = false;  // the microphones instead
    std::vector<desktop::AudioOutput> list;
    double at = -100;
    void refresh() {
        if (ImGui::GetTime() - at < 3) return;
        list = inputs ? desktop::AudioControl().inputs() : desktop::AudioControl().outputs();
        at = ImGui::GetTime();
    }
    std::string label(const std::string& name) const {
        if (name.empty()) return inputs ? "Default" : "None";
        for (const auto& o : list)
            if (o.name == name) return o.description;
        return name;
    }
};
OutputList gOutputs, gInputs = [] {
    OutputList l;
    l.inputs = true;
    return l;
}();

}  // namespace

void Ui::previewPanels() {
    if (!ctx_.desktop) return;
    ctx_.desktop->configure(ctx_.settings.desktop, mcduDraft_, fcuDraft_, x52Draft_);
    panelsPreview_ = true;
}

void Ui::drawPanelsTab() {
    if (!ctx_.desktop) return;
    panelsDrawn_ = true;
    // the edits start from the saved settings; settings saved elsewhere (the MCDU's own pages) join them
    if (!panelsInit_) {
        mcduDraft_ = mcduBase_ = ctx_.settings.mcdu;
        fcuDraft_ = fcuBase_ = ctx_.settings.fcu;
        x52Draft_ = x52Base_ = ctx_.settings.x52;
        panelsInit_ = true;
    }
    if (!(ctx_.settings.mcdu == mcduBase_)) {
        if (mcduDraft_ == mcduBase_) mcduDraft_ = ctx_.settings.mcdu;
        else takeRuntimePrefs(mcduDraft_, ctx_.settings.mcdu);
        mcduBase_ = ctx_.settings.mcdu;
    }
    if (!(ctx_.settings.fcu == fcuBase_)) {
        if (fcuDraft_ == fcuBase_) fcuDraft_ = ctx_.settings.fcu;
        fcuBase_ = ctx_.settings.fcu;
    }
    if (!(ctx_.settings.x52 == x52Base_)) {  // the fuel or baro unit changed on the unit itself
        if (x52Draft_ == x52Base_) x52Draft_ = ctx_.settings.x52;
        else x52Draft_.fuelUnit = ctx_.settings.x52.fuelUnit, x52Draft_.baroInHg = ctx_.settings.x52.baroInHg;
        x52Base_ = ctx_.settings.x52;
    }
    syncFcuMapping();
    const int changes = mcduChanges(mcduDraft_, mcduBase_) + fcuChanges(fcuDraft_, fcuBase_) + fcuMappingChanges() + x52Changes(x52Draft_, x52Base_);
    if (!panelsPreview_ && changes) previewPanels();  // back on the page: the edits are shown again

    // a panel's tab shows while it is plugged in, while it has edits not saved yet, or when a link opened it (a binding's FCU part):
    // a computer that never had a unit does not show its tab
    const bool there[3] = {ctx_.desktop->mcdu().status().deviceOpen, ctx_.desktop->fcu().status().deviceOpen, ctx_.desktop->x52().status().deviceOpen};
    const bool edited[3] = {mcduChanges(mcduDraft_, mcduBase_) > 0, fcuChanges(fcuDraft_, fcuBase_) + fcuMappingChanges() > 0, x52Changes(x52Draft_, x52Base_) > 0};
    const char* const names[3] = {"MCDU", "FCU", "X52"};
    std::vector<const char*> shownNames;
    std::vector<bool> greyed;
    std::vector<int> shownTabs;
    for (int i = 0; i < 3; ++i)
        if (ctx_.settings.allPanelTabs || there[i] || edited[i] || (panelLinked_ && panelTab_ == i)) {
            shownNames.push_back(names[i]);
            greyed.push_back(!there[i]);
            shownTabs.push_back(i);
        }
    if (shownTabs.empty()) {
        ImGui::Spacing();
        ImGui::TextDisabled("No MCDU, FCU or X52 connected.");
        ImGui::TextDisabled("Connect a device to show its tab, or turn on Show all EFIS tabs in Settings.");
        return;
    }
    int pick = 0;
    for (size_t i = 0; i < shownTabs.size(); ++i)
        if (shownTabs[i] == panelTab_) pick = static_cast<int>(i);
    panelTab_ = shownTabs[static_cast<size_t>(pick)];
    if (tabRow("panels", shownNames, pick)) {
        panelTab_ = shownTabs[static_cast<size_t>(pick)];
        panelLinked_ = false;
    }
    ImGui::Spacing();
    const float bar = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y * 2;
    ImGui::BeginChild("##panel", ImVec2(0, -bar));
    if (panelTab_ == 0) drawMcduTab();
    else if (panelTab_ == 1) drawFcuTab();
    else drawX52Tab();
    ImGui::EndChild();
    ImGui::Separator();
    switch (saveBar("panels", changes)) {
        case 1:
            ctx_.settings.mcdu = mcduBase_ = mcduDraft_;
            ctx_.settings.fcu = fcuBase_ = fcuDraft_;
            ctx_.settings.x52 = x52Base_ = x52Draft_;
            saveFcuMapping();
            ctx_.pushDesktopConfig();
            ctx_.save();
            panelsPreview_ = false;
            break;
        case -1:
            mcduDraft_ = mcduBase_;
            fcuDraft_ = fcuBase_;
            x52Draft_ = x52Base_;
            revertFcuMapping();
            ctx_.pushDesktopConfig();
            panelsPreview_ = false;
            break;
        default: break;
    }
}

void Ui::drawFcuPicture(float width) {
    fcu::FcuService& svc = ctx_.desktop->fcu();
    const fcu::ServiceStatus st = svc.status();
    const float k = width / kFcuW, height = kFcuH * k;
    const ImVec2 o = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    auto at = [&](float x, float y) { return ImVec2(o.x + x * k, o.y + y * k); };
    auto text = [&](float size, float cx, float baseline, ImU32 col, const char* s) {  // centred on cx, sitting on the baseline
        const ImVec2 ts = font->CalcTextSizeA(size * k, FLT_MAX, 0.0f, s);
        dl->AddText(font, size * k, ImVec2(o.x + cx * k - ts.x * 0.5f, o.y + baseline * k - ts.y * 0.8f), col, s);
    };
    const ImU32 amber = IM_COL32(247, 194, 27, 255), white = IM_COL32(232, 238, 243, 255);

    // the body, its screws, the display strip
    dl->AddRectFilled(o, at(kFcuW, kFcuH), IM_COL32(76, 90, 104, 255), 6 * k);
    for (const ImVec2 p : {ImVec2(18, 16), ImVec2(822, 16), ImVec2(18, 280), ImVec2(822, 280), ImVec2(196, 272), ImVec2(640, 272)}) {
        dl->AddCircleFilled(at(p.x, p.y), 5 * k, IM_COL32(58, 70, 82, 255));
        dl->AddCircle(at(p.x, p.y), 5 * k, IM_COL32(42, 51, 60, 255));
    }
    dl->AddRectFilled(at(88, 26), at(768, 84), IM_COL32(11, 12, 10, 255), 3 * k);
    dl->AddLine(at(422, 34), at(422, 76), IM_COL32(141, 146, 152, 255), 2 * k);
    dl->AddLine(at(429, 34), at(429, 76), IM_COL32(141, 146, 152, 255), 2 * k);

    // what the displays show now
    const fcu::Display& d = st.display;
    auto label = [&](bool on, float cx, float baseline, const char* s) { if (on) text(13, cx, baseline, amber, s); };
    label(d.spdLabel, 116, 45, "SPD");
    label(d.machLabel, 160, 45, "MACH");
    label(d.hdgLabel, 244, 45, "HDG");
    label(d.trkLabel, 278, 45, "TRK");
    label(d.latLabel, 312, 45, "LAT");
    label(d.hdgVsLabel, 392, 50, "HDG");
    label(d.hdgVsLabel, 460, 50, "V/S");
    label(d.trkFpaLabel, 392, 72, "TRK");
    label(d.trkFpaLabel, 460, 72, "FPA");
    label(d.altLabel, 572, 45, "ALT");
    label(d.vsLabel, 704, 45, "V/S");
    label(d.fpaLabel, 744, 45, "FPA");
    if (d.lvlChLabel) {
        text(13, 645, 45, amber, "LVL/CH");
        const ImVec2 bracket1[] = {at(598, 48), at(598, 40), at(617, 40)}, bracket2[] = {at(672, 40), at(700, 40), at(700, 48)};
        dl->AddPolyline(bracket1, 3, amber, 0, 2 * k);
        dl->AddPolyline(bracket2, 3, amber, 0, 2 * k);
    }
    std::string vs = shownText(d.vs);
    if (d.vsPlus) vs = "+" + vs;
    else if (d.vsMinus) vs = "-" + vs;
    text(30, 146, 77, amber, shownText(d.spd).c_str());
    text(30, 278, 77, amber, shownText(d.hdg).c_str());
    text(30, 568, 77, amber, shownText(d.alt).c_str());
    text(30, 704, 77, amber, vs.c_str());
    for (const auto& [on, x] : {std::pair{d.spdDot, 192.0f}, std::pair{d.hdgDot, 322.0f}, std::pair{d.altDot, 626.0f}})
        if (on) dl->AddCircleFilled(at(x, 66), 5 * k, amber);

    // the printed lines and labels
    dl->AddLine(at(347, 112), at(347, 268), IM_COL32(201, 208, 214, 255), 1.5f * k);
    dl->AddLine(at(500, 112), at(500, 268), IM_COL32(201, 208, 214, 255), 1.5f * k);
    text(10, 383, 125, white, "HDG");
    text(10, 383, 137, white, "TRK");
    text(10, 466, 125, white, "V/S");
    text(10, 466, 137, white, "FPA");
    text(10, 731, 114, white, "UP");
    text(10, 716, 216, white, "DN");
    static const char* const kLevelOff[] = {"PUSH", "TO", "LEVEL", "OFF"};
    for (int i = 0; i < 4; ++i) text(10, 808, 148 + 12.0f * i, white, kLevelOff[i]);

    const ImVec2 cursor = ImGui::GetCursorPos();
    auto held = [&](fcu::Button b) { return (st.buttonsDown >> static_cast<unsigned>(b)) & 1u; };
    // On the Mapping tab a click selects the part instead of pressing it; the selected part has an accent frame, the parts the
    // profile sets a thin one.
    const bool pick = fcuPickMode_;
    auto partSet = [&](const std::string& part) {
        if (fcuReadDraft_.count(part)) return true;
        fcu::Button b{};
        if (!fcu::buttonFromId(part, b)) return false;
        for (const auto& bd : fcuBindDraft_)
            if (bd.input.code == static_cast<int>(b)) return true;
        return false;
    };
    auto frame = [&](ImVec2 a, ImVec2 b, bool selected, bool set, float rounding) {
        if (!pick || !(selected || set)) return;
        const float m = 3 * k;
        dl->AddRect(ImVec2(a.x - m, a.y - m), ImVec2(b.x + m, b.y + m), ImGui::GetColorU32(kAccent), rounding + m, 0, selected ? 3 * k : 1.5f * k);
    };
    auto press = [&](fcu::Button b, const std::string& part) {
        if (pick) fcuPart_ = part;
        else svc.pressButton(b);
    };
    if (pick) {  // the four displays
        static const std::pair<const char*, float> kWindows[] = {{"spd", 96}, {"hdg", 228}, {"alt", 512}, {"vs", 648}};
        for (const auto& [part, x] : kWindows) {
            const float w = std::string(part) == "alt" ? 120 : 112;
            const ImVec2 a = at(x, 28), b = at(x + w, 82);
            ImGui::SetCursorScreenPos(a);
            ImGui::PushID(part);
            if (ImGui::InvisibleButton("display", ImVec2(b.x - a.x, b.y - a.y))) fcuPart_ = part;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s display", fcu::partLabel(part));
            ImGui::PopID();
            frame(a, b, fcuPart_ == part, partSet(part), 2 * k);
        }
    }
    // the square buttons with their lamps
    for (const FcuRect& r : kFcuSquare) {
        const ImVec2 a = at(r.x, r.y), b = at(r.x + r.w, r.y + r.h);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(static_cast<int>(r.button));
        if (ImGui::InvisibleButton("sq", ImVec2(b.x - a.x, b.y - a.y))) press(r.button, fcu::buttonId(r.button));
        const bool down = ImGui::IsItemActive() || held(r.button), hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        dl->AddRectFilled(a, b, down ? IM_COL32(48, 54, 60, 255) : hovered ? IM_COL32(34, 38, 43, 255) : IM_COL32(21, 24, 27, 255), 3 * k);
        dl->AddRect(a, b, IM_COL32(10, 11, 12, 255), 3 * k, 0, 2 * k);
        frame(a, b, fcuPart_ == fcu::buttonId(r.button), partSet(fcu::buttonId(r.button)), 3 * k);
        const float lampX = r.x + (r.w - 30) * 0.5f;
        dl->AddRectFilled(at(lampX, r.lampY), at(lampX + 30, r.lampY + r.lampH), lampOf(st.lamps, r.button) ? IM_COL32(91, 209, 127, 255) : IM_COL32(42, 48, 56, 255));
        text(11, r.x + r.w * 0.5f, r.y + r.h * 0.5f + 7, white, r.label);
    }
    // the round buttons
    for (const FcuRound& r : kFcuRound) {
        ImGui::SetCursorScreenPos(at(r.x - r.r, r.y - r.r));
        ImGui::PushID(100 + static_cast<int>(r.button));
        if (ImGui::InvisibleButton("rd", ImVec2(r.r * 2 * k, r.r * 2 * k))) press(r.button, fcu::buttonId(r.button));
        const bool down = ImGui::IsItemActive() || held(r.button), hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        dl->AddCircleFilled(at(r.x, r.y), r.r * k, down ? IM_COL32(48, 54, 60, 255) : hovered ? IM_COL32(30, 34, 38, 255) : IM_COL32(14, 16, 18, 255));
        dl->AddCircle(at(r.x, r.y), r.r * k, IM_COL32(174, 182, 189, 255), 0, 3 * k);
        frame(at(r.x - r.r, r.y - r.r), at(r.x + r.r, r.y + r.r), fcuPart_ == fcu::buttonId(r.button), partSet(fcu::buttonId(r.button)), r.r * k);
        if (*r.top) text(10, r.x, r.labelY, white, r.top);
        if (*r.bottom) text(10, r.x, r.labelY + 12, white, r.bottom);
    }
    // the knobs, as in MSFS: the wheel or a left-button drag turns, a right click pushes, a wheel click pulls
    for (const FcuKnob& kn : kFcuKnobs) {
        ImGui::SetCursorScreenPos(at(kn.x - kn.r, kn.y - kn.r));
        ImGui::PushID(200 + static_cast<int>(kn.push));
        ImGui::InvisibleButton("knob", ImVec2(kn.r * 2 * k, kn.r * 2 * k),
                               ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
        const bool hovered = ImGui::IsItemHovered();
        const std::string knobParts[] = {fcu::buttonId(kn.dec), fcu::buttonId(kn.inc), fcu::buttonId(kn.push), fcu::buttonId(kn.pull)};
        const bool knobSelected = std::find(std::begin(knobParts), std::end(knobParts), fcuPart_) != std::end(knobParts);
        const bool knobSet = std::any_of(std::begin(knobParts), std::end(knobParts), partSet);
        if (pick) {  // a click selects the knob's push (its four parts are listed together)
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !knobSelected) fcuPart_ = knobParts[2];
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) fcuPart_ = knobParts[2];
            if (ImGui::IsItemClicked(ImGuiMouseButton_Middle)) fcuPart_ = knobParts[3];
            if (hovered) ImGui::SetTooltip("Click: select   Right click: push   Wheel click: pull");
        } else {
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) svc.pressButton(kn.push);
            if (ImGui::IsItemClicked(ImGuiMouseButton_Middle)) svc.pressButton(kn.pull);
        }
        if (!pick && ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {  // held: moving the mouse turns it, one step per few pixels
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            if (ImGui::IsItemActivated()) fcuKnobDrag_ = 0;
            fcuKnobDrag_ += ImGui::GetIO().MouseDelta.x - ImGui::GetIO().MouseDelta.y;
            const float step = 10 * k + 4;
            for (; fcuKnobDrag_ >= step; fcuKnobDrag_ -= step) svc.pressButton(kn.inc);
            for (; fcuKnobDrag_ <= -step; fcuKnobDrag_ += step) svc.pressButton(kn.dec);
        }
        if (!pick && ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY) && hovered) {
            const float wheel = ImGui::GetIO().MouseWheel;
            if (wheel > 0) svc.pressButton(kn.inc);
            else if (wheel < 0) svc.pressButton(kn.dec);
        }
        if (!pick && hovered && !ImGui::IsItemActive()) ImGui::SetTooltip("Wheel or drag: turn   Right click: push   Wheel click: pull");
        const bool down = (ImGui::IsItemActive() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) || held(kn.push) || held(kn.pull);
        ImGui::PopID();
        if (kn.dark) {
            dl->AddCircleFilled(at(kn.x, kn.y), kn.r * k, IM_COL32(23, 25, 27, 255));
            dl->AddCircle(at(kn.x, kn.y), kn.r * k, IM_COL32(201, 130, 47, 255), 0, 3 * k);
            dl->AddCircleFilled(at(kn.x, kn.y), 17 * k, down ? IM_COL32(150, 160, 170, 255) : hovered ? IM_COL32(220, 226, 232, 255) : IM_COL32(200, 207, 214, 255));
        } else {
            dl->AddCircleFilled(at(kn.x, kn.y), kn.r * k, down ? IM_COL32(150, 160, 170, 255) : hovered ? IM_COL32(220, 226, 232, 255) : IM_COL32(200, 207, 214, 255));
            dl->AddCircleFilled(at(kn.x - kn.r * 0.2f, kn.y - kn.r * 0.3f), kn.r * 0.55f * k, IM_COL32(240, 243, 246, 90));
            dl->AddCircle(at(kn.x, kn.y), kn.r * k, IM_COL32(201, 130, 47, 255), 0, 3 * k);
        }
        frame(at(kn.x - kn.r, kn.y - kn.r), at(kn.x + kn.r, kn.y + kn.r), knobSelected, knobSet, kn.r * k);
        if (kn.push == fcu::Button::HdgPush) {  // the blue triangle of the heading knob
            const ImVec2 tri[] = {at(277, 139), at(293, 169), at(261, 169)};
            dl->AddPolyline(tri, 3, IM_COL32(46, 123, 214, 255), ImDrawFlags_Closed, 3 * k);
        }
    }
    // the printed arcs: 100 / 1000 over the altitude knob, UP / DN beside the vertical speed knob
    dl->PathArcTo(at(568, 155), 36 * k, -2.415f, -0.727f, 16);
    dl->PathStroke(white, 0, 1.5f * k);
    dl->PathArcTo(at(739.5f, 160), 50 * k, 2.278f, 4.005f, 20);
    dl->PathStroke(white, 0, 2 * k);
    dl->AddTriangleFilled(at(701, 120), at(711, 118), at(706, 128), white);
    dl->AddTriangleFilled(at(701, 200), at(711, 202), at(706, 192), white);
    // the 100 / 1000 switch around the altitude knob
    const bool alt1000 = held(fcu::Button::Alt1000);
    for (const auto& [b, x, name] : {std::tuple{fcu::Button::Alt100, 541.0f, "100"}, std::tuple{fcu::Button::Alt1000, 597.0f, "1000"}}) {
        ImGui::SetCursorScreenPos(at(x - 16, 108));
        ImGui::PushID(300 + static_cast<int>(b));
        if (ImGui::InvisibleButton("step", ImVec2(32 * k, 18 * k))) press(b, fcu::buttonId(b));
        ImGui::PopID();
        const bool on = (b == fcu::Button::Alt1000) == alt1000;
        text(10, x, 121, on && st.deviceOpen ? amber : white, name);
    }
    ImGui::SetCursorPos(cursor);
    ImGui::Dummy(ImVec2(width, height));
}

void Ui::drawFcuTab() {
    fcuPanelDrawn_ = true;
    fcu::FcuService& svc = ctx_.desktop->fcu();
    svc.setPanelOpen(true);
    const fcu::ServiceStatus st = svc.status();
    desktop::FcuConfig& cfg = fcuDraft_;
    const desktop::FcuConfig& base = fcuBase_;
    auto apply = [&] { previewPanels(); };
    const float fs = ImGui::GetFontSize();

    if (st.deviceOpen) {
        std::string what = "Connected";
        if (fcu::hasEfisLeft(st.productId) && fcu::hasEfisRight(st.productId)) what += "  EFIS L + R";
        else if (fcu::hasEfisLeft(st.productId)) what += "  EFIS L";
        else if (fcu::hasEfisRight(st.productId)) what += "  EFIS R";
        pill(kGreen, what.c_str());
    } else if (!st.error.empty()) {
        pill(kRed, st.error.c_str());
    } else {
        pill(kGrey, "Not connected");
    }
    ImGui::SameLine();
    if (st.simOwns) pill(kGreen, ("MSFS  " + std::string(fcu::kindLabel(st.kind))).c_str());
    else if (st.desktopInSim) pill(kYellow, "Desktop  MSFS running");
    else pill(kGreen, "Desktop");
    ImGui::Spacing();

    // the picture takes at most about a third of the page's height: the settings below keep room
    const ImVec2 room = ImGui::GetContentRegionAvail();
    drawFcuPicture(std::max(fs * 20, std::min({room.x, fs * 46, room.y * 0.36f * kFcuW / kFcuH})));
    ImGui::Spacing();
    tabRow("fcu_sub", {"Flight", "Mapping", "Desktop", "Brightness", "Mode switch"}, fcuSub_);
    ImGui::Spacing();
    ImGui::BeginChild("##fcu_settings", ImVec2(0, 0));

    auto choice = [&](const char* label, std::string& value, const std::string& was, const auto& options) {
        fieldLabel(label);
        if (std::size(options) <= 4) {  // a few choices: side by side
            if (segmented(label, std::data(options), std::size(options), value)) apply();
            markChanged(value != was);
            return;
        }
        const char* preview = options[0].second;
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

    if (fcuSub_ == 0) {  // ---------------------------------------------------------------- Flight
        fieldLabel("Aircraft");
        if ((st.simOwns || st.desktopInSim) && !st.aircraft.empty()) ImGui::TextUnformatted(st.aircraft.c_str());
        else ImGui::TextDisabled("None");
        fieldLabel("Autopilot");
        ImGui::TextUnformatted(fcu::kindLabel(st.kind));
        fieldLabel("Show sim data");
        if (toggleSwitch("##fcu_displays", &cfg.flightDisplays)) apply();
        markChanged(cfg.flightDisplays != base.flightDisplays);
        fieldLabel("Aircraft lighting");
        if (toggleSwitch("##fcu_lighting", &cfg.aircraftLighting)) apply();
        markChanged(cfg.aircraftLighting != base.aircraftLighting);
        ImGui::SeparatorText("Controls");
        if (ImGui::BeginTable("fcu_flight", 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_WidthFixed, fs * 2.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 1.4f);
            ImGui::TableHeadersRow();
            for (fcu::Button b : kFcuControls) {
                const std::string id = fcu::buttonId(b);
                std::string does = fcu::actionLabel(st.kind, b);
                for (const auto& bd : ctx_.settings.ensureActive().bindings)
                    if (bd.input.device == fcu::kInputDevice && bd.input.code == static_cast<int>(b)) {
                        does = "Binding: " + (bd.onPress.empty() ? std::string("nothing") : bd.onPress[0].describe());
                        break;
                    }
                ImGui::PushID(id.c_str());
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(1);
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(fcu::buttonLabel(b));
                ImGui::TableSetColumnIndex(2);
                ImGui::AlignTextToFramePadding();
                if (does.empty()) ImGui::TextDisabled("None");
                else ImGui::TextUnformatted(does.c_str());
                ImGui::TableSetColumnIndex(0);
                auto& off = cfg.flightOff;
                bool on = std::find(off.begin(), off.end(), id) == off.end();
                const bool wasOn = std::find(base.flightOff.begin(), base.flightOff.end(), id) == base.flightOff.end();
                ImGui::BeginDisabled(does.empty());
                if (ImGui::Checkbox("##on", &on)) {
                    if (on) off.erase(std::remove(off.begin(), off.end(), id), off.end());
                    else off.push_back(id);
                    std::sort(off.begin(), off.end());
                    apply();
                }
                markChanged(on != wasOn);
                ImGui::EndDisabled();
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    } else if (fcuSub_ == kFcuMappingTab) {  // ------------------------------------------------- Mapping (UiFcuMapping.cpp)
        drawFcuMapping();
    } else if (fcuSub_ == 2) {  // ---------------------------------------------------------------- Desktop
        ImGui::SeparatorText("Displays");
        choice("SPD display", cfg.spdShows, base.spdShows, kShows);
        choice("HDG display", cfg.hdgShows, base.hdgShows, kShows);
        choice("ALT display", cfg.altShows, base.altShows, kShows);
        choice("V/S display", cfg.vsShows, base.vsShows, kShows);
        if (cfg.spdShows == "ping" || cfg.hdgShows == "ping" || cfg.altShows == "ping" || cfg.vsShows == "ping") {
            fieldLabel("Ping host");
            ImGui::SetNextItemWidth(fs * 14);
            ImGui::InputTextWithHint("##ping_host", "1.1.1.1", &cfg.pingHost);
            if (ImGui::IsItemDeactivatedAfterEdit()) apply();
            markChanged(cfg.pingHost != base.pingHost);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Host or host:port (443 by default)");
        }
        ImGui::SeparatorText("Knobs");
        choice("SPD knob", cfg.spdKnob, base.spdKnob, kKnobs);
        choice("HDG knob", cfg.hdgKnob, base.hdgKnob, kKnobs);
        choice("ALT knob", cfg.altKnob, base.altKnob, kKnobs);
        choice("V/S knob", cfg.vsKnob, base.vsKnob, kKnobs);
        ImGui::TextDisabled("Timer: turn = minutes, push = start/stop, pull = reset");
        ImGui::SeparatorText("Buttons");
        for (fcu::Button b : kFcuButtons) {
            const std::string id = fcu::buttonId(b);
            std::string fn = cfg.buttonFunction(id);
            const std::string was = base.buttonFunction(id);
            ImGui::PushID(id.c_str());
            choice(fcu::buttonLabel(b), fn, was, kButtonFns);
            ImGui::PopID();
            if (fn != cfg.buttonFunction(id)) {
                auto& list = cfg.buttons;
                list.erase(std::remove_if(list.begin(), list.end(), [&](const auto& p) { return p.first == id; }), list.end());
                if (fn != "none") list.emplace_back(id, fn);
                std::sort(list.begin(), list.end());
            }
        }
        const auto uses = [&](const char* fn) {
            return std::any_of(cfg.buttons.begin(), cfg.buttons.end(), [&](const auto& p) { return p.second == fn; });
        };
        if (uses("deafen")) {
            ImGui::SeparatorText("Deafen");
            fieldLabel("Voice app");
            ImGui::SetNextItemWidth(fs * 14);
            ImGui::InputText("##voice_app", &cfg.voiceApp);
            if (ImGui::IsItemDeactivatedAfterEdit()) apply();
            markChanged(cfg.voiceApp != base.voiceApp);
        }
        if (uses("output")) {
            ImGui::SeparatorText("Audio output");
            auto output = [&](const char* label, std::string& value, const std::string& was) {
                fieldLabel(label);
                ImGui::SetNextItemWidth(fs * 18);
                const bool open = ImGui::BeginCombo((std::string("##") + label).c_str(), gOutputs.label(value).c_str());
                markChanged(value != was);
                if (!open) return;
                gOutputs.refresh();
                if (gOutputs.list.empty()) ImGui::TextDisabled("None found");
                for (const auto& o : gOutputs.list)
                    if (ImGui::Selectable(o.description.c_str(), value == o.name)) {
                        value = o.name;
                        apply();
                    }
                ImGui::EndCombo();
            };
            output("Lamp on", cfg.outputLit, base.outputLit);
            output("Lamp off", cfg.outputUnlit, base.outputUnlit);
        }
        if (uses("voice")) {
            ImGui::SeparatorText("Voice (TX)");
            fieldLabel("Microphone");
            ImGui::SetNextItemWidth(fs * 18);
            if (ImGui::BeginCombo("##voice_source", gInputs.label(cfg.voiceSource).c_str())) {
                gInputs.refresh();
                if (ImGui::Selectable("Default", cfg.voiceSource.empty())) cfg.voiceSource.clear(), apply();
                for (const auto& o : gInputs.list)
                    if (ImGui::Selectable(o.description.c_str(), cfg.voiceSource == o.name)) {
                        cfg.voiceSource = o.name;
                        apply();
                    }
                ImGui::EndCombo();
            }
            markChanged(cfg.voiceSource != base.voiceSource);
            fieldLabel("Threshold");
            if (sliderField("voice_db", &cfg.voiceDb, -70, -10, "dB", fs * 10, 5)) apply();
            markChanged(cfg.voiceDb != base.voiceDb);
            fieldLabel("Mic level");
            if (st.voiceDb > -120) ImGui::TextColored(st.voiceDb > cfg.voiceDb ? kGreen : ImGui::GetStyleColorVec4(ImGuiCol_Text), "%d dB", st.voiceDb);
            else ImGui::TextDisabled("-");
        }
        if (st.timerRunning || st.timerDone) {
            fieldLabel("Timer");
            ImGui::Text("%02d:%02d%s", st.timerSeconds / 60, st.timerSeconds % 60, st.timerDone ? "  Done" : "");
        }
    } else if (fcuSub_ == 3) {  // ---------------------------------------------------------------- Brightness
        auto level = [&](const char* label, const char* id, int& value, int was) {
            fieldLabel(label);
            ImGui::BeginGroup();
            const bool changed = percentField(id, &value, fs * 10);
            ImGui::EndGroup();
            markChanged(value != was);
            if (changed) apply();
        };
        fieldLabel("Automatic");
        if (toggleSwitch("##fcu_auto_brightness", &cfg.autoBrightness)) apply();
        markChanged(cfg.autoBrightness != base.autoBrightness);
        if (cfg.autoBrightness) {  // the room light comes from the MCDU's sensors
            ImGui::SameLine();
            if (st.room >= 0) ImGui::Text("   Room light %d %%", st.room);
            else ImGui::TextColored(kYellow, "   MCDU not connected");
            const desktop::FcuConfig d;
            const BrightnessCurve curves[3] = {{"Display", &cfg.autoScreen, d.autoScreen, 0, kCurveBlue},
                                               {"Backlight", &cfg.autoBacklight, d.autoBacklight, 0, kCurveGreen},
                                               {"Lights", &cfg.autoLights, d.autoLights, 0, kCurveOrange}};
            bool reset = false;
            if (drawBrightnessCurves(curves, st.room, fcuCurve_, fcuCurveDrag_, reset, fs)) apply();
            markChanged(cfg.autoBacklight != base.autoBacklight || cfg.autoScreen != base.autoScreen || cfg.autoLights != base.autoLights);
        }
        if (!cfg.autoBrightness || st.room < 0) {  // also what is used while the MCDU is unplugged
            if (cfg.autoBrightness) ImGui::SeparatorText("Manual");
            level("Backlight", "backlight", cfg.backlightPercent, base.backlightPercent);
            level("Display", "display", cfg.screenPercent, base.screenPercent);
            level("Lights", "lights", cfg.lightsPercent, base.lightsPercent);
        }
        ImGui::Spacing();
        fieldLabel("Current");
        if (st.backlight >= 0) ImGui::Text("Backlight %d %%   Display %d %%   Lights %d %%", st.backlight, st.screen, st.lights);
        else ImGui::TextDisabled("-");
    } else {  // ---------------------------------------------------------------- Switch key
        if (const std::string bound = svc.takeBoundButton(); !bound.empty()) {
            cfg.switchButton = bound;
            fcuBinding_ = false;
            apply();
        }
        if (fcuBinding_ && !st.binding) fcuBinding_ = false;  // timed out
        fieldLabel("Button");
        fcu::Button b{};
        const std::string text = fcuBinding_ ? std::string("Press a button") : fcu::buttonFromId(cfg.switchButton, b) ? std::string(fcu::buttonLabel(b)) : std::string("None");
        if (ImGui::Button((text + "##fcu_switch").c_str(), ImVec2(fs * 14, 0))) {
            fcuBinding_ = !fcuBinding_;
            svc.bindButton(fcuBinding_);
        }
        markChanged(cfg.switchButton != base.switchButton);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip(fcuBinding_ ? "Click to cancel" : "Click, then press a button on the FCU");
        if (!cfg.switchButton.empty() && !fcuBinding_) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Clear##fcu_switch")) {
                cfg.switchButton.clear();
                apply();
            }
        }
        std::string press = cfg.switchHold ? "hold" : "press";
        static const std::pair<const char*, const char*> kPress[] = {{"hold", "Hold"}, {"press", "Press"}};
        choice("Trigger", press, base.switchHold ? "hold" : "press", kPress);
        if (cfg.switchHold != (press == "hold")) {
            cfg.switchHold = press == "hold";
            apply();
        }
    }
    ImGui::EndChild();
}

}  // namespace lr::app
