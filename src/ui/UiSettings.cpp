// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "ui/Ui.hpp"
#include "ui/UiCommon.hpp"
#include "ui/Theme.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>
#include <iterator>
#include <filesystem>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "app/Paths.hpp"
#include "desktop/DesktopService.hpp"
#include "plugin/PluginManager.hpp"
#include "util/Log.hpp"

namespace lr::app {

using namespace uidetail;

// ---------------------------------------------------------------- Log

void Ui::drawLogToolbar() {
    ImGui::TextDisabled("Sent %llu   Errors %llu", static_cast<unsigned long long>(status_.commandsSent), static_cast<unsigned long long>(status_.exceptions));
    ImGui::SameLine(0, ImGui::GetFontSize());
    segmented("log_level", {"Debug", "Info", "Warn", "Error"}, logMinLevel_);
    ImGui::SameLine(0, ImGui::GetFontSize());
    toggleSwitch("Auto-scroll", &logAutoScroll_);
    ImGui::SameLine(0, ImGui::GetFontSize());
    if (ImGui::Button("Clear")) Log::instance().clear();
}

void Ui::drawLogTab() {
    const auto fires = ctx_.engine.recentFires();
    ImGui::SeparatorText("Recent bindings");
    if (ImGui::BeginChild("fires", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 5), ImGuiChildFlags_None)) {
        if (fires.empty()) emptyState("None yet");
        for (auto it = fires.rbegin(); it != fires.rend(); ++it) ImGui::TextUnformatted(it->text.c_str());
    }
    ImGui::EndChild();

    ImGui::SeparatorText("Log");
    if (ImGui::BeginChild("log", ImVec2(0, 0), ImGuiChildFlags_None)) {
        // up to 3000 lines: copied when the log has changed, and only the ones in view are drawn
        const uint64_t serial = Log::instance().serial();
        if (serial != logCacheSerial_ || logMinLevel_ != logCacheLevel_) {
            if (serial != logCacheSerial_) logEntries_ = Log::instance().snapshot();
            logShown_.clear();
            for (size_t i = 0; i < logEntries_.size(); ++i)
                if (static_cast<int>(logEntries_[i].level) >= logMinLevel_) logShown_.push_back(i);
            logCacheSerial_ = serial;
            logCacheLevel_ = logMinLevel_;
        }
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(logShown_.size()));
        while (clipper.Step()) {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                const LogEntry& e = logEntries_[logShown_[static_cast<size_t>(row)]];
                ImVec4 c = e.level == LogLevel::Error ? kRed : e.level == LogLevel::Warn ? kYellow : e.level == LogLevel::Debug ? kGrey : ImGui::GetStyleColorVec4(ImGuiCol_Text);
                ImGui::TextColored(c, "%s  %s", formatTime(e.time).c_str(), e.text.c_str());
            }
        }
        if (logAutoScroll_ && serial != logSerialSeen_) ImGui::SetScrollHereY(1.0f);
        logSerialSeen_ = serial;
    }
    ImGui::EndChild();
}

// ---------------------------------------------------------------- Settings

Ui::SettingsDraft Ui::settingsFromSaved() const {
    const Settings& s = ctx_.settings;
    SettingsDraft d;
    d.uiScale = s.uiScale;
    d.trayIcon = s.trayIcon;
    d.uiTheme = s.uiTheme;
    d.uiDensity = s.uiDensity;
    d.idleFps = s.idleFps;
    d.themeFromProfile = s.themeFromProfile;
    d.host = s.host;
    d.port = s.port;
    d.autoConnect = s.autoConnect;
    d.disabledPlugins = s.disabledPlugins;
    std::sort(d.disabledPlugins.begin(), d.disabledPlugins.end());
    d.hiddenTabs = s.hiddenTabs;
    d.allPanelTabs = s.allPanelTabs;
    d.discord = s.discord;
    std::sort(d.hiddenTabs.begin(), d.hiddenTabs.end());
    d.hiddenTabs.erase(std::unique(d.hiddenTabs.begin(), d.hiddenTabs.end()), d.hiddenTabs.end());
    return d;
}

int Ui::settingsChanges() const {
    const SettingsDraft& a = settingsDraft_;
    const SettingsDraft& b = settingsBase_;
    int n = (std::fabs(a.uiScale - b.uiScale) > 1e-6) + (a.trayIcon != b.trayIcon) + (a.uiTheme != b.uiTheme) + (a.uiDensity != b.uiDensity) + (a.idleFps != b.idleFps) +
            (a.themeFromProfile != b.themeFromProfile) + (a.host != b.host) + (a.port != b.port) + (a.autoConnect != b.autoConnect) +
            (a.allPanelTabs != b.allPanelTabs);
    const desktop::DiscordConfig &da = a.discord, &db = b.discord;
    n += (da.enabled != db.enabled) + (da.aircraft != db.aircraft) + (da.altitude != db.altitude) + (da.speed != db.speed) +
         (da.landingRate != db.landingRate) + (da.callsign != db.callsign) + (da.timer != db.timer);
    for (const auto& id : a.disabledPlugins) n += !std::binary_search(b.disabledPlugins.begin(), b.disabledPlugins.end(), id);
    for (const auto& id : b.disabledPlugins) n += !std::binary_search(a.disabledPlugins.begin(), a.disabledPlugins.end(), id);
    for (const auto& t : a.hiddenTabs) n += !std::binary_search(b.hiddenTabs.begin(), b.hiddenTabs.end(), t);
    for (const auto& t : b.hiddenTabs) n += !std::binary_search(a.hiddenTabs.begin(), a.hiddenTabs.end(), t);
    return n;
}

void Ui::drawSettingsTab() {
    settingsDrawn_ = true;
    const SettingsDraft saved = settingsFromSaved();
    if (!settingsInit_) {
        settingsDraft_ = settingsBase_ = saved;
        settingsInit_ = true;
    } else if (!(saved == settingsBase_)) {  // changed elsewhere (the tray, a profile): taken in when not being edited
        if (settingsDraft_ == settingsBase_) settingsDraft_ = saved;
        settingsBase_ = saved;
    }
    SettingsDraft& d = settingsDraft_;
    const SettingsDraft& b = settingsBase_;
    syncApiDraft();
    enum Tab { General, Connections, Plugins, About };
    tabRow("settings_sub", {"General", "Connections", "Plugins", "About"}, settingsSub_);
    const int changes = settingsChanges() + apiChanges();
    // a plugin's own settings have their own Save: the page's shows there only for edits made on the other tabs
    const bool pluginPage = settingsSub_ == Plugins && ctx_.plugins && !settingsPlugin_.empty();
    const bool saveShown = !pluginPage || changes > 0;
    const float bar = saveShown ? ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y * 2 : 0.0f;
    ImGui::BeginChild(("##settings_body" + std::to_string(settingsSub_) + settingsPlugin_).c_str(), ImVec2(0, -bar));  // each tab keeps its own scroll
    switch (settingsSub_) {
        case General: drawGeneralSettings(); break;
        case Connections:
            drawConnectionSection();
            drawDiscordSection();
            drawGameApiSection();
            break;
        case Plugins: drawPluginsSection(); break;
        default: drawAboutSection(); break;
    }
    ImGui::EndChild();
    if (!saveShown) return;

    // one Save for the whole page
    ImGui::Separator();
    const bool portOk = apiDraft_.port >= 1024;
    switch (saveBar("settings", changes, portOk)) {
        case 1: {
            Settings& s = ctx_.settings;
            const bool pluginsChanged = d.disabledPlugins != b.disabledPlugins;
            s.uiScale = d.uiScale;
            s.trayIcon = d.trayIcon;
            s.uiTheme = d.uiTheme;
            s.uiDensity = d.uiDensity;
            s.idleFps = d.idleFps;
            s.themeFromProfile = d.themeFromProfile;
            s.host = d.host;
            s.port = d.port;
            s.autoConnect = d.autoConnect;
            s.disabledPlugins = d.disabledPlugins;
            s.hiddenTabs = d.hiddenTabs;
            s.allPanelTabs = d.allPanelTabs;
            s.discord = d.discord;
            if (ctx_.desktop) ctx_.desktop->configureDiscord(s.discord);
            ctx_.bridge.setAutoConnect(s.autoConnect);
            if (apiChanges()) {
                api::ApiConfig next = apiDraft_;
                next.apps.erase(std::remove_if(next.apps.begin(), next.apps.end(), [&](const api::ApiApp& a) {
                                    return std::find(apiRemoved_.begin(), apiRemoved_.end(), a.name) != apiRemoved_.end();
                                }), next.apps.end());
                s.api = next;
                apiDraft_ = apiBase_ = next;
                apiRemoved_.clear();
                if (ctx_.desktop) ctx_.desktop->configureApi(next);
            }
            settingsBase_ = d;
            ctx_.save();
            if (pluginsChanged && ctx_.plugins) ctx_.plugins->requestReload();  // between two frames (main())
            break;
        }
        case -1:
            settingsDraft_ = settingsBase_;
            apiDraft_ = apiBase_;
            apiRemoved_.clear();
            apiConfirmRemove_.clear();
            break;
        default: break;
    }
}

void Ui::drawGeneralSettings() {
    SettingsDraft& d = settingsDraft_;
    const SettingsDraft& b = settingsBase_;
    const float fs = ImGui::GetFontSize();
    ImGui::SeparatorText("Appearance");
    {
        struct Size { const char* label; double scale; };
        static const Size sizes[] = {{"Small", 0.9}, {"Normal", 1.0}, {"Large", 1.15}, {"Larger", 1.3}, {"Largest", 1.5}};
        const char* current = "Custom";
        for (const auto& z : sizes)
            if (std::fabs(d.uiScale - z.scale) < 1e-3) current = z.label;
        fieldLabel("Text size");
        ImGui::SetNextItemWidth(fs * 9);
        const bool open = ImGui::BeginCombo("##text_size", current);
        markChanged(std::fabs(d.uiScale - b.uiScale) > 1e-6);
        if (open) {
            for (const auto& z : sizes)
                if (ImGui::Selectable(z.label, std::fabs(d.uiScale - z.scale) < 1e-3)) d.uiScale = z.scale;
            ImGui::EndCombo();
        }
    }
    fieldLabel("Density");
    segmented("density", {{"comfortable", "Comfortable"}, {"compact", "Compact"}, {"dense", "Dense"}}, d.uiDensity);
    markChanged(d.uiDensity != b.uiDensity);
    fieldLabel("Idle frame rate");
    sliderField("idle_fps", &d.idleFps, 1, 30, "FPS", fs * 8, 1);
    markChanged(d.idleFps != b.idleFps);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Frames per second while the window is not in use (30 while it is). Bindings are not affected");
    {
        int tray = static_cast<int>(d.trayIcon);
        fieldLabel("Tray icon");
        if (segmented("tray_icon", {"Colour", "Light", "Dark"}, tray)) d.trayIcon = static_cast<desktop::TrayIcon>(tray);
        markChanged(d.trayIcon != b.trayIcon);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Light: for a dark panel. Dark: for a light panel");
    }
    {   // colour themes, as small cards with their colours
        int count = 0;
        const ui::ThemeInfo* list = ui::themes(count);
        fieldLabel("Theme");
        const float startX = ImGui::GetCursorPosX(), cardW = fs * 9.5f, cardH = fs * 2.0f;
        const char* group = "";
        for (int i = 0; i < count; ++i) {
            if (std::strcmp(group, list[i].group) != 0) {
                group = list[i].group;
                if (i) { ImGui::NewLine(); fieldLabel(""); }
                ImGui::AlignTextToFramePadding();
                ImGui::TextDisabled("%s", group);
                ImGui::SameLine(startX + fs * 4.5f);
            } else {
                ImGui::SameLine();
                if (ImGui::GetCursorPosX() + cardW > ImGui::GetContentRegionMax().x) { ImGui::NewLine(); ImGui::SetCursorPosX(startX + fs * 4.5f); }
            }
            ImGui::PushID(i);
            const bool on = d.uiTheme == list[i].id;
            const ImVec2 p = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("theme", ImVec2(cardW, cardH))) d.uiTheme = list[i].id;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p, ImVec2(p.x + cardW, p.y + cardH), ImGui::GetColorU32(ui::palette::kSurface), fs * 0.35f);
            dl->AddRect(p, ImVec2(p.x + cardW, p.y + cardH), ImGui::GetColorU32(on ? kAccent : ImGui::IsItemHovered() ? ui::palette::kTextDim : ui::palette::kBorder), fs * 0.35f, 0, on ? 2.0f : 1.0f);
            for (int k = 0; k < 3; ++k) {
                const ImVec2 a(p.x + fs * 0.65f + k * fs * 0.8f, p.y + cardH * 0.5f);
                dl->AddCircleFilled(a, fs * 0.3f, ImGui::GetColorU32(ui::themeSwatch(list[i].id, k)));
                dl->AddCircle(a, fs * 0.3f, ImGui::GetColorU32(withAlpha(ui::palette::kTextDim, 0.5f)));
            }
            dl->AddText(ImVec2(p.x + fs * 2.9f, p.y + (cardH - fs) * 0.5f), ImGui::GetColorU32(ui::palette::kText), list[i].name);
            if (on) markChanged(d.uiTheme != b.uiTheme);
            ImGui::PopID();
        }
        fieldLabel("Use profile theme");
        toggleSwitch("##profile_theme", &d.themeFromProfile);
        markChanged(d.themeFromProfile != b.themeFromProfile);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Profiles page: a profile can have its own theme");
    }

    ImGui::SeparatorText("Sidebar");
    {   // a checkbox per page: unticked = left out of the sidebar. Home and Settings always stay.
        std::vector<std::string> names = {"Bindings", "Profiles", "Devices", "Guides", "Catalog", "Vibration", "Lights", "Desktop", "Gamepad", "EFIS", "Log"};
        if (ctx_.plugins)
            for (const auto& h : ctx_.plugins->tabs())
                if (std::find(names.begin(), names.end(), h.name) == names.end()) names.push_back(h.name);
        // a page hidden earlier whose plugin is gone stays listed, so it can be shown again
        for (const auto& t : d.hiddenTabs)
            if (std::find(names.begin(), names.end(), t) == names.end()) names.push_back(t);
        ImGui::PushID("sidebar");
        const float colW = fs * 11;
        const int perRow = std::max(1, static_cast<int>(ImGui::GetContentRegionAvail().x / colW));
        for (size_t i = 0; i < names.size(); ++i) {
            const std::string& n = names[i];
            if (i % static_cast<size_t>(perRow) != 0) ImGui::SameLine(static_cast<float>(i % static_cast<size_t>(perRow)) * colW);
            auto pos = std::lower_bound(d.hiddenTabs.begin(), d.hiddenTabs.end(), n);
            const bool hiddenNow = pos != d.hiddenTabs.end() && *pos == n;
            bool shown = !hiddenNow;
            if (ImGui::Checkbox(n.c_str(), &shown)) {
                if (shown) d.hiddenTabs.erase(pos);
                else d.hiddenTabs.insert(pos, n);
            }
            markChanged(hiddenNow != std::binary_search(b.hiddenTabs.begin(), b.hiddenTabs.end(), n));
        }
        if (!d.hiddenTabs.empty() && ImGui::SmallButton("Show all")) d.hiddenTabs.clear();
        ImGui::PopID();
        // the EFIS page: a panel's tab (and its live picture) only while the unit is plugged in, unless asked for all
        fieldLabel("Show all EFIS tabs");
        toggleSwitch("##all_panel_tabs", &d.allPanelTabs);
        markChanged(d.allPanelTabs != b.allPanelTabs);
        ImGui::SameLine();
        ImGui::TextDisabled("Include devices that are not connected");
    }

}

void Ui::drawConnectionSection() {
    SettingsDraft& d = settingsDraft_;
    const SettingsDraft& b = settingsBase_;
    const float fs = ImGui::GetFontSize();
    ImGui::SeparatorText("MSFS");
    fieldLabel("Host");
    ImGui::SetNextItemWidth(fs * 14);
    ImGui::InputText("##host", &d.host);
    markChanged(d.host != b.host);
    fieldLabel("Port");
    ImGui::SetNextItemWidth(fs * 9);
    if (ImGui::InputInt("##port", &d.port)) d.port = std::clamp(d.port, 0, 65535);
    markChanged(d.port != b.port);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("0: auto-detect");
    fieldLabel("Auto-connect");
    toggleSwitch("##auto_connect", &d.autoConnect);
    markChanged(d.autoConnect != b.autoConnect);
    fieldLabel("");
    if (ImGui::Button("Connect")) {
        ctx_.bridge.setEndpoint(d.host, static_cast<uint16_t>(d.port));
        ctx_.bridge.connectNow();
    }
    ImGui::SameLine();
    if (ImGui::Button("Disconnect")) ctx_.bridge.disconnect();

}

void Ui::drawAboutSection() {
    ImGui::SeparatorText("Files");
    if (ImGui::BeginTable("files", 2, ImGuiTableFlags_SizingFixedFit)) {  // the names set the first column: no name runs under its path
        ImGui::TableSetupColumn("##name", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("##path", ImGuiTableColumnFlags_WidthStretch);
        auto row = [](const std::string& name, const std::string& path) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(name.c_str());
            ImGui::TableNextColumn();
            ImGui::TextWrapped("%s", path.c_str());
        };
        row("Settings", ctx_.configPath);
        for (const auto& c : ctx_.catalogs) row("Catalog " + c.aircraft, c.sourcePath.empty() ? "From the sim (cached)" : c.sourcePath);
        ImGui::EndTable();
    }

    ImGui::SeparatorText("About");
    ImGui::Text("msfs-linux-companion %s (Dear ImGui %s)", COMPANION_VERSION, IMGUI_VERSION);
    ImGui::TextDisabled("GPL-3.0-only. github.com/Kyr4l/msfs-linux-companion");
}

// The Discord status while MSFS runs: on / off, what it shows, the timer. Part of the page's one Save.
void Ui::drawDiscordSection() {
    ImGui::SeparatorText("Discord");
    desktop::DiscordConfig& d = settingsDraft_.discord;
    const desktop::DiscordConfig& b = settingsBase_.discord;
    fieldLabel("Discord status");
    toggleSwitch("##discord", &d.enabled);
    markChanged(d.enabled != b.enabled);
    if (ctx_.desktop && b.enabled) {
        const desktop::DiscordStatus st = ctx_.desktop->discord().status();
        ImGui::SameLine();
        switch (st.state) {
            case desktop::DiscordState::Connected: pill(kGreen, "Connected"); break;
            case desktop::DiscordState::NotFound: pill(kRed, "Discord not found"); break;
            case desktop::DiscordState::WaitingForSim: pill(ui::palette::kTextDim, "Waiting for MSFS"); break;
            case desktop::DiscordState::Off: break;
        }
        if (st.state == desktop::DiscordState::Connected && !st.details.empty()) {
            fieldLabel("Now");
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s%s%s", st.details.c_str(), st.stateLine.empty() ? "" : "  ·  ", st.stateLine.c_str());
        }
    }
    ImGui::BeginDisabled(!d.enabled);
    fieldLabel("Show");
    struct Item { const char* label; bool desktop::DiscordConfig::*field; };
    static const Item items[] = {{"Aircraft", &desktop::DiscordConfig::aircraft}, {"Altitude", &desktop::DiscordConfig::altitude},
                                 {"Speed", &desktop::DiscordConfig::speed}, {"Landing rate", &desktop::DiscordConfig::landingRate},
                                 {"Callsign", &desktop::DiscordConfig::callsign}};
    for (size_t i = 0; i < std::size(items); ++i) {
        if (i) ImGui::SameLine();
        ImGui::Checkbox(items[i].label, &(d.*items[i].field));
        markChanged(d.*items[i].field != b.*items[i].field);
    }
    fieldLabel("Timer");
    int timer = static_cast<int>(d.timer);
    if (segmented("discord_timer", {"Flight time", "Time left", "Off"}, timer)) d.timer = static_cast<desktop::DiscordTimer>(timer);
    markChanged(d.timer != b.timer);
    ImGui::EndDisabled();
}

int Ui::apiChanges() const {
    int changes = (apiDraft_.enabled != apiBase_.enabled) + (apiDraft_.port != apiBase_.port) + (apiDraft_.network != apiBase_.network) + static_cast<int>(apiRemoved_.size());
    for (const auto& a : apiDraft_.apps)
        for (const auto& base : apiBase_.apps)
            if (base.name == a.name)
                for (const char* scope : api::kScopes) changes += a.has(scope) != base.has(scope);
    return changes;
}

void Ui::syncApiDraft() {
    const api::ApiConfig& saved = ctx_.settings.api;
    if (!apiInit_) {
        apiDraft_ = apiBase_ = saved;
        apiInit_ = true;
    } else if (!(saved == apiBase_)) {  // saved elsewhere (a program was paired): its apps join the edits
        for (const api::ApiApp& a : saved.apps) {
            auto it = std::find_if(apiDraft_.apps.begin(), apiDraft_.apps.end(), [&](const api::ApiApp& x) { return x.name == a.name; });
            if (it == apiDraft_.apps.end()) apiDraft_.apps.push_back(a);
            else if (it->token != a.token) *it = a;
        }
        if (apiDraft_.enabled == apiBase_.enabled) apiDraft_.enabled = saved.enabled;
        if (apiDraft_.port == apiBase_.port) apiDraft_.port = saved.port;
        if (apiDraft_.network == apiBase_.network) apiDraft_.network = saved.network;
        apiBase_ = saved;
    }
}

void Ui::drawGameApiSection() {
    ImGui::SeparatorText("Game API");
    const api::ApiConfig& saved = ctx_.settings.api;
    const auto savedApp = [&](const std::string& name) -> const api::ApiApp* {
        for (const auto& a : apiBase_.apps)
            if (a.name == name) return &a;
        return nullptr;
    };
    const float fs = ImGui::GetFontSize();
    const api::ApiStatus st = ctx_.desktop ? ctx_.desktop->api().status() : api::ApiStatus{};

    fieldLabel("Enable");
    toggleSwitch("##api_on", &apiDraft_.enabled);
    markChanged(apiDraft_.enabled != apiBase_.enabled);
    if (saved.enabled) {
        ImGui::SameLine(0, fs);
        if (st.listening) ImGui::TextDisabled("Listening on %s:%d", saved.network ? "every interface" : "127.0.0.1", st.port);
        else if (!st.error.empty()) ImGui::TextColored(kRed, "%s", st.error.c_str());
    }
    fieldLabel("Port");
    ImGui::SetNextItemWidth(fs * 9);
    if (ImGui::InputInt("##api_port", &apiDraft_.port, 0, 0)) apiDraft_.port = std::clamp(apiDraft_.port, 1, 65535);
    markChanged(apiDraft_.port != apiBase_.port);
    if (apiDraft_.port < 1024) {
        ImGui::SameLine();
        ImGui::TextColored(kRed, "1024 to 65535");
    }
    fieldLabel("Access");
    int access = apiDraft_.network ? 1 : 0;
    if (segmented("api_access", {"Local", "Network"}, access)) apiDraft_.network = access == 1;
    markChanged(apiDraft_.network != apiBase_.network);

    if (st.pending) {  // answered at once, like on the MCDU
        fieldLabel("Request");
        ImGui::TextColored(kYellow, "%s  Code %s", st.pending->name.c_str(), st.pending->code.c_str());
        ImGui::SameLine(0, fs);
        if (ImGui::Button("Allow##api_pair")) ctx_.desktop->api().answer(true);
        ImGui::SameLine();
        if (ImGui::Button("Deny##api_pair")) ctx_.desktop->api().answer(false);
    }

    if (apiDraft_.apps.empty()) {
        fieldLabel("Apps");
        emptyState("None yet");
    } else if (ImGui::BeginTable("api_apps", 3 + static_cast<int>(std::size(api::kScopes)), ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("App", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Status");
        ImGui::TableSetupColumn("MCDU screen");
        ImGui::TableSetupColumn("MCDU keys");
        ImGui::TableSetupColumn("FCU");
        ImGui::TableSetupColumn("Companion status");
        ImGui::TableSetupColumn("##actions");
        ImGui::TableHeadersRow();
        for (api::ApiApp& a : apiDraft_.apps) {
            ImGui::PushID(a.name.c_str());
            const bool removed = std::find(apiRemoved_.begin(), apiRemoved_.end(), a.name) != apiRemoved_.end();
            const api::ApiApp* base = savedApp(a.name);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::BeginDisabled(removed);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(a.name.c_str());
            if (!a.paired.empty()) {
                ImGui::SameLine();
                ImGui::TextDisabled("Paired %s", a.paired.c_str());
            }
            ImGui::TableSetColumnIndex(1);
            const bool connected = std::find(st.connected.begin(), st.connected.end(), a.name) != st.connected.end();
            if (connected) ImGui::TextColored(kGreen, "Connected");
            else ImGui::TextDisabled("Offline");
            int column = 2;
            for (const char* scope : api::kScopes) {
                ImGui::TableSetColumnIndex(column++);
                bool on = a.has(scope);
                if (ImGui::Checkbox((std::string("##") + scope).c_str(), &on)) {
                    if (on) a.scopes.emplace_back(scope);
                    else a.scopes.erase(std::remove(a.scopes.begin(), a.scopes.end(), scope), a.scopes.end());
                }
                markChanged(base && on != base->has(scope));
            }
            ImGui::EndDisabled();
            ImGui::TableSetColumnIndex(column);
            if (apiConfirmRemove_ == a.name) {
                ImGui::AlignTextToFramePadding();
                ImGui::Text("Remove \"%s\"?", a.name.c_str());
                ImGui::SameLine();
                if (ImGui::Button("Remove")) {
                    apiRemoved_.push_back(a.name);
                    apiConfirmRemove_.clear();
                }
                ImGui::SameLine();
                if (ImGui::Button("Cancel")) apiConfirmRemove_.clear();
            } else if (removed) {
                if (ImGui::Button("Undo")) apiRemoved_.erase(std::remove(apiRemoved_.begin(), apiRemoved_.end(), a.name), apiRemoved_.end());
                markChanged(true);
            } else if (ImGui::Button("Remove")) {
                apiConfirmRemove_ = a.name;
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
}

void Ui::drawPluginsSection() {
    const auto* pm = ctx_.plugins;
    if (pm && !pm->settingsSections().empty()) {  // the list, then a tab per plugin with settings
        const auto& sections = pm->settingsSections();
        std::vector<const char*> names = {"Installed"};
        int pick = 0;
        for (const auto& h : sections) {
            if (h.plugin + "/" + h.name == settingsPlugin_) pick = static_cast<int>(names.size());
            names.push_back(h.name.c_str());
        }
        tabRow("plugin_tabs", names, pick);
        settingsPlugin_ = pick == 0 ? "" : sections[static_cast<size_t>(pick - 1)].plugin + "/" + sections[static_cast<size_t>(pick - 1)].name;
        if (pick > 0) {
            const auto& h = sections[static_cast<size_t>(pick - 1)];
            ImGui::PushID(h.plugin.c_str());
            plugin::PluginManager::draw(h);
            ImGui::PopID();
            return;
        }
    } else {
        settingsPlugin_.clear();
    }
    if (!pm || pm->plugins().empty()) emptyState("None");
    if (pm && !pm->plugins().empty() && ImGui::BeginTable("plugins", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 2);
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Version", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 6);
        ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableHeadersRow();
        for (const auto& r : pm->plugins()) {
            ImGui::PushID(r.folder.c_str());
            ImGui::PushID(r.id.c_str());
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            auto& off = settingsDraft_.disabledPlugins;  // kept by the page's Save, which reloads the plugins
            const auto& wasOff = settingsBase_.disabledPlugins;
            bool on = std::find(off.begin(), off.end(), r.id) == off.end();
            if (ImGui::Checkbox("##on", &on)) {
                if (on) off.erase(std::remove(off.begin(), off.end(), r.id), off.end());
                else off.push_back(r.id);
                std::sort(off.begin(), off.end());
            }
            markChanged(on != (std::find(wasOff.begin(), wasOff.end(), r.id) == wasOff.end()));
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(r.name.c_str());
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s%s%s", r.description.c_str(), r.description.empty() ? "" : "\n", r.library.empty() ? r.folder.c_str() : r.library.c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(r.version.c_str());
            ImGui::TableSetColumnIndex(3);
            switch (r.state) {
                case plugin::PluginState::Loaded: ImGui::TextColored(kGreen, r.library.empty() ? "Data" : "Loaded"); break;
                case plugin::PluginState::Disabled: ImGui::TextDisabled("Off"); break;
                case plugin::PluginState::Failed:
                    ImGui::TextColored(kRed, "Error");
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", r.error.c_str());
                    break;
            }
            ImGui::PopID();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (pm && ImGui::Button("Reload")) ctx_.plugins->requestReload();  // between two frames (main()), not while this list is drawn
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Load the plugins again from their folders");
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s/plugins", configDir().c_str());
}

}  // namespace lr::app
