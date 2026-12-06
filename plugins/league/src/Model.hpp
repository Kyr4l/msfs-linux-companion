// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// What the plugin knows about the game, the players and the user, as read from Riot's API.
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace league {

struct Rank {
    std::string tier;      // IRON ... CHALLENGER, empty: unranked
    std::string division;  // I ... IV (none from MASTER up)
    int lp = 0, wins = 0, losses = 0;
    bool hot = false, veteran = false, fresh = false, inactive = false;
    bool ranked() const { return !tier.empty(); }
};

// The rank the plugin saw for a player before (Riot's API has no rank of past seasons).
struct Seen {
    std::string tier, division;
    int lp = 0;
    int64_t when = 0;  // unix seconds
};

struct Mastery {
    bool known = false;  // asked for
    int level = 0;
    int64_t points = 0;  // 0 with known: never played this champion
    int64_t lastPlay = 0;  // unix ms
};

// One player's line of a finished match.
struct GameStat {
    std::string matchId;
    int queue = 0, champion = 0, team = 0;
    bool win = false, remake = false;
    int kills = 0, deaths = 0, assists = 0, cs = 0;
    int durationS = 0;
    int64_t endMs = 0;
    std::string position;              // TOP JUNGLE MIDDLE BOTTOM UTILITY
    std::vector<std::string> mates;    // the puuids of the player's team
};

struct Player {
    std::string puuid, riotId;  // riotId: "Name#TAG"
    int team = 0, champion = 0, spell1 = 0, spell2 = 0, keystone = 0;
    bool bot = false;
    // filled in after
    bool rankLoaded = false, historyLoaded = false;
    Rank solo, flex;
    int level = -1;
    int64_t score = -1;  // total mastery score
    Mastery mastery;
    std::optional<Seen> seen;
    std::vector<GameStat> recent;  // newest first, at most kHistory
};

constexpr int kHistory = 10;

struct Game {
    int64_t id = 0;
    int queue = 0, map = 0;
    int64_t startMs = 0;   // 0 while loading
    int64_t lengthS = 0;   // as the API said when it was read
    std::chrono::steady_clock::time_point readAt{};
    int myTeam = 0;
    std::vector<Player> players;
    std::vector<std::pair<int, int>> bans;  // champion, team
};

// A line of a finished match's scoreboard.
struct MatchLine {
    std::string riotId;
    int champion = 0, team = 0, kills = 0, deaths = 0, assists = 0, cs = 0;
    std::string position;
    bool me = false;
};

// One of the user's games: their line, and the whole scoreboard for the kHistory newest.
struct MatchView {
    GameStat mine;
    std::vector<MatchLine> lines;
};

struct TopMastery {
    int champion = 0, level = 0;
    int64_t points = 0, lastPlay = 0;  // lastPlay: unix ms
};

// Solo/duo LP, from the plugin's own log of the user's rank (Riot gives no LP per game).
struct LpInfo {
    bool todayKnown = false;
    int today = 0, todayWins = 0, todayLosses = 0;
    std::vector<int> last;  // LP of each of the last games, newest first, at most 5
    int avgWin = 0, avgLoss = 0;  // 0: not known yet
    std::string streak;  // "W2", "L1", "" unknown
};

constexpr int kProfileGames = 20;

struct Profile {
    bool loaded = false;
    std::string riotId;
    int level = -1;
    Rank solo, flex;
    std::vector<MatchView> games;  // newest first, at most kProfileGames (scoreboards for the first kHistory)
    std::vector<TopMastery> top;   // best first, at most 10
    int64_t score = -1;
    LpInfo lp;
};

// A player on the watch list.
struct Watched {
    std::string riotId;
    bool checked = false, found = true, inGame = false;
    Rank solo;
    int champion = 0;
    int64_t startMs = 0, lengthS = 0;
    std::chrono::steady_clock::time_point readAt{};
};
constexpr size_t kWatchMax = 5, kRecentMax = 5;

struct Notice {
    std::string kind, text;  // kind: MAINTENANCE, INCIDENT
    int64_t when = 0;         // unix seconds
};

struct ServerStatus {
    bool loaded = false;
    int64_t checked = 0;  // unix seconds
    std::vector<Notice> notices;
};

enum class Status { NoKey, NoRiotId, Starting, KeyRefused, RiotIdNotFound, Offline, NoCurl, NotInGame, InGame };

struct Snapshot {
    Status status = Status::Starting;
    std::string region;           // EUW
    bool waitingLimit = false;    // Riot's request limit: waiting
    std::optional<Game> game;
    Profile me;
    std::optional<Player> lookup;
    bool lookupBusy = false;
    std::string lookupError;
    int historyDone = 0, historyTotal = 0;
    uint64_t gameFound = 0, gameOver = 0, lookupDone = 0;  // count up when that happens
    std::vector<Watched> watch;
    std::vector<std::string> recent;  // look-ups, newest first
    ServerStatus server;
    std::vector<int> freeChampions;
    bool freeLoaded = false;
};

}  // namespace league
