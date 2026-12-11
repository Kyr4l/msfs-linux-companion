// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "Pages.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <limits>
#include <map>

namespace league {

using lr::mcdu::Color;
using lr::mcdu::Key;
using lr::mcdu::Screen;

namespace {
constexpr int kPerPage = 5;
constexpr int kSummonersRift = 11;  // Riot's mapId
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

// G2, M, GM: the rank without LP, for the team lists (3 characters at most)
std::string rankTier(const std::string& tier, const std::string& div) {
    if (tier.empty()) return "UNR";
    std::string t = tier == "GRANDMASTER" ? "GM" : tier.substr(0, 1);
    if (!apex(tier)) t += std::to_string(division(div));
    return t;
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

// When a game was played: 4H AGO, 6D AGO, then its date (6 APR, APR 2025 after 300 days).
std::string played(int64_t ms) {
    if (ms <= 0) return "";
    const int64_t s = std::time(nullptr) - ms / 1000;
    if (s < 14 * 86400) return ago(ms);
    if (s < 300 * 86400) return date(ms / 1000);
    const std::time_t t = ms / 1000;
    std::tm tm{};
    localtime_r(&t, &tm);
    return std::string(kMonths[tm.tm_mon]) + " " + std::to_string(tm.tm_year + 1900);
}

Color gameColor(const ChampGame& g) { return g.remake ? Color::Grey : g.win ? Color::Green : Color::Red; }
const char* gameLetter(const ChampGame& g) { return g.remake ? "R" : g.win ? "W" : "L"; }

// Moving through a long list: up / down one page, left / right ten pages.
int turnPage(int page, int pages, Key key) {
    if (key == Key::UpArrow) return (page + pages - 1) % pages;
    if (key == Key::DownArrow) return (page + 1) % pages;
    if (key == Key::LeftArrow) return std::max(0, page - 10);
    if (key == Key::RightArrow) return std::min(pages - 1, page + 10);
    return page;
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

const char* const kModeNames[kModes] = {"LAST 20", "30 DAYS", "SEASON", "ALL"};
const char* const kPositionNames[5] = {"TOP", "JUNGLE", "MID", "ADC", "SUPPORT"};
const char* const kRoleShort[5] = {"TOP", "JGL", "MID", "ADC", "SUP"};
constexpr int kSupport = 4;

int partnerOf(int position) {  // as the service counts lane partners
    static const int kPartner[5] = {1, 2, 1, 4, 3};
    return position >= 0 && position < 5 ? kPartner[position] : -1;
}

std::string thousands(double v) {  // 4100 -> 4.1K
    char buf[32];
    if (v >= 1000) std::snprintf(buf, sizeof buf, "%.1fK", v / 1000);
    else std::snprintf(buf, sizeof buf, "%.0f", v);
    return buf;
}

std::string percent(double fraction) { return std::to_string(static_cast<int>(std::lround(100 * fraction))) + "%"; }

Color rateColor(int wins, int games) { return games > 0 && wins * 2 >= games ? Color::Green : Color::Amber; }

// Riot IDs do not care about case
bool sameId(const std::string& a, const std::string& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return std::toupper(static_cast<unsigned char>(x)) == std::toupper(static_cast<unsigned char>(y)); });
}

std::string playerName(const Player& p) { return p.bot ? "BOT" : nameOnly(p.riotId); }

// M7 312K when it fits in `width`, else the points alone
std::string masteryShort(const Player& p, size_t width = 7) {
    if (!p.rankLoaded) return "...";
    if (!p.mastery.known) return "";
    const std::string s = "M" + std::to_string(p.mastery.level) + " " + big(p.mastery.points);
    return s.size() <= width ? s : big(p.mastery.points);
}

Color resultColor(const GameStat& g) { return g.remake ? Color::Grey : g.win ? Color::Green : Color::Red; }
const char* resultLetter(const GameStat& g) { return g.remake ? "R" : g.win ? "W" : "L"; }

// ---- premades: teammates in at least 2 of the recent games, read from either player's history (the same games, but one of them
// may be loaded first, or have played more since). Players linked that way form a group: DUO, TRIO, PRE4, PRE5; two duos on a team
// are DUO1 and DUO2, so it shows who goes with whom.
constexpr int kTogether = 2;

int gamesWith(const Player& p, const Player& q) {  // p's recent games with q on p's team
    int n = 0;
    for (const GameStat& s : p.recent) n += std::find(s.mates.begin(), s.mates.end(), q.puuid) != s.mates.end();
    return n;
}

int together(const Player& p, const Player& q) {
    if (&p == &q || p.team != q.team || p.puuid.empty() || q.puuid.empty() || p.puuid == q.puuid) return 0;
    return std::max(gamesWith(p, q), gamesWith(q, p));
}

struct Premade {
    std::string shortName, longName;  // DUO1 / DUO 1
    const Player* mate = nullptr;     // the one played with most
    int games = 0, of = 0;            // games together, of that many recent ones
};

std::map<const Player*, Premade> premades(const Game* g) {
    std::map<const Player*, Premade> out;
    if (!g) return out;
    const size_t n = g->players.size();
    std::vector<size_t> group(n);
    for (size_t i = 0; i < n; ++i) group[i] = i;
    const auto root = [&](size_t i) {
        while (group[i] != i) i = group[i] = group[group[i]];
        return i;
    };
    for (size_t i = 0; i < n; ++i)
        for (size_t j = i + 1; j < n; ++j)
            if (together(g->players[i], g->players[j]) >= kTogether) group[root(j)] = root(i);
    std::map<size_t, std::vector<size_t>> groups;  // by root, in the order of the game's players
    for (size_t i = 0; i < n; ++i) groups[root(i)].push_back(i);
    std::map<int, std::map<int, int>> counts;  // team -> size -> groups of that size
    for (const auto& [r, members] : groups)
        if (members.size() >= 2) ++counts[g->players[members.front()].team][static_cast<int>(members.size())];
    std::map<int, std::map<int, int>> numbered;
    for (const auto& [r, members] : groups) {
        if (members.size() < 2) continue;
        const int size = static_cast<int>(members.size()), team = g->players[members.front()].team;
        std::string shortName = size == 2 ? "DUO" : size == 3 ? "TRIO" : "PRE" + std::to_string(size);
        std::string longName = size == 2 ? "DUO" : size == 3 ? "TRIO" : "PREMADE " + std::to_string(size);
        if (counts[team][size] > 1) {
            const std::string k = std::to_string(++numbered[team][size]);
            shortName = shortName.size() < 4 ? shortName + k : shortName;
            longName += " " + k;
        }
        for (size_t i : members) {
            const Player& p = g->players[i];
            Premade& pm = out[&p];
            pm.shortName = shortName;
            pm.longName = longName;
            for (size_t j : members) {
                const Player& q = g->players[j];
                const int t = together(p, q);
                if (&q != &p && t > pm.games) {
                    pm.mate = &q;
                    pm.games = t;
                    pm.of = static_cast<int>(gamesWith(p, q) >= gamesWith(q, p) ? p.recent.size() : q.recent.size());
                }
            }
        }
    }
    return out;
}

// ---- roles: Riot's live game has none. Guessed per team, the best of the 120 ways to give out the five roles:
// - Smite: the jungler, always; without it never, unless nobody has it.
// - the role the champion is played in, from every kept game (both teams), when it was seen in 5 games or more;
// - the player's recent games: above all on the champion played now;
// - the other spells, only to break a tie: they say little (Ignite goes anywhere, top laners take Ghost or Ignite as often as
//   Teleport, supports Heal, Exhaust or Ignite, ADCs mostly Barrier).
constexpr int kSpellExhaust = 3, kSpellGhost = 6, kSpellHeal = 7, kSpellSmite = 11, kSpellTeleport = 12, kSpellBarrier = 21;
constexpr int kChampionSeen = 5;  // games a champion needs before its usual role counts
using ChampRoles = std::map<int, std::array<int, 5>>;

int positionOf(const std::string& position) {  // 0 TOP, 1 JUNGLE, 2 MID, 3 ADC, 4 SUPPORT, -1
    static const char* const names[5] = {"TOP", "JUNGLE", "MIDDLE", "BOTTOM", "UTILITY"};
    for (int i = 0; i < 5; ++i)
        if (position == names[i]) return i;
    return -1;
}

int roleScore(const Player& p, int role, const ChampRoles* champRoles) {
    const auto has = [&p](int spell) { return p.spell1 == spell || p.spell2 == spell; };
    int score = 0;
    if (has(kSpellSmite)) score += role == 1 ? 1000 : -1000;
    else if (role == 1) score -= 100;
    if (champRoles) {
        if (const auto it = champRoles->find(p.champion); it != champRoles->end()) {
            int games = 0;
            for (int n : it->second) games += n;
            if (games >= kChampionSeen) score += 20 * it->second[static_cast<size_t>(role)] / games;
        }
    }
    for (const GameStat& g : p.recent)
        if (positionOf(g.position) == role) score += g.champion == p.champion ? 4 : 1;
    if (role == 3) score += 2 * has(kSpellBarrier) + has(kSpellHeal);
    if (role == 4) score += has(kSpellExhaust) + has(kSpellHeal);
    if (role == 0) score += has(kSpellTeleport) + has(kSpellGhost);
    return score;
}

// The guessed role of each of the five (same order), or nothing when it is not a team of five.
std::vector<int> guessRoles(const std::vector<const Player*>& team, const ChampRoles* champRoles) {
    if (team.size() != 5) return {};
    int score[5][5];
    for (int i = 0; i < 5; ++i)
        for (int r = 0; r < 5; ++r) score[i][r] = roleScore(*team[static_cast<size_t>(i)], r, champRoles);
    std::array<int, 5> roles{0, 1, 2, 3, 4}, best = roles;
    int bestSum = std::numeric_limits<int>::min();
    do {  // a tie keeps the first: Riot's own order
        int sum = 0;
        for (int i = 0; i < 5; ++i) sum += score[i][roles[static_cast<size_t>(i)]];
        if (sum > bestSum) {
            bestSum = sum;
            best = roles;
        }
    } while (std::next_permutation(roles.begin(), roles.end()));
    return {best.begin(), best.end()};
}

int onChampion(const Player& p) {
    return static_cast<int>(std::count_if(p.recent.begin(), p.recent.end(), [&](const GameStat& s) { return s.champion == p.champion; }));
}

struct Tag {
    std::string shortName, longName;
    Color color;
    bool premade = false;
};

std::vector<Tag> tags(const Player& p, const Game* g) {
    std::vector<Tag> out;  // most important first: the first shows on the name line
    if (const auto all = premades(g); all.count(&p)) out.push_back({all.at(&p).shortName, all.at(&p).longName, Color::Magenta, true});
    if (p.mastery.known && p.mastery.points == 0) out.push_back({"1ST", "1ST TIME", Color::Amber});
    if (p.level > 0 && p.level < 50) out.push_back({"LOW", "LOW LEVEL", Color::Amber});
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

void Pages::startLookup(const std::string& id) {
    const size_t hash = id.find('#');
    if (hash == std::string::npos || hash == 0 || hash + 1 >= id.size()) return say("NO RIOT ID");
    svc_.lookup(id);
    lookupFrom_ = page_;
    myLookup_ = true;
}

void Pages::toggleWatch(const std::string& riotId) {
    if (svc_.removeWatch(riotId)) return say(cut(nameOnly(riotId), 14) + " REMOVED");
    switch (svc_.addWatch(riotId)) {
        case AddWatch::Added: return say("ADDED TO WATCH LIST");
        case AddWatch::Full: return say("WATCH LIST FULL");
        case AddWatch::Already: return say("ALREADY ON THE LIST");
        case AddWatch::Bad: return say("NO RIOT ID");
    }
}

// The PLAYERS page's lists: 0 your team in your last game, 1 the other team, 2 who you played with most, 3 profiles opened.
std::vector<Pages::Listed> Pages::listed() const {
    std::vector<Listed> out;
    if (playersView_ <= 1) {
        if (snap_.me.games.empty()) return out;
        const MatchView& v = snap_.me.games.front();
        for (const MatchLine& l : v.lines) {
            if (l.me || (l.team == v.mine.team) != (playersView_ == 0) || out.size() >= static_cast<size_t>(kPerPage)) continue;
            out.push_back({l.riotId, l.puuid, role(l.position), "", l.champion});
        }
    } else if (playersView_ == 2) {
        for (const Mate& m : snap_.me.mates)
            out.push_back({m.riotId, m.puuid, std::to_string(m.games) + " GAMES", std::to_string(m.wins) + "W " + std::to_string(m.games - m.wins) + "L " + pct(m.wins, m.games - m.wins), 0});
    } else {
        for (const Recent& r : snap_.recent) out.push_back({r.riotId, r.puuid, ago(r.when), "", 0});
    }
    if (out.size() > static_cast<size_t>(kPerPage)) out.resize(kPerPage);
    return out;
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
            back_ = myLookup_ ? lookupFrom_ : Page::Players;  // from Settings: RETURN goes to PLAYERS (RECENT has them)
            go(Page::Player1);
        } else if (!snap_.lookupError.empty()) {
            say(snap_.lookupError);
        }
        myLookup_ = false;
    }
    if ((page_ == Page::Player1 || page_ == Page::Player2) && !selected()) go(Page::Home);
    if (page_ == Page::Match && !boardMode_ && (match_ < 0 || match_ >= static_cast<int>(snap_.me.games.size()))) go(Page::History);
    if (page_ == Page::Matchups && !snap_.game) go(Page::Home);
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
    if (snap_.game->map == kSummonersRift) {  // TOP JGL MID ADC SUP
        const std::vector<int> roles = guessRoles(out, snap_.champRoles.get());
        if (!roles.empty()) {
            std::vector<const Player*> sorted(out.size());
            for (size_t i = 0; i < out.size(); ++i) sorted[static_cast<size_t>(roles[i])] = out[i];
            out = std::move(sorted);
        }
    }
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
        case Status::Paused: return "PAUSED";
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
        case Page::Players: drawPlayers(s); break;
        case Page::Champ: drawChamp(s); break;
        case Page::Matchups: drawMatchups(s); break;
    }
    if (page_ == Page::Players) {  // the ranks of the players shown, read when missing
        std::vector<std::string> ids;
        for (const Listed& l : listed()) ids.push_back(l.puuid);
        svc_.wantRanks(ids);
    }
    // the scratchpad row: the first message not cleared with CLR, most important first
    struct Message {
        int id;  // what it is about: a progress line keeps its id while its numbers change
        std::string text;
        Color color;
    };
    std::vector<Message> messages;
    if (clr_) messages.push_back({1, "CLR", Color::White});
    if (std::chrono::steady_clock::now() < toastUntil_) messages.push_back({2, toast_, Color::Amber});
    if (snap_.waitingLimit) messages.push_back({3, "RIOT LIMIT, WAITING", Color::Amber});
    if (snap_.lookupBusy) messages.push_back({4, "LOOKING UP", Color::White});
    if (snap_.status != Status::InGame && snap_.status != Status::NotInGame)
        messages.push_back({100 + static_cast<int>(snap_.status), statusText(), Color::Amber});
    if ((page_ == Page::Champs || page_ == Page::Matchups || (page_ == Page::Champ && champPage_ >= 1 && champPage_ <= 3)) && modeReading() &&
        snap_.history.open) {  // the match history is still being read
        const HistoryInfo& h = snap_.history;
        messages.push_back({5, h.listed ? "HISTORY " + std::to_string(h.kept) + "/" + std::to_string(h.kept + h.queued) : "LISTING YOUR GAMES", Color::Amber});
    }
    if ((page_ == Page::Allies || page_ == Page::Enemies) && snap_.historyDone < snap_.historyTotal)
        messages.push_back({6, "HISTORY " + std::to_string(snap_.historyDone) + "/" + std::to_string(snap_.historyTotal), Color::White});
    if (page_ == Page::Home && (snap_.status == Status::InGame || snap_.status == Status::NotInGame))
        messages.push_back({100 + static_cast<int>(snap_.status), statusText(), Color::White});
    for (auto it = cleared_.begin(); it != cleared_.end();)  // a cleared message whose cause has ended can come back later
        it = std::any_of(messages.begin(), messages.end(), [&](const Message& m) { return m.id == *it; }) ? std::next(it) : cleared_.erase(it);
    std::string line;
    Color color = Color::White;
    shownMessage_ = 0;
    for (const Message& m : messages) {
        if (cleared_.count(m.id)) continue;
        line = m.text;
        color = m.color;
        shownMessage_ = m.id;
        break;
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
    s.put(12, 0, "<PLAYERS");
    s.putRight(12, "REFRESH>");
}

// Between the champion and the rank, at most 5 characters: Settings > League of Legends > Champion line.
void Pages::drawTeamLine(Screen& s, int row, int col, const Player& p, const Game* g) const {
    const TeamLine line = teamLine_.load();
    if (p.bot) return;
    if (line == TeamLine::Premade) {  // always here, in small letters: the name line keeps the other tags
        for (const Tag& tag : tags(p, g))
            if (tag.premade) return s.put(row, col, tag.shortName, tag.color, true);
        return;
    }
    if (!p.historyLoaded) return s.put(row, col, "...", Color::Grey);
    if (line == TeamLine::Form) {  // the last 5 games, newest first
        for (size_t i = 0; i < p.recent.size() && i < 5; ++i)
            s.put(row, col + static_cast<int>(i), resultLetter(p.recent[i]), resultColor(p.recent[i]));
        return;
    }
    int games = 0, k = 0, d = 0, a = 0;
    for (const GameStat& r : p.recent)
        if (r.champion == p.champion) {
            ++games;
            k += r.kills;
            d += r.deaths;
            a += r.assists;
        }
    if (line == TeamLine::ChampionGames)
        return s.put(row, col, std::to_string(games) + "/" + std::to_string(p.recent.size()), games == 0 ? Color::Amber : Color::White);
    if (games == 0) return s.put(row, col, "--", Color::Grey);
    s.put(row, col, ratio(static_cast<double>(k + a) / std::max(d, 1)), Color::White);  // KDA on the champion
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
        size_t tagWidth = 0;  // the first tag; a premade one only when the champion line does not show it
        const bool premadeBelow = teamLine_.load() == TeamLine::Premade;
        for (const Tag& tag : tags(p, g))
            if (!tag.shortName.empty() && !(premadeBelow && tag.premade)) {
                s.put(row, 13, tag.shortName, tag.color, true);
                tagWidth = tag.shortName.size();
                break;
            }
        s.putRight(row, masteryShort(p, tagWidth > 3 ? 6 : 7), p.rankLoaded ? Color::Green : Color::Grey, true);  // a space after the tag
        // champion (10), what the settings chose (5), rank without LP, win rate
        s.put(row + 1, 0, champ(svc_.names().champion(p.champion), 10));
        drawTeamLine(s, row + 1, 11, p, g);
        if (p.bot) s.put(row + 1, 17, "--", Color::Grey);
        else if (!p.rankLoaded) s.put(row + 1, 17, "...", Color::Grey);
        else s.put(row + 1, 17, rankTier(p.solo.tier, p.solo.division), p.solo.ranked() ? Color::Green : Color::Grey);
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
    const size_t hash = p.riotId.find('#');
    s.put(1, 1, hash == std::string::npos ? "RIOT ID" : "RIOT ID #" + clip(mcduText(p.riotId.substr(hash + 1)), 6), Color::White, true);
    if (p.level > 0) s.putRight(1, "LVL " + std::to_string(p.level) + " ", p.level < 50 ? Color::Amber : Color::White, true);
    s.put(2, 0, clip(nameOnly(p.riotId), 16), Color::Green);
    if (hash != std::string::npos && !p.bot && p.riotId != snap_.me.riotId) {
        bool watched = false;
        for (const Watched& w : snap_.watch) watched = watched || sameId(w.riotId, p.riotId);
        s.putRight(2, watched ? "WATCHED" : "WATCH>", watched ? Color::Green : Color::Cyan);
    }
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
    const auto all = premades(g);
    if (const auto it = all.find(&p); it != all.end() && it->second.mate) {
        const Premade& pm = it->second;
        s.put(11, 1, pm.shortName, Color::Magenta, true);
        const int col = 2 + static_cast<int>(pm.shortName.size());
        s.put(11, col, clip(playerName(*pm.mate), 22 - col - 6) + " " + std::to_string(pm.games) + "/" + std::to_string(pm.of), Color::Magenta, true);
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
    s.put(11, 1, "PROG: MATCHUPS", Color::White, true);
    s.put(12, 0, "<ALLIES");
    s.putRight(12, "ENEMIES>");
}

const std::vector<ChampGame>* Pages::keptGames() const { return snap_.kept && !snap_.kept->empty() ? snap_.kept.get() : nullptr; }

int Pages::historySize() const {
    if (const auto* kept = keptGames()) return static_cast<int>(kept->size());
    return std::min(static_cast<int>(snap_.me.games.size()), kHistory);
}

// Every game kept (the whole match history), or the profile's newest games before the history is open.
void Pages::drawHistory(Screen& s) const {
    const std::vector<ChampGame>* kept = keptGames();
    const int n = historySize();
    const int pages = std::max(1, (n + kPerPage - 1) / kPerPage);
    const int page = std::min(histPage_, pages - 1);
    s.putCentered(0, "HISTORY");
    s.putRight(0, std::to_string(page + 1) + "/" + std::to_string(pages));
    if (!kept && !snap_.me.loaded) s.put(2, 0, "...", Color::Grey);
    else if (n == 0) s.put(2, 0, "NO GAMES", Color::Grey);
    for (int i = 0; i < kPerPage; ++i) {
        const int index = page * kPerPage + i;
        if (index >= n) break;
        const int row = 2 + 2 * i;
        if (kept) {
            const ChampGame& g = (*kept)[static_cast<size_t>(index)];
            s.put(row - 1, 1, cut(queueName(g.queue) + "  " + played(g.start), 23), Color::Grey, true);
            s.put(row, 0, gameLetter(g), gameColor(g));
            s.put(row, 2, champ(svc_.names().champion(g.champion), 9));
            s.put(row, 12, kda(g.kills, g.deaths, g.assists), Color::Green);
            s.putRight(row, std::to_string(g.durationS / 60) + "M");
        } else {
            const GameStat& g = snap_.me.games[static_cast<size_t>(index)].mine;
            s.put(row - 1, 1, cut(queueName(g.queue) + "  " + ago(g.endMs), 23), Color::Grey, true);
            s.put(row, 0, resultLetter(g), resultColor(g));
            s.put(row, 2, champ(svc_.names().champion(g.champion), 9));
            s.put(row, 12, kda(g.kills, g.deaths, g.assists), Color::Green);
            s.putRight(row, std::to_string(g.durationS / 60) + "M");
        }
    }
    if (pages > 10) s.put(11, 1, std::string(kUpDown) + " PAGE  \xe2\x86\x90\xe2\x86\x92 10 PAGES", Color::White, true);
    else if (pages > 1) s.put(11, 1, std::string(kUpDown) + " MORE", Color::White, true);
    s.put(12, 0, "<RETURN");
}

void Pages::drawMatch(Screen& s) const {
    const MatchView* shown = shownMatch();
    if (!shown) {
        s.putCentered(0, "SCOREBOARD");
        s.put(2, 0, boardMode_ && snap_.boardId == boardId_ ? "NO SCOREBOARD" : "...", Color::Grey);
        s.put(12, 0, "<RETURN");
        return;
    }
    const MatchView& v = *shown;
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
    const std::vector<ChampTotals>& list = snap_.champs[static_cast<size_t>(mode_)];
    const int shown = std::min(static_cast<int>(list.size()), 3 * kPerPage);
    const int pages = std::max(1, (shown + kPerPage - 1) / kPerPage);
    const int page = champsPage_ % pages;
    s.putCentered(0, "CHAMPIONS");
    s.putRight(0, std::to_string(page + 1) + "/" + std::to_string(pages));
    s.put(1, 1, "AVG K/D/A", Color::White, true);
    s.putRight(1, modeLabel() + " " + std::to_string(snap_.modeGames[static_cast<size_t>(mode_)]) + "G ", modeReading() ? Color::Amber : Color::White, true);
    if (!snap_.history.open) s.put(2, 0, "...", Color::Grey);
    else if (list.empty()) s.put(2, 0, "NO GAMES", Color::Grey);
    for (int i = 0; i < kPerPage; ++i) {
        const int index = page * kPerPage + i;
        if (index >= shown) break;
        const ChampTotals& c = list[static_cast<size_t>(index)];
        const Totals& t = c.t;
        const double n = std::max(t.games, 1);
        const int row = 2 + 2 * i;
        s.put(row, 0, champ(svc_.names().champion(c.champion), 9));
        s.putRight(row, ratio(t.kills / n) + "/" + ratio(t.deaths / n) + "/" + ratio(t.assists / n), Color::Green);  // at most 14
        const int main = t.mainRole();
        const std::string roleName = main >= 0 ? kRoleShort[main] : "";
        const std::string games = std::to_string(t.games) + "G " + pct(t.wins, t.games - t.wins);
        std::string perMinute;  // a support's CS means little: their vision score instead
        if (t.minutes > 0) perMinute = main == kSupport ? ratio(t.vision / t.minutes) + " VIS/MIN " : ratio(t.cs / t.minutes) + " CS/MIN ";
        const std::string left = !roleName.empty() && 1 + chars(games) + 1 + chars(roleName) + 1 + chars(perMinute) <= 24 ? games + " " + roleName : games;
        s.put(row + 1, 1, left, Color::White, true);
        s.putRight(row + 1, perMinute, Color::Grey, true);
    }
    s.put(12, 0, "<RETURN");
    s.putRight(12, std::string(kModeNames[(mode_ + 1) % kModes]) + ">");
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
    if (snap_.watch.empty()) {
        s.put(2, 0, "NOBODY YET", Color::Grey);
        s.put(3, 1, "WATCH> ON A PROFILE", Color::White, true);
    }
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
    if (!snap_.watch.empty()) s.put(11, 1, clr_ ? "PRESS A KEY TO REMOVE" : "CLR THEN KEY: REMOVE", clr_ ? Color::Amber : Color::White, true);
    s.put(12, 0, "<RETURN");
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

void Pages::drawPlayers(Screen& s) const {
    static const char* const kCaptions[4] = {"LAST GAME ALLIES", "LAST GAME ENEMIES", "PLAYED WITH LAST 20", "OPENED LATELY"};
    const std::vector<Listed> list = listed();
    s.putCentered(0, "PLAYERS");
    s.putRight(0, std::to_string(playersView_ + 1) + "/4");
    if (list.empty()) {
        if (!snap_.me.loaded && playersView_ <= 2) s.put(2, 0, "...", Color::Grey);
        else s.put(2, 0, "NOBODY YET", Color::Grey);
        if (playersView_ == 2 && snap_.me.loaded) s.put(3, 1, "NOBODY IN 2 GAMES", Color::White, true);
        if (playersView_ == 3) s.put(3, 1, "PROFILES YOU OPEN", Color::White, true);
    }
    for (size_t i = 0; i < list.size(); ++i) {
        const Listed& l = list[i];
        const int a = 1 + 2 * static_cast<int>(i), b = a + 1;
        const std::string right = l.right.empty() ? "" : l.right + " ";
        s.put(a, 1, clip(nameOnly(l.riotId), std::min<size_t>(16, 22 - chars(right))), Color::White, true);
        if (!right.empty()) s.putRight(a, right, Color::White, true);
        const auto rk = snap_.ranks.find(l.puuid);
        const int col = l.champion ? 10 : 0;
        if (l.champion) s.put(b, 0, champ(svc_.names().champion(l.champion), 9));
        if (rk == snap_.ranks.end()) s.put(b, col, "...", Color::Grey);
        else s.put(b, col, rankShort(rk->second.tier, rk->second.division, rk->second.lp), rk->second.ranked() ? Color::Green : Color::Grey);
        if (!l.together.empty()) s.putRight(b, l.together, Color::Green);
        else if (rk != snap_.ranks.end()) s.putRight(b, pct(rk->second.wins, rk->second.losses));
    }
    s.put(11, 1, kCaptions[playersView_], Color::White, true);
    s.putRight(11, std::string(kUpDown) + " ", Color::White, true);
    s.put(12, 0, "<RETURN");
    s.putRight(12, "WATCH LIST>");
}

std::string Pages::modeLabel() const { return kModeNames[mode_]; }

std::vector<const ChampGame*> Pages::champGames() const {
    std::vector<const ChampGame*> out;
    if (const auto* kept = keptGames())
        for (const ChampGame& g : *kept)
            if (g.champion == champId_ && (g.modes & (1 << mode_))) out.push_back(&g);
    return out;
}

void Pages::openBoard(const std::string& matchId, Page from) {
    boardId_ = matchId;
    boardFrom_ = from;
    boardMode_ = true;
    matchPage_ = 0;
    svc_.wantBoard(boardId_);
    go(Page::Match);
}

bool Pages::modeReading() const { return mode_ >= 0 && mode_ < kModes && !snap_.modeComplete[static_cast<size_t>(mode_)]; }

void Pages::openChamp(int champion, Page from, int page) {
    if (champion <= 0) return;
    svc_.wantChampion(champion);
    champId_ = champion;
    champFrom_ = from;
    champPage_ = page;
    champSub_ = 0;
    go(Page::Champ);
}

const MatchView* Pages::shownMatch() const {
    if (boardMode_) return snap_.board && snap_.boardId == boardId_ ? &*snap_.board : nullptr;
    if (match_ < 0 || match_ >= static_cast<int>(snap_.me.games.size())) return nullptr;
    return &snap_.me.games[static_cast<size_t>(match_)];
}

// A champion's pages: 1 mastery, 2 stats, 3 against lane opponents, 4 with lane partners, 5 its games (in the mode).
void Pages::drawChamp(Screen& s) const {
    s.putCentered(0, champ(svc_.names().champion(champId_), 16));
    s.putRight(0, std::to_string(champPage_ + 1) + "/5");
    const ChampDetail* d = snap_.champ && snap_.champ->champion == champId_ ? &*snap_.champ : nullptr;
    const size_t m = static_cast<size_t>(mode_);
    const auto modeOnRow1 = [&] { s.putRight(1, modeLabel() + " ", modeReading() ? Color::Amber : Color::White, true); };
    if (champPage_ != 0) modeOnRow1();
    if (!d) {
        s.put(2, 0, "...", Color::Grey);
    } else if (champPage_ == 0) {  // mastery
        const TopMastery& t = d->mastery;
        s.put(1, 1, "MASTERY", Color::White, true);
        s.putRight(1, "LAST PLAYED ", Color::White, true);
        if (!d->masteryLoaded) {
            s.put(2, 0, "...", Color::Grey);
        } else if (t.level == 0) {
            s.put(2, 0, "NOT PLAYED", Color::Grey);
        } else {
            s.put(2, 0, "M" + std::to_string(t.level) + "  " + big(t.points), Color::Green);
            if (t.lastPlay > 0) s.putRight(2, ago(t.lastPlay));
            if (t.toNext > 0) s.put(3, 1, "NEXT LEVEL", Color::White, true);
            if (t.marksNeeded > 0) s.putRight(3, "MARKS ", Color::White, true);
            if (t.toNext > 0) s.put(4, 0, thousands(static_cast<double>(t.toNext)) + " PTS", Color::Green);
            if (t.marksNeeded > 0) s.putRight(4, std::to_string(t.marks) + "/" + std::to_string(t.marksNeeded), t.marks >= t.marksNeeded ? Color::Green : Color::White);
            s.put(5, 1, "SEASON MILESTONE", Color::White, true);
            s.put(6, 0, std::to_string(t.milestone), Color::Green);
            std::string grades;
            for (const std::string& g : t.grades) grades += (grades.empty() ? "" : " ") + mcduText(g);
            if (!grades.empty()) s.put(6, 4, cut(grades, 20), Color::Green);
            if (!t.nextMilestone.empty()) {
                s.put(7, 1, "NEXT MILESTONE", Color::White, true);
                s.put(8, 0, cut(mcduText(t.nextMilestone), 24));
            }
        }
    } else if (champPage_ == 1) {  // stats in the mode
        const Totals& t = d->stats[m];
        if (t.games == 0) {
            s.put(1, 1, "NO GAMES", Color::White, true);
            s.put(2, 0, modeReading() ? "READING YOUR GAMES" : "NONE IN THIS MODE", Color::Grey);
        } else {
            const double n = t.games, min = std::max(t.minutes, 1.0);
            s.put(1, 1, std::to_string(t.games) + (t.games == 1 ? " GAME" : " GAMES"), Color::White, true);
            s.put(2, 0, std::to_string(t.wins) + "W " + std::to_string(t.games - t.wins) + "L");
            s.putRight(2, pct(t.wins, t.games - t.wins), rateColor(t.wins, t.games));
            s.put(3, 1, "AVG K/D/A", Color::White, true);
            s.putRight(3, "KP ", Color::White, true);
            s.put(4, 0, ratio(t.kills / n) + "/" + ratio(t.deaths / n) + "/" + ratio(t.assists / n), Color::Green);
            s.putRight(4, percent(t.kp / n), Color::Green);
            if (d->role == kSupport) {
                s.put(5, 1, "VISION/MIN", Color::White, true);
                s.putRight(5, "WARDS ", Color::White, true);
                s.put(6, 0, ratio(t.vision / min), Color::Green);
                s.putRight(6, ratio(t.wards / n), Color::Green);
                s.put(7, 1, "CONTROL WARDS", Color::White, true);
                s.putRight(7, "CLEARED ", Color::White, true);
                s.put(8, 0, ratio(t.controlWards / n), Color::Green);
                s.putRight(8, ratio(t.wardsKilled / n), Color::Green);
                s.put(9, 1, "SHIELD+HEAL", Color::White, true);
                s.putRight(9, "LENGTH ", Color::White, true);
                s.put(10, 0, thousands(t.shieldHeal / n), Color::Green);
            } else {
                s.put(5, 1, "CS/MIN", Color::White, true);
                s.putRight(5, "DMG/MIN ", Color::White, true);
                s.put(6, 0, ratio(t.cs / min), Color::Green);
                s.putRight(6, std::to_string(static_cast<int>(std::lround(t.damage / min))), Color::Green);
                s.put(7, 1, "GOLD/MIN", Color::White, true);
                s.putRight(7, "DMG SHARE ", Color::White, true);
                s.put(8, 0, std::to_string(static_cast<int>(std::lround(t.gold / min))), Color::Green);
                s.putRight(8, percent(t.share / n), Color::Green);
                s.put(9, 1, "VISION/MIN", Color::White, true);
                s.putRight(9, "LENGTH ", Color::White, true);
                s.put(10, 0, ratio(t.vision / min), Color::Green);
            }
            s.putRight(10, std::to_string(static_cast<int>(std::lround(t.minutes / n))) + "M");
            s.put(11, 1, "PER GAME", Color::White, true);
        }
    } else if (champPage_ == 2 || champPage_ == 3) {  // against lane opponents / with lane partners
        const bool against = champPage_ == 2;
        const std::vector<Versus>& list = (against ? d->vs : d->with)[m];
        const int pos = against ? d->role : partnerOf(d->role);
        const int pages = std::max(1, (static_cast<int>(list.size()) + kPerPage - 1) / kPerPage);
        const int page = champSub_ % pages;
        std::string head = std::string(against ? "VS " : "WITH ") + (pos >= 0 ? kPositionNames[pos] : "LANE");
        if (pages > 1) head += " " + std::to_string(page + 1) + "/" + std::to_string(pages);
        s.put(1, 1, head, Color::White, true);
        if (list.empty()) s.put(2, 0, modeReading() ? "READING YOUR GAMES" : "NO GAMES", Color::Grey);
        for (int i = 0; i < kPerPage; ++i) {
            const size_t index = static_cast<size_t>(page * kPerPage + i);
            if (index >= list.size()) break;
            const Versus& v = list[index];
            const int row = 2 + 2 * i;
            s.put(row, 0, champ(svc_.names().champion(v.champion), 9));
            s.put(row, 10, std::to_string(v.games) + "G");
            s.putRight(row, pct(v.wins, v.games - v.wins), rateColor(v.wins, v.games));
            s.put(row + 1, 1, std::to_string(v.wins) + "W " + std::to_string(v.games - v.wins) + "L", Color::Grey, true);
        }
    } else {  // its games in the mode, newest first
        const std::vector<const ChampGame*> games = champGames();
        const int pages = std::max(1, (static_cast<int>(games.size()) + kPerPage - 1) / kPerPage);
        const int page = std::min(champSub_, pages - 1);
        std::string head = std::to_string(games.size()) + "G";  // the mode is on the right
        if (pages > 1) head += " " + std::to_string(page + 1) + "/" + std::to_string(pages);
        s.put(1, 1, head, Color::White, true);
        if (games.empty()) s.put(2, 0, modeReading() ? "READING YOUR GAMES" : "NO GAMES", Color::Grey);
        for (int i = 0; i < kPerPage; ++i) {
            const size_t index = static_cast<size_t>(page * kPerPage + i);
            if (index >= games.size()) break;
            const ChampGame& g = *games[index];
            const int row = 2 + 2 * i;
            s.put(row, 0, gameLetter(g), gameColor(g));
            s.put(row, 2, kda(g.kills, g.deaths, g.assists), Color::Green);  // at most 8
            s.put(row, 11, std::to_string(g.durationS / 60) + "M");
            s.putRight(row, "KP " + std::to_string(g.kp) + "%");
            s.put(row + 1, 1, cut(queueName(g.queue) + "  " + played(g.start), 23), Color::Grey, true);
        }
    }
    if (champPage_ != 4) s.putRight(11, "\xe2\x86\x90\xe2\x86\x92 ", Color::White, true);  // ←→: the other pages
    s.put(12, 0, "<RETURN");
    if (champPage_ == 0) s.putRight(12, "STATS>");
    else s.putRight(12, std::string(kModeNames[(mode_ + 1) % kModes]) + ">");
}

// PROG's second page in a game: the user's record on their champion against each enemy and with each ally.
void Pages::drawMatchups(Screen& s) const {
    if (!snap_.game) return;
    const Game& g = *snap_.game;
    s.put(0, 0, g.myTeam == 200 ? "RED" : "BLUE", g.myTeam == 200 ? Color::Red : Color::Cyan);
    s.putCentered(0, "MATCHUPS");
    s.putRight(0, gameClock(g.startMs, g.lengthS, g.readAt), Color::Green);
    if (!snap_.live) {
        s.put(2, 0, "...", Color::Grey);
    } else {
        const LiveMatchups& lm = *snap_.live;
        s.put(1, 1, "ON " + champ(svc_.names().champion(lm.champion), 9) + " VS", Color::White, true);
        s.putRight(1, modeLabel() + " ", modeReading() ? Color::Amber : Color::White, true);
        const auto line = [&](int row, const std::pair<int, std::array<Versus, kModes>>& e, Color color) {
            const Versus& v = e.second[static_cast<size_t>(mode_)];
            s.put(row, 0, champ(svc_.names().champion(e.first), 9), color);
            if (v.games == 0) {
                s.put(row, 10, "--", Color::Grey);
                return;
            }
            s.put(row, 10, std::to_string(v.games) + "G");
            s.putRight(row, pct(v.wins, v.games - v.wins), rateColor(v.wins, v.games));
        };
        for (size_t i = 0; i < lm.vs.size() && i < 5; ++i) line(2 + static_cast<int>(i), lm.vs[i], Color::Red);
        s.put(7, 1, "WITH", Color::White, true);
        for (size_t i = 0; i < lm.with.size() && i < 4; ++i) line(8 + static_cast<int>(i), lm.with[i], Color::Cyan);
    }
    s.put(12, 0, "<ALLIES");
    s.putRight(12, "ENEMIES>");
}

// ---------------------------------------------------------------- the FCU

// In game: SPD / HDG the average win rate of your team / the enemies, V/S today's LP. Between games: SPD your LP, HDG today's
// wins-losses, ALT the season's (the win rate when that is too long), V/S today's LP. Lamps: AP1 in game, LOC an enemy premade,
// APPR an enemy one-trick, AP2 a watched player in game, EXPED 3 losses in a row, A/THR flashing while Riot asks to wait.
bool Pages::fcuView(lr::fcu::AppView& v) {
    using namespace lr::fcu;
    const Profile& me = snap_.me;
    const LpInfo& lp = me.lp;
    const Game* g = snap_.game ? &*snap_.game : nullptr;
    const auto winRate = [](int wins, int losses) { return std::to_string(static_cast<int>(std::lround(100.0 * wins / (wins + losses)))); };
    if (g) {
        const auto teamRate = [&](bool allies) -> std::string {
            int n = 0;
            double sum = 0;
            for (const Player* p : side(allies))
                if (p->rankLoaded && p->solo.wins + p->solo.losses > 0) sum += 100.0 * p->solo.wins / (p->solo.wins + p->solo.losses), ++n;
            return n ? std::to_string(static_cast<int>(std::lround(sum / n))) : "--";
        };
        v.spd = teamRate(true);
        v.hdg = teamRate(false);
        for (const Player* p : side(false))
            for (const Tag& t : tags(*p, g)) {
                if (t.premade) v.lamps |= kLampLoc;
                if (t.shortName == "OTP") v.lamps |= kLampAppr;
            }
        v.lamps |= kLampAp1;
    } else if (me.loaded) {
        v.spd = me.solo.ranked() ? std::to_string(std::min(me.solo.lp, 999)) : "--";
        if (lp.todayKnown) {
            const std::string today = std::to_string(lp.todayWins) + "-" + std::to_string(lp.todayLosses);
            v.hdg = today.size() <= 3 ? today : std::to_string(lp.todayWins);
        }
        if (me.solo.wins + me.solo.losses > 0) {
            const std::string season = std::to_string(me.solo.wins) + "-" + std::to_string(me.solo.losses);
            v.alt = season.size() <= 5 ? season : winRate(me.solo.wins, me.solo.losses);
        }
    }
    if (lp.todayKnown) {
        v.vs = std::to_string(std::abs(lp.today));
        v.vsSign = lp.today > 0 ? 1 : lp.today < 0 ? -1 : 0;
    }
    for (const Watched& w : snap_.watch)
        if (w.inGame) v.lamps |= kLampAp2;
    if (lp.streak.size() >= 2 && lp.streak[0] == 'L' && std::atoi(lp.streak.c_str() + 1) >= 3) v.lamps |= kLampExped;
    if (snap_.waitingLimit) v.flash |= kLampAthr;
    return true;
}

void Pages::onFcu(lr::fcu::Button b) {
    using lr::fcu::Button;
    events();
    const bool inGame = snap_.game.has_value();
    switch (b) {
        case Button::Loc:
            if (!inGame) return say("NOT IN GAME");
            sidePage_ = 0;
            return go(Page::Enemies);
        case Button::Appr:
            if (!inGame) return say("NOT IN GAME");
            return go(Page::Matchups);
        case Button::Ap1:
            if (!inGame) return say("NOT IN GAME");
            return go(Page::Game);
        case Button::Ap2: return go(Page::Watch);
        case Button::Athr: svc_.refresh(); return say("UPDATING");
        case Button::Exped: return go(Page::Lp);
        case Button::HdgInc: return onKey(Key::DownArrow);  // the HDG knob scrolls, its push goes back
        case Button::HdgDec: return onKey(Key::UpArrow);
        case Button::HdgPush: return onKey(Key::L6);
        case Button::AltInc: return onKey(Key::RightArrow);  // the ALT knob turns the pages
        case Button::AltDec: return onKey(Key::LeftArrow);
        default: return;
    }
}

// ---------------------------------------------------------------- keys

void Pages::onKey(Key key) {
    events();
    const bool inGame = snap_.game.has_value();
    if (key == Key::Clr) {  // as on an Airbus MCDU: CLR clears the message shown, and with nothing shown it is typed in
        if (shownMessage_ == 1) clr_ = false;
        else if (shownMessage_ == 2) toastUntil_ = {};
        else if (shownMessage_ != 0) cleared_.insert(shownMessage_);
        else if (page_ == Page::Watch && !snap_.watch.empty()) clr_ = true;  // the next player's key removes them
        refresh();
        return;
    }
    if (key == Key::Brt || key == Key::Dim || key == Key::Blank1 || key == Key::Blank2) return;
    switch (key) {  // the page keys
        case Key::Init: return go(Page::Home);
        case Key::Dir: playersView_ = 0; return go(Page::Players);
        case Key::Data: histPage_ = 0; return go(Page::History);
        case Key::Perf: champsPage_ = 0; return go(Page::Champs);
        case Key::Rad: mastPage_ = 0; return go(Page::Mastery);
        case Key::Fuel: return go(Page::Lp);
        case Key::Sec: return go(Page::Watch);
        case Key::Atc: svc_.wantServerStatus(false); return go(Page::Status);
        case Key::Airport: svc_.wantFreeChampions(); return go(Page::Free);
        case Key::Fpln:
            if (!inGame) return say("NOT IN GAME");
            sidePage_ = 0;
            return go(page_ == Page::Allies ? Page::Enemies : Page::Allies);
        case Key::Prog:  // the game, then its matchups
            if (!inGame) return say("NOT IN GAME");
            return go(page_ == Page::Game ? Page::Matchups : Page::Game);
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
                case Key::L6: playersView_ = 0; return go(Page::Players);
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
            if (key == Key::R1 && page_ == Page::Player1) {
                const Player* p = selected();
                if (p && !p->bot && p->riotId.find('#') != std::string::npos && p->riotId != snap_.me.riotId) toggleWatch(p->riotId);
                return;
            }
            if (key == Key::L6) {
                Page to = back_;
                if (who_ == Who::Game && !inGame) to = Page::Home;
                return go(to);
            }
            if (key == Key::R6 || key == Key::LeftArrow || key == Key::RightArrow) return go(page_ == Page::Player1 ? Page::Player2 : Page::Player1);
            break;
        case Page::Game:
        case Page::Matchups:
            if (key == Key::L6) return go(Page::Allies);
            if (key == Key::R6) return go(Page::Enemies);
            if (key == Key::UpArrow || key == Key::DownArrow) return go(page_ == Page::Game ? Page::Matchups : Page::Game);
            break;
        case Page::History: {
            const int n = historySize();
            const int pages = std::max(1, (n + kPerPage - 1) / kPerPage);
            if (lsk >= 0) {
                const int index = std::min(histPage_, pages - 1) * kPerPage + lsk;
                if (index >= n) return;
                if (const auto* kept = keptGames()) return openBoard((*kept)[static_cast<size_t>(index)].id, Page::History);
                match_ = index;
                matchPage_ = 0;
                boardMode_ = false;
                return go(Page::Match);
            }
            if (arrow) { histPage_ = turnPage(std::min(histPage_, pages - 1), pages, key); return; }
            if (key == Key::L6) return go(Page::Home);
            break;
        }
        case Page::Match:
            if (lsk >= 0 || rsk >= 0) {  // that player's profile
                const MatchView* shown = shownMatch();
                if (!shown) return;
                const MatchView& v = *shown;
                int i = 0;
                for (const MatchLine& l : v.lines) {
                    if ((l.team == v.mine.team) == (matchPage_ == 1) || i >= 5) continue;
                    if (i++ != std::max(lsk, rsk)) continue;
                    if (l.me) return go(Page::Home);
                    return startLookup(l.riotId);
                }
                return;
            }
            if (key == Key::L6) return go(boardMode_ ? boardFrom_ : Page::History);
            if (key == Key::R6 || key == Key::LeftArrow || key == Key::RightArrow) { matchPage_ = 1 - matchPage_; return; }
            break;
        case Page::Mastery: {
            const int pages = std::max(1, (static_cast<int>(snap_.me.top.size()) + kPerPage - 1) / kPerPage);
            if (lsk >= 0 || rsk >= 0) {  // that champion's pages
                const size_t index = static_cast<size_t>(std::min(mastPage_, pages - 1) * kPerPage + std::max(lsk, rsk));
                if (index < snap_.me.top.size()) openChamp(snap_.me.top[index].champion, Page::Mastery, 0);
                return;
            }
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
            if (key == Key::L6) return go(Page::Home);
            if (key == Key::R6) { svc_.refreshWatch(); return say("UPDATING"); }
            break;
        case Page::Players: {
            if (lsk >= 0) {
                const std::vector<Listed> list = listed();
                if (static_cast<size_t>(lsk) < list.size()) startLookup(list[static_cast<size_t>(lsk)].riotId);
                return;
            }
            if (key == Key::DownArrow || key == Key::RightArrow) { playersView_ = (playersView_ + 1) % 4; return; }
            if (key == Key::UpArrow || key == Key::LeftArrow) { playersView_ = (playersView_ + 3) % 4; return; }
            if (key == Key::L6) return go(Page::Home);
            if (key == Key::R6) return go(Page::Watch);
            break;
        }
        case Page::Status:
            if (key == Key::L6) return go(Page::Home);
            if (key == Key::R6) { svc_.wantServerStatus(true); return say("UPDATING"); }
            break;
        case Page::Champs: {
            const std::vector<ChampTotals>& list = snap_.champs[static_cast<size_t>(mode_)];
            const int shown = std::min(static_cast<int>(list.size()), 3 * kPerPage);
            const int pages = std::max(1, (shown + kPerPage - 1) / kPerPage);
            if (lsk >= 0 || rsk >= 0) {
                const int index = (champsPage_ % pages) * kPerPage + std::max(lsk, rsk);
                if (index < shown) openChamp(list[static_cast<size_t>(index)].champion, Page::Champs, 1);
                return;
            }
            if (key == Key::UpArrow) { champsPage_ = (champsPage_ + pages - 1) % pages; return; }
            if (key == Key::DownArrow) { champsPage_ = (champsPage_ + 1) % pages; return; }
            if (key == Key::R6) { mode_ = (mode_ + 1) % kModes; champsPage_ = 0; return; }
            if (key == Key::L6) return go(Page::Home);
            break;
        }
        case Page::Champ: {
            const ChampDetail* d = snap_.champ && snap_.champ->champion == champId_ ? &*snap_.champ : nullptr;
            if (key == Key::RightArrow) { champPage_ = (champPage_ + 1) % 5; champSub_ = 0; return; }
            if (key == Key::LeftArrow) { champPage_ = (champPage_ + 4) % 5; champSub_ = 0; return; }
            if (key == Key::UpArrow || key == Key::DownArrow) {
                size_t n = 0;
                if (d && champPage_ == 2) n = d->vs[static_cast<size_t>(mode_)].size();
                if (d && champPage_ == 3) n = d->with[static_cast<size_t>(mode_)].size();
                if (champPage_ == 4) n = champGames().size();
                const int pages = std::max(1, (static_cast<int>(n) + kPerPage - 1) / kPerPage);
                champSub_ = turnPage(std::min(champSub_, pages - 1), pages, key);
                return;
            }
            if (key == Key::L6) return go(champFrom_);
            if (key == Key::R6) {
                if (champPage_ == 0) { champPage_ = 1; return; }
                mode_ = (mode_ + 1) % kModes;
                champSub_ = 0;
                return;
            }
            if (champPage_ == 4 && lsk >= 0) {  // a game's scoreboard (read from Riot when needed)
                const std::vector<const ChampGame*> games = champGames();
                const int pages = std::max(1, (static_cast<int>(games.size()) + kPerPage - 1) / kPerPage);
                const size_t index = static_cast<size_t>(std::min(champSub_, pages - 1) * kPerPage + lsk);
                if (index < games.size()) openBoard(games[index]->id, Page::Champ);
                return;
            }
            break;
        }
        case Page::Lp:
        case Page::Free:
            if (key == Key::L6) return go(Page::Home);
            break;
    }
    if ((key >= Key::L1 && key <= Key::L6) || (key >= Key::R1 && key <= Key::R6)) return;
    say("NOT USED");
}

}  // namespace league
