// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "History.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace league {

using nlohmann::json;

namespace {

int64_t num(const json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_number() ? it->get<int64_t>() : 0;
}
std::string str(const json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}
bool flag(const json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_boolean() && it->get<bool>();
}

json toLine(const GameRecord& r) {
    json a = json::array(), e = json::array();
    for (int i = 0; i < kPositions; ++i) {
        a.push_back(r.allies[static_cast<size_t>(i)]);
        e.push_back(r.enemies[static_cast<size_t>(i)]);
    }
    const int flags = (r.win ? 1 : 0) | (r.remake ? 2 : 0) | (r.missing ? 4 : 0);
    return json::array({r.id, r.start, r.queue, r.durationS, r.champion, r.position, flags, r.kills, r.deaths, r.assists, r.cs, r.vision, r.wards,
                        r.wardsKilled, r.controlWards, r.shieldHeal, r.damage, r.gold, r.teamKills, r.teamDamage, a, e});
}

std::optional<GameRecord> fromLine(const json& j) {
    if (!j.is_array() || j.size() < 22 || !j[0].is_string()) return std::nullopt;
    for (size_t i = 1; i < 20; ++i)
        if (!j[i].is_number()) return std::nullopt;
    if (!j[20].is_array() || !j[21].is_array() || j[20].size() != kPositions || j[21].size() != kPositions) return std::nullopt;
    GameRecord r;
    r.id = j[0].get<std::string>();
    r.start = j[1].get<int64_t>();
    int* const fields[] = {&r.queue, &r.durationS, &r.champion, &r.position};
    for (size_t i = 0; i < 4; ++i) *fields[i] = j[2 + i].get<int>();
    const int flags = j[6].get<int>();
    r.win = flags & 1;
    r.remake = flags & 2;
    r.missing = flags & 4;
    int* const stats[] = {&r.kills, &r.deaths, &r.assists, &r.cs, &r.vision, &r.wards, &r.wardsKilled, &r.controlWards, &r.shieldHeal, &r.damage, &r.gold,
                          &r.teamKills, &r.teamDamage};
    for (size_t i = 0; i < 13; ++i) *stats[i] = j[7 + i].get<int>();
    for (size_t i = 0; i < kPositions; ++i) {
        r.allies[i] = static_cast<int16_t>(j[20][i].is_number() ? j[20][i].get<int>() : 0);
        r.enemies[i] = static_cast<int16_t>(j[21][i].is_number() ? j[21][i].get<int>() : 0);
    }
    return r;
}

bool newer(const GameRecord& a, const GameRecord& b) { return a.start > b.start; }

}  // namespace

int positionIndex(const std::string& p) {
    if (p == "TOP") return 0;
    if (p == "JUNGLE") return 1;
    if (p == "MIDDLE") return 2;
    if (p == "BOTTOM") return 3;
    if (p == "UTILITY") return 4;
    return -1;
}

bool summonersRift(int queue) {
    switch (queue) {
        case 400: case 420: case 430: case 440: case 480: case 490: case 700: return true;  // draft, solo/duo, blind, flex, swiftplay, quickplay, clash
        default: return false;
    }
}

std::optional<GameRecord> recordFromMatch(const std::string& id, const json& match, const std::string& puuid) {
    const json info = match.value("info", json::object());
    const json players = info.value("participants", json::array());
    const json* me = nullptr;
    for (const json& p : players)
        if (p.is_object() && str(p, "puuid") == puuid) me = &p;
    if (!me) return std::nullopt;
    GameRecord r;
    r.id = id;
    r.start = num(info, "gameStartTimestamp");
    if (r.start == 0) r.start = num(info, "gameCreation");
    r.queue = static_cast<int>(num(info, "queueId"));
    r.durationS = static_cast<int>(num(info, "gameDuration"));
    if (!info.contains("gameEndTimestamp")) r.durationS /= 1000;  // before patch 11.20 the length was in milliseconds
    r.champion = static_cast<int>(num(*me, "championId"));
    r.position = positionIndex(str(*me, "teamPosition"));
    r.win = flag(*me, "win");
    r.kills = static_cast<int>(num(*me, "kills"));
    r.deaths = static_cast<int>(num(*me, "deaths"));
    r.assists = static_cast<int>(num(*me, "assists"));
    r.cs = static_cast<int>(num(*me, "totalMinionsKilled") + num(*me, "neutralMinionsKilled"));
    r.vision = static_cast<int>(num(*me, "visionScore"));
    r.wards = static_cast<int>(num(*me, "wardsPlaced"));
    r.wardsKilled = static_cast<int>(num(*me, "wardsKilled"));
    r.controlWards = static_cast<int>(num(*me, "detectorWardsPlaced"));
    r.shieldHeal = static_cast<int>(num(*me, "totalDamageShieldedOnTeammates") + num(*me, "totalHealsOnTeammates"));
    r.damage = static_cast<int>(num(*me, "totalDamageDealtToChampions"));
    r.gold = static_cast<int>(num(*me, "goldEarned"));
    const int64_t team = num(*me, "teamId");
    for (const json& p : players) {
        if (!p.is_object()) continue;
        if (flag(p, "gameEndedInEarlySurrender")) r.remake = true;
        const bool ally = num(p, "teamId") == team;
        if (ally) {
            r.teamKills += static_cast<int>(num(p, "kills"));
            r.teamDamage += static_cast<int>(num(p, "totalDamageDealtToChampions"));
        }
        const int pos = positionIndex(str(p, "teamPosition"));
        if (pos < 0) continue;
        (ally ? r.allies : r.enemies)[static_cast<size_t>(pos)] = static_cast<int16_t>(num(p, "championId"));
    }
    return r;
}

void History::open(const std::string& folder, const std::string& puuid) {
    close();
    if (puuid.empty()) return;
    puuid_ = puuid;
    base_ = folder + "/history-" + puuid.substr(0, 16);
    if (std::ifstream in(base_ + ".jsonl"); in) {
        std::string line;
        while (std::getline(in, line) && games_.size() < kMax) {
            const json j = json::parse(line, nullptr, false);
            if (auto r = fromLine(j); r && ids_.insert(r->id).second) games_.push_back(std::move(*r));
        }
    }
    std::stable_sort(games_.begin(), games_.end(), newer);
    if (std::ifstream in(base_ + ".json"); in) {
        const json j = json::parse(in, nullptr, false);
        if (j.is_object()) {
            listed_ = j.value("listed", false);
            listUntil_ = j.value("list_until", int64_t{0});
            listNext_ = j.value("list_next", 0);
            for (const json& id : j.value("queue", json::array()))
                if (id.is_string() && !has(id.get<std::string>()) && queued_.insert(id.get<std::string>()).second) queue_.push_back(id.get<std::string>());
        }
    }
}

void History::close() {
    if (isOpen()) saveState();
    puuid_.clear();
    base_.clear();
    games_.clear();
    ids_.clear();
    queued_.clear();
    queue_.clear();
    listed_ = false;
    listUntil_ = 0;
    listNext_ = 0;
}

bool History::add(GameRecord r) {
    if (r.id.empty() || has(r.id) || full()) return false;
    queued_.erase(r.id);
    ids_.insert(r.id);
    append(r);
    games_.insert(std::upper_bound(games_.begin(), games_.end(), r, newer), std::move(r));
    return true;
}

void History::listed(const std::vector<std::string>& ids, bool last) {
    for (const std::string& id : ids)
        if (!has(id) && queued_.insert(id).second) queue_.push_back(id);
    listNext_ += static_cast<int>(ids.size());
    if (last) listed_ = true;
}

void History::queueNewer(const std::vector<std::string>& ids) {
    for (auto it = ids.rbegin(); it != ids.rend(); ++it)  // newest first at the front
        if (!has(*it) && queued_.insert(*it).second) queue_.push_front(*it);
}

void History::saveState() {
    if (base_.empty()) return;
    json q = json::array();
    for (const std::string& id : queue_) q.push_back(id);
    const std::string file = base_ + ".json", tmp = file + ".tmp";
    if (std::ofstream out(tmp); out) {
        out << json{{"listed", listed_}, {"list_until", listUntil_}, {"list_next", listNext_}, {"queue", q}}.dump();
        out.close();
        std::error_code ec;
        std::filesystem::rename(tmp, file, ec);
    }
}

void History::append(const GameRecord& r) {
    if (std::ofstream out(base_ + ".jsonl", std::ios::app); out) out << toLine(r).dump() << '\n';
}

}  // namespace league
