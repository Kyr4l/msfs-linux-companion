// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// EFIS › FCU › Mapping: what the FCU's displays and lamps read and what its buttons and knobs send, for the active profile. A part the
// profile does not set uses the default of the aircraft (fcu/FcuAircraft.hpp). The readings are the profile's fcu_readings, the buttons
// and knobs its ordinary bindings on the device fcu::kInputDevice; both are edited here and kept by the EFIS page's one Save.
// Learn watches the aircraft's L: variables and the autopilot A: variables and lists the ones that change while the user switches
// something in the sim (K: events cannot be seen from outside, so it is for lamps and displays only).
#include "ui/Ui.hpp"
#include "ui/UiCommon.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "desktop/DesktopService.hpp"
#include "fcu/FcuAircraft.hpp"
#include "fcu/FcuMapping.hpp"
#include "fcu/FcuProtocol.hpp"
#include "fcu/FcuService.hpp"

namespace lr::app {

using namespace uidetail;

namespace {

constexpr const char* kWatchOwner = "fcu-map";
constexpr size_t kLearnLVars = 300;   // MobiFlight's watch list holds 512 values for everyone: Learn takes at most this many L: vars
constexpr size_t kLearnHits = 40;
constexpr size_t kLearnValues = 6;
constexpr double kLearnQuiet = 3.0;   // seconds at the start: what changes then changes by itself and is hidden

// The standard autopilot variables of the MSFS SDK that Learn watches besides the aircraft's L: vars.
constexpr const char* kLearnApVars[] = {
    "(A:AUTOPILOT MASTER, bool)", "(A:AUTOPILOT DISENGAGED, bool)", "(A:AUTOPILOT FLIGHT DIRECTOR ACTIVE, bool)",
    "(A:AUTOPILOT HEADING LOCK, bool)", "(A:AUTOPILOT HEADING LOCK DIR, degrees)", "(A:AUTOPILOT HEADING LOCK DIR:1, degrees)",
    "(A:AUTOPILOT HEADING LOCK DIR:2, degrees)", "(A:AUTOPILOT ALTITUDE LOCK, bool)", "(A:AUTOPILOT ALTITUDE LOCK VAR, feet)",
    "(A:AUTOPILOT ALTITUDE LOCK VAR:1, feet)", "(A:AUTOPILOT ALTITUDE LOCK VAR:2, feet)", "(A:AUTOPILOT ALTITUDE LOCK VAR:3, feet)",
    "(A:AUTOPILOT VERTICAL HOLD, bool)", "(A:AUTOPILOT VERTICAL HOLD VAR, feet per minute)", "(A:AUTOPILOT VERTICAL HOLD VAR:1, feet per minute)",
    "(A:AUTOPILOT VERTICAL HOLD VAR:2, feet per minute)", "(A:AUTOPILOT VERTICAL HOLD VAR:3, feet per minute)", "(A:AUTOPILOT AIRSPEED HOLD, bool)",
    "(A:AUTOPILOT AIRSPEED HOLD VAR, knots)", "(A:AUTOPILOT AIRSPEED HOLD VAR:1, knots)", "(A:AUTOPILOT AIRSPEED HOLD VAR:2, knots)",
    "(A:AUTOPILOT MACH HOLD, bool)", "(A:AUTOPILOT MACH HOLD VAR, number)", "(A:AUTOPILOT MANAGED SPEED IN MACH, bool)",
    "(A:AUTOPILOT NAV1 LOCK, bool)", "(A:AUTOPILOT APPROACH HOLD, bool)", "(A:AUTOPILOT GLIDESLOPE HOLD, bool)",
    "(A:AUTOPILOT BACKCOURSE HOLD, bool)", "(A:AUTOPILOT FLIGHT LEVEL CHANGE, bool)", "(A:AUTOPILOT YAW DAMPER, bool)",
    "(A:AUTOPILOT THROTTLE ARM, bool)", "(A:AUTOPILOT MANAGED THROTTLE ACTIVE, bool)", "(A:AUTOPILOT WING LEVELER, bool)",
    "(A:AUTOPILOT PITCH HOLD, bool)", "(A:AUTOPILOT ATTITUDE HOLD, bool)", "(A:AUTOPILOT HEADING SLOT INDEX, number)",
    "(A:AUTOPILOT SPEED SLOT INDEX, number)", "(A:AUTOPILOT ALTITUDE SLOT INDEX, number)", "(A:AUTOPILOT VS SLOT INDEX, number)",
};
// L: names with one of these first, when an aircraft has more than Learn can watch
constexpr const char* kLearnWords[] = {"AP", "FCU", "ATHR", "AUTOPILOT", "AUTOTHR", "FD", "ALT", "HDG", "SPD", "VS", "TRK", "FPA", "LOC",
                                       "APPR", "EXPED", "MACH", "SPEED", "HEADING", "ALTITUDE", "LIGHT", "LAMP", "MCP", "GFC"};

// The buttons and knobs in the order of the list: the knobs, the buttons, the 100 / 1000 switch.
constexpr fcu::Button kMapButtons[] = {
    fcu::Button::SpdDec, fcu::Button::SpdInc, fcu::Button::SpdPush, fcu::Button::SpdPull, fcu::Button::HdgDec, fcu::Button::HdgInc,
    fcu::Button::HdgPush, fcu::Button::HdgPull, fcu::Button::AltDec, fcu::Button::AltInc, fcu::Button::AltPush, fcu::Button::AltPull,
    fcu::Button::VsDec, fcu::Button::VsInc, fcu::Button::VsPush, fcu::Button::VsPull, fcu::Button::SpdMach, fcu::Button::Loc,
    fcu::Button::HdgTrk, fcu::Button::Ap1, fcu::Button::Ap2, fcu::Button::Athr, fcu::Button::Exped, fcu::Button::Metric,
    fcu::Button::Appr, fcu::Button::Alt100, fcu::Button::Alt1000};

std::string upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

bool isFcuBinding(const Binding& b) { return b.input.device == fcu::kInputDevice && b.input.kind == input::InputKind::Button; }

std::string formatValue(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%g", v);
    return buf;
}

// "Not saved" / "Profile" / "Default" in the From column
void fromCell(bool changed, bool set) {
    if (changed) ImGui::TextColored(kYellow, "Not saved");
    else if (set) ImGui::TextColored(kAccent, "Profile");
    else ImGui::TextDisabled("Default");
}

}  // namespace

// ---------------------------------------------------------------- drafts

void Ui::syncFcuMapping() {
    const Profile& p = ctx_.settings.ensureActive();
    std::vector<Binding> saved;
    for (const auto& b : p.bindings)
        if (isFcuBinding(b)) saved.push_back(b);
    if (!fcuMapInit_ || fcuMapProfile_ != p.name) {  // first time, or another profile: its own mapping (edits of the other one are dropped)
        fcuReadDraft_ = fcuReadBase_ = p.fcuReadings;
        fcuBindDraft_ = fcuBindBase_ = saved;
        fcuMapProfile_ = p.name;
        fcuMapInit_ = true;
        return;
    }
    auto sameBindings = [](const std::vector<Binding>& a, const std::vector<Binding>& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (bindingFingerprint(a[i]) != bindingFingerprint(b[i])) return false;
        return true;
    };
    if (!(p.fcuReadings == fcuReadBase_)) {  // changed elsewhere: taken in when not being edited
        if (fcuReadDraft_ == fcuReadBase_) fcuReadDraft_ = p.fcuReadings;
        fcuReadBase_ = p.fcuReadings;
    }
    if (!sameBindings(saved, fcuBindBase_)) {  // a binding of the FCU made or changed on the Bindings page
        if (sameBindings(fcuBindDraft_, fcuBindBase_)) fcuBindDraft_ = saved;
        fcuBindBase_ = saved;
    }
}

int Ui::fcuMappingChanges() const {
    int n = 0;
    for (const char* part : fcu::kDisplayParts) {
        auto a = fcuReadDraft_.find(part), b = fcuReadBase_.find(part);
        n += (a == fcuReadDraft_.end()) != (b == fcuReadBase_.end()) || (a != fcuReadDraft_.end() && b != fcuReadBase_.end() && !(a->second == b->second));
    }
    for (const char* part : fcu::kLampParts) {
        auto a = fcuReadDraft_.find(part), b = fcuReadBase_.find(part);
        n += (a == fcuReadDraft_.end()) != (b == fcuReadBase_.end()) || (a != fcuReadDraft_.end() && b != fcuReadBase_.end() && !(a->second == b->second));
    }
    for (int code = 0; code < fcu::kButtonCount; ++code) n += fcuButtonChanged(code);
    return n;
}

bool Ui::fcuButtonChanged(int code) const {
    auto prints = [code](const std::vector<Binding>& list) {
        std::vector<std::string> out;
        for (const auto& b : list)
            if (b.input.code == code) out.push_back(bindingFingerprint(b));
        return out;
    };
    return prints(fcuBindDraft_) != prints(fcuBindBase_);
}

bool Ui::fcuReadingChanged(const std::string& part) const {
    auto a = fcuReadDraft_.find(part), b = fcuReadBase_.find(part);
    if ((a == fcuReadDraft_.end()) != (b == fcuReadBase_.end())) return true;
    return a != fcuReadDraft_.end() && !(a->second == b->second);
}

void Ui::saveFcuMapping() {
    Profile& p = ctx_.settings.ensureActive();
    // the FCU's bindings take the places the old ones had, so the other bindings keep their order (and the open editor its binding)
    std::vector<Binding> out;
    out.reserve(p.bindings.size() + fcuBindDraft_.size());
    size_t next = 0;
    int editedAt = -1;
    for (size_t i = 0; i < p.bindings.size(); ++i) {
        if (isFcuBinding(p.bindings[i])) {
            if (next < fcuBindDraft_.size()) out.push_back(fcuBindDraft_[next++]);
            if (static_cast<int>(i) == editIndex_) editedAt = -2;  // an FCU binding was open in the Bindings editor
            continue;
        }
        if (static_cast<int>(i) == editIndex_) editedAt = static_cast<int>(out.size());
        out.push_back(p.bindings[i]);
    }
    while (next < fcuBindDraft_.size()) out.push_back(fcuBindDraft_[next++]);
    p.bindings = std::move(out);
    p.fcuReadings = fcuReadDraft_;
    if (editorOpen_ && editIndex_ >= 0) {
        if (editedAt >= 0) editIndex_ = editedAt;
        else editorOpen_ = false;
    }
    fcuReadBase_ = fcuReadDraft_;
    fcuBindBase_ = fcuBindDraft_;
    ctx_.markDirty();
    ctx_.pushProfileToEngine();
}

void Ui::revertFcuMapping() {
    fcuReadDraft_ = fcuReadBase_;
    fcuBindDraft_ = fcuBindBase_;
}

void Ui::openFcuPart(const std::string& part) {
    page_ = "EFIS";
    pagePlugin_.clear();
    panelTab_ = 1;
    panelLinked_ = true;  // shown even with the FCU unplugged
    fcuSub_ = kFcuMappingTab;
    fcuPart_ = part;
}

// ---------------------------------------------------------------- watching and Learn

void Ui::watchFcuMapping(const std::vector<std::string>& shown) {
    std::vector<std::string> want = shown;
    if (fcuLearn_.on) want.insert(want.end(), fcuLearn_.codes.begin(), fcuLearn_.codes.end());
    if (want != fcuMapWatched_) {
        ctx_.bridge.watchLVars(want, kWatchOwner);
        fcuMapWatched_ = std::move(want);
    }
}

void Ui::stopFcuMappingWatch() {
    fcuLearn_ = FcuLearn{};
    if (!fcuMapWatched_.empty()) ctx_.bridge.watchLVars({}, kWatchOwner);
    fcuMapWatched_.clear();
}

void Ui::startFcuLearn() {
    FcuLearn l;
    l.on = true;
    l.part = fcuPart_;
    l.startedAt = ImGui::GetTime();
    const sim::LiveSnapshot live = ctx_.bridge.liveSnapshot();
    l.lvarsKnown = live.lvarsDone;
    l.lvarsTotal = live.lvars.size();
    // the filter's words all have to be in the name; without a filter the autopilot-looking names come first
    std::vector<std::string> words;
    {
        const std::string f = upper(fcuLearnFilter_);
        size_t i = 0;
        while (i < f.size()) {
            const size_t j = f.find(' ', i);
            if (j != i) words.push_back(f.substr(i, j == std::string::npos ? std::string::npos : j - i));
            if (j == std::string::npos) break;
            i = j + 1;
        }
    }
    std::vector<std::string> first, rest;
    for (const auto& name : live.lvars) {
        const std::string u = upper(name);
        if (!std::all_of(words.begin(), words.end(), [&](const std::string& w) { return u.find(w) != std::string::npos; })) continue;
        const bool likely = std::any_of(std::begin(kLearnWords), std::end(kLearnWords), [&](const char* w) { return u.find(w) != std::string::npos; });
        (likely ? first : rest).push_back("L:" + name);
    }
    l.lvarsMatching = first.size() + rest.size();
    for (auto* list : {&first, &rest})
        for (const auto& c : *list) {
            if (l.codes.size() >= kLearnLVars) break;
            l.codes.push_back(c);
        }
    l.lvarsWatched = l.codes.size();
    for (const char* c : kLearnApVars) l.codes.emplace_back(c);
    fcuLearn_ = std::move(l);
}

void Ui::updateFcuLearn() {
    FcuLearn& l = fcuLearn_;
    if (!l.on) return;
    const double t = ImGui::GetTime() - l.startedAt;
    for (const auto& code : l.codes) {
        const std::optional<double> v = ctx_.bridge.lvarValue(code);
        if (!v) continue;
        auto it = l.last.find(code);
        if (it == l.last.end()) {
            l.last.emplace(code, *v);
            continue;
        }
        if (*v == it->second) continue;
        const double was = it->second;
        it->second = *v;
        if (t < kLearnQuiet) {
            l.noisy.insert(code);
            continue;
        }
        if (l.noisy.count(code)) continue;
        auto hit = std::find_if(l.hits.begin(), l.hits.end(), [&](const FcuLearn::Hit& h) { return h.code == code; });
        FcuLearn::Hit h;
        if (hit != l.hits.end()) {
            h = std::move(*hit);
            l.hits.erase(hit);
        } else {
            h.code = code;
            h.values.push_back(was);
        }
        h.values.push_back(*v);
        if (h.values.size() > kLearnValues) h.values.erase(h.values.begin(), h.values.end() - static_cast<long>(kLearnValues));
        l.hits.insert(l.hits.begin(), std::move(h));
        if (l.hits.size() > kLearnHits) l.hits.pop_back();
    }
}

// ---------------------------------------------------------------- the tab

void Ui::drawFcuMapping() {
    fcuMapDrawn_ = true;
    syncFcuMapping();
    updateFcuLearn();
    const fcu::ServiceStatus st = ctx_.desktop->fcu().status();
    const fcu::AircraftKind kind = st.kind;
    const float fs = ImGui::GetFontSize();
    if (fcuLearn_.on && fcuLearn_.part != fcuPart_) fcuLearn_ = FcuLearn{};  // another part selected: Learn was for the other one

    // what each display and lamp reads now (the profile's, or the default), watched while the tab is shown
    auto sourceOf = [&](const std::string& part) {
        auto it = fcuReadDraft_.find(part);
        return it != fcuReadDraft_.end() ? it->second.source() : fcu::defaultSource(kind, part);
    };
    {
        std::vector<std::string> shown;
        for (const char* p : fcu::kDisplayParts)
            if (const std::string s = sourceOf(p); !s.empty()) shown.push_back(s);
        for (const char* p : fcu::kLampParts)
            if (const std::string s = sourceOf(p); !s.empty()) shown.push_back(s);
        watchFcuMapping(shown);
    }
    const bool connected = status_.state == sim::ConnState::Connected;

    ImGui::TextDisabled("Profile");
    ImGui::SameLine();
    ImGui::TextUnformatted(fcuMapProfile_.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled(" %s", fcu::kindLabel(kind));
    if (!connected) {
        ImGui::SameLine();
        ImGui::TextColored(kYellow, " Sim not connected");
    }

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const bool side = avail.x >= fs * 44;
    const float panelW = side ? std::clamp(avail.x * 0.42f, fs * 20, fs * 30) : avail.x;
    ImGui::BeginChild("##fcu_map_list", ImVec2(side ? avail.x - panelW - ImGui::GetStyle().ItemSpacing.x : 0, side ? 0 : std::max(fs * 12, avail.y * 0.5f)));

    const ImGuiTableFlags tf = ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH;
    auto readingTable = [&](const char* id, const char* title, const char* readsHeader, const char* const* parts, size_t count, bool lamps) {
        ImGui::SeparatorText(title);
        if (!ImGui::BeginTable(id, 4, tf)) return;
        ImGui::TableSetupColumn("Part", ImGuiTableColumnFlags_WidthFixed, fs * 4.5f);
        ImGui::TableSetupColumn(readsHeader, ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, fs * 4.5f);
        ImGui::TableSetupColumn("From", ImGuiTableColumnFlags_WidthFixed, fs * 5.0f);
        ImGui::TableHeadersRow();
        for (size_t i = 0; i < count; ++i) {
            const std::string part = parts[i];
            const std::string src = sourceOf(part);
            ImGui::PushID(part.c_str());
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            if (ImGui::Selectable(fcu::partLabel(part), fcuPart_ == part, ImGuiSelectableFlags_SpanAllColumns)) fcuPart_ = part;
            ImGui::TableSetColumnIndex(1);
            if (src.empty()) ImGui::TextDisabled("Nothing");
            else ImGui::TextUnformatted(src.c_str());
            if (ImGui::IsItemHovered() && !src.empty()) ImGui::SetTooltip("%s", src.c_str());
            ImGui::TableSetColumnIndex(2);
            const std::optional<double> v = src.empty() ? std::nullopt : ctx_.bridge.lvarValue(src);
            if (!v) ImGui::TextDisabled("-");
            else if (lamps) {
                auto it = fcuReadDraft_.find(part);
                const bool lit = it != fcuReadDraft_.end() ? it->second.lit(*v) : *v > 0.5;
                ImGui::TextColored(lit ? kGreen : kGrey, "%s %s", formatValue(*v).c_str(), lit ? "lit" : "off");
            } else {
                ImGui::TextUnformatted(formatValue(*v).c_str());
            }
            ImGui::TableSetColumnIndex(3);
            fromCell(fcuReadingChanged(part), fcuReadDraft_.count(part) > 0);
            ImGui::PopID();
        }
        ImGui::EndTable();
    };
    readingTable("fcu_map_displays", "Displays", "Reads", fcu::kDisplayParts, std::size(fcu::kDisplayParts), false);
    readingTable("fcu_map_lamps", "Lamps", "Lit when", fcu::kLampParts, std::size(fcu::kLampParts), true);

    ImGui::SeparatorText("Buttons and knobs");
    if (ImGui::BeginTable("fcu_map_buttons", 3, tf)) {
        ImGui::TableSetupColumn("Part", ImGuiTableColumnFlags_WidthFixed, fs * 7.5f);
        ImGui::TableSetupColumn("Sends", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("From", ImGuiTableColumnFlags_WidthFixed, fs * 5.0f);
        ImGui::TableHeadersRow();
        for (fcu::Button b : kMapButtons) {
            const int code = static_cast<int>(b);
            const std::string id = fcu::buttonId(b);
            const Binding* bound = nullptr;
            for (const auto& bd : fcuBindDraft_)
                if (bd.input.code == code) { bound = &bd; break; }
            ImGui::PushID(id.c_str());
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            if (ImGui::Selectable(fcu::buttonLabel(b), fcuPart_ == id, ImGuiSelectableFlags_SpanAllColumns)) fcuPart_ = id;
            ImGui::TableSetColumnIndex(1);
            if (bound) {
                std::string text = bound->onPress.empty() ? std::string("Nothing") : bound->onPress[0].describe();
                if (bound->onPress.size() > 1) text += "  +" + std::to_string(bound->onPress.size() - 1);
                ImGui::TextUnformatted(text.c_str());
            } else {
                const std::string does = fcu::actionLabel(kind, b);
                if (does.empty()) ImGui::TextDisabled("Nothing");
                else ImGui::TextUnformatted(does.c_str());
            }
            ImGui::TableSetColumnIndex(2);
            fromCell(fcuButtonChanged(code), bound != nullptr);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();

    if (side) ImGui::SameLine();
    ImGui::BeginChild("##fcu_map_edit", ImVec2(side ? panelW : 0, 0), ImGuiChildFlags_Borders);
    drawFcuPartEditor(kind, connected);
    ImGui::EndChild();
}

void Ui::drawFcuPartEditor(fcu::AircraftKind kind, bool connected) {
    const float fs = ImGui::GetFontSize();
    if (fcuPart_.empty()) {
        ImGui::TextDisabled("Select a part in the list or on the picture");
        return;
    }
    fcu::Button button{};
    const bool isButton = fcu::buttonFromId(fcuPart_, button);
    const bool isDisplay = fcu::isDisplayPart(fcuPart_), isLamp = fcu::isLampPart(fcuPart_);
    {
        ImGui::PushFont(nullptr, fs * 1.15f);
        const std::string title = isDisplay ? std::string(fcu::partLabel(fcuPart_)) + " display" : std::string(fcu::partLabel(fcuPart_));
        ImGui::TextUnformatted(title.c_str());
        ImGui::PopFont();
    }

    if (isDisplay || isLamp) {  // ------------------------------------------------ what it reads
        if (isButton) ImGui::SeparatorText("Lamp");
        const std::string def = fcu::defaultSource(kind, fcuPart_);
        auto baseIt = fcuReadBase_.find(fcuPart_);
        const fcu::Reading* base = baseIt != fcuReadBase_.end() ? &baseIt->second : nullptr;
        auto it = fcuReadDraft_.find(fcuPart_);
        if (it == fcuReadDraft_.end()) {
            fieldLabel("Reads");
            if (def.empty()) ImGui::TextDisabled("Nothing");
            else ImGui::TextWrapped("%s", def.c_str());
            fieldLabel("");
            if (ImGui::Button("Change##reading")) {
                fcu::Reading r;
                r.var = def;
                fcuReadDraft_[fcuPart_] = r;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Read another variable for this profile");
        } else {
            fcu::Reading& r = it->second;
            int mode = r.useCode ? 1 : 0;
            fieldLabel("Read");
            if (segmented("reading_mode", {"Variable", "Code"}, mode)) r.useCode = mode == 1;
            markChanged(base && base->useCode != r.useCode);
            if (!r.useCode) {
                fieldLabel("Variable");
                ImGui::SetNextItemWidth(std::max(fs * 8, ImGui::GetContentRegionAvail().x - fs * 5));
                ImGui::InputTextWithHint("##var", "L:NAME or (A:NAME, unit)", &r.var);
                markChanged(base && base->var != r.var);
                ImGui::SameLine();
                if (ImGui::Button("Browse")) {
                    fcuLvarList_ = ctx_.bridge.liveSnapshot().lvars;
                    fcuBrowseFilter_.clear();
                    ImGui::OpenPopup("lvar_browse");
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("The L: variables of the loaded aircraft");
                if (ImGui::BeginPopup("lvar_browse")) {
                    ImGui::SetNextItemWidth(fs * 18);
                    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
                    ImGui::InputTextWithHint("##filter", "Filter", &fcuBrowseFilter_);
                    if (fcuLvarList_.empty()) ImGui::TextDisabled(connected ? "The sim has not listed them yet" : "Sim not connected");
                    const std::string f = upper(fcuBrowseFilter_);
                    int shownCount = 0, matching = 0;
                    ImGui::BeginChild("##lvar_list", ImVec2(fs * 24, fs * 16));
                    for (const auto& name : fcuLvarList_) {
                        if (!f.empty() && upper(name).find(f) == std::string::npos) continue;
                        ++matching;
                        if (shownCount >= 300) continue;  // a few hundred at most: type more of the name
                        ++shownCount;
                        if (ImGui::Selectable(name.c_str())) {
                            r.var = "L:" + name;
                            ImGui::CloseCurrentPopup();
                        }
                    }
                    ImGui::EndChild();
                    if (matching > shownCount) ImGui::TextDisabled("%d more: type part of the name", matching - shownCount);
                    ImGui::EndPopup();
                }
            } else {
                ImGui::TextDisabled(isLamp ? "RPN code. Lit when not 0" : "RPN code. Its result is shown");
                ImGui::InputTextMultiline("##code", &r.code, ImVec2(-1, ImGui::GetTextLineHeight() * 3.5f));
                markChanged(base && base->code != r.code);
            }
            if (isLamp && !r.useCode) {
                static const char* const kTests[] = {"Not 0", "Equal to", "Above"};
                int test = static_cast<int>(r.test);
                fieldLabel("Lit when");
                ImGui::SetNextItemWidth(fs * 7);
                if (ImGui::Combo("##test", &test, kTests, 3)) r.test = static_cast<fcu::LampTest>(test);
                markChanged(base && base->test != r.test);
                if (r.test != fcu::LampTest::NotZero) {
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(fs * 6);
                    ImGui::InputDouble("##value", &r.value, 0, 0, "%g");
                    markChanged(base && base->value != r.value);
                }
            }
            fieldLabel("Default");
            if (def.empty()) ImGui::TextDisabled("Nothing");
            else ImGui::TextDisabled("%s", def.c_str());
            if (ImGui::SmallButton("Use default##reading")) fcuReadDraft_.erase(fcuPart_);  // `r` is gone after this
        }
        {   // its value now
            auto cur = fcuReadDraft_.find(fcuPart_);
            const std::string src = cur != fcuReadDraft_.end() ? cur->second.source() : def;
            fieldLabel("Value");
            const std::optional<double> v = src.empty() || !connected ? std::nullopt : ctx_.bridge.lvarValue(src);
            if (!connected) ImGui::TextDisabled("Sim not connected");
            else if (src.empty()) ImGui::TextDisabled("-");
            else if (!v) ImGui::TextDisabled("Not read yet");
            else if (isLamp) {
                const bool lit = cur != fcuReadDraft_.end() ? cur->second.lit(*v) : *v > 0.5;
                ImGui::TextColored(lit ? kGreen : kGrey, "%s: %s", formatValue(*v).c_str(), lit ? "lit" : "off");
            } else {
                ImGui::TextUnformatted(formatValue(*v).c_str());
            }
        }

        // Learn
        ImGui::SeparatorText("Learn");
        if (!fcuLearn_.on) {
            ImGui::BeginDisabled(!connected);
            if (ImGui::Button("Learn")) startFcuLearn();
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::SetNextItemWidth(std::max(fs * 6, ImGui::GetContentRegionAvail().x));
            ImGui::InputTextWithHint("##learn_filter", "Only names with (optional)", &fcuLearnFilter_);
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("Press Learn, wait 3 s, then switch it on and off in the sim. The variables that followed are listed.");
            ImGui::PopStyleColor();
        } else {
            FcuLearn& l = fcuLearn_;
            if (ImGui::Button("Stop")) l = FcuLearn{};
            if (l.on) {
                ImGui::SameLine();
                const double t = ImGui::GetTime() - l.startedAt;
                if (t < kLearnQuiet) ImGui::TextColored(kYellow, "Hands off... %.0f", std::ceil(kLearnQuiet - t));
                else ImGui::TextColored(kGreen, "Now switch it in the sim");
                if (!l.lvarsKnown) ImGui::TextDisabled("Autopilot A: vars only: the sim has not listed its L: vars");
                else if (l.lvarsWatched < l.lvarsMatching) ImGui::TextDisabled("%zu of %zu L: vars and the autopilot A: vars. Type part of a name to narrow", l.lvarsWatched, l.lvarsMatching);
                else ImGui::TextDisabled("%zu L: vars and the autopilot A: vars", l.lvarsWatched);
                if (!l.noisy.empty()) ImGui::TextDisabled("%zu hidden: they change by themselves", l.noisy.size());
                if (l.hits.empty()) ImGui::TextDisabled("Nothing changed yet");
                else if (ImGui::BeginTable("learn_hits", 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
                    ImGui::TableSetupColumn("Variable", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                    ImGui::TableSetupColumn("Values", ImGuiTableColumnFlags_WidthStretch, 0.6f);
                    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, fs * 3);
                    ImGui::TableHeadersRow();
                    std::string use;
                    for (size_t i = 0; i < l.hits.size(); ++i) {
                        const auto& h = l.hits[i];
                        ImGui::PushID(static_cast<int>(i));
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::TextUnformatted(h.code.c_str());
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", h.code.c_str());
                        ImGui::TableSetColumnIndex(1);
                        std::string vals;
                        for (size_t k = 0; k < h.values.size(); ++k) vals += (k ? " > " : "") + formatValue(h.values[k]);
                        ImGui::TextUnformatted(vals.c_str());
                        ImGui::TableSetColumnIndex(2);
                        if (ImGui::SmallButton("Use")) use = h.code;
                        ImGui::PopID();
                    }
                    ImGui::EndTable();
                    if (!use.empty()) {
                        fcu::Reading& r = fcuReadDraft_[fcuPart_];
                        r.useCode = false;
                        r.var = use;
                        r.test = fcu::LampTest::NotZero;
                        l = FcuLearn{};
                    }
                }
            }
        }
    }

    if (isButton) {  // ------------------------------------------------ what it sends
        ImGui::SeparatorText(isLamp ? "Button" : "Sends");
        const int code = static_cast<int>(button);
        auto it = std::find_if(fcuBindDraft_.begin(), fcuBindDraft_.end(), [&](const Binding& b) { return b.input.code == code; });
        const std::string defCode = fcu::actionCode(kind, button, false), defLabel = fcu::actionLabel(kind, button);
        if (it == fcuBindDraft_.end()) {
            fieldLabel("Sends");
            if (defLabel.empty()) ImGui::TextDisabled("Nothing");
            else ImGui::TextUnformatted(defLabel.c_str());
            if (!defCode.empty()) {
                fieldLabel("");
                ImGui::TextDisabled("%s", defCode.c_str());
            }
            fieldLabel("");
            if (ImGui::Button("Change##button")) {
                Binding b;
                b.label = std::string("FCU ") + fcu::buttonLabel(button);
                b.group = "WINCTRL FCU";  // together in the Bindings page's "My groups" view too
                b.input = {fcu::kInputDevice, input::InputKind::Button, code, 0};
                if (!defCode.empty()) {
                    Action a;
                    a.kind = ActionKind::CalcCode;
                    a.name = defCode;
                    b.onPress.push_back(a);
                }
                fcuBindDraft_.push_back(std::move(b));
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("A binding of this profile, starting from what it sends now");
        } else {
            Binding& b = *it;
            const Binding* base = nullptr;
            for (const auto& bb : fcuBindBase_)
                if (bb.input.code == code) { base = &bb; break; }
            pickDraft_ = &b;  // "From catalog" adds to this binding
            ImGui::TextDisabled("On press");
            drawActionList("fcu_press", b.onPress, 0);
            ImGui::TextDisabled("On release");
            drawActionList("fcu_release", b.onRelease, 1);
            pickDraft_ = nullptr;
            ImGui::Checkbox("Repeat while held", &b.repeat);
            markChanged(base && base->repeat != b.repeat);
            bool hold = b.holdMs > 0;
            if (ImGui::Checkbox("Hold to trigger", &hold)) b.holdMs = hold ? 1200 : 0;
            markChanged(base && (base->holdMs > 0) != hold);
            if (hold) {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(fs * 6);
                if (ImGui::InputInt("ms##hold", &b.holdMs, 100, 500)) b.holdMs = std::clamp(b.holdMs, 100, 10000);
            }
            const long others = std::count_if(fcuBindDraft_.begin(), fcuBindDraft_.end(), [&](const Binding& x) { return x.input.code == code; }) - 1;
            if (others > 0) ImGui::TextColored(kYellow, "%ld more %s for this button on the Bindings page", others, others == 1 ? "binding" : "bindings");
            if (ImGui::SmallButton("Use default##button")) fcuBindDraft_.erase(it);  // `b` is gone after this
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", defLabel.empty() ? "Nothing" : defLabel.c_str());
        }
    }
}

}  // namespace lr::app
