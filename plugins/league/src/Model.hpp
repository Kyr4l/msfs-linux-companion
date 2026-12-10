// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// What the plugin knows about the game, the players and the user, as read from Riot's API.
#include <array>
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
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
    int kills = 0, deaths = 0, assists = 0, cs = 0, vision = 0;  // vision: Riot's vision score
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
    std::string riotId, puuid;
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
    // the rest of Riot's mastery data (undocumented by Riot: read as named)
    int64_t toNext = 0;                // points to the next level
    int marks = 0, marksNeeded = 0;    // tokensEarned, markRequiredForNextLevel
    int milestone = 0;                 // championSeasonMilestone
    std::vector<std::string> grades;   // milestoneGrades
    std::string nextMilestone;         // nextSeasonMilestone.requireGradeCounts, as "2 GAMES S- OR BETTER"
};

// Stats come in modes: the newest 20 games, the last 30 days, the season, everything kept. Summoner's Rift games only.
constexpr int kModes = 4;
enum Mode { Last20, Days30, Season, All };

// Sums over games (averages are sum / games).
struct Totals {
    int games = 0, wins = 0;
    double kills = 0, deaths = 0, assists = 0, minutes = 0, cs = 0, vision = 0, wards = 0, wardsKilled = 0, controlWards = 0, shieldHeal = 0;
    double damage = 0, gold = 0, kp = 0, share = 0;  // kp, share: sums of the fractions of each game
    std::array<int, 5> roles{};                      // games in each position
    int mainRole() const;                            // -1: none
};

struct ChampTotals {
    int champion = 0;
    Totals t;
};

// Games against (or with) one champion.
struct Versus {
    int champion = 0, games = 0, wins = 0;
};

struct ChampGame {  // a kept game, as the lists show it
    std::string id;
    int64_t start = 0;
    int queue = 0, durationS = 0, champion = 0, kills = 0, deaths = 0, assists = 0, kp = 0;  // kp: %
    bool win = false, remake = false;
    uint8_t modes = 0;  // bit m: the game counts in mode m (Summoner's Rift, not a remake)
};

struct ChampDetail {
    int champion = 0;
    bool masteryLoaded = false;
    TopMastery mastery;
    int role = -1;  // the position played most on it (all games kept)
    std::array<Totals, kModes> stats;
    std::array<std::vector<Versus>, kModes> vs, with;  // lane opponent / lane partner, most games first, at most 20
};

// In a live game: the user's record on their champion against each enemy and with each ally.
struct LiveMatchups {
    int champion = 0;
    std::vector<std::pair<int, std::array<Versus, kModes>>> vs, with;  // in the game's order
};

struct HistoryInfo {
    bool open = false, listed = false;
    int kept = 0, queued = 0;  // games kept / match ids still to read
    int found = 0;             // match ids listed so far
    bool full = false;
    int64_t oldest = 0;        // unix ms of the oldest game kept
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

// Someone the user played on the same team with, in their kProfileGames newest games.
struct Mate {
    std::string puuid, riotId;
    int games = 0, wins = 0;
};
constexpr size_t kMatesMax = 5;

struct Profile {
    bool loaded = false;
    std::string riotId;
    int level = -1;
    Rank solo, flex;
    std::vector<MatchView> games;  // newest first, at most kProfileGames (scoreboards for the first kHistory)
    std::vector<TopMastery> top;   // best first, at most 10
    std::vector<Mate> mates;       // most games together first, at least 2 games, at most kMatesMax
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

// A profile the user opened.
struct Recent {
    std::string riotId, puuid;
    int64_t when = 0;  // unix ms
};

struct Notice {
    std::string kind, text;  // kind: MAINTENANCE, INCIDENT
    int64_t when = 0;         // unix seconds
};

struct ServerStatus {
    bool loaded = false;
    int64_t checked = 0;  // unix seconds
    std::vector<Notice> notices;
};

enum class Status { NoKey, NoRiotId, Starting, KeyRefused, RiotIdNotFound, Offline, NoCurl, NotInGame, InGame, Paused };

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
    std::vector<Recent> recent;  // profiles opened, newest first
    std::map<std::string, Rank> ranks;  // solo/duo rank by puuid, for the PLAYERS lists (Service::wantRanks)
    int64_t seasonStart = 0;                                 // unix ms
    std::array<std::vector<ChampTotals>, kModes> champs;     // most games first
    std::array<int, kModes> modeGames{};
    std::array<bool, kModes> modeComplete{};                 // every game of the period is kept (SEASON, ALL may still be reading)
    std::shared_ptr<const std::vector<ChampGame>> kept;      // every game kept (not the missing ones), newest first
    // Champion -> games in each position (TOP JUNGLE MID ADC SUPPORT), all ten players of every kept Summoner's Rift game: which
    // role a champion is played in, for the live game's role guess.
    std::shared_ptr<const std::map<int, std::array<int, 5>>> champRoles;
    HistoryInfo history;
    std::optional<ChampDetail> champ;                        // asked for with Service::wantChampion
    std::optional<LiveMatchups> live;
    std::optional<MatchView> board;                          // a scoreboard asked for with Service::wantBoard
    std::string boardId;
    ServerStatus server;
    std::vector<int> freeChampions;
    bool freeLoaded = false;
};

}  // namespace league
