// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The user's own games, kept in the plugin's folder: one line of numbers per game. The whole account is listed once and read slowly
// (newest first) within a share of Riot's request limit, so the stats of any period (30 days, the season, everything) come from disk.
// Used by the plugin's worker thread only: no lock.
#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace league {

constexpr int kPositions = 5;  // TOP JUNGLE MIDDLE BOTTOM UTILITY
int positionIndex(const std::string& teamPosition);  // -1: none (ARAM, Arena, ...)
bool summonersRift(int queue);                       // the queues whose stats count (normal, ranked, quickplay, clash)

struct GameRecord {
    std::string id;
    int64_t start = 0;  // unix ms
    int queue = 0, durationS = 0, champion = 0, position = -1;
    bool win = false, remake = false;
    bool missing = false;  // Riot no longer has the game: kept so it is not asked for again
    int kills = 0, deaths = 0, assists = 0, cs = 0, vision = 0, wards = 0, wardsKilled = 0, controlWards = 0;
    int shieldHeal = 0, damage = 0, gold = 0, teamKills = 0, teamDamage = 0;
    std::array<int16_t, kPositions> allies{}, enemies{};  // champions by position, 0: unknown; allies has the user's own
};

// The user's line of a match-v5 match; nothing when they are not in it.
std::optional<GameRecord> recordFromMatch(const std::string& id, const nlohmann::json& match, const std::string& puuid);

class History {
public:
    static constexpr size_t kMax = 20000;  // games kept (about 3 MB in memory, 2.5 MB on disk)

    void open(const std::string& folder, const std::string& puuid);  // loads what was kept for this account
    void close();
    bool isOpen() const { return !puuid_.empty(); }
    const std::string& puuid() const { return puuid_; }

    bool has(const std::string& id) const { return ids_.count(id) > 0; }
    bool add(GameRecord r);  // false: already there, or full
    const std::vector<GameRecord>& games() const { return games_; }  // newest first
    bool full() const { return games_.size() >= kMax; }

    // Listing every match id of the account, page by page (Riot gives 100 a request), before reading them.
    bool listed() const { return listed_; }
    int64_t listUntil() const { return listUntil_; }  // unix seconds: the listing counts back from here, so its pages do not move
    int listNext() const { return listNext_; }
    void beginListing(int64_t nowSeconds) { if (listUntil_ == 0) listUntil_ = nowSeconds; }
    void listed(const std::vector<std::string>& ids, bool last);  // a page: the ids not kept yet go to the queue
    void queueNewer(const std::vector<std::string>& ids);          // games newer than the kept ones (played while the program was off)

    std::deque<std::string>& queue() { return queue_; }  // still to read, newest first
    size_t queued() const { return queue_.size(); }
    void saveState();                                    // the listing and the queue
    int64_t newestStart() const { return games_.empty() ? 0 : games_.front().start; }

private:
    void append(const GameRecord& r);
    std::string base_, puuid_;
    std::vector<GameRecord> games_;
    std::set<std::string> ids_, queued_;
    std::deque<std::string> queue_;
    bool listed_ = false;
    int64_t listUntil_ = 0;
    int listNext_ = 0;
};

}  // namespace league
