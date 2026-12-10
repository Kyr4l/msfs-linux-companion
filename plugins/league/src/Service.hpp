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

#include "History.hpp"
#include "Model.hpp"
#include "Riot.hpp"

namespace league {

// What ALLIES / ENEMIES show between the champion and the rank of each player.
enum class TeamLine { Form, ChampionGames, SecondTag, Kda };

struct Settings {
    std::string riotId, region = "EUW", apiKey;
    int poll = 30;  // seconds between two looks for a game
    std::string seasonStart;  // YYYY-MM-DD; empty: the newest ranked season Riot announced (defaultSeasonStart)
    TeamLine teamLine = TeamLine::SecondTag;  // the pages' alone: the service ignores it
    bool operator==(const Settings&) const = default;
    bool sameForRiot(const Settings& o) const {
        return riotId == o.riotId && region == o.region && apiKey == o.apiKey && poll == o.poll && seasonStart == o.seasonStart;
    }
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
    bool removeWatch(const std::string& riotId);
    void wantRanks(const std::vector<std::string>& puuids);  // solo/duo ranks for a list on the screen (at most 10, kept a while)
    void wantChampion(int champion);       // Snapshot::champ for this champion (0: none)
    void wantBoard(const std::string& matchId);  // Snapshot::board: the scoreboard of one of the user's games
    void refreshWatch();
    void wantServerStatus(bool now);  // now: even when it was read a moment ago
    void wantFreeChampions();
    // The LEAGUE pages are on an MCDU screen. Riot is only asked on its own (live game, profile, watch list, history) while they are;
    // what the user asks for (a look-up, a page's data) is read anyway.
    void setShown(bool on);
    void setOnChange(std::function<void()> fn) { onChange_ = std::move(fn); }      // something new to show (worker thread)
    void setOnGameFound(std::function<void()> fn) { onGameFound_ = std::move(fn); }

    Snapshot snapshot() const;
    const Names& names() const { return names_; }

    static std::string defaultSeasonStart(int64_t nowSeconds);  // the start of the newest ranked season Riot announced, YYYY-MM-DD
    static int64_t parseDate(const std::string& date);          // YYYY-MM-DD to unix ms (00:00 UTC); 0 when not a date

private:
    using Clock = std::chrono::steady_clock;
    void run();
    void publish();  // state_ changed: tell the pages
    void waitUntil(Clock::time_point t);
    void setStatus(Status s);
    void pause();  // not on screen: says so (unless something is wrong) and waits to be woken
    Result findMe(const Settings& cfg);
    Result checkGame();
    Result loadProfile();
    Result loadRank(Player& p);
    Result loadHistory(Player& p, int queue);
    Result doLookup(const std::string& riotId);
    Result loadServerStatus();
    Result loadFreeChampions();
    Result checkWatched(const std::string& riotId);
    Result loadRanks(const std::vector<std::string>& puuids);
    bool historyWork() const;  // the match history has something to list or read
    Result historyStep();      // one request of it
    void computeStats();       // the modes, the champion asked for and the live matchups, from the history
    Result loadChampion(int champion);
    Result loadBoard(const std::string& id);
    void noteRank(const std::string& puuid, const Rank& solo);  // m_ held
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
    bool running_ = false, wake_ = false, shown_ = false;
    Settings cfg_;
    bool cfgChanged_ = true, refreshWanted_ = false;
    bool statusWanted_ = false, statusNow_ = false, freeWanted_ = false, watchWanted_ = false;
    std::string lookupWanted_;
    std::vector<std::string> ranksWanted_, ranksLoading_;
    int champWanted_ = 0;
    std::string boardWanted_;
    std::deque<std::pair<std::string, Clock::time_point>> rankFifo_;  // when each rank in state_.ranks was read, oldest first
    Snapshot state_;

    // the worker's own
    std::string myPuuid_;
    Clock::time_point nextGameCheck_{}, profileDue_{};
    struct MatchPlayer {
        std::string puuid, riotId, position;
        int champion = 0, team = 0, kills = 0, deaths = 0, assists = 0, cs = 0, vision = 0;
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
    // the match history
    History history_;
    bool wasShown_ = false;
    bool newerChecked_ = false;  // games played while the program was off: listed
    int newerNext_ = 0;
    int64_t frontier_ = 0;       // unix ms of the last game read from the listing: everything newer is kept
    int sinceSave_ = 0;
    bool statsDirty_ = true;
    Clock::time_point statsAt_{};
    int champShown_ = 0;         // the champion of state_.champ, recomputed with the stats
    bool hadGame_ = false;
    Clock::time_point historyDue_{};
};

}  // namespace league
