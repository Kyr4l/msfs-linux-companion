// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "Pages.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <map>

namespace league {

using lr::mcdu::Color;
using lr::mcdu::Key;
using lr::mcdu::Screen;

namespace {
constexpr int kPerPage = 5;
const char* const kTiers[] = {"IRON", "BRONZE", "SILVER", "GOLD", "PLATINUM", "EMERALD", "DIAMOND", "MASTER", "GRANDMASTER", "CHALLENGER"};
const char* const kUpDown = "\xe2\x86\x91\xe2\x86\x93";  // ↑↓

// ---------------------------------------------------------------- text that fits (counted in characters: ☐ is three bytes)

size_t chars(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80;
    return n;
}

std::string cut(const std::string& s, size_t n) {
    size_t count = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) continue;
        if (count++ == n) return s.substr(0, i);
    }
    return s;
}

// a name cut short ends with "."
std::string clip(const std::string& s, size_t n) { return chars(s) <= n ? s : cut(s, n - 1) + "."; }

// Champion names too long for the place: the short names players use, else cut
std::string champ(const std::string& name, size_t max) {
    if (chars(name) <= max) return name;
    static const std::map<std::string, std::string> kShort{
        {"MISS FORTUNE", "MF"},  {"TWISTED FATE", "TF"},    {"NUNU & WILLUMP", "NUNU"}, {"AURELION SOL", "ASOL"},
        {"TAHM KENCH", "TAHM"},  {"RENATA GLASC", "RENATA"}, {"HEIMERDINGER", "HEIMER"}, {"FIDDLESTICKS", "FIDDLE"},
        {"MORDEKAISER", "MORDE"}, {"BLITZCRANK", "BLITZ"},   {"CASSIOPEIA", "CASSIO"},  {"TRYNDAMERE", "TRYND"},
    };
    auto it = kShort.find(name);
    return it != kShort.end() && it->second.size() <= max ? it->second : cut(name, max);
}

// ---------------------------------------------------------------- ranks and numbers

int division(const std::string& roman) {
    if (roman == "I") return 1;
    if (roman == "II") return 2;
    if (roman == "III") return 3;
    if (roman == "IV") return 4;
    return 0;
}

int tierIndex(const std::string& tier) {
    for (int i = 0; i < 10; ++i)
        if (tier == kTiers[i]) return i;
    return -1;
}

bool apex(const std::string& tier) { return tierIndex(tier) >= 7; }

std::string tierName(const std::string& tier) { return tier == "PLATINUM" ? "PLAT" : tier; }

// G2 45LP, M 312LP
std::string rankShort(const std::string& tier, const std::string& div, int lp) {
    if (tier.empty()) return "UNRANKED";
    std::string t = tier == "GRANDMASTER" ? "GM" : tier.substr(0, 1);
    if (!apex(tier)) t += std::to_string(division(div));
    return t + " " + std::to_string(lp) + "LP";
}

// GOLD 2  45LP
std::string rankLong(const std::string& tier, const std::string& div, int lp) {
    if (tier.empty()) return "UNRANKED";
    std::string t = tierName(tier);
    if (!apex(tier)) t += " " + std::to_string(division(div));
    return t + "  " + std::to_string(lp) + "LP";
}

// the division after this one: GOLD 1 after GOLD 2, PLAT 4 after GOLD 1, MASTER after DIAMOND 1; "" from MASTER up
std::string nextDivision(const std::string& tier, const std::string& div) {
    const int t = tierIndex(tier), d = division(div);
    if (t < 0 || t >= 7 || d == 0) return "";
    if (d > 1) return tierName(tier) + " " + std::to_string(d - 1);
    return t + 1 >= 7 ? std::string(kTiers[t + 1]) : tierName(kTiers[t + 1]) + " 4";
}

std::string pct(int w, int l) { return w + l > 0 ? std::to_string(static_cast<int>(std::lround(100.0 * w / (w + l)))) + "%" : ""; }

std::string big(int64_t n) {
    char buf[32];
    if (n >= 1000000) std::snprintf(buf, sizeof buf, n >= 10000000 ? "%.0fM" : "%.1fM", static_cast<double>(n) / 1e6);
    else if (n >= 1000) std::snprintf(buf, sizeof buf, "%lldK", static_cast<long long>(n / 1000));
    else std::snprintf(buf, sizeof buf, "%lld", static_cast<long long>(n));
    return buf;
}

std::string signedNumber(int n) { return n > 0 ? "+" + std::to_string(n) : std::to_string(n); }

std::string kda(int k, int d, int a) { return std::to_string(k) + "/" + std::to_string(d) + "/" + std::to_string(a); }

std::string ratio(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f", v);
    return buf;
}

std::string ago(int64_t ms) {
    if (ms <= 0) return "";
    const int64_t s = std::time(nullptr) - ms / 1000;
    if (s < 3600) return std::to_string(std::max<int64_t>(s / 60, 1)) + "M AGO";
    if (s < 86400) return std::to_string(s / 3600) + "H AGO";
    if (s < 14 * 86400) return std::to_string(s / 86400) + "D AGO";
    if (s < 60 * 86400) return std::to_string(s / (7 * 86400)) + "W AGO";
    return std::to_string(s / (30 * 86400)) + "MO AGO";
}

const char* const kMonths[12] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};

std::string date(int64_t unix) {
    const std::time_t t = unix;
    std::tm tm{};
    localtime_r(&t, &tm);
    return std::to_string(tm.tm_mday) + " " + kMonths[tm.tm_mon];
}

// TODAY 03:00, 5 DEC 03:00
std::string when(int64_t unix) {
    if (unix <= 0) return "";
    const std::time_t t = unix, now = std::time(nullptr);
    std::tm tm{}, today{};
    localtime_r(&t, &tm);
    localtime_r(&now, &today);
    char hm[16];
    std::snprintf(hm, sizeof hm, "%02d:%02d", tm.tm_hour, tm.tm_min);
    const bool sameDay = tm.tm_year == today.tm_year && tm.tm_yday == today.tm_yday;
    return (sameDay ? std::string("TODAY") : std::to_string(tm.tm_mday) + " " + kMonths[tm.tm_mon]) + " " + hm;
}

std::string gameClock(int64_t startMs, int64_t lengthS, std::chrono::steady_clock::time_point readAt) {
    int64_t s;
    if (startMs > 0) {
        s = std::time(nullptr) - startMs / 1000;
    } else {
        if (lengthS <= 0) return "LOAD";
        s = lengthS + std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - readAt).count();
    }
    s = std::clamp<int64_t>(s, 0, 999 * 60);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%lld:%02lld", static_cast<long long>(s / 60), static_cast<long long>(s % 60));
    return buf;
}

std::string queueName(int q) {
    switch (q) {
        case 420: return "RANKED SOLO";
        case 440: return "RANKED FLEX";
        case 400: return "DRAFT";
        case 430: return "BLIND";
        case 480: case 490: return "QUICKPLAY";
        case 450: return "ARAM";
        case 1700: case 1710: return "ARENA";
        case 900: case 1900: return "URF";
        case 1020: return "ONE FOR ALL";
        case 0: return "CUSTOM";
        default: return q >= 800 && q < 900 ? "CO-OP VS AI" : "GAME";
    }
}

std::string role(const std::string& position) {
    if (position == "TOP") return "TOP";
    if (position == "JUNGLE") return "JGL";
    if (position == "MIDDLE") return "MID";
    if (position == "BOTTOM") return "ADC";
    if (position == "UTILITY") return "SUP";
    return "";
}

std::string nameOnly(const std::string& riotId) { return mcduText(riotId.substr(0, riotId.find('#'))); }

std::string playerName(const Player& p) { return p.bot ? "BOT" : nameOnly(p.riotId); }

// M7 312K when it fits in 7, else the points alone
std::string masteryShort(const Player& p) {
    if (!p.rankLoaded) return "...";
    if (!p.mastery.known) return "";
    const std::string s = "M" + std::to_string(p.mastery.level) + " " + big(p.mastery.points);
    return s.size() <= 7 ? s : big(p.mastery.points);
}

Color resultColor(const GameStat& g) { return g.remake ? Color::Grey : g.win ? Color::Green : Color::Red; }
const char* resultLetter(const GameStat& g) { return g.remake ? "R" : g.win ? "W" : "L"; }

// The best teammate in this game the player queued with: name, games together in their recent ones.
std::pair<const Player*, int> premade(const Player& p, const Game* g) {
    std::pair<const Player*, int> best{nullptr, 0};
    if (!g) return best;
    for (const Player& q : g->players) {
        if (&q == &p || q.team != p.team || q.puuid.empty() || q.puuid == p.puuid) continue;
        int n = 0;
        for (const GameStat& s : p.recent) n += std::count(s.mates.begin(), s.mates.end(), q.puuid) > 0;
        if (n > best.second) best = {&q, n};
    }
    return best;
}

int onChampion(const Player& p) {
    return static_cast<int>(std::count_if(p.recent.begin(), p.recent.end(), [&](const GameStat& s) { return s.champion == p.champion; }));
}

struct Tag {
    std::string shortName, longName;
    Color color;
};

std::vector<Tag> tags(const Player& p, const Game* g) {
    std::vector<Tag> out;
    if (p.mastery.known && p.mastery.points == 0) out.push_back({"1ST", "1ST TIME", Color::Amber});
    if (p.level > 0 && p.level < 50) out.push_back({"LOW", "LOW LEVEL", Color::Amber});
    if (premade(p, g).second >= 2) out.push_back({"DUO", "PREMADE", Color::Magenta});
    if (p.solo.hot) out.push_back({"HOT", "HOT STREAK", Color::Amber});
    if (p.recent.size() >= 8 && onChampion(p) >= 7) out.push_back({"OTP", "ONE-TRICK", Color::Magenta});
    if (p.solo.veteran) out.push_back({"VET", "VETERAN", Color::Cyan});
    if (p.solo.fresh) out.push_back({"", "NEW TIER", Color::Amber});
    return out;
}

// Average rank of the ranked players: "GOLD 2"
std::string averageRank(const std::vector<const Player*>& team) {
    double sum = 0;
    int n = 0;
    for (const Player* p : team) {
        if (!p->rankLoaded || !p->solo.ranked()) continue;
        const int t = tierIndex(p->solo.tier);
        if (t < 0) continue;
        sum += t >= 7 ? 28 + (t - 7) : t * 4 + (4 - division(p->solo.division)) + std::min(p->solo.lp, 99) / 100.0;
        ++n;
    }
    if (n == 0) return "--";
    const int v = static_cast<int>(sum / n);
    if (v >= 28) return tierName(kTiers[std::min(v - 28 + 7, 9)]);
    return tierName(kTiers[v / 4]) + " " + std::to_string(4 - v % 4);
}

std::string averageWinRate(const std::vector<const Player*>& team) {
    double sum = 0;
    int n = 0;
    for (const Player* p : team)
        if (p->rankLoaded && p->solo.wins + p->solo.losses > 0) {
            sum += 100.0 * p->solo.wins / (p->solo.wins + p->solo.losses);
            ++n;
        }
    return n ? std::to_string(static_cast<int>(std::lround(sum / n))) + "%" : "--";
}

std::string teamMastery(const std::vector<const Player*>& team) {
    int64_t sum = 0;
    for (const Player* p : team) sum += p->mastery.points;
    return big(sum);
}

// Words on lines of at most `width` characters
std::vector<std::string> wrap(const std::string& text, size_t width) {
    std::vector<std::string> lines;
    std::string line, word;
    const auto flush = [&] {
        if (word.empty()) return;
        if (!line.empty() && chars(line) + 1 + chars(word) > width) {
            lines.push_back(line);
            line.clear();
        }
        while (chars(word) > width) {
            lines.push_back(cut(word, width));
            word = word.substr(cut(word, width).size());
        }
        line += (line.empty() ? "" : " ") + word;
        word.clear();
    };
    for (char c : text) {
        if (c == ' ') flush();
        else word += c;
    }
    flush();
    if (!line.empty()) lines.push_back(line);
    return lines;
}
}  // namespace

// ---------------------------------------------------------------- state

void Pages::say(const std::string& text) {
    toast_ = text;
    toastUntil_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(2500);
}

void Pages::go(Page page) {
    page_ = page;
    clr_ = false;
    toastUntil_ = {};
}

void Pages::startLookup(const std::string& typed) {
    std::string id = typed;
    while (!id.empty() && id.back() == ' ') id.pop_back();
    const size_t hash = id.find('#');
    if (hash == std::string::npos || hash == 0 || hash + 1 >= id.size() || id.find('#', hash + 1) != std::string::npos) return say("TYPE NAME#TAG FIRST");
    svc_.lookup(id);
    lookupFrom_ = page_;
    scratch_.clear();
}

void Pages::events() {
    snap_ = svc_.snapshot();
    inGame_ = snap_.game.has_value();
    if (snap_.gameFound != found_) {
        found_ = snap_.gameFound;
        if (snap_.game) {
            go(Page::Allies);
            sidePage_ = 0;
            say("GAME FOUND");
        }
    }
    if (snap_.gameOver != over_) {
        over_ = snap_.gameOver;
        if (page_ == Page::Allies || page_ == Page::Enemies || page_ == Page::Game || ((page_ == Page::Player1 || page_ == Page::Player2) && who_ == Who::Game)) {
            go(Page::Home);
            say("GAME OVER");
        }
    }
    if (snap_.lookupDone != looked_) {
        looked_ = snap_.lookupDone;
        if (snap_.lookup && snap_.lookupError.empty()) {
            who_ = Who::Lookup;
            back_ = lookupFrom_;
            go(Page::Player1);
        } else if (!snap_.lookupError.empty()) {
            say(snap_.lookupError);
        }
    }
    if ((page_ == Page::Player1 || page_ == Page::Player2) && !selected()) go(Page::Home);
    if (page_ == Page::Match && (match_ < 0 || match_ >= static_cast<int>(snap_.me.games.size()))) go(Page::History);
}

const Player* Pages::selected() const {
    if (who_ == Who::Lookup) return snap_.lookup ? &*snap_.lookup : nullptr;
    if (!snap_.game) return nullptr;
    for (const Player& p : snap_.game->players)
        if (p.puuid == selPuuid_ && !p.puuid.empty()) return &p;
    return nullptr;
}

std::vector<const Player*> Pages::side(bool allies) const {
    std::vector<const Player*> out;
    if (!snap_.game) return out;
    for (const Player& p : snap_.game->players)
        if ((p.team == snap_.game->myTeam) == allies) out.push_back(&p);
    return out;
}

std::string Pages::statusText() const {
    switch (snap_.status) {
        case Status::NoKey: return "SET THE KEY IN SETTINGS";
        case Status::NoRiotId: return "SET RIOT ID IN SETTINGS";
        case Status::Starting: return "STARTING";
        case Status::KeyRefused: return "API KEY REFUSED";
        case Status::RiotIdNotFound: return "RIOT ID NOT FOUND";
        case Status::Offline: return "NO CONNECTION";
        case Status::NoCurl: return "NO LIBCURL";
        case Status::NotInGame: return "NOT IN GAME";
        case Status::InGame: return "IN GAME";
    }
    return "";
}

// ---------------------------------------------------------------- drawing

void Pages::render(Screen& s) {
    events();
    s.clear();
    const Player* p = selected();
    switch (page_) {
        case Page::Home: drawHome(s); break;
        case Page::Allies: drawTeam(s, true); break;
        case Page::Enemies: drawTeam(s, false); break;
        case Page::Player1: if (p) drawPlayer1(s, *p); break;
        case Page::Player2: if (p) drawPlayer2(s, *p); break;
        case Page::Game: drawGame(s); break;
        case Page::History: drawHistory(s); break;
        case Page::Match: drawMatch(s); break;
        case Page::Champs: drawChamps(s); break;
        case Page::Mastery: drawMastery(s); break;
        case Page::Lp: drawLp(s); break;
        case Page::Watch: drawWatch(s); break;
        case Page::Status: drawStatus(s); break;
        case Page::Free: drawFree(s); break;
        case Page::Lookup: drawLookup(s); break;
    }
    // the scratchpad row: a message, what is typed, or what the plugin is doing
    std::string line;
    Color color = Color::White;
    if (std::chrono::steady_clock::now() < toastUntil_) {
        line = toast_;
        color = Color::Amber;
    } else if (!scratch_.empty()) {
        line = scratch_;
    } else if (clr_) {
        line = "CLR";
    } else if (snap_.waitingLimit) {
        line = "RIOT LIMIT, WAITING";
        color = Color::Amber;
    } else if (snap_.lookupBusy) {
        line = "LOOKING UP";
    } else if (snap_.status != Status::InGame && snap_.status != Status::NotInGame) {
        line = statusText();
        color = Color::Amber;
    } else if ((page_ == Page::Allies || page_ == Page::Enemies) && snap_.historyDone < snap_.historyTotal) {
        line = "HISTORY " + std::to_string(snap_.historyDone) + "/" + std::to_string(snap_.historyTotal);
    } else if (page_ == Page::Home) {
        line = statusText();
    }
    s.put(13, 0, cut(line, 24), color);
}

void Pages::drawHome(Screen& s) const {
    const Profile& me = snap_.me;
    s.putCentered(0, "LEAGUE");
    s.put(1, 1, cut(mcduText(me.riotId), 23), Color::White, true);
    if (me.loaded) {
        s.put(2, 0, rankLong(me.solo.tier, me.solo.division, me.solo.lp), me.solo.ranked() ? Color::Green : Color::Grey);
        s.putRight(2, pct(me.solo.wins, me.solo.losses), Color::Green);
        const LpInfo& lp = me.lp;
        if (lp.todayKnown && lp.todayWins + lp.todayLosses > 0)
            s.put(3, 1, "TODAY  " + std::to_string(lp.todayWins) + "W " + std::to_string(lp.todayLosses) + "L  " + signedNumber(lp.today) + "LP", Color::Green, true);
    } else {
        s.put(2, 0, "...", Color::Grey);
    }
    if (snap_.game) s.put(4, 0, "<LIVE GAME", Color::Green);
    s.putRight(4, "FREE>");
    s.put(6, 0, "<HISTORY");
    s.putRight(6, "CHAMPS>");
    s.put(8, 0, "<MASTERY");
    s.putRight(8, "LP>");
    s.put(10, 0, "<WATCH LIST");
    s.putRight(10, "STATUS>");
    s.put(11, 1, "NAME#TAG, / TYPES #", Color::White, true);
    s.put(12, 0, "<LOOK UP");
    s.putRight(12, "REFRESH>");
}

void Pages::drawTeam(Screen& s, bool allies) const {
    const std::vector<const Player*> team = side(allies);
    const Game* g = snap_.game ? &*snap_.game : nullptr;
    const int teamId = team.empty() ? 0 : team.front()->team;
    s.put(0, 0, teamId == 200 ? "RED" : "BLUE", teamId == 200 ? Color::Red : Color::Cyan);
    s.putCentered(0, allies ? "ALLIES" : "ENEMIES");
    if (g) s.putRight(0, gameClock(g->startMs, g->lengthS, g->readAt), Color::Green);
    const int pages = std::max(1, (static_cast<int>(team.size()) + kPerPage - 1) / kPerPage);
    const int page = std::min(sidePage_, pages - 1);
    for (int i = 0; i < kPerPage; ++i) {
        const size_t index = static_cast<size_t>(page * kPerPage + i);
        if (index >= team.size()) break;
        const Player& p = *team[index];
        const int row = 1 + 2 * i;
        const bool me = !snap_.me.riotId.empty() && p.riotId == snap_.me.riotId;
        s.put(row, 1, clip(playerName(p), 11), me ? Color::Green : Color::White, true);
        for (const Tag& tag : tags(p, g))
            if (!tag.shortName.empty()) {
                s.put(row, 13, tag.shortName, tag.color, true);
                break;
            }
        s.putRight(row, masteryShort(p), p.rankLoaded ? Color::Green : Color::Grey, true);
        s.put(row + 1, 0, champ(svc_.names().champion(p.champion), 9));
        if (p.bot) s.put(row + 1, 10, "--", Color::Grey);
        else if (!p.rankLoaded) s.put(row + 1, 10, "...", Color::Grey);
        else s.put(row + 1, 10, rankShort(p.solo.tier, p.solo.division, p.solo.lp), p.solo.ranked() ? Color::Green : Color::Grey);
        if (p.rankLoaded) s.putRight(row + 1, pct(p.solo.wins, p.solo.losses));
    }
    s.put(11, 1, "TEAM  " + averageRank(team) + "  " + averageWinRate(team), Color::White, true);
    if (pages > 1) s.putRight(11, std::to_string(page + 1) + "/" + std::to_string(pages) + " " + kUpDown + " ", Color::White, true);
    s.put(12, 0, "<GAME");
    s.putRight(12, allies ? "ENEMIES>" : "ALLIES>");
}

void Pages::drawPlayer1(Screen& s, const Player& p) const {
    const std::string name = svc_.names().champion(p.champion);
    s.putCentered(0, name.empty() ? "PLAYER" : champ(name, 18));
    s.putRight(0, "1/2");
    s.put(1, 1, "RIOT ID", Color::White, true);
    if (p.level > 0) s.putRight(1, "LVL " + std::to_string(p.level) + " ", p.level < 50 ? Color::Amber : Color::White, true);
    s.put(2, 0, cut(mcduText(p.riotId), 24), Color::Green);
    if (!p.rankLoaded) {
        s.put(4, 0, "...", Color::Grey);
    } else {
        s.put(3, 1, "SOLO/DUO", Color::White, true);
        if (p.solo.ranked()) s.putRight(3, std::to_string(p.solo.wins) + "W " + std::to_string(p.solo.losses) + "L ", Color::White, true);
        s.put(4, 0, rankLong(p.solo.tier, p.solo.division, p.solo.lp), p.solo.ranked() ? Color::Green : Color::Grey);
        s.putRight(4, pct(p.solo.wins, p.solo.losses), Color::Green);
        s.put(5, 1, "FLEX", Color::White, true);
        if (p.flex.ranked()) s.putRight(5, std::to_string(p.flex.wins) + "W " + std::to_string(p.flex.losses) + "L ", Color::White, true);
        s.put(6, 0, rankLong(p.flex.tier, p.flex.division, p.flex.lp), p.flex.ranked() ? Color::Green : Color::Grey);
        s.putRight(6, pct(p.flex.wins, p.flex.losses), Color::Green);
        s.put(7, 1, "SEEN BEFORE", Color::White, true);
        if (p.seen) {
            s.putRight(7, date(p.seen->when) + " ", Color::White, true);
            s.put(8, 0, rankLong(p.seen->tier, p.seen->division, p.seen->lp), Color::Cyan);
        } else {
            s.put(8, 0, "NEVER MET", Color::Grey);
        }
        s.put(9, 1, "MASTERY", Color::White, true);
        s.putRight(9, "SCORE ", Color::White, true);
        if (p.mastery.known && p.mastery.points > 0) s.put(10, 0, cut("M" + std::to_string(p.mastery.level) + "  " + big(p.mastery.points) + "  " + ago(p.mastery.lastPlay), 18), Color::Green);
        else if (p.mastery.known) s.put(10, 0, "NEVER PLAYED", Color::Amber);
        if (p.score >= 0) s.putRight(10, std::to_string(p.score), Color::Green);
        const Game* g = who_ == Who::Game && snap_.game ? &*snap_.game : nullptr;
        std::string line;
        for (const Tag& t : tags(p, g)) {
            const std::string next = line + (line.empty() ? "" : "  ") + t.longName;
            if (next.size() > 24) break;
            line = next;
        }
        s.put(11, 0, line, Color::Amber, true);
    }
    s.put(12, 0, "<RETURN");
    s.putRight(12, "HISTORY>");
}

void Pages::drawPlayer2(Screen& s, const Player& p) const {
    const std::string name = svc_.names().champion(p.champion);
    s.putCentered(0, name.empty() ? "PLAYER" : champ(name, 18));
    s.putRight(0, "2/2");
    const int n = static_cast<int>(p.recent.size());
    s.put(1, 1, "LAST " + std::to_string(n), Color::White, true);
    if (!p.historyLoaded) {
        s.put(2, 0, "...", Color::Grey);
    } else if (n == 0) {
        s.put(2, 0, "NO GAMES", Color::Grey);
    } else {
        int wins = 0;
        for (int i = 0; i < n && i < 12; ++i) {
            const GameStat& g = p.recent[static_cast<size_t>(i)];
            wins += g.win;
            s.put(2, i * 2, resultLetter(g), resultColor(g));
        }
        s.putRight(1, std::to_string(wins) + "W " + std::to_string(n - wins) + "L ", Color::White, true);
        if (!name.empty()) {
            s.put(3, 1, "ON " + champ(name, 9) + ", LAST " + std::to_string(n), Color::White, true);
            int games = 0, won = 0, k = 0, d = 0, a = 0;
            for (const GameStat& g : p.recent)
                if (g.champion == p.champion) {
                    ++games;
                    won += g.win;
                    k += g.kills;
                    d += g.deaths;
                    a += g.assists;
                }
            if (games == 0) {
                s.put(4, 0, "NO GAMES", Color::Amber);
            } else {
                s.put(4, 0, std::to_string(games) + (games == 1 ? " GAME  " : " GAMES  ") + pct(won, games - won), Color::Green);
                s.putRight(4, "KDA " + ratio(static_cast<double>(k + a) / std::max(d, 1)), Color::Green);
            }
        }
        std::map<std::string, int> roles;
        double cs = 0, minutes = 0;
        for (const GameStat& g : p.recent) {
            const std::string r = role(g.position);
            if (!r.empty()) ++roles[r];
            cs += g.cs;
            minutes += g.durationS / 60.0;
        }
        s.put(5, 1, "ROLE", Color::White, true);
        s.putRight(5, "CS/MIN ", Color::White, true);
        if (!roles.empty()) {
            const auto top = std::max_element(roles.begin(), roles.end(), [](const auto& x, const auto& y) { return x.second < y.second; });
            s.put(6, 0, top->first + " " + std::to_string(100 * top->second / n) + "%", Color::Green);
        }
        if (minutes > 0) s.putRight(6, ratio(cs / minutes), Color::Green);
    }
    s.put(7, 1, "SPELLS", Color::White, true);
    if (p.spell1) s.put(8, 0, cut(svc_.names().spell(p.spell1) + " " + svc_.names().spell(p.spell2), 24), Color::Green);
    else s.put(8, 0, "--", Color::Grey);
    s.put(9, 1, "KEYSTONE", Color::White, true);
    const std::string rune = p.keystone ? svc_.names().rune(p.keystone) : "";
    if (!rune.empty()) s.put(10, 0, cut(rune, 24), Color::Green);
    else s.put(10, 0, "--", Color::Grey);
    const Game* g = who_ == Who::Game && snap_.game ? &*snap_.game : nullptr;
    const auto [mate, together] = premade(p, g);
    if (mate && together >= 2) {
        s.put(11, 1, "DUO", Color::Magenta, true);
        s.put(11, 5, clip(playerName(*mate), 12) + " " + std::to_string(together) + "/" + std::to_string(n), Color::Magenta, true);
    } else if (g) {
        s.put(11, 1, p.historyLoaded ? "NO DUO" : "...", Color::Grey, true);
    }
    s.put(12, 0, "<RETURN");
    s.putRight(12, "RANK>");
}

void Pages::drawGame(Screen& s) const {
    if (!snap_.game) return;
    const Game& g = *snap_.game;
    s.put(0, 0, g.myTeam == 200 ? "RED" : "BLUE", g.myTeam == 200 ? Color::Red : Color::Cyan);
    s.putCentered(0, queueName(g.queue));
    s.putRight(0, gameClock(g.startMs, g.lengthS, g.readAt), Color::Green);
    const std::vector<const Player*> allies = side(true), enemies = side(false);
    s.put(1, 1, "ALLIES", Color::Cyan, true);
    s.putCentered(1, "RANK", Color::White, true);
    s.putRight(1, "ENEMIES ", Color::Red, true);
    s.put(2, 0, averageRank(allies), Color::Cyan);
    s.putRight(2, averageRank(enemies), Color::Red);
    s.putCentered(3, "WIN RATE  MASTERY", Color::White, true);
    s.put(4, 0, averageWinRate(allies) + "  " + teamMastery(allies), Color::Cyan);
    s.putRight(4, teamMastery(enemies) + "  " + averageWinRate(enemies), Color::Red);
    s.putCentered(5, "BANS", Color::White, true);
    std::vector<int> mine, theirs;
    for (const auto& [id, team] : g.bans) (team == g.myTeam ? mine : theirs).push_back(id);
    if (mine.empty() && theirs.empty()) s.putCentered(6, "NO BANS", Color::Grey);
    for (size_t i = 0; i < 5; ++i) {
        if (i < mine.size()) s.put(6 + static_cast<int>(i), 0, champ(svc_.names().champion(mine[i]), 11), Color::Cyan);
        if (i < theirs.size()) s.putRight(6 + static_cast<int>(i), champ(svc_.names().champion(theirs[i]), 11), Color::Red);
    }
    s.put(12, 0, "<ALLIES");
    s.putRight(12, "ENEMIES>");
}

void Pages::drawHistory(Screen& s) const {
    const std::vector<MatchView>& games = snap_.me.games;
    const int n = std::min(static_cast<int>(games.size()), kHistory);
    const int pages = std::max(1, (n + kPerPage - 1) / kPerPage);
    const int page = std::min(histPage_, pages - 1);
    s.putCentered(0, "HISTORY");
    s.putRight(0, std::to_string(page + 1) + "/" + std::to_string(pages));
    if (!snap_.me.loaded) s.put(2, 0, "...", Color::Grey);
    else if (n == 0) s.put(2, 0, "NO GAMES", Color::Grey);
    for (int i = 0; i < kPerPage; ++i) {
        const int index = page * kPerPage + i;
        if (index >= n) break;
        const GameStat& g = games[static_cast<size_t>(index)].mine;
        s.put(1 + 2 * i, 1, cut(queueName(g.queue) + "  " + ago(g.endMs), 23), Color::Grey, true);
        s.put(2 + 2 * i, 0, resultLetter(g), resultColor(g));
        s.put(2 + 2 * i, 2, champ(svc_.names().champion(g.champion), 9));
        s.put(2 + 2 * i, 12, kda(g.kills, g.deaths, g.assists), Color::Green);
        s.putRight(2 + 2 * i, std::to_string(g.durationS / 60) + "M");
    }
    if (pages > 1) s.put(11, 1, std::string(kUpDown) + " MORE", Color::White, true);
    s.put(12, 0, "<RETURN");
}

void Pages::drawMatch(Screen& s) const {
    if (match_ < 0 || match_ >= static_cast<int>(snap_.me.games.size())) return;
    const MatchView& v = snap_.me.games[static_cast<size_t>(match_)];
    const bool foes = matchPage_ == 1;
    s.putCentered(0, foes ? "THEIR TEAM" : "YOUR TEAM");
    s.putRight(0, std::to_string(matchPage_ + 1) + "/2");
    const GameStat& g = v.mine;
    const std::string minutes = std::to_string(g.durationS / 60) + "M";
    s.put(1, 1, g.remake ? "REMAKE" : (g.win ? "WIN " : "LOSS ") + minutes, resultColor(g), true);
    s.put(1, 10, "KDA", Color::White, true);
    s.putRight(1, "CS ", Color::White, true);
    int i = 0;
    for (const MatchLine& l : v.lines) {
        if ((l.team == g.team) == foes || i >= 5) continue;
        s.put(2 + 2 * i, 1, clip(nameOnly(l.riotId), 16), l.me ? Color::Green : Color::White, true);
        if (const std::string r = role(l.position); !r.empty()) s.putRight(2 + 2 * i, r + " ", Color::White, true);
        s.put(3 + 2 * i, 0, champ(svc_.names().champion(l.champion), 9));
        s.put(3 + 2 * i, 10, kda(l.kills, l.deaths, l.assists), Color::Green);
        s.putRight(3 + 2 * i, std::to_string(l.cs));
        ++i;
    }
    if (v.lines.empty()) s.put(3, 0, "NO SCOREBOARD", Color::Grey);
    s.put(12, 0, "<RETURN");
    s.putRight(12, foes ? "YOUR TEAM>" : "THEIR TEAM>");
}

void Pages::drawChamps(Screen& s) const {
    struct Line {
        int champion = 0, games = 0, wins = 0, k = 0, d = 0, a = 0, cs = 0;
        double minutes = 0;
        std::map<std::string, int> roles;
    };
    std::map<int, Line> by;
    int total = 0;
    for (const MatchView& v : snap_.me.games) {
        const GameStat& g = v.mine;
        if (g.remake) continue;
        ++total;
        Line& l = by[g.champion];
        l.champion = g.champion;
        ++l.games;
        l.wins += g.win;
        l.k += g.kills;
        l.d += g.deaths;
        l.a += g.assists;
        l.cs += g.cs;
        l.minutes += g.durationS / 60.0;
        if (const std::string r = role(g.position); !r.empty()) ++l.roles[r];
    }
    std::vector<Line> lines;
    for (auto& [id, l] : by) lines.push_back(l);
    std::sort(lines.begin(), lines.end(), [](const Line& a, const Line& b) { return a.games != b.games ? a.games > b.games : a.wins > b.wins; });
    s.putCentered(0, "CHAMPIONS");
    s.putRight(0, std::to_string(total) + "G");
    s.put(1, 1, "LAST " + std::to_string(total) + " GAMES", Color::White, true);
    s.putRight(1, "KDA ", Color::White, true);
    if (!snap_.me.loaded) s.put(2, 0, "...", Color::Grey);
    else if (lines.empty()) s.put(2, 0, "NO GAMES", Color::Grey);
    for (size_t i = 0; i < lines.size() && i < 5; ++i) {
        const Line& l = lines[i];
        const int row = 2 + 2 * static_cast<int>(i);
        s.put(row, 0, champ(svc_.names().champion(l.champion), 9));
        s.put(row, 10, std::to_string(l.games) + "G");
        s.put(row, 14, pct(l.wins, l.games - l.wins), Color::Green);
        s.putRight(row, ratio(static_cast<double>(l.k + l.a) / std::max(l.d, 1)), Color::Green);
        std::string info;
        if (!l.roles.empty()) info = std::max_element(l.roles.begin(), l.roles.end(), [](const auto& x, const auto& y) { return x.second < y.second; })->first + "  ";
        if (l.minutes > 0) info += ratio(l.cs / l.minutes) + " CS/MIN";
        s.put(row + 1, 1, info, Color::Grey, true);
    }
    s.put(12, 0, "<RETURN");
}

void Pages::drawMastery(Screen& s) const {
    const std::vector<TopMastery>& top = snap_.me.top;
    const int pages = std::max(1, (static_cast<int>(top.size()) + kPerPage - 1) / kPerPage);
    const int page = std::min(mastPage_, pages - 1);
    s.putCentered(0, "MASTERY");
    s.putRight(0, std::to_string(page + 1) + "/" + std::to_string(pages));
    if (snap_.me.score >= 0) s.put(1, 1, "SCORE " + std::to_string(snap_.me.score), Color::White, true);
    s.putRight(1, "POINTS ", Color::White, true);
    if (!snap_.me.loaded) s.put(2, 0, "...", Color::Grey);
    else if (top.empty()) s.put(2, 0, "NONE", Color::Grey);
    for (int i = 0; i < kPerPage; ++i) {
        const size_t index = static_cast<size_t>(page * kPerPage + i);
        if (index >= top.size()) break;
        const TopMastery& m = top[index];
        s.put(2 + 2 * i, 0, champ(svc_.names().champion(m.champion), 9));
        s.put(2 + 2 * i, 10, "M" + std::to_string(m.level), Color::Green);
        s.putRight(2 + 2 * i, big(m.points), Color::Green);
        if (m.lastPlay > 0) s.put(3 + 2 * i, 1, "PLAYED " + ago(m.lastPlay), Color::Grey, true);
    }
    s.put(12, 0, "<RETURN");
}

void Pages::drawLp(Screen& s) const {
    const Profile& me = snap_.me;
    const Rank& r = me.solo;
    const LpInfo& lp = me.lp;
    s.putCentered(0, "LP");
    s.put(1, 1, "SOLO/DUO", Color::White, true);
    s.putRight(1, "TODAY ", Color::White, true);
    if (!me.loaded) {
        s.put(2, 0, "...", Color::Grey);
        s.put(12, 0, "<RETURN");
        return;
    }
    s.put(2, 0, rankLong(r.tier, r.division, r.lp), r.ranked() ? Color::Green : Color::Grey);
    if (lp.todayKnown) s.putRight(2, signedNumber(lp.today), lp.today >= 0 ? Color::Green : Color::Red);
    const std::string next = r.ranked() ? nextDivision(r.tier, r.division) : "";
    s.put(3, 1, next.empty() ? "TO NEXT" : "TO " + next, Color::White, true);
    s.putRight(3, "AVG GAIN ", Color::White, true);
    const int need = next.empty() ? 0 : std::max(100 - r.lp, 0);
    s.put(4, 0, next.empty() ? "--" : std::to_string(need) + "LP", next.empty() ? Color::Grey : Color::Cyan);
    if (lp.avgWin > 0 || lp.avgLoss > 0) s.putRight(4, "+" + std::to_string(lp.avgWin) + "/-" + std::to_string(lp.avgLoss), Color::Green);
    else s.putRight(4, "--", Color::Grey);
    s.put(5, 1, "WINS NEEDED", Color::White, true);
    s.putRight(5, "STREAK ", Color::White, true);
    if (!next.empty() && lp.avgWin > 0) s.put(6, 0, std::to_string((need + lp.avgWin - 1) / lp.avgWin), Color::Cyan);
    else s.put(6, 0, "--", Color::Grey);
    if (!lp.streak.empty()) s.putRight(6, lp.streak, lp.streak[0] == 'W' ? Color::Green : Color::Red);
    else s.putRight(6, "--", Color::Grey);
    s.put(7, 1, "LAST GAMES", Color::White, true);
    if (lp.last.empty()) s.put(8, 0, "--", Color::Grey);
    for (size_t i = 0; i < lp.last.size() && i < 5; ++i) s.put(8, static_cast<int>(i) * 4, signedNumber(lp.last[i]), lp.last[i] >= 0 ? Color::Green : Color::Red);
    s.put(9, 1, "TODAY", Color::White, true);
    s.putRight(9, "SEASON ", Color::White, true);
    if (lp.todayKnown) s.put(10, 0, std::to_string(lp.todayWins) + "W " + std::to_string(lp.todayLosses) + "L", Color::Green);
    else s.put(10, 0, "--", Color::Grey);
    if (r.ranked()) s.putRight(10, std::to_string(r.wins) + "W " + std::to_string(r.losses) + "L", Color::Green);
    s.put(11, 1, "FROM YOUR LAST GAMES", Color::Grey, true);
    s.put(12, 0, "<RETURN");
}

void Pages::drawWatch(Screen& s) const {
    s.putCentered(0, "WATCH LIST");
    s.putRight(0, "1/1");
    if (snap_.watch.empty()) s.put(2, 0, "NOBODY YET", Color::Grey);
    for (size_t i = 0; i < snap_.watch.size() && i < kWatchMax; ++i) {
        const Watched& w = snap_.watch[i];
        const int row = 1 + 2 * static_cast<int>(i);
        s.put(row, 1, clip(nameOnly(w.riotId), 16), Color::White, true);
        if (w.inGame) s.putRight(row, "IN GAME ", Color::Green, true);
        if (!w.checked) {
            s.put(row + 1, 0, "...", Color::Grey);
        } else if (!w.found) {
            s.put(row + 1, 0, "NOT FOUND", Color::Grey);
        } else {
            s.put(row + 1, 0, rankShort(w.solo.tier, w.solo.division, w.solo.lp), w.solo.ranked() ? Color::Green : Color::Grey);
            if (w.inGame) {
                s.put(row + 1, 10, champ(svc_.names().champion(w.champion), 8));
                s.putRight(row + 1, gameClock(w.startMs, w.lengthS, w.readAt), Color::Green);
            }
        }
    }
    s.put(11, 1, "CLR THEN KEY: REMOVE", Color::White, true);
    s.put(12, 0, "<ADD");
    s.putRight(12, "REFRESH>");
}

void Pages::drawStatus(Screen& s) const {
    const ServerStatus& st = snap_.server;
    s.putCentered(0, "SERVER STATUS");
    s.put(1, 1, snap_.region, Color::White, true);
    if (st.loaded) s.putRight(1, "CHECKED " + ago(st.checked * 1000) + " ", Color::White, true);
    if (!st.loaded) s.put(2, 0, "...", Color::Grey);
    else if (st.notices.empty()) s.put(2, 0, "NO ISSUES", Color::Green);
    int row = 2;
    for (const Notice& n : st.notices) {
        if (row > 10) break;
        s.put(row++, 0, n.kind, Color::Amber);
        s.put(row++, 1, when(n.when), Color::White, true);
        int lines = 0;
        for (const std::string& line : wrap(n.text, 23)) {
            if (row > 11 || ++lines > 4) break;
            s.put(row++, 1, line, Color::White, true);
        }
    }
    s.put(12, 0, "<RETURN");
    s.putRight(12, "REFRESH>");
}

void Pages::drawFree(Screen& s) const {
    s.putCentered(0, "FREE CHAMPIONS");
    if (!snap_.freeLoaded) {
        s.put(2, 0, "...", Color::Grey);
    } else {
        std::vector<std::string> names;
        for (int id : snap_.freeChampions) names.push_back(svc_.names().champion(id));
        std::sort(names.begin(), names.end());
        for (size_t i = 0; i < names.size() && i < 20; ++i) {
            const int row = 1 + static_cast<int>(i / 2);
            if (i % 2 == 0) s.put(row, 0, champ(names[i], 11), Color::Cyan);
            else s.putRight(row, champ(names[i], 11), Color::Cyan);
        }
    }
    s.put(11, 1, "THIS WEEK", Color::Grey, true);
    s.put(12, 0, "<RETURN");
}

void Pages::drawLookup(Screen& s) const {
    s.putCentered(0, "LOOK UP");
    s.put(1, 1, "RECENT", Color::White, true);
    if (snap_.recent.empty()) s.put(2, 0, "NONE YET", Color::Grey);
    for (size_t i = 0; i < snap_.recent.size() && i < kRecentMax; ++i) s.put(2 + 2 * static_cast<int>(i), 0, "<" + cut(mcduText(snap_.recent[i]), 23));
    s.put(11, 1, "NAME#TAG, / TYPES #", Color::White, true);
    s.put(12, 0, "<LOOK UP");
}

// ---------------------------------------------------------------- keys

void Pages::onKey(Key key) {
    events();
    const bool inGame = snap_.game.has_value();
    // typing: letters, digits, space; "/" types "#" (the MCDU has no # key)
    char typed = 0;
    if (key >= Key::A && key <= Key::Z) typed = static_cast<char>('A' + (static_cast<int>(key) - static_cast<int>(Key::A)));
    else if (key >= Key::D1 && key <= Key::D9) typed = static_cast<char>('1' + (static_cast<int>(key) - static_cast<int>(Key::D1)));
    else if (key == Key::D0) typed = '0';
    else if (key == Key::Space) typed = ' ';
    else if (key == Key::Slash) typed = '#';
    else if (key == Key::Dot) typed = '.';
    if (typed) {
        if (scratch_.size() < 24) scratch_ += typed;
        toastUntil_ = {};
        clr_ = false;
        return;
    }
    if (key == Key::Clr) {
        if (!scratch_.empty()) {
            scratch_.pop_back();
            toastUntil_ = {};
        } else {
            clr_ = !clr_;
        }
        return;
    }
    if (key == Key::Brt || key == Key::Dim || key == Key::Blank1 || key == Key::Blank2) return;
    switch (key) {  // the page keys
        case Key::Init: return go(Page::Home);
        case Key::Dir: return go(Page::Lookup);
        case Key::Data: histPage_ = 0; return go(Page::History);
        case Key::Perf: return go(Page::Champs);
        case Key::Rad: mastPage_ = 0; return go(Page::Mastery);
        case Key::Fuel: return go(Page::Lp);
        case Key::Sec: return go(Page::Watch);
        case Key::Atc: svc_.wantServerStatus(false); return go(Page::Status);
        case Key::Airport: svc_.wantFreeChampions(); return go(Page::Free);
        case Key::Fpln:
            if (!inGame) return say("NOT IN GAME");
            sidePage_ = 0;
            return go(page_ == Page::Allies ? Page::Enemies : Page::Allies);
        case Key::Prog:
            if (!inGame) return say("NOT IN GAME");
            return go(Page::Game);
        default: break;
    }
    const int lsk = key >= Key::L1 && key <= Key::L5 ? static_cast<int>(key) - static_cast<int>(Key::L1) : -1;
    const int rsk = key >= Key::R1 && key <= Key::R5 ? static_cast<int>(key) - static_cast<int>(Key::R1) : -1;
    const bool arrow = key == Key::UpArrow || key == Key::DownArrow || key == Key::LeftArrow || key == Key::RightArrow;
    switch (page_) {
        case Page::Home:
            switch (key) {
                case Key::L2: if (!inGame) return say("NOT IN GAME"); sidePage_ = 0; return go(Page::Allies);
                case Key::R2: svc_.wantFreeChampions(); return go(Page::Free);
                case Key::L3: histPage_ = 0; return go(Page::History);
                case Key::R3: return go(Page::Champs);
                case Key::L4: mastPage_ = 0; return go(Page::Mastery);
                case Key::R4: return go(Page::Lp);
                case Key::L5: return go(Page::Watch);
                case Key::R5: svc_.wantServerStatus(false); return go(Page::Status);
                case Key::L6: return startLookup(scratch_);
                case Key::R6: svc_.refresh(); return say("UPDATING");
                default: break;
            }
            break;
        case Page::Allies:
        case Page::Enemies: {
            const std::vector<const Player*> team = side(page_ == Page::Allies);
            const int pages = std::max(1, (static_cast<int>(team.size()) + kPerPage - 1) / kPerPage);
            if (lsk >= 0 || rsk >= 0) {
                const size_t index = static_cast<size_t>(std::min(sidePage_, pages - 1) * kPerPage + std::max(lsk, rsk));
                if (index < team.size() && !team[index]->bot && !team[index]->puuid.empty()) {
                    selPuuid_ = team[index]->puuid;
                    who_ = Who::Game;
                    back_ = page_;
                    go(lsk >= 0 ? Page::Player1 : Page::Player2);
                }
                return;
            }
            if (key == Key::L6) return go(Page::Game);
            if (key == Key::R6) {
                sidePage_ = 0;
                return go(page_ == Page::Allies ? Page::Enemies : Page::Allies);
            }
            if (key == Key::DownArrow) { sidePage_ = (sidePage_ + 1) % pages; return; }
            if (key == Key::UpArrow) { sidePage_ = (sidePage_ + pages - 1) % pages; return; }
            break;
        }
        case Page::Player1:
        case Page::Player2:
            if (key == Key::L6) {
                Page to = back_;
                if (who_ == Who::Game && !inGame) to = Page::Home;
                return go(to);
            }
            if (key == Key::R6 || key == Key::LeftArrow || key == Key::RightArrow) return go(page_ == Page::Player1 ? Page::Player2 : Page::Player1);
            break;
        case Page::Game:
            if (key == Key::L6) return go(Page::Allies);
            if (key == Key::R6) return go(Page::Enemies);
            break;
        case Page::History: {
            const int n = std::min(static_cast<int>(snap_.me.games.size()), kHistory);
            const int pages = std::max(1, (n + kPerPage - 1) / kPerPage);
            if (lsk >= 0) {
                const int index = std::min(histPage_, pages - 1) * kPerPage + lsk;
                if (index < n) {
                    match_ = index;
                    matchPage_ = 0;
                    go(Page::Match);
                }
                return;
            }
            if (arrow) { histPage_ = (histPage_ + 1) % pages; return; }
            if (key == Key::L6) return go(Page::Home);
            break;
        }
        case Page::Match:
            if (key == Key::L6) return go(Page::History);
            if (key == Key::R6 || key == Key::LeftArrow || key == Key::RightArrow) { matchPage_ = 1 - matchPage_; return; }
            break;
        case Page::Mastery: {
            const int pages = std::max(1, (static_cast<int>(snap_.me.top.size()) + kPerPage - 1) / kPerPage);
            if (key == Key::UpArrow || key == Key::DownArrow) { mastPage_ = (mastPage_ + 1) % pages; return; }
            if (key == Key::L6) return go(Page::Home);
            break;
        }
        case Page::Watch:
            if (lsk >= 0) {
                if (static_cast<size_t>(lsk) >= snap_.watch.size()) return;
                if (clr_) {
                    clr_ = false;
                    const std::string gone = svc_.removeWatch(static_cast<size_t>(lsk));
                    if (!gone.empty()) say(cut(nameOnly(gone), 16) + " REMOVED");
                    return;
                }
                return startLookup(snap_.watch[static_cast<size_t>(lsk)].riotId);
            }
            if (key == Key::L6) {
                std::string id = scratch_;
                while (!id.empty() && id.back() == ' ') id.pop_back();
                switch (svc_.addWatch(id)) {
                    case AddWatch::Added: scratch_.clear(); return say("ADDED");
                    case AddWatch::Full: return say("LIST FULL");
                    case AddWatch::Already: return say("ALREADY ON THE LIST");
                    case AddWatch::Bad: return say("TYPE NAME#TAG FIRST");
                }
                return;
            }
            if (key == Key::R6) { svc_.refreshWatch(); return say("UPDATING"); }
            break;
        case Page::Lookup:
            if (lsk >= 0) {
                if (static_cast<size_t>(lsk) < snap_.recent.size()) startLookup(snap_.recent[static_cast<size_t>(lsk)]);
                return;
            }
            if (key == Key::L6) return startLookup(scratch_);
            break;
        case Page::Status:
            if (key == Key::L6) return go(Page::Home);
            if (key == Key::R6) { svc_.wantServerStatus(true); return say("UPDATING"); }
            break;
        case Page::Champs:
        case Page::Lp:
        case Page::Free:
            if (key == Key::L6) return go(Page::Home);
            break;
    }
    if ((key >= Key::L1 && key <= Key::L6) || (key >= Key::R1 && key <= Key::R6)) return;
    say("NOT USED");
}

}  // namespace league
