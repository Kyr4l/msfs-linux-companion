// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "Service.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>

#include "util/Log.hpp"

namespace league {

namespace {
constexpr size_t kMatchCache = 400;  // matches kept in memory (a few hundred bytes each)
constexpr size_t kSeenMax = 2000;    // players remembered on disk
constexpr size_t kLpMax = 300;       // entries of the LP log
constexpr size_t kRankCache = 100;   // ranks kept for the PLAYERS lists
constexpr size_t kRanksAsked = 10;   // ranks one list may ask for
constexpr int64_t kSeenGap = 6 * 3600;  // an older record than this is "seen before"
constexpr size_t kHistoryShare = 60;  // requests in Riot's 2-minute window the match history may use (of 100)
constexpr size_t kChampsShown = 30;    // champions kept per mode
constexpr size_t kVersusShown = 20;    // lane opponents / partners kept per mode
constexpr std::chrono::seconds kStatsEvery{3};
constexpr std::chrono::seconds kProfileEvery{600}, kRetry{30}, kAfterGame{90}, kWatchEvery{300}, kStatusFresh{120}, kFreeFresh{6 * 3600}, kRankFresh{600};
const char* const kTiers[] = {"IRON", "BRONZE", "SILVER", "GOLD", "PLATINUM", "EMERALD", "DIAMOND", "MASTER", "GRANDMASTER", "CHALLENGER"};
using json = nlohmann::json;

std::string str(const json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

int64_t num(const json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_number() ? it->get<int64_t>() : 0;
}

bool flag(const json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_boolean() && it->get<bool>();
}

Rank parseEntry(const json& e) {
    Rank r;
    r.tier = str(e, "tier");
    r.division = str(e, "rank");
    r.lp = static_cast<int>(num(e, "leaguePoints"));
    r.wins = static_cast<int>(num(e, "wins"));
    r.losses = static_cast<int>(num(e, "losses"));
    r.hot = flag(e, "hotStreak");
    r.veteran = flag(e, "veteran");
    r.fresh = flag(e, "freshBlood");
    r.inactive = flag(e, "inactive");
    return r;
}

std::string upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// LP counted from IRON 4 0LP, so a promotion is no jump; -1: unranked
int absoluteLp(const Rank& r) {
    int tier = -1;
    for (int i = 0; i < 10; ++i)
        if (r.tier == kTiers[i]) tier = i;
    if (tier < 0) return -1;
    if (tier >= 7) return 2800 + r.lp;
    const int div = r.division == "I" ? 1 : r.division == "II" ? 2 : r.division == "III" ? 3 : 4;
    return tier * 400 + (4 - div) * 100 + r.lp;
}

// "2026-12-06T03:00:00.000+00:00" (Riot's times are UTC) -> unix seconds
int64_t isoTime(const std::string& s) {
    std::tm tm{};
    if (std::sscanf(s.c_str(), "%d-%d-%dT%d:%d:%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec) < 5) return 0;
    tm.tm_year -= 1900;
    tm.tm_mon -= 1;
    return static_cast<int64_t>(timegm(&tm));
}

// The English text of a list of {locale, content}
std::string english(const json& list) {
    std::string any;
    if (!list.is_array()) return any;
    for (const json& t : list) {
        if (!t.is_object()) continue;
        const std::string text = str(t, "content");
        if (str(t, "locale") == "en_US") return text;
        if (any.empty()) any = text;
    }
    return any;
}

// The worse of two results: the one to act on.
Result worst(Result a, Result b) {
    const auto weight = [](Result r) {
        switch (r) {
            case Result::Stopped: return 5;
            case Result::Refused: return 4;
            case Result::NoCurl: return 3;
            case Result::Offline: return 2;
            case Result::Error: return 1;
            default: return 0;
        }
    };
    return weight(a) >= weight(b) ? a : b;
}
// One champion of Riot's mastery data. The fields after the points are not documented by Riot: read as named.
TopMastery parseMastery(const json& m) {
    TopMastery t;
    t.champion = static_cast<int>(num(m, "championId"));
    t.level = static_cast<int>(num(m, "championLevel"));
    t.points = num(m, "championPoints");
    t.lastPlay = num(m, "lastPlayTime");
    t.toNext = num(m, "championPointsUntilNextLevel");
    t.marks = static_cast<int>(num(m, "tokensEarned"));
    t.marksNeeded = static_cast<int>(num(m, "markRequiredForNextLevel"));
    t.milestone = static_cast<int>(num(m, "championSeasonMilestone"));
    for (const json& g : m.value("milestoneGrades", json::array()))
        if (g.is_string() && t.grades.size() < 6) t.grades.push_back(g.get<std::string>());
    const json next = m.value("nextSeasonMilestone", json::object());
    const json need = next.is_object() ? next.value("requireGradeCounts", json::object()) : json::object();
    if (need.is_object() && !need.empty()) {  // {"A-": 1}: one game graded A- or better
        const auto it = need.begin();
        const int64_t n = it.value().is_number() ? it.value().get<int64_t>() : 0;
        if (n > 0) t.nextMilestone = std::to_string(n) + (n == 1 ? " GAME " : " GAMES ") + it.key() + " OR BETTER";
    }
    return t;
}

void addGame(Totals& t, const GameRecord& g) {
    ++t.games;
    t.wins += g.win;
    t.kills += g.kills;
    t.deaths += g.deaths;
    t.assists += g.assists;
    t.minutes += g.durationS / 60.0;
    t.cs += g.cs;
    t.vision += g.vision;
    t.wards += g.wards;
    t.wardsKilled += g.wardsKilled;
    t.controlWards += g.controlWards;
    t.shieldHeal += g.shieldHeal;
    t.damage += g.damage;
    t.gold += g.gold;
    if (g.teamKills > 0) t.kp += std::min(1.0, static_cast<double>(g.kills + g.assists) / g.teamKills);
    if (g.teamDamage > 0) t.share += static_cast<double>(g.damage) / g.teamDamage;
    if (g.position >= 0 && g.position < kPositions) ++t.roles[static_cast<size_t>(g.position)];
}

// The lane partner of a position: the ADC for a support, the support for an ADC, the jungler for top and mid, mid for the jungler.
int partner(int position) {
    switch (position) {
        case 0: return 1;
        case 1: return 2;
        case 2: return 1;
        case 3: return 4;
        case 4: return 3;
        default: return -1;
    }
}

std::vector<Versus> sortedVersus(const std::map<int, Versus>& by, size_t max) {
    std::vector<Versus> out;
    for (const auto& [id, v] : by) out.push_back(v);
    std::sort(out.begin(), out.end(), [](const Versus& a, const Versus& b) { return a.games != b.games ? a.games > b.games : a.wins > b.wins; });
    if (out.size() > max) out.resize(max);
    return out;
}

}  // namespace

void Service::start(const Settings& s) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (running_) return;
        cfg_ = s;
        cfgChanged_ = true;
        running_ = true;
    }
    riot_.restart();
    thread_ = std::thread([this] { run(); });
}

void Service::stop() {
    {
        std::lock_guard<std::mutex> lock(m_);
        running_ = false;
        wake_ = true;
    }
    riot_.stop();
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void Service::configure(const Settings& s) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (cfg_.sameForRiot(s)) return;  // a display setting alone: nothing read again
        cfg_ = s;
        cfgChanged_ = true;
        wake_ = true;
    }
    cv_.notify_all();
}

void Service::setShown(bool on) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (shown_ == on) return;
        shown_ = on;
        wake_ = true;
    }
    cv_.notify_all();
}

void Service::refresh() {
    {
        std::lock_guard<std::mutex> lock(m_);
        refreshWanted_ = true;
        wake_ = true;
    }
    cv_.notify_all();
}

void Service::lookup(const std::string& riotId) {
    {
        std::lock_guard<std::mutex> lock(m_);
        lookupWanted_ = riotId;
        state_.lookupBusy = true;
        state_.lookupError.clear();
        wake_ = true;
    }
    cv_.notify_all();
}

AddWatch Service::addWatch(const std::string& riotId) {
    const size_t hash = riotId.find('#');
    if (hash == std::string::npos || hash == 0 || hash + 1 >= riotId.size()) return AddWatch::Bad;
    {
        std::lock_guard<std::mutex> lock(m_);
        for (const Watched& w : state_.watch)
            if (upper(w.riotId) == upper(riotId)) return AddWatch::Already;
        if (state_.watch.size() >= kWatchMax) return AddWatch::Full;
        Watched w;
        w.riotId = riotId;
        state_.watch.push_back(w);
        saveLists();
        watchWanted_ = true;
        wake_ = true;
    }
    cv_.notify_all();
    return AddWatch::Added;
}

std::string Service::removeWatch(size_t index) {
    std::lock_guard<std::mutex> lock(m_);
    if (index >= state_.watch.size()) return "";
    const std::string gone = state_.watch[index].riotId;
    state_.watch.erase(state_.watch.begin() + static_cast<std::ptrdiff_t>(index));
    saveLists();
    return gone;
}

bool Service::removeWatch(const std::string& riotId) {
    std::lock_guard<std::mutex> lock(m_);
    const size_t before = state_.watch.size();
    std::erase_if(state_.watch, [&](const Watched& w) { return upper(w.riotId) == upper(riotId); });
    if (state_.watch.size() == before) return false;
    saveLists();
    return true;
}

void Service::wantRanks(const std::vector<std::string>& puuids) {
    {
        std::lock_guard<std::mutex> lock(m_);
        const auto now = Clock::now();
        std::vector<std::string> missing;
        for (const std::string& id : puuids) {
            if (id.empty() || missing.size() >= kRanksAsked) continue;
            if (std::find(ranksLoading_.begin(), ranksLoading_.end(), id) != ranksLoading_.end()) continue;
            const auto it = std::find_if(rankFifo_.begin(), rankFifo_.end(), [&](const auto& e) { return e.first == id; });
            if (it == rankFifo_.end() || now - it->second > kRankFresh) missing.push_back(id);
        }
        if (missing.empty() || missing == ranksWanted_) return;
        ranksWanted_ = std::move(missing);
        wake_ = true;
    }
    cv_.notify_all();
}

int Totals::mainRole() const {
    int best = -1;
    for (int i = 0; i < kPositions; ++i)
        if (roles[static_cast<size_t>(i)] > 0 && (best < 0 || roles[static_cast<size_t>(i)] > roles[static_cast<size_t>(best)])) best = i;
    return best;
}

void Service::wantChampion(int champion) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (champion == 0 || (state_.champ && state_.champ->champion == champion) || champWanted_ == champion) return;
        champWanted_ = champion;
        wake_ = true;
    }
    cv_.notify_all();
}

void Service::wantBoard(const std::string& matchId) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (matchId.empty() || state_.boardId == matchId || boardWanted_ == matchId) return;
        boardWanted_ = matchId;
        wake_ = true;
    }
    cv_.notify_all();
}

std::string Service::defaultSeasonStart(int64_t now) {
    // Riot's ranked seasons (patch notes); the newest that has started. Settings > Season started overrides it.
    static const char* const kStarts[] = {"2026-01-08", "2026-04-29", "2026-07-29"};
    std::string best = kStarts[0];
    for (const char* d : kStarts)
        if (parseDate(d) / 1000 <= now) best = d;
    return best;
}

int64_t Service::parseDate(const std::string& date) {
    int y = 0, m = 0, d = 0;
    char tail = 0;
    if (std::sscanf(date.c_str(), "%4d-%2d-%2d%c", &y, &m, &d, &tail) != 3 || y < 2009 || m < 1 || m > 12 || d < 1 || d > 31) return 0;
    std::tm tm{};
    tm.tm_year = y - 1900;
    tm.tm_mon = m - 1;
    tm.tm_mday = d;
    return static_cast<int64_t>(timegm(&tm)) * 1000;
}

void Service::noteRank(const std::string& puuid, const Rank& solo) {
    state_.ranks[puuid] = solo;
    std::erase_if(rankFifo_, [&](const auto& e) { return e.first == puuid; });
    rankFifo_.emplace_back(puuid, Clock::now());
    while (rankFifo_.size() > kRankCache) {
        state_.ranks.erase(rankFifo_.front().first);
        rankFifo_.pop_front();
    }
}

void Service::refreshWatch() {
    {
        std::lock_guard<std::mutex> lock(m_);
        watchWanted_ = true;
        wake_ = true;
    }
    cv_.notify_all();
}

void Service::wantServerStatus(bool now) {
    {
        std::lock_guard<std::mutex> lock(m_);
        statusWanted_ = true;
        statusNow_ = statusNow_ || now;
        wake_ = true;
    }
    cv_.notify_all();
}

void Service::wantFreeChampions() {
    {
        std::lock_guard<std::mutex> lock(m_);
        freeWanted_ = true;
        wake_ = true;
    }
    cv_.notify_all();
}

Snapshot Service::snapshot() const {
    std::lock_guard<std::mutex> lock(m_);
    Snapshot s = state_;
    s.region = cfg_.region;
    s.waitingLimit = riot_.waiting();
    return s;
}

void Service::publish() {
    if (onChange_) onChange_();
}

void Service::waitUntil(Clock::time_point t) {
    std::unique_lock<std::mutex> lock(m_);
    cv_.wait_until(lock, t, [this] { return wake_ || !running_; });
    wake_ = false;
}

void Service::pause() {
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(m_);
        const Status s = state_.status;
        if (s == Status::Starting || s == Status::Offline || s == Status::NotInGame || s == Status::InGame) {
            state_.status = Status::Paused;
            changed = true;
        }
    }
    if (changed) publish();
    waitUntil(Clock::time_point::max());
}

void Service::setStatus(Status s) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (state_.status == s) return;
        state_.status = s;
    }
    publish();
}

void Service::run() {
    loadSeen();
    loadLists();
    loadLp();
    names_.load(folder_, riot_.stopFlag());
    publish();
    Settings cfg;
    for (;;) {
        bool changed, refresh, status = false, free = false, watch, shown;
        std::string lookupId, board;
        std::vector<std::string> ranks;
        int champ = 0;
        {
            std::lock_guard<std::mutex> lock(m_);
            if (!running_) break;
            changed = std::exchange(cfgChanged_, false);
            cfg = cfg_;
            refresh = std::exchange(refreshWanted_, false);
            lookupId = std::exchange(lookupWanted_, std::string());
            ranks = std::exchange(ranksWanted_, {});
            ranksLoading_ = ranks;
            champ = std::exchange(champWanted_, 0);
            board = std::exchange(boardWanted_, std::string());
            const auto now = Clock::now();
            if (statusWanted_ && (statusNow_ || statusRead_ == Clock::time_point{} || now - statusRead_ > kStatusFresh)) status = true;
            statusWanted_ = statusNow_ = false;
            if (freeWanted_ && (freeRead_ == Clock::time_point{} || now - freeRead_ > kFreeFresh)) free = true;
            freeWanted_ = false;
            watch = std::exchange(watchWanted_, false);
            shown = shown_;
        }
        if (changed) {
            riot_.configure(cfg.apiKey, cfg.region);
            myPuuid_.clear();
            nextGameCheck_ = profileDue_ = watchDue_ = statusRead_ = freeRead_ = Clock::time_point{};
            watchNext_ = 0;
            watchPuuid_.clear();
            std::lock_guard<std::mutex> lock(m_);
            state_.game.reset();
            state_.me = Profile{};
            state_.historyDone = state_.historyTotal = 0;
            state_.server = ServerStatus{};
            state_.freeChampions.clear();
            state_.freeLoaded = false;
            state_.ranks.clear();  // ranks are per region
            rankFifo_.clear();
            history_.close();
            state_.champs = {};
            state_.modeGames = {};
            state_.modeComplete = {};
            state_.history = HistoryInfo{};
            state_.kept.reset();
            state_.champ.reset();
            state_.live.reset();
            state_.board.reset();
            state_.boardId.clear();
            const std::string season = cfg.seasonStart.empty() ? defaultSeasonStart(std::time(nullptr)) : cfg.seasonStart;
            state_.seasonStart = parseDate(season);
            champShown_ = 0;
            statsDirty_ = true;
            for (Watched& w : state_.watch) {
                const std::string id = w.riotId;
                w = Watched{};
                w.riotId = id;
            }
        }
        if (cfg.apiKey.empty()) {
            setStatus(Status::NoKey);
            waitUntil(Clock::time_point::max());
            continue;
        }
        if (cfg.riotId.find('#') == std::string::npos) {
            setStatus(Status::NoRiotId);
            waitUntil(Clock::time_point::max());
            continue;
        }
        const bool asked = !lookupId.empty() || champ != 0 || !board.empty() || !ranks.empty() || status || free;
        if (refresh) profileDue_ = Clock::time_point{};
        if (watch) {
            watchDue_ = Clock::time_point{};
            watchNext_ = 0;
        }
        if (shown != wasShown_) {  // just put on screen: whether a game is on, at once
            wasShown_ = shown;
            if (shown) nextGameCheck_ = Clock::time_point{};
        }
        if (!shown && !asked) {  // not on screen: nothing sent to Riot on its own
            pause();
            continue;
        }
        if (myPuuid_.empty()) {
            const Result r = findMe(cfg);
            if (r == Result::Stopped) break;
            if (r != Result::Ok) continue;
        }
        if (history_.puuid() != myPuuid_) {  // the user's games kept on disk
            history_.open(folder_, myPuuid_);
            newerChecked_ = history_.games().empty();  // nothing kept: the listing finds everything
            newerNext_ = 0;
            frontier_ = std::numeric_limits<int64_t>::max();
            statsDirty_ = true;
            LOG_INFO("league: %zu games kept, %zu to read%s", history_.games().size(), history_.queue().size(), history_.listed() ? "" : ", listing");
        }
        if (statsDirty_ && Clock::now() - statsAt_ >= kStatsEvery) computeStats();
        if (!lookupId.empty()) {
            if (doLookup(lookupId) == Result::Stopped) break;
            continue;
        }
        if (champ != 0) {
            if (loadChampion(champ) == Result::Stopped) break;
            continue;
        }
        if (!board.empty()) {
            if (loadBoard(board) == Result::Stopped) break;
            continue;
        }
        if (!ranks.empty()) {
            const Result r = loadRanks(ranks);
            std::lock_guard<std::mutex> lock(m_);
            ranksLoading_.clear();
            if (r == Result::Stopped) break;
            continue;
        }
        if (status) {
            if (loadServerStatus() == Result::Stopped) break;
            continue;
        }
        if (free) {
            if (loadFreeChampions() == Result::Stopped) break;
            continue;
        }
        if (!shown) {
            pause();
            continue;
        }
        if (Clock::now() >= nextGameCheck_) {
            const Result r = checkGame();
            if (r == Result::Stopped) break;
            nextGameCheck_ = Clock::now() + std::chrono::seconds(std::clamp(cfg.poll, 15, 300));
            if (r == Result::Refused) {
                setStatus(Status::KeyRefused);
                waitUntil(Clock::time_point::max());
                continue;
            }
            if (r == Result::Offline || r == Result::Error) setStatus(Status::Offline);
        }
        bool inGame, meLoaded;
        {
            std::lock_guard<std::mutex> lock(m_);
            inGame = state_.game.has_value();
            meLoaded = state_.me.loaded;
        }
        if (inGame != hadGame_) {  // the live matchups follow the game
            hadGame_ = inGame;
            statsDirty_ = true;
            statsAt_ = Clock::time_point{};
            continue;
        }
        if (inGame && workOnGame()) continue;
        if ((!inGame || !meLoaded) && Clock::now() >= profileDue_) {
            const Result r = loadProfile();
            if (r == Result::Stopped) break;
            profileDue_ = Clock::now() + (r == Result::Ok ? kProfileEvery : kRetry);
            continue;
        }
        if (Clock::now() >= watchDue_) {  // the watch list: one player a turn, so a game found meanwhile goes first
            std::string id;
            {
                std::lock_guard<std::mutex> lock(m_);
                if (watchNext_ < state_.watch.size()) id = state_.watch[watchNext_].riotId;
            }
            if (id.empty()) {
                watchNext_ = 0;
                watchDue_ = Clock::now() + kWatchEvery;
            } else {
                ++watchNext_;
                const Result r = checkWatched(id);
                if (r == Result::Stopped) break;
                if (r != Result::Ok) watchDue_ = Clock::now() + kRetry;
                continue;
            }
        }
        Clock::time_point next = std::min(nextGameCheck_, watchDue_);
        if (!inGame) next = std::min(next, profileDue_);
        if (historyWork() && Clock::now() >= historyDue_) {  // the match history, slowly, in what is left of Riot's limit
            const auto room = riot_.roomAt(kHistoryShare);
            if (room <= Clock::now()) {
                const Result r = historyStep();
                if (r == Result::Stopped) break;
                if (r != Result::Ok) historyDue_ = Clock::now() + kRetry;
                continue;
            }
            next = std::min(next, room);
        }
        if (historyWork()) next = std::min(next, historyDue_);
        if (statsDirty_) next = std::min(next, statsAt_ + kStatsEvery);
        waitUntil(next);
    }
    history_.saveState();
    saveSeen(true);
}

Result Service::findMe(const Settings& cfg) {
    std::string puuid, name;
    const Result r = account(cfg.riotId, puuid, name);
    switch (r) {
        case Result::Ok:
            myPuuid_ = puuid;
            {
                std::lock_guard<std::mutex> lock(m_);
                state_.me.riotId = name;
            }
            return r;
        case Result::Refused: setStatus(Status::KeyRefused); waitUntil(Clock::time_point::max()); return r;
        case Result::NotFound: setStatus(Status::RiotIdNotFound); waitUntil(Clock::time_point::max()); return r;
        case Result::NoCurl: setStatus(Status::NoCurl); waitUntil(Clock::time_point::max()); return r;
        case Result::Stopped: return r;
        default: setStatus(Status::Offline); waitUntil(Clock::now() + kRetry); return r;
    }
}

Result Service::account(const std::string& riotId, std::string& puuid, std::string& name) {
    const size_t hash = riotId.rfind('#');
    if (hash == std::string::npos || hash == 0 || hash + 1 >= riotId.size()) return Result::NotFound;
    json j;
    const Result r = riot_.get("/riot/account/v1/accounts/by-riot-id/" + urlEncode(riotId.substr(0, hash)) + "/" + urlEncode(riotId.substr(hash + 1)), j, true, true);
    if (r != Result::Ok) return r;
    puuid = str(j, "puuid");
    name = str(j, "gameName") + "#" + str(j, "tagLine");
    return puuid.empty() ? Result::NotFound : Result::Ok;
}

Result Service::rank(const std::string& puuid, Rank& solo, Rank& flex) {
    json j;
    const Result r = riot_.get("/lol/league/v4/entries/by-puuid/" + puuid, j);
    if (r == Result::NotFound) return Result::Ok;
    if (r != Result::Ok || !j.is_array()) return r;
    for (const json& e : j) {
        const std::string queue = str(e, "queueType");
        if (queue == "RANKED_SOLO_5x5") solo = parseEntry(e);
        else if (queue == "RANKED_FLEX_SR") flex = parseEntry(e);
    }
    return Result::Ok;
}

Result Service::checkGame() {
    json j;
    const Result r = riot_.get("/lol/spectator/v5/active-games/by-summoner/" + myPuuid_, j);
    if (r == Result::NotFound) {
        bool ended = false;
        {
            std::lock_guard<std::mutex> lock(m_);
            if (state_.game) {
                state_.game.reset();
                ++state_.gameOver;
                state_.historyDone = state_.historyTotal = 0;
                ended = true;
            }
            state_.status = Status::NotInGame;
        }
        if (ended) profileDue_ = Clock::now() + kAfterGame;  // the match shows in the history a moment after it ends
        publish();
        return Result::Ok;
    }
    if (r != Result::Ok) return r;
    const int64_t id = num(j, "gameId");
    {
        std::lock_guard<std::mutex> lock(m_);
        state_.status = Status::InGame;
        if (state_.game && state_.game->id == id) {
            state_.game->startMs = num(j, "gameStartTime");
            state_.game->lengthS = num(j, "gameLength");
            state_.game->readAt = Clock::now();
            return Result::Ok;
        }
    }
    Game g;
    g.id = id;
    g.queue = static_cast<int>(num(j, "gameQueueConfigId"));
    g.map = static_cast<int>(num(j, "mapId"));
    g.startMs = num(j, "gameStartTime");
    g.lengthS = num(j, "gameLength");
    g.readAt = Clock::now();
    int toLoad = 0;
    for (const json& p : j.value("participants", json::array())) {
        Player pl;
        pl.puuid = str(p, "puuid");
        pl.riotId = str(p, "riotId");
        pl.team = static_cast<int>(num(p, "teamId"));
        pl.champion = static_cast<int>(num(p, "championId"));
        pl.spell1 = static_cast<int>(num(p, "spell1Id"));
        pl.spell2 = static_cast<int>(num(p, "spell2Id"));
        pl.bot = flag(p, "bot");
        if (auto perks = p.find("perks"); perks != p.end() && perks->is_object()) {
            const json ids = perks->value("perkIds", json::array());
            if (ids.is_array() && !ids.empty() && ids[0].is_number()) pl.keystone = ids[0].get<int>();
        }
        if (pl.puuid == myPuuid_) g.myTeam = pl.team;
        if (!pl.bot && !pl.puuid.empty()) ++toLoad;
        g.players.push_back(std::move(pl));
        if (g.players.size() >= 16) break;  // Arena has the most: 16
    }
    if (g.myTeam == 0 && !g.players.empty()) g.myTeam = g.players.front().team;
    for (const json& b : j.value("bannedChampions", json::array()))
        if (num(b, "championId") > 0) g.bans.emplace_back(static_cast<int>(num(b, "championId")), static_cast<int>(num(b, "teamId")));
    LOG_INFO("league: game found (queue %d, %zu players)", g.queue, g.players.size());
    {
        std::lock_guard<std::mutex> lock(m_);
        state_.game = std::move(g);
        ++state_.gameFound;
        state_.historyDone = 0;
        state_.historyTotal = toLoad;
    }
    publish();
    if (onGameFound_) onGameFound_();
    return Result::Ok;
}

bool Service::workOnGame() {
    Game g;
    {
        std::lock_guard<std::mutex> lock(m_);
        if (!state_.game) return false;
        g = *state_.game;
    }
    const auto commit = [&](const Player& p, bool history) {
        {
            std::lock_guard<std::mutex> lock(m_);
            if (!state_.game || state_.game->id != g.id) return;
            for (Player& q : state_.game->players)
                if (q.puuid == p.puuid) q = p;
            if (history) ++state_.historyDone;
        }
        publish();
    };
    const auto handle = [&](Result r) {
        if (r == Result::Refused) setStatus(Status::KeyRefused);
        else if (r == Result::Offline) setStatus(Status::Offline);
        else if (r == Result::Ok) setStatus(Status::InGame);
    };
    for (const Player& p : g.players) {  // ranks and mastery of everyone first
        if (p.bot || p.puuid.empty() || p.rankLoaded) continue;
        Player copy = p;
        const Result r = loadRank(copy);
        if (r == Result::Stopped) return false;
        handle(r);
        copy.rankLoaded = true;
        commit(copy, false);
        return true;
    }
    for (const Player& p : g.players) {
        if (p.bot || p.puuid.empty() || p.historyLoaded) continue;
        Player copy = p;
        const Result r = loadHistory(copy, g.queue);
        if (r == Result::Stopped) return false;
        handle(r);
        copy.historyLoaded = true;
        commit(copy, true);
        return true;
    }
    return false;
}

Result Service::loadRank(Player& p) {
    Result out = Result::Ok;
    json j;
    Result r = riot_.get("/lol/summoner/v4/summoners/by-puuid/" + p.puuid, j);
    if (r == Result::Ok) p.level = static_cast<int>(num(j, "summonerLevel"));
    out = worst(out, r == Result::NotFound ? Result::Ok : r);
    if (out == Result::Stopped || out == Result::Refused) return out;
    out = worst(out, rank(p.puuid, p.solo, p.flex));
    if (out == Result::Stopped || out == Result::Refused) return out;
    if (p.champion > 0) {
        r = riot_.get("/lol/champion-mastery/v4/champion-masteries/by-puuid/" + p.puuid + "/by-champion/" + std::to_string(p.champion), j);
        if (r == Result::Ok) {
            p.mastery.known = true;
            p.mastery.level = static_cast<int>(num(j, "championLevel"));
            p.mastery.points = num(j, "championPoints");
            p.mastery.lastPlay = num(j, "lastPlayTime");
        } else if (r == Result::NotFound) {
            p.mastery = Mastery{true, 0, 0, 0};
        }
        out = worst(out, r == Result::NotFound ? Result::Ok : r);
        if (out == Result::Stopped || out == Result::Refused) return out;
    }
    r = riot_.get("/lol/champion-mastery/v4/scores/by-puuid/" + p.puuid, j);
    if (r == Result::Ok && j.is_number()) p.score = j.get<int64_t>();
    out = worst(out, r == Result::NotFound ? Result::Ok : r);
    if (out == Result::Ok) noteSeen(p);
    return out;
}

Result Service::loadHistory(Player& p, int queue) {
    json ids;
    std::string path = "/lol/match/v5/matches/by-puuid/" + p.puuid + "/ids?start=0&count=" + std::to_string(kHistory);
    if (queue == 420 || queue == 440) path += "&queue=" + std::to_string(queue);  // ranked: the same queue's games
    const Result r = riot_.get(path, ids, true);
    if (r != Result::Ok || !ids.is_array()) return r == Result::NotFound ? Result::Ok : r;
    p.recent.clear();
    for (const json& id : ids) {
        if (!id.is_string() || static_cast<int>(p.recent.size()) >= kHistory) continue;
        GameStat s;
        const Result m = matchStats(id.get<std::string>(), p.puuid, s);
        if (m == Result::Stopped || m == Result::Refused) return m;
        if (m == Result::Ok) p.recent.push_back(std::move(s));
    }
    return Result::Ok;
}

Result Service::fetchMatch(const std::string& id, const Match*& out) {
    auto it = matches_.find(id);
    if (it == matches_.end()) {
        json j;
        const Result r = riot_.get("/lol/match/v5/matches/" + urlEncode(id), j, true);
        if (r != Result::Ok) return r;
        if (history_.isOpen() && !history_.has(id))  // one of the user's games: kept
            if (auto rec = recordFromMatch(id, j, myPuuid_); rec && history_.add(std::move(*rec))) statsDirty_ = true;
        const json info = j.value("info", json::object());
        Match m;
        m.queue = static_cast<int>(num(info, "queueId"));
        m.durationS = static_cast<int>(num(info, "gameDuration"));
        m.endMs = num(info, "gameEndTimestamp");
        for (const json& p : info.value("participants", json::array())) {
            MatchPlayer mp;
            mp.puuid = str(p, "puuid");
            const std::string name = str(p, "riotIdGameName");
            mp.riotId = name.empty() ? str(p, "summonerName") : name + "#" + str(p, "riotIdTagline");
            mp.position = str(p, "teamPosition");
            mp.champion = static_cast<int>(num(p, "championId"));
            mp.team = static_cast<int>(num(p, "teamId"));
            if (const int sub = static_cast<int>(num(p, "playerSubteamId")); sub > 0) mp.team = sub;  // Arena: the pair
            mp.kills = static_cast<int>(num(p, "kills"));
            mp.deaths = static_cast<int>(num(p, "deaths"));
            mp.assists = static_cast<int>(num(p, "assists"));
            mp.cs = static_cast<int>(num(p, "totalMinionsKilled") + num(p, "neutralMinionsKilled"));
            mp.vision = static_cast<int>(num(p, "visionScore"));
            mp.win = flag(p, "win");
            if (flag(p, "gameEndedInEarlySurrender")) m.remake = true;
            m.players.push_back(std::move(mp));
            if (m.players.size() >= 16) break;
        }
        matchFifo_.push_back(id);
        while (matchFifo_.size() > kMatchCache) {
            matches_.erase(matchFifo_.front());
            matchFifo_.pop_front();
        }
        it = matches_.emplace(id, std::move(m)).first;
    }
    out = &it->second;
    return Result::Ok;
}

Result Service::matchStats(const std::string& id, const std::string& puuid, GameStat& out) {
    const Match* found = nullptr;
    const Result r = fetchMatch(id, found);
    if (r != Result::Ok) return r;
    const Match& m = *found;
    for (const MatchPlayer& mp : m.players) {
        if (mp.puuid != puuid) continue;
        out.matchId = id;
        out.queue = m.queue;
        out.champion = mp.champion;
        out.team = mp.team;
        out.win = mp.win;
        out.remake = m.remake;
        out.kills = mp.kills;
        out.deaths = mp.deaths;
        out.assists = mp.assists;
        out.cs = mp.cs;
        out.vision = mp.vision;
        out.durationS = m.durationS;
        out.endMs = m.endMs;
        out.position = mp.position;
        for (const MatchPlayer& o : m.players)
            if (o.team == mp.team && o.puuid != puuid) out.mates.push_back(o.puuid);
        return Result::Ok;
    }
    return Result::NotFound;
}

Result Service::loadProfile() {
    Profile me;
    {
        std::lock_guard<std::mutex> lock(m_);
        me.riotId = state_.me.riotId;
    }
    json j;
    Result r = riot_.get("/lol/summoner/v4/summoners/by-puuid/" + myPuuid_, j);
    if (r == Result::Ok) me.level = static_cast<int>(num(j, "summonerLevel"));
    else if (r != Result::NotFound) return r;
    r = rank(myPuuid_, me.solo, me.flex);
    if (r != Result::Ok) return r;
    noteLp(me.solo);
    json ids;
    r = riot_.get("/lol/match/v5/matches/by-puuid/" + myPuuid_ + "/ids?start=0&count=" + std::to_string(kProfileGames), ids, true);
    if (r == Result::Ok && ids.is_array()) {
        for (const json& id : ids) {
            if (!id.is_string() || static_cast<int>(me.games.size()) >= kProfileGames) continue;
            MatchView v;
            const Result m = matchStats(id.get<std::string>(), myPuuid_, v.mine);
            if (m == Result::Stopped || m == Result::Refused) return m;
            if (m != Result::Ok) continue;
            if (static_cast<int>(me.games.size()) < kHistory) {
                const Match* match = nullptr;
                if (fetchMatch(id.get<std::string>(), match) == Result::Ok)  // in the cache now: no request
                    for (const MatchPlayer& mp : match->players)
                        v.lines.push_back({mp.riotId, mp.puuid, mp.champion, mp.team, mp.kills, mp.deaths, mp.assists, mp.cs, mp.position, mp.puuid == myPuuid_});
            }
            me.games.push_back(std::move(v));
        }
    } else if (r != Result::NotFound && r != Result::Ok) {
        return r;
    }
    {  // who the user played with most: the matches are in the cache now
        std::map<std::string, Mate> mates;
        for (const MatchView& v : me.games) {
            if (v.mine.remake) continue;
            const auto it = matches_.find(v.mine.matchId);
            if (it == matches_.end()) continue;
            for (const MatchPlayer& mp : it->second.players) {
                if (mp.team != v.mine.team || mp.puuid == myPuuid_ || mp.puuid.empty()) continue;
                Mate& m = mates[mp.puuid];
                if (m.riotId.empty()) {  // the newest game first: their name now
                    m.puuid = mp.puuid;
                    m.riotId = mp.riotId;
                }
                ++m.games;
                m.wins += v.mine.win;
            }
        }
        for (auto& [id, m] : mates)
            if (m.games >= 2) me.mates.push_back(std::move(m));
        std::sort(me.mates.begin(), me.mates.end(), [](const Mate& a, const Mate& b) { return a.games != b.games ? a.games > b.games : a.wins > b.wins; });
        if (me.mates.size() > kMatesMax) me.mates.resize(kMatesMax);
    }
    r = riot_.get("/lol/champion-mastery/v4/champion-masteries/by-puuid/" + myPuuid_ + "/top?count=10", j);
    if (r == Result::Stopped || r == Result::Refused) return r;
    if (r == Result::Ok && j.is_array())
        for (const json& m : j)
            if (m.is_object() && me.top.size() < 10)
                me.top.push_back(parseMastery(m));
    r = riot_.get("/lol/champion-mastery/v4/scores/by-puuid/" + myPuuid_, j);
    if (r == Result::Stopped || r == Result::Refused) return r;
    if (r == Result::Ok && j.is_number()) me.score = j.get<int64_t>();
    me.lp = lpInfo(me);
    me.loaded = true;
    {
        std::lock_guard<std::mutex> lock(m_);
        state_.me = std::move(me);
        if (state_.status != Status::InGame) state_.status = Status::NotInGame;
    }
    publish();
    return Result::Ok;
}

Result Service::doLookup(const std::string& riotId) {
    const auto fail = [this](const std::string& why) {
        {
            std::lock_guard<std::mutex> lock(m_);
            state_.lookupBusy = false;
            state_.lookupError = why;
            ++state_.lookupDone;
        }
        publish();
    };
    Player p;
    std::string name;
    Result r = account(riotId, p.puuid, name);
    if (r == Result::Stopped) return r;
    if (r == Result::NotFound) return fail("NOT FOUND"), r;
    if (r == Result::Refused) return fail("KEY REFUSED"), r;
    if (r != Result::Ok) return fail("NO CONNECTION"), r;
    p.riotId = name;
    r = loadHistory(p, 0);
    if (r == Result::Stopped) return r;
    std::map<int, int> played;  // their champion: the one of most recent games
    for (const GameStat& s : p.recent) ++played[s.champion];
    int best = 0;
    for (const auto& [champ, n] : played)
        if (best == 0 || n > played[best]) best = champ;
    p.champion = best;
    r = loadRank(p);
    if (r == Result::Stopped) return r;
    p.rankLoaded = p.historyLoaded = true;
    {
        std::lock_guard<std::mutex> lock(m_);
        std::vector<Recent>& recent = state_.recent;
        std::erase_if(recent, [&](const Recent& e) { return e.puuid == p.puuid || upper(e.riotId) == upper(name); });
        recent.insert(recent.begin(), Recent{name, p.puuid, static_cast<int64_t>(std::time(nullptr)) * 1000});
        if (recent.size() > kRecentMax) recent.resize(kRecentMax);
        saveLists();
        noteRank(p.puuid, p.solo);
        state_.lookup = std::move(p);
        state_.lookupBusy = false;
        state_.lookupError.clear();
        ++state_.lookupDone;
    }
    publish();
    return Result::Ok;
}

Result Service::loadRanks(const std::vector<std::string>& puuids) {
    for (const std::string& id : puuids) {
        Rank solo, flex;
        const Result r = rank(id, solo, flex);
        if (r != Result::Ok) return r;
        {
            std::lock_guard<std::mutex> lock(m_);
            noteRank(id, solo);
        }
        publish();
    }
    return Result::Ok;
}

Result Service::loadServerStatus() {
    json j;
    const Result r = riot_.get("/lol/status/v4/platform-data", j);
    if (r != Result::Ok) return r;
    statusRead_ = Clock::now();
    ServerStatus st;
    st.loaded = true;
    st.checked = std::time(nullptr);
    for (const char* key : {"maintenances", "incidents"}) {
        for (const json& e : j.value(key, json::array())) {
            if (!e.is_object() || st.notices.size() >= 6) continue;
            Notice n;
            n.kind = key[0] == 'm' ? "MAINTENANCE" : "INCIDENT";
            n.when = isoTime(str(e, "created_at"));
            std::string text = english(e.value("titles", json::array()));
            int64_t newest = -1;  // the latest update says the most
            for (const json& u : e.value("updates", json::array())) {
                if (!u.is_object()) continue;
                const int64_t t = isoTime(str(u, "created_at"));
                const std::string said = english(u.value("translations", json::array()));
                if (!said.empty() && t >= newest) {
                    newest = t;
                    text = said;
                }
            }
            n.text = mcduText(text);
            st.notices.push_back(std::move(n));
        }
    }
    {
        std::lock_guard<std::mutex> lock(m_);
        state_.server = std::move(st);
    }
    publish();
    return Result::Ok;
}

Result Service::loadFreeChampions() {
    json j;
    const Result r = riot_.get("/lol/platform/v3/champion-rotations", j);
    if (r != Result::Ok) return r;
    freeRead_ = Clock::now();
    std::vector<int> ids;
    for (const json& id : j.value("freeChampionIds", json::array()))
        if (id.is_number() && ids.size() < 40) ids.push_back(id.get<int>());
    {
        std::lock_guard<std::mutex> lock(m_);
        state_.freeChampions = std::move(ids);
        state_.freeLoaded = true;
    }
    publish();
    return Result::Ok;
}

Result Service::checkWatched(const std::string& riotId) {
    const std::string key = upper(riotId);
    Watched w;
    w.riotId = riotId;
    w.checked = true;
    std::string puuid;
    if (auto it = watchPuuid_.find(key); it != watchPuuid_.end()) puuid = it->second;
    if (puuid.empty()) {
        std::string name;
        const Result r = account(riotId, puuid, name);
        if (r == Result::NotFound) {
            w.found = false;
        } else if (r != Result::Ok) {
            return r;
        } else {
            if (watchPuuid_.size() >= 4 * kWatchMax) watchPuuid_.clear();
            watchPuuid_[key] = puuid;
            w.riotId = name;
        }
    }
    if (w.found) {
        Rank flex;
        Result r = rank(puuid, w.solo, flex);
        if (r != Result::Ok) return r;
        json j;
        r = riot_.get("/lol/spectator/v5/active-games/by-summoner/" + puuid, j);
        if (r == Result::Ok) {
            w.inGame = true;
            w.startMs = num(j, "gameStartTime");
            w.lengthS = num(j, "gameLength");
            w.readAt = Clock::now();
            for (const json& p : j.value("participants", json::array()))
                if (str(p, "puuid") == puuid) w.champion = static_cast<int>(num(p, "championId"));
        } else if (r != Result::NotFound) {
            return r;
        }
    }
    {
        std::lock_guard<std::mutex> lock(m_);
        for (Watched& e : state_.watch)
            if (upper(e.riotId) == key) {
                const bool renamed = e.riotId != w.riotId;
                e = w;
                if (renamed) saveLists();
            }
    }
    publish();
    return Result::Ok;
}

// ---------------------------------------------------------------- the watch list and recent look-ups (state.json)

void Service::loadLists() {
    std::ifstream in(std::filesystem::path(folder_) / "state.json");
    if (!in) return;
    const json j = json::parse(in, nullptr, false);
    if (!j.is_object()) return;
    std::lock_guard<std::mutex> lock(m_);
    state_.watch.clear();
    state_.recent.clear();
    for (const json& id : j.value("watch", json::array()))
        if (id.is_string() && state_.watch.size() < kWatchMax) {
            Watched w;
            w.riotId = id.get<std::string>();
            state_.watch.push_back(std::move(w));
        }
    for (const json& e : j.value("recent", json::array())) {
        if (state_.recent.size() >= kRecentMax) break;
        if (e.is_string()) state_.recent.push_back({e.get<std::string>(), "", 0});  // before 0.9.32: the Riot ID alone
        else if (e.is_object() && !str(e, "id").empty()) state_.recent.push_back({str(e, "id"), str(e, "puuid"), num(e, "when")});
    }
}

void Service::saveLists() {
    json watch = json::array(), recent = json::array();
    for (const Watched& w : state_.watch) watch.push_back(w.riotId);
    for (const Recent& r : state_.recent) recent.push_back(json{{"id", r.riotId}, {"puuid", r.puuid}, {"when", r.when}});
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(folder_, ec);
    const fs::path file = fs::path(folder_) / "state.json", tmp = file.string() + ".tmp";
    if (std::ofstream out(tmp); out) {
        out << json{{"watch", watch}, {"recent", recent}}.dump();
        out.close();
        fs::rename(tmp, file, ec);
    }
}

// ---------------------------------------------------------------- the LP log (lp.json): the user's solo/duo rank each time it changed

void Service::loadLp() {
    std::ifstream in(std::filesystem::path(folder_) / "lp.json");
    if (!in) return;
    const json j = json::parse(in, nullptr, false);
    if (!j.is_object()) return;
    lpPuuid_ = str(j, "puuid");
    for (const json& e : j.value("log", json::array()))
        if (e.is_array() && e.size() == 4 && lp_.size() < kLpMax)
            lp_.push_back({e[0].get<int64_t>(), e[1].get<int>(), e[2].get<int>(), e[3].get<int>()});
}

void Service::noteLp(const Rank& solo) {
    const int lp = absoluteLp(solo);
    if (lp < 0) return;
    if (lpPuuid_ != myPuuid_) {  // another account: its own log
        lp_.clear();
        lpPuuid_ = myPuuid_;
    }
    if (!lp_.empty() && lp_.back().lp == lp && lp_.back().wins == solo.wins && lp_.back().losses == solo.losses) return;
    lp_.push_back({static_cast<int64_t>(std::time(nullptr)), lp, solo.wins, solo.losses});
    while (lp_.size() > kLpMax) lp_.pop_front();
    json log = json::array();
    for (const LpEntry& e : lp_) log.push_back(json::array({e.when, e.lp, e.wins, e.losses}));
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(folder_, ec);
    const fs::path file = fs::path(folder_) / "lp.json", tmp = file.string() + ".tmp";
    if (std::ofstream out(tmp); out) {
        out << json{{"puuid", lpPuuid_}, {"log", log}}.dump();
        out.close();
        fs::rename(tmp, file, ec);
    }
}

LpInfo Service::lpInfo(const Profile& me) const {
    LpInfo info;
    // the streak: the user's last ranked solo/duo games
    int run = 0;
    bool wins = false;
    for (const MatchView& v : me.games) {
        if (v.mine.queue != 420 || v.mine.remake) continue;
        if (run == 0) wins = v.mine.win;
        else if (v.mine.win != wins) break;
        ++run;
    }
    if (run > 0) info.streak = (wins ? "W" : "L") + std::to_string(run);
    if (lp_.empty() || lpPuuid_ != myPuuid_) return info;
    // what each game gave: between two entries one game apart
    std::vector<int> won, lost;
    for (size_t i = lp_.size() - 1; i >= 1 && won.size() + lost.size() < 20; --i) {
        const LpEntry &a = lp_[i - 1], &b = lp_[i];
        if (b.wins + b.losses - a.wins - a.losses != 1) continue;
        const int delta = b.lp - a.lp;
        if (info.last.size() < 5) info.last.push_back(delta);
        (b.wins > a.wins ? won : lost).push_back(delta);
    }
    const auto mean = [](const std::vector<int>& v) {
        double sum = 0;
        for (int d : v) sum += std::abs(d);
        return v.empty() ? 0 : static_cast<int>(std::lround(sum / static_cast<double>(v.size())));
    };
    info.avgWin = mean(won);
    info.avgLoss = mean(lost);
    // today: against the last entry before midnight (or the first one of today)
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_r(&now, &tm);
    tm.tm_hour = tm.tm_min = tm.tm_sec = 0;
    const int64_t midnight = static_cast<int64_t>(std::mktime(&tm));
    const LpEntry* base = nullptr;
    for (const LpEntry& e : lp_) {
        if (e.when < midnight) base = &e;
        else if (!base) base = &e;
        if (e.when >= midnight) break;
    }
    if (base) {
        const LpEntry& last = lp_.back();
        info.todayKnown = true;
        info.today = last.lp - base->lp;
        info.todayWins = last.wins - base->wins;
        info.todayLosses = last.losses - base->losses;
    }
    return info;
}

// ---------------------------------------------------------------- seen before

void Service::noteSeen(Player& p) {
    const int64_t now = std::time(nullptr);
    const Seen current{p.solo.tier, p.solo.division, p.solo.lp, now};
    auto it = seen_.find(p.puuid);
    if (it == seen_.end()) {
        seen_[p.puuid] = SeenEntry{current, std::nullopt};
        p.seen.reset();
    } else {
        if (now - it->second.last.when > kSeenGap) it->second.before = it->second.last;
        it->second.last = current;
        p.seen = it->second.before;
    }
    while (seen_.size() > kSeenMax) {
        auto oldest = std::min_element(seen_.begin(), seen_.end(), [](const auto& a, const auto& b) { return a.second.last.when < b.second.last.when; });
        seen_.erase(oldest);
    }
    seenDirty_ = true;
    saveSeen(false);
}

void Service::loadSeen() {
    std::ifstream in(std::filesystem::path(folder_) / "seen.json");
    if (!in) return;
    const json j = json::parse(in, nullptr, false);
    if (!j.is_object()) return;
    const auto read = [](const json& e) { return Seen{str(e, "t"), str(e, "d"), static_cast<int>(num(e, "l")), num(e, "w")}; };
    for (const auto& [puuid, e] : j.items()) {
        if (!e.is_object()) continue;
        SeenEntry entry{read(e), std::nullopt};
        if (auto b = e.find("b"); b != e.end() && b->is_object()) entry.before = read(*b);
        seen_[puuid] = entry;
        if (seen_.size() >= kSeenMax) break;
    }
}

void Service::saveSeen(bool force) {
    if (!seenDirty_ || (!force && Clock::now() - seenSaved_ < std::chrono::minutes(1))) return;
    const auto write = [](const Seen& s) { return json{{"t", s.tier}, {"d", s.division}, {"l", s.lp}, {"w", s.when}}; };
    json j = json::object();
    for (const auto& [puuid, e] : seen_) {
        json o = write(e.last);
        if (e.before) o["b"] = write(*e.before);
        j[puuid] = std::move(o);
    }
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(folder_, ec);
    const fs::path file = fs::path(folder_) / "seen.json", tmp = file.string() + ".tmp";
    if (std::ofstream out(tmp); out) {
        out << j.dump();
        out.close();
        fs::rename(tmp, file, ec);
    }
    seenDirty_ = false;
    seenSaved_ = Clock::now();
}

// ---------------------------------------------------------------- the match history and the stats made of it

bool Service::historyWork() const {
    return history_.isOpen() && !history_.full() && (!newerChecked_ || !history_.listed() || history_.queued() > 0);
}

Result Service::historyStep() {
    const std::string list = "/lol/match/v5/matches/by-puuid/" + myPuuid_ + "/ids?count=100";
    const auto strings = [](const json& j) {
        std::vector<std::string> out;
        if (j.is_array())
            for (const json& id : j)
                if (id.is_string()) out.push_back(id.get<std::string>());
        return out;
    };
    json j;
    if (!newerChecked_) {  // games played while the program was off, newer than every game kept
        const int64_t after = history_.newestStart() / 1000 + 1;
        const Result r = riot_.get(list + "&startTime=" + std::to_string(after) + "&start=" + std::to_string(newerNext_), j, true);
        if (r != Result::Ok) return r;
        const std::vector<std::string> ids = strings(j);
        history_.queueNewer(ids);
        newerNext_ += static_cast<int>(ids.size());
        if (ids.size() < 100) newerChecked_ = true;
        history_.saveState();
        statsDirty_ = true;
        return Result::Ok;
    }
    if (!history_.listed()) {  // every match id of the account, 100 a request, counted back from when the listing began
        history_.beginListing(static_cast<int64_t>(std::time(nullptr)));
        const Result r = riot_.get(list + "&endTime=" + std::to_string(history_.listUntil()) + "&start=" + std::to_string(history_.listNext()), j, true);
        if (r != Result::Ok) return r;
        const std::vector<std::string> ids = strings(j);
        history_.listed(ids, ids.size() < 100);
        history_.saveState();
        if (history_.listed()) LOG_INFO("league: %d match ids listed, %zu to read", history_.listNext(), history_.queued());
        statsDirty_ = true;
        return Result::Ok;
    }
    const std::string id = history_.queue().front();
    Result r = Result::Ok;
    if (!history_.has(id)) {
        r = riot_.get("/lol/match/v5/matches/" + urlEncode(id), j, true);
        if (r != Result::Ok && r != Result::NotFound) return r;
        std::optional<GameRecord> rec = r == Result::Ok ? recordFromMatch(id, j, myPuuid_) : std::nullopt;
        if (!rec) {  // gone from Riot (or the user is not in it): kept as missing so it is not asked again
            rec.emplace();
            rec->id = id;
            rec->missing = true;
        } else {
            frontier_ = std::min(frontier_, rec->start);
        }
        history_.add(std::move(*rec));
    }
    history_.queue().pop_front();
    if (++sinceSave_ >= 20 || history_.queued() == 0) {
        sinceSave_ = 0;
        history_.saveState();
    }
    if (history_.queued() == 0) LOG_INFO("league: match history complete, %zu games", history_.games().size());
    statsDirty_ = true;
    return Result::Ok;
}

void Service::computeStats() {
    statsDirty_ = false;
    statsAt_ = Clock::now();
    const int64_t now = static_cast<int64_t>(std::time(nullptr)) * 1000;
    int64_t season = 0;
    int shown = 0, mine = 0;
    std::vector<std::pair<int, bool>> others;  // the live game's other champions: champion, ally
    {
        std::lock_guard<std::mutex> lock(m_);
        season = state_.seasonStart;
        shown = state_.champ ? state_.champ->champion : 0;
        if (state_.game) {
            int myTeam = state_.game->myTeam;
            for (const Player& p : state_.game->players)
                if (p.puuid == myPuuid_) mine = p.champion;
            for (const Player& p : state_.game->players)
                if (p.puuid != myPuuid_ && p.champion > 0) others.emplace_back(p.champion, p.team == myTeam);
        }
    }
    const int64_t from[kModes] = {0, now - 30LL * 86400 * 1000, season, 0};
    std::array<std::map<int, Totals>, kModes> by;
    std::array<int, kModes> count{};
    ChampDetail detail;
    detail.champion = shown;
    std::array<std::map<int, Versus>, kModes> vs, with;
    std::vector<std::array<Versus, kModes>> live(others.size());
    int last20 = 0;
    int64_t oldest = 0;
    auto kept = std::make_shared<std::vector<ChampGame>>();
    auto champRoles = std::make_shared<std::map<int, std::array<int, 5>>>();
    kept->reserve(history_.games().size());
    for (const GameRecord& g : history_.games()) {
        if (g.missing) continue;
        oldest = g.start;
        ChampGame& c = kept->emplace_back();
        c.id = g.id;
        c.start = g.start;
        c.queue = g.queue;
        c.durationS = g.durationS;
        c.champion = g.champion;
        c.kills = g.kills;
        c.deaths = g.deaths;
        c.assists = g.assists;
        c.kp = g.teamKills > 0 ? std::min(100, (g.kills + g.assists) * 100 / g.teamKills) : 0;
        c.win = g.win;
        c.remake = g.remake;
        if (g.remake || g.durationS <= 0 || !summonersRift(g.queue)) continue;
        for (size_t i = 0; i < static_cast<size_t>(kPositions); ++i) {  // the other nine: the user's own picks would make them look like everyone's
            if (g.allies[i] > 0 && static_cast<int>(i) != g.position) ++(*champRoles)[g.allies[i]][i];
            if (g.enemies[i] > 0) ++(*champRoles)[g.enemies[i]][i];
        }
        const bool in[kModes] = {last20 < 20, g.start >= from[1], g.start >= from[2], true};
        last20 += in[0];
        for (int m = 0; m < kModes; ++m)
            if (in[m]) c.modes |= static_cast<uint8_t>(1 << m);
        for (int m = 0; m < kModes; ++m)
            if (in[m]) {
                Totals& t = by[static_cast<size_t>(m)][g.champion];
                addGame(t, g);
                ++count[static_cast<size_t>(m)];
            }
        if (shown != 0 && g.champion == shown) {
            const int opp = g.position >= 0 ? g.enemies[static_cast<size_t>(g.position)] : 0;
            const int part = partner(g.position) >= 0 ? g.allies[static_cast<size_t>(partner(g.position))] : 0;
            for (int m = 0; m < kModes; ++m) {
                if (!in[m]) continue;
                addGame(detail.stats[static_cast<size_t>(m)], g);
                if (opp > 0) {
                    Versus& v = vs[static_cast<size_t>(m)][opp];
                    v.champion = opp;
                    ++v.games;
                    v.wins += g.win;
                }
                if (part > 0) {
                    Versus& v = with[static_cast<size_t>(m)][part];
                    v.champion = part;
                    ++v.games;
                    v.wins += g.win;
                }
            }
        }
        if (mine != 0 && g.champion == mine)
            for (size_t i = 0; i < others.size(); ++i) {
                const auto& team = others[i].second ? g.allies : g.enemies;
                if (std::find(team.begin(), team.end(), others[i].first) == team.end()) continue;
                for (int m = 0; m < kModes; ++m)
                    if (in[m]) {
                        Versus& v = live[i][static_cast<size_t>(m)];
                        v.champion = others[i].first;
                        ++v.games;
                        v.wins += g.win;
                    }
            }
    }
    std::array<std::vector<ChampTotals>, kModes> champs;
    for (int m = 0; m < kModes; ++m) {
        for (const auto& [id, t] : by[static_cast<size_t>(m)]) champs[static_cast<size_t>(m)].push_back({id, t});
        auto& list = champs[static_cast<size_t>(m)];
        std::sort(list.begin(), list.end(), [](const ChampTotals& a, const ChampTotals& b) { return a.t.games != b.t.games ? a.t.games > b.t.games : a.t.wins > b.t.wins; });
        if (list.size() > kChampsShown) list.resize(kChampsShown);
        detail.vs[static_cast<size_t>(m)] = sortedVersus(vs[static_cast<size_t>(m)], kVersusShown);
        detail.with[static_cast<size_t>(m)] = sortedVersus(with[static_cast<size_t>(m)], kVersusShown);
    }
    detail.role = detail.stats[All].mainRole();
    // a period is complete when every game in it is kept: the history is read newest first, so once the reading has gone past its start
    const bool started = history_.listed() && newerChecked_;
    const bool allRead = started && (history_.queued() == 0 || history_.full());
    const bool past = started && frontier_ != std::numeric_limits<int64_t>::max();
    std::array<bool, kModes> complete{};
    complete[Last20] = allRead || (past && count[Last20] >= 20);
    complete[Days30] = allRead || (past && frontier_ < from[Days30]);
    complete[Season] = allRead || (past && frontier_ < from[Season]);
    complete[All] = allRead;
    HistoryInfo info;
    info.open = history_.isOpen();
    info.listed = history_.listed();
    info.kept = static_cast<int>(history_.games().size());
    info.queued = static_cast<int>(history_.queued());
    info.found = history_.listNext();
    info.full = history_.full();
    info.oldest = oldest;
    {
        std::lock_guard<std::mutex> lock(m_);
        state_.champs = std::move(champs);
        state_.modeGames = count;
        state_.modeComplete = complete;
        state_.history = info;
        state_.kept = std::move(kept);
        state_.champRoles = std::move(champRoles);
        if (shown != 0 && state_.champ && state_.champ->champion == shown) {
            detail.masteryLoaded = state_.champ->masteryLoaded;
            detail.mastery = state_.champ->mastery;
            state_.champ = std::move(detail);
        }
        if (mine != 0) {
            LiveMatchups lm;
            lm.champion = mine;
            for (size_t i = 0; i < others.size(); ++i) (others[i].second ? lm.with : lm.vs).emplace_back(others[i].first, live[i]);
            state_.live = std::move(lm);
        } else {
            state_.live.reset();
        }
    }
    publish();
}

Result Service::loadChampion(int champion) {
    ChampDetail d;
    d.champion = champion;
    {
        std::lock_guard<std::mutex> lock(m_);
        for (const TopMastery& t : state_.me.top)
            if (t.champion == champion) {
                d.mastery = t;
                d.masteryLoaded = true;
            }
    }
    if (!d.masteryLoaded) {  // not in the 10 best: asked for
        json j;
        const Result r = riot_.get("/lol/champion-mastery/v4/champion-masteries/by-puuid/" + myPuuid_ + "/by-champion/" + std::to_string(champion), j);
        if (r == Result::Stopped) return r;
        if (r == Result::Ok && j.is_object()) d.mastery = parseMastery(j);
        else d.mastery.champion = champion;
        d.masteryLoaded = r == Result::Ok || r == Result::NotFound;
    }
    {
        std::lock_guard<std::mutex> lock(m_);
        state_.champ = std::move(d);
    }
    computeStats();  // fills in its stats
    return Result::Ok;
}

Result Service::loadBoard(const std::string& id) {
    const Match* found = nullptr;
    const Result r = fetchMatch(id, found);
    if (r == Result::Stopped) return r;
    std::optional<MatchView> view;
    if (r == Result::Ok && found) {
        MatchView v;
        matchStats(id, myPuuid_, v.mine);  // in the cache: no request
        for (const MatchPlayer& mp : found->players)
            v.lines.push_back({mp.riotId, mp.puuid, mp.champion, mp.team, mp.kills, mp.deaths, mp.assists, mp.cs, mp.position, mp.puuid == myPuuid_});
        view = std::move(v);
    }
    {
        std::lock_guard<std::mutex> lock(m_);
        state_.boardId = id;
        state_.board = std::move(view);
    }
    publish();
    return Result::Ok;
}

}  // namespace league
