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
#include "ui/UiCommon.hpp"  // the program's own settings widgets, so the section looks like the rest

namespace {

using namespace lr::app::uidetail;

std::string trim(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    return s.substr(i);
}

// team_line in the config, in the order of league::TeamLine
const char* const kTeamLineKeys[] = {"last_5_games", "games_on_champion", "premade", "kda_on_champion"};
const char* const kTeamLineNames[] = {"Last 5 games", "Games on champion", "Premade", "KDA on champion"};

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
    const std::string line = j.value("team_line", std::string());
    for (int i = 0; i < 4; ++i)
        if (line == kTeamLineKeys[i]) s.teamLine = static_cast<league::TeamLine>(i);
    if (line == "second_tag") s.teamLine = league::TeamLine::Premade;  // its name up to plugin 1.2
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
    j["team_line"] = kTeamLineKeys[static_cast<int>(s.teamLine)];
    host.setSettings(j);
}

struct Editor {
    bool init = false, showKey = false;
    league::Settings base, draft;
    // Find a player: any Riot ID, typed here since the MCDU cannot type most names
    std::string find, findMsg;
    const ImVec4* findColor = &kGrey;
    bool findAsked = false;
    uint64_t findDone = 0;  // the look-up count when Show was pressed
};

bool riotIdOk(const std::string& id) {
    const size_t hash = id.find('#');
    return hash != std::string::npos && hash > 0 && hash + 1 < id.size() && id.find('#', hash + 1) == std::string::npos;
}

void say(Editor& ed, const char* text, const ImVec4& color) {
    ed.findMsg = text;
    ed.findColor = &color;
}

// Find a player: shown on the MCDU (and kept under PLAYERS > OPENED LATELY) or added to the watch list. Needs a working key.
void drawFind(league::Service& svc, league::Pages& pages, Editor& ed, const league::Snapshot& snap) {
    const float fs = ImGui::GetFontSize();
    const bool ready = snap.status == league::Status::NotInGame || snap.status == league::Status::InGame || snap.status == league::Status::Paused;
    ImGui::SeparatorText("Find a player");
    fieldLabel("Riot ID");
    ImGui::SetNextItemWidth(fs * 14);
    ImGui::InputTextWithHint("##league_find", "Name#TAG", &ed.find);
    const std::string id = trim(ed.find);
    ImGui::SameLine();
    ImGui::BeginDisabled(!ready || id.empty());
    if (ImGui::Button("Show on MCDU##league")) {
        ed.findAsked = false;
        if (!riotIdOk(id)) {
            say(ed, "Name#TAG", kRed);
        } else {
            ed.findDone = snap.lookupDone;
            ed.findAsked = true;
            svc.lookup(id);
            pages.askForScreen();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Watch##league")) {
        ed.findAsked = false;
        switch (riotIdOk(id) ? svc.addWatch(id) : league::AddWatch::Bad) {
            case league::AddWatch::Added: say(ed, "Added", kGreen); break;
            case league::AddWatch::Full: say(ed, "Watch list full", kYellow); break;
            case league::AddWatch::Already: say(ed, "Already watched", kGrey); break;
            case league::AddWatch::Bad: say(ed, "Name#TAG", kRed); break;
        }
    }
    ImGui::EndDisabled();
    if (ed.findAsked) {  // how the look-up went
        if (snap.lookupDone == ed.findDone) {
            say(ed, "Searching", kGrey);
        } else {
            ed.findAsked = false;
            if (snap.lookupError.empty()) say(ed, "Shown", kGreen);
            else say(ed, snap.lookupError == "NOT FOUND" ? "Not found" : "No answer", kRed);
        }
    }
    if (ready && !ed.findMsg.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(*ed.findColor, "%s", ed.findMsg.c_str());
    }
}

int changes(const league::Settings& d, const league::Settings& b) {
    return (d.riotId != b.riotId) + (d.region != b.region) + (d.apiKey != b.apiKey) + (d.poll != b.poll) + (d.seasonStart != b.seasonStart) +
           (d.teamLine != b.teamLine);
}

bool dateOk(const league::Settings& d) { return d.seasonStart.empty() || league::Service::parseDate(trim(d.seasonStart)) > 0; }

void drawSettings(lr::plugin::Host& host, league::Service& svc, league::Pages& pages, Editor& ed) {
    if (!ed.init) {
        ed.base = ed.draft = readSettings(host);
        ed.init = true;
    }
    const float fs = ImGui::GetFontSize();
    league::Settings& d = ed.draft;
    const league::Settings& b = ed.base;

    fieldLabel("Riot ID");
    ImGui::SetNextItemWidth(fs * 14);
    ImGui::InputTextWithHint("##league_riot", "Name#TAG", &d.riotId);
    markChanged(d.riotId != b.riotId);

    fieldLabel("Region");
    ImGui::SetNextItemWidth(fs * 8);
    if (ImGui::BeginCombo("##league_region", d.region.c_str())) {
        for (const league::Region& r : league::regions())
            if (ImGui::Selectable(r.name, d.region == r.name)) d.region = r.name;
        ImGui::EndCombo();
    }
    markChanged(d.region != b.region);

    fieldLabel("API key");  // a development key lasts 24 hours, a personal key does not expire (README)
    ImGui::SetNextItemWidth(fs * 20);
    ImGui::InputTextWithHint("##league_key", "RGAPI-...", &d.apiKey, ed.showKey ? 0 : ImGuiInputTextFlags_Password);
    markChanged(d.apiKey != b.apiKey);
    ImGui::SameLine();
    if (ImGui::Button(ed.showKey ? "Hide##league_key" : "Show##league_key")) ed.showKey = !ed.showKey;

    fieldLabel("Check every");  // for a live game, only while LEAGUE is on the MCDU
    sliderField("league_poll", &d.poll, 15, 120, "s", 0, 5);
    markChanged(d.poll != b.poll);

    fieldLabel("Season start");  // empty: the newest ranked season; used by SEASON on the MCDU
    ImGui::SetNextItemWidth(fs * 8);
    const std::string automatic = league::Service::defaultSeasonStart(static_cast<int64_t>(std::time(nullptr)));
    ImGui::InputTextWithHint("##league_season", automatic.c_str(), &d.seasonStart);
    markChanged(d.seasonStart != b.seasonStart);
    if (!dateOk(d)) {
        ImGui::SameLine();
        ImGui::TextColored(kRed, "YYYY-MM-DD");
    }

    fieldLabel("Champion line");  // ALLIES / ENEMIES: between the champion and the rank
    int line = static_cast<int>(d.teamLine);
    if (segmented("league_team_line", kTeamLineNames, 4, line)) d.teamLine = static_cast<league::TeamLine>(line);
    markChanged(d.teamLine != b.teamLine);

    const league::Snapshot snap = svc.snapshot();
    fieldLabel("Status");
    {
        const char* text = "";
        const ImVec4* color = &kGrey;
        switch (snap.status) {
            case league::Status::NoKey: text = "No key"; break;
            case league::Status::NoRiotId: text = "No Riot ID"; break;
            case league::Status::Starting: text = "Checking"; break;
            case league::Status::KeyRefused: text = "Key refused"; color = &kRed; break;
            case league::Status::RiotIdNotFound: text = "Riot ID not found"; color = &kRed; break;
            case league::Status::Offline: text = "Offline"; color = &kYellow; break;
            case league::Status::NoCurl: text = "libcurl missing"; color = &kRed; break;
            case league::Status::NotInGame: text = "Not in game"; color = &kGreen; break;
            case league::Status::InGame: text = "In game"; color = &kGreen; break;
            case league::Status::Paused: text = "Paused"; break;  // Riot is only asked while LEAGUE is on the MCDU
        }
        dot(*color);
        ImGui::TextUnformatted(text);
    }
    if (snap.history.open) {  // the match history, read in the background (README: limits, Riot's 1000 games)
        const league::HistoryInfo& h = snap.history;
        fieldLabel("Match history");
        char text[64];
        if (!h.listed) {
            std::snprintf(text, sizeof text, "Listing: %d", h.found);
            ImGui::ProgressBar(-1.0f * static_cast<float>(ImGui::GetTime()), ImVec2(fs * 16, 0), text);  // moving: the total is not known yet
        } else {
            const int total = h.kept + h.queued;
            if (h.queued > 0) std::snprintf(text, sizeof text, "%d / %d", h.kept, total);
            else std::snprintf(text, sizeof text, "%d games", h.kept);
            ImGui::ProgressBar(total > 0 ? static_cast<float>(h.kept) / static_cast<float>(total) : 1.0f, ImVec2(fs * 16, 0), text);
        }
    }

    drawFind(svc, pages, ed, snap);
}

void save(lr::plugin::Host& host, league::Service& svc, league::Pages& pages, Editor& ed) {
    league::Settings& d = ed.draft;
    d.riotId = trim(d.riotId);
    d.apiKey = trim(d.apiKey);
    d.seasonStart = trim(d.seasonStart);
    writeSettings(host, d);
    ed.base = d;
    svc.configure(d);
    pages.setTeamLine(d.teamLine);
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

COMPANION_PLUGIN("league", "League of Legends", "1.4", "Live game, ranks, mastery and your whole match history from Riot's API on the MCDU") {
    moveOldFiles(host.dataFolder());
    auto svc = std::make_shared<league::Service>(host.dataFolder());
    auto pages = std::make_shared<league::Pages>(*svc);
    auto editor = std::make_shared<Editor>();
    svc->setOnChange([pages] { pages->refresh(); });
    svc->setOnGameFound([pages] { pages->askForScreen(); });
    host.addMcduPages("League", pages);
    host.addSettingsPage("League of Legends", {[&host, svc, pages, editor] { drawSettings(host, *svc, *pages, *editor); },
                                               [editor] { return changes(editor->draft, editor->base); }, [editor] { return dateOk(editor->draft); },
                                               [&host, svc, pages, editor] { save(host, *svc, *pages, *editor); }, [editor] { editor->draft = editor->base; }});
    host.onStart([&host, svc, pages] {
        const league::Settings s = readSettings(host);
        pages->setTeamLine(s.teamLine);
        svc->start(s);
    });
    host.onShutdown([svc] { svc->stop(); });
    return true;
}
