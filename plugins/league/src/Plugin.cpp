// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// League of Legends on the MCDU: the user's live game (allies, enemies, ranks, mastery, recent games), their profile, the players of
// their games and any player by Riot ID (typed in Settings), from Riot's web API with the user's own key. League itself does not have to run on this computer.
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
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
    s.seasonStart = j.value("season_start", std::string());
    if (league::Service::parseDate(s.seasonStart) == 0) s.seasonStart.clear();
    return s;
}

void writeSettings(lr::plugin::Host& host, const league::Settings& s) {
    nlohmann::json j = host.settings();
    if (!j.is_object()) j = nlohmann::json::object();
    j["riot_id"] = s.riotId;
    j["region"] = s.region;
    j["api_key"] = s.apiKey;
    j["poll_seconds"] = s.poll;
    j["season_start"] = s.seasonStart;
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
    // Find a player: any Riot ID, typed here since the MCDU cannot type most names
    std::string find, findMsg;
    bool findAsked = false, findBad = false;
    uint64_t findDone = 0;  // the look-up count when Show was pressed
};

bool riotIdOk(const std::string& id) {
    const size_t hash = id.find('#');
    return hash != std::string::npos && hash > 0 && hash + 1 < id.size() && id.find('#', hash + 1) == std::string::npos;
}

void drawFind(league::Service& svc, league::Pages& pages, Editor& ed, const league::Snapshot& snap) {
    const float fs = ImGui::GetFontSize();
    const bool ready = snap.status == league::Status::NotInGame || snap.status == league::Status::InGame || snap.status == league::Status::Paused;
    ImGui::SeparatorText("Find a player");
    label("Riot ID");
    ImGui::SetNextItemWidth(fs * 14);
    ImGui::InputTextWithHint("##league_find", "Name#TAG", &ed.find);
    const std::string id = trim(ed.find);
    ImGui::BeginDisabled(!ready || id.empty());
    if (ImGui::Button("Show on MCDU##league")) {
        if (!riotIdOk(id)) {
            ed.findMsg = "Type Name#TAG.";
            ed.findBad = true;
            ed.findAsked = false;
        } else {
            ed.findDone = snap.lookupDone;
            ed.findAsked = true;
            ed.findMsg.clear();
            svc.lookup(id);
            pages.askForScreen();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Add to watch list##league")) {
        ed.findAsked = false;
        ed.findBad = true;
        switch (riotIdOk(id) ? svc.addWatch(id) : league::AddWatch::Bad) {
            case league::AddWatch::Added: ed.findMsg = "Added to the watch list."; ed.findBad = false; break;
            case league::AddWatch::Full: ed.findMsg = "The watch list is full (5)."; break;
            case league::AddWatch::Already: ed.findMsg = "Already on the watch list."; break;
            case league::AddWatch::Bad: ed.findMsg = "Type Name#TAG."; break;
        }
    }
    ImGui::EndDisabled();
    if (ed.findAsked) {  // how the look-up went
        if (snap.lookupDone == ed.findDone) {
            ed.findMsg = "Looking up...";
            ed.findBad = false;
        } else {
            ed.findAsked = false;
            ed.findBad = !snap.lookupError.empty();
            ed.findMsg = ed.findBad ? (snap.lookupError == "NOT FOUND" ? "No such Riot ID in this region." : "Riot did not answer.") : "Shown on the MCDU (LEAGUE).";
        }
    }
    if (!ready) ImGui::TextDisabled("Works once the key works.");
    else if (!ed.findMsg.empty()) ImGui::TextColored(ed.findBad ? ImVec4(1.0f, 0.45f, 0.45f, 1) : ImVec4(0.45f, 0.85f, 0.55f, 1), "%s", ed.findMsg.c_str());
    else ImGui::TextDisabled("Any characters. The player also goes to PLAYERS > OPENED LATELY.");
}

void drawSettings(lr::plugin::Host& host, league::Service& svc, league::Pages& pages, Editor& ed) {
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
    ImGui::TextDisabled("seconds, while LEAGUE is on the MCDU");

    label("Season started");
    ImGui::SetNextItemWidth(fs * 8);
    const std::string automatic = league::Service::defaultSeasonStart(static_cast<int64_t>(std::time(nullptr)));
    ImGui::InputTextWithHint("##league_season", automatic.c_str(), &d.seasonStart);
    markChanged(d.seasonStart != b.seasonStart);
    const bool dateOk = d.seasonStart.empty() || league::Service::parseDate(trim(d.seasonStart)) > 0;
    ImGui::SameLine();
    if (!dateOk) ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1), "YYYY-MM-DD");
    else ImGui::TextDisabled(d.seasonStart.empty() ? "empty: the newest ranked season" : "for SEASON on the MCDU");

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
        case league::Status::Paused: ImGui::TextDisabled("Paused: Riot is checked only while LEAGUE is on the MCDU."); break;
    }
    ImGui::TextDisabled("A development key stops working after 24 hours; a personal key does not.");
    if (snap.history.open) {  // the match history, read by itself in the background
        const league::HistoryInfo& h = snap.history;
        label("Match history");
        char text[96];
        if (!h.listed) {
            std::snprintf(text, sizeof text, "Listing your games: %d found", h.found);
            ImGui::ProgressBar(-1.0f * static_cast<float>(ImGui::GetTime()), ImVec2(fs * 20, 0), text);  // moving: the total is not known yet
        } else {
            const int total = h.kept + h.queued;
            if (h.queued > 0) std::snprintf(text, sizeof text, "%d / %d games, about %d min left", h.kept, total, std::max(1, h.queued / 30));
            else std::snprintf(text, sizeof text, h.full ? "%d games (the most it keeps)" : "Complete: %d games", h.kept);
            ImGui::ProgressBar(total > 0 ? static_cast<float>(h.kept) / static_cast<float>(total) : 1.0f, ImVec2(fs * 20, 0), text);
        }
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Read in the background while LEAGUE is on the MCDU, at most 60 requests every 2 minutes, so a live game still loads fast. It goes on after a restart.\n"
                              "Riot lists only about your last 1000 games. Games kept here stay, so the history grows past that from now on.");
    }

    const bool changed = !(d == b);
    ImGui::BeginDisabled(!changed || !dateOk);
    if (ImGui::Button("Save##league")) {
        d.riotId = trim(d.riotId);
        d.apiKey = trim(d.apiKey);
        d.seasonStart = trim(d.seasonStart);
        writeSettings(host, d);
        ed.base = d;
        svc.configure(d);
    }
    ImGui::SameLine();
    if (ImGui::Button("Revert##league")) d = b;
    ImGui::EndDisabled();

    drawFind(svc, pages, ed, snap);
}

// Before 0.9.32 the plugin kept its files in <state>/league: moved to its own data folder once.
void moveOldFiles(const std::string& to) {
    namespace fs = std::filesystem;
    const fs::path from = fs::path(lr::app::stateDir()) / "league";
    std::error_code ec;
    if (!fs::is_directory(from, ec)) return;
    for (const fs::directory_entry& e : fs::directory_iterator(from, ec)) {
        const fs::path target = fs::path(to) / e.path().filename();
        if (!fs::exists(target, ec)) fs::rename(e.path(), target, ec);
    }
    fs::remove(from, ec);  // only when empty
}

}  // namespace

COMPANION_PLUGIN("league", "League of Legends", "1.1", "Live game, ranks, mastery and your whole match history from Riot's API on the MCDU") {
    moveOldFiles(host.dataFolder());
    auto svc = std::make_shared<league::Service>(host.dataFolder());
    auto pages = std::make_shared<league::Pages>(*svc);
    auto editor = std::make_shared<Editor>();
    svc->setOnChange([pages] { pages->refresh(); });
    svc->setOnGameFound([pages] { pages->askForScreen(); });
    host.addMcduPages("League", pages);
    host.addSettingsSection("League of Legends", [&host, svc, pages, editor] { drawSettings(host, *svc, *pages, *editor); });
    host.onStart([&host, svc] { svc->start(readSettings(host)); });
    host.onShutdown([svc] { svc->stop(); });
    return true;
}
