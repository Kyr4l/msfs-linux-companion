// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// League of Legends on the MCDU: the user's live game (allies, enemies, ranks, mastery, recent games), their profile and any player
// by Riot ID, from Riot's web API with the user's own key. League itself does not have to run on this computer.
#include <algorithm>
#include <memory>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "Pages.hpp"
#include "Service.hpp"
#include "app/Paths.hpp"
#include "plugin/Plugin.hpp"

namespace {

std::string trim(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    return s.substr(i);
}

league::Settings readSettings(const lr::plugin::Host& host) {
    const nlohmann::json j = host.settings();
    league::Settings s;
    if (!j.is_object()) return s;
    s.riotId = j.value("riot_id", std::string());
    s.region = j.value("region", std::string("EUW"));
    s.apiKey = j.value("api_key", std::string());
    s.poll = std::clamp(j.value("poll_seconds", 30), 15, 120);
    return s;
}

void writeSettings(lr::plugin::Host& host, const league::Settings& s) {
    nlohmann::json j = host.settings();
    if (!j.is_object()) j = nlohmann::json::object();
    j["riot_id"] = s.riotId;
    j["region"] = s.region;
    j["api_key"] = s.apiKey;
    j["poll_seconds"] = s.poll;
    host.setSettings(j);
}

// A frame around the widget just drawn while its value differs from the saved one (as the program's own settings do).
void markChanged(bool changed) {
    if (!changed) return;
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddRect(ImVec2(a.x - 3, a.y - 2), ImVec2(b.x + 3, b.y + 2), ImGui::GetColorU32(ImGuiCol_CheckMark), ImGui::GetStyle().FrameRounding, 0, 1.5f);
}

void label(const char* text) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(text);
    ImGui::SameLine(ImGui::GetFontSize() * 9);
}

struct Editor {
    bool init = false, showKey = false;
    league::Settings base, draft;
};

void drawSettings(lr::plugin::Host& host, league::Service& svc, Editor& ed) {
    if (!ed.init) {
        ed.base = ed.draft = readSettings(host);
        ed.init = true;
    }
    const float fs = ImGui::GetFontSize();
    league::Settings& d = ed.draft;
    const league::Settings& b = ed.base;

    label("Riot ID");
    ImGui::SetNextItemWidth(fs * 14);
    ImGui::InputTextWithHint("##league_riot", "Name#TAG", &d.riotId);
    markChanged(d.riotId != b.riotId);

    label("Region");
    ImGui::SetNextItemWidth(fs * 8);
    if (ImGui::BeginCombo("##league_region", d.region.c_str())) {
        for (const league::Region& r : league::regions())
            if (ImGui::Selectable(r.name, d.region == r.name)) d.region = r.name;
        ImGui::EndCombo();
    }
    markChanged(d.region != b.region);

    label("API key");
    ImGui::SetNextItemWidth(fs * 20);
    ImGui::InputTextWithHint("##league_key", "RGAPI-...", &d.apiKey, ed.showKey ? 0 : ImGuiInputTextFlags_Password);
    markChanged(d.apiKey != b.apiKey);
    ImGui::SameLine();
    if (ImGui::Button(ed.showKey ? "Hide##league_key" : "Show##league_key")) ed.showKey = !ed.showKey;

    label("Look for game");
    ImGui::SetNextItemWidth(fs * 10);
    ImGui::SliderInt("##league_poll", &d.poll, 15, 120, "%d s");
    markChanged(d.poll != b.poll);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(fs * 4);
    if (ImGui::InputInt("##league_poll_n", &d.poll, 0, 0)) d.poll = std::clamp(d.poll, 15, 120);
    ImGui::SameLine();
    ImGui::TextDisabled("seconds");

    // how the saved settings work
    const league::Snapshot snap = svc.snapshot();
    const ImVec4 green(0.45f, 0.85f, 0.55f, 1), red(1.0f, 0.45f, 0.45f, 1), amber(1.0f, 0.7f, 0.2f, 1);
    switch (snap.status) {
        case league::Status::NoKey: ImGui::TextDisabled("Paste your key from developer.riotgames.com."); break;
        case league::Status::NoRiotId: ImGui::TextDisabled("Type your Riot ID: Name#TAG."); break;
        case league::Status::Starting: ImGui::TextDisabled("Checking..."); break;
        case league::Status::KeyRefused: ImGui::TextColored(red, "Riot refused the key. Renew it at developer.riotgames.com."); break;
        case league::Status::RiotIdNotFound: ImGui::TextColored(red, "No such Riot ID in this region."); break;
        case league::Status::Offline: ImGui::TextColored(amber, "No connection to Riot."); break;
        case league::Status::NoCurl: ImGui::TextColored(red, "libcurl is missing."); break;
        case league::Status::NotInGame: ImGui::TextColored(green, "Key works. Not in a game."); break;
        case league::Status::InGame: ImGui::TextColored(green, "Key works. In a game."); break;
    }
    ImGui::TextDisabled("A development key stops working after 24 hours; a personal key does not.");

    const bool changed = !(d == b);
    ImGui::BeginDisabled(!changed);
    if (ImGui::Button("Save##league")) {
        d.riotId = trim(d.riotId);
        d.apiKey = trim(d.apiKey);
        writeSettings(host, d);
        ed.base = d;
        svc.configure(d);
    }
    ImGui::SameLine();
    if (ImGui::Button("Revert##league")) d = b;
    ImGui::EndDisabled();
}

}  // namespace

COMPANION_PLUGIN("league", "League of Legends", "1.0", "Live game, ranks and mastery from Riot's API on the MCDU") {
    auto svc = std::make_shared<league::Service>(lr::app::stateDir() + "/league");
    auto pages = std::make_shared<league::Pages>(*svc);
    auto editor = std::make_shared<Editor>();
    svc->setOnChange([pages] { pages->refresh(); });
    svc->setOnGameFound([pages] { pages->askForScreen(); });
    host.addMcduPages("League", pages);
    host.addSettingsSection("League of Legends", [&host, svc, editor] { drawSettings(host, *svc, *editor); });
    host.onStart([&host, svc] { svc->start(readSettings(host)); });
    host.onShutdown([svc] { svc->stop(); });
    return true;
}
