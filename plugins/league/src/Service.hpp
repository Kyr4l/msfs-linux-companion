// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The plugin's one thread: looks for the user's game, then fills in the players (ranks and mastery first, recent games after), keeps
// the user's profile (games, mastery, LP), the watch list, the server status and the free champions, and answers look-ups. Everything
// it asks Riot goes through Riot's request limits.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "Model.hpp"
#include "Riot.hpp"

namespace league {

struct Settings {
    std::string riotId, region = "EUW", apiKey;
    int poll = 30;  // seconds between two looks for a game
    bool operator==(const Settings&) const = default;
};

enum class AddWatch { Added, Full, Already, Bad };

class Service {
public:
    explicit Service(std::string folder) : folder_(std::move(folder)) {}
    ~Service() { stop(); }

    void start(const Settings& s);
    void stop();
    void configure(const Settings& s);  // after Save
    void refresh();                     // the profile again now
    void lookup(const std::string& riotId);
    AddWatch addWatch(const std::string& riotId);
    std::string removeWatch(size_t index);  // the Riot ID taken off, "" when there is none
    void refreshWatch();
    void wantServerStatus(bool now);  // now: even when it was read a moment ago
    void wantFreeChampions();
    void setOnChange(std::function<void()> fn) { onChange_ = std::move(fn); }      // something new to show (worker thread)
    void setOnGameFound(std::function<void()> fn) { onGameFound_ = std::move(fn); }

    Snapshot snapshot() const;
    const Names& names() const { return names_; }

private:
    using Clock = std::chrono::steady_clock;
    void run();
    void publish();  // state_ changed: tell the pages
    void waitUntil(Clock::time_point t);
    void setStatus(Status s);
    Result findMe(const Settings& cfg);
    Result checkGame();
    Result loadProfile();
    Result loadRank(Player& p);
    Result loadHistory(Player& p, int queue);
    Result doLookup(const std::string& riotId);
    Result loadServerStatus();
    Result loadFreeChampions();
    Result checkWatched(const std::string& riotId);
    bool workOnGame();  // one player's next step; false when every player is done
    Result account(const std::string& riotId, std::string& puuid, std::string& name);
    Result rank(const std::string& puuid, Rank& solo, Rank& flex);
    struct Match;
    Result fetchMatch(const std::string& id, const Match*& out);
    Result matchStats(const std::string& id, const std::string& puuid, GameStat& out);
    void noteSeen(Player& p);
    void loadSeen();
    void saveSeen(bool force);
    void loadLists();
    void saveLists();  // m_ held
    void loadLp();
    void noteLp(const Rank& solo);
    LpInfo lpInfo(const Profile& me) const;

    std::string folder_;
    Riot riot_;
    Names names_;
    std::thread thread_;
    std::function<void()> onChange_, onGameFound_;

    mutable std::mutex m_;
    std::condition_variable cv_;
    bool running_ = false, wake_ = false;
    Settings cfg_;
    bool cfgChanged_ = true, refreshWanted_ = false;
    bool statusWanted_ = false, statusNow_ = false, freeWanted_ = false, watchWanted_ = false;
    std::string lookupWanted_;
    Snapshot state_;

    // the worker's own
    std::string myPuuid_;
    Clock::time_point nextGameCheck_{}, profileDue_{};
    struct MatchPlayer {
        std::string puuid, riotId, position;
        int champion = 0, team = 0, kills = 0, deaths = 0, assists = 0, cs = 0;
        bool win = false;
    };
    struct Match {
        int queue = 0, durationS = 0;
        int64_t endMs = 0;
        bool remake = false;
        std::vector<MatchPlayer> players;
    };
    std::map<std::string, Match> matches_;  // what was read of each match, the kMatchCache newest
    std::deque<std::string> matchFifo_;
    struct SeenEntry {
        Seen last;
        std::optional<Seen> before;
    };
    std::map<std::string, SeenEntry> seen_;
    bool seenDirty_ = false;
    Clock::time_point seenSaved_{};
    Clock::time_point statusRead_{}, freeRead_{}, watchDue_{};
    size_t watchNext_ = 0;
    std::map<std::string, std::string> watchPuuid_;  // upper-case Riot ID -> puuid
    struct LpEntry {
        int64_t when = 0;  // unix seconds
        int lp = 0, wins = 0, losses = 0;  // lp: counted from IRON 4 0LP
    };
    std::deque<LpEntry> lp_;
    std::string lpPuuid_;
};

}  // namespace league
