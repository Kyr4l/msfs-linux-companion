// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "Riot.hpp"

#include <cctype>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>

#include "util/Http.hpp"
#include "util/Log.hpp"

namespace league {

namespace {
// Riot's limits for development and personal keys: 20 requests a second, 100 every 2 minutes. A little under both.
constexpr size_t kShort = 18, kLong = 95;
constexpr auto kShortWindow = std::chrono::seconds(1), kLongWindow = std::chrono::seconds(120);
constexpr size_t kMaxBody = 2 << 20;  // a match is about 30 KB, Data Dragon's champion list about 300 KB
}  // namespace

const std::vector<Region>& regions() {
    static const std::vector<Region> list{
        {"EUW", "euw1", "europe", "europe"},   {"EUNE", "eun1", "europe", "europe"}, {"TR", "tr1", "europe", "europe"},
        {"RU", "ru", "europe", "europe"},      {"ME", "me1", "europe", "europe"},    {"NA", "na1", "americas", "americas"},
        {"BR", "br1", "americas", "americas"}, {"LAN", "la1", "americas", "americas"}, {"LAS", "la2", "americas", "americas"},
        {"KR", "kr", "asia", "asia"},          {"JP", "jp1", "asia", "asia"},        {"OCE", "oc1", "sea", "asia"},
        {"SG", "sg2", "sea", "asia"},          {"TW", "tw2", "sea", "asia"},         {"VN", "vn2", "sea", "asia"},
    };
    return list;
}

const Region& findRegion(const std::string& name) {
    for (const Region& r : regions())
        if (name == r.name) return r;
    return regions().front();
}

void Riot::configure(const std::string& key, const std::string& region) {
    std::lock_guard<std::mutex> lock(m_);
    key_ = key;
    region_ = findRegion(region);
}

void Riot::stop() {
    stop_ = true;
    cv_.notify_all();
}

bool Riot::waitSlot() {
    std::unique_lock<std::mutex> lock(m_);
    for (;;) {
        if (stop_) return false;
        const auto now = std::chrono::steady_clock::now();
        while (!sent_.empty() && now - sent_.front() >= kLongWindow) sent_.pop_front();
        size_t lastSecond = 0;
        for (auto it = sent_.rbegin(); it != sent_.rend() && now - *it < kShortWindow; ++it) ++lastSecond;
        auto until = blockedUntil_;
        if (sent_.size() >= kLong) until = std::max(until, sent_.front() + kLongWindow);
        if (lastSecond >= kShort) until = std::max(until, sent_[sent_.size() - kShort] + kShortWindow);
        if (until <= now) {
            sent_.push_back(now);
            waiting_ = false;
            return true;
        }
        waiting_ = until - now > std::chrono::seconds(2);
        cv_.wait_until(lock, until);
    }
}

std::chrono::steady_clock::time_point Riot::roomAt(size_t share) {
    std::lock_guard<std::mutex> lock(m_);
    const auto now = std::chrono::steady_clock::now();
    while (!sent_.empty() && now - sent_.front() >= kLongWindow) sent_.pop_front();
    auto at = std::max(now, blockedUntil_);
    if (share > 0 && sent_.size() >= share) at = std::max(at, sent_[sent_.size() - share] + kLongWindow);
    return at;
}

Result Riot::get(const std::string& path, nlohmann::json& out, bool regional, bool account) {
    std::string key, host;
    {
        std::lock_guard<std::mutex> lock(m_);
        key = key_;
        host = account ? region_.account : regional ? region_.regional : region_.platform;
    }
    if (key.empty()) return Result::Refused;
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (!waitSlot()) return Result::Stopped;
        lr::http::Request req;
        req.url = "https://" + host + ".api.riotgames.com" + path;
        req.headers = {"X-Riot-Token: " + key, "Accept: application/json"};
        req.maxBody = kMaxBody;
        req.cancel = &stop_;
        const lr::http::Response r = lr::http::get(req);
        if (stop_) return Result::Stopped;
        if (!r.available) return Result::NoCurl;
        if (r.curlError != 0) {
            LOG_INFO("league: %s: no answer (curl error %d)", path.c_str(), r.curlError);
            return Result::Offline;
        }
        if (r.status == 429 || r.status == 503) {  // over a limit (or Riot busy): wait as long as it says, then once more
            const long wait = r.retryAfter > 0 ? std::min(r.retryAfter, 120L) : 10;
            LOG_INFO("league: Riot says wait %ld s (HTTP %ld)", wait, r.status);
            {
                std::lock_guard<std::mutex> lock(m_);
                blockedUntil_ = std::chrono::steady_clock::now() + std::chrono::seconds(wait);
            }
            continue;
        }
        if (r.status == 404) return Result::NotFound;
        if (r.status == 401 || r.status == 403) {
            LOG_INFO("league: Riot refused the key (HTTP %ld)", r.status);
            return Result::Refused;
        }
        if (!r.ok()) {
            LOG_INFO("league: %s: HTTP %ld", path.c_str(), r.status);
            return Result::Error;
        }
        out = nlohmann::json::parse(r.body, nullptr, false);
        return out.is_discarded() ? Result::Error : Result::Ok;
    }
    return Result::Error;
}

// ---------------------------------------------------------------- Data Dragon

namespace {
nlohmann::json fetchJson(const std::string& url, const std::atomic<bool>& stop) {
    lr::http::Request req;
    req.url = url;
    req.maxBody = kMaxBody;
    req.cancel = &stop;
    const lr::http::Response r = lr::http::get(req);
    if (!r.ok()) return nlohmann::json();
    nlohmann::json j = nlohmann::json::parse(r.body, nullptr, false);
    return j.is_discarded() ? nlohmann::json() : j;
}

std::map<int, std::string> readMap(const nlohmann::json& j) {
    std::map<int, std::string> out;
    if (!j.is_object()) return out;
    for (auto it = j.begin(); it != j.end(); ++it)
        if (it.value().is_string()) out[std::atoi(it.key().c_str())] = it.value().get<std::string>();
    return out;
}

nlohmann::json writeMap(const std::map<int, std::string>& m) {
    nlohmann::json j = nlohmann::json::object();
    for (const auto& [id, name] : m) j[std::to_string(id)] = name;
    return j;
}
}  // namespace

void Names::load(const std::string& folder, const std::atomic<bool>& stop) {
    namespace fs = std::filesystem;
    const fs::path file = fs::path(folder) / "ddragon.json";
    nlohmann::json cache;
    if (std::ifstream in(file); in) cache = nlohmann::json::parse(in, nullptr, false);
    if (cache.is_discarded() || !cache.is_object()) cache = nlohmann::json::object();
    const auto apply = [this](const nlohmann::json& c) {
        std::lock_guard<std::mutex> lock(m_);
        champions_ = readMap(c.value("champions", nlohmann::json()));
        spells_ = readMap(c.value("spells", nlohmann::json()));
        runes_ = readMap(c.value("runes", nlohmann::json()));
    };
    apply(cache);
    const int64_t now = std::time(nullptr);
    if (now - cache.value("checked", int64_t{0}) < 24 * 3600 && cache.contains("champions")) return;

    const nlohmann::json versions = fetchJson("https://ddragon.leagueoflegends.com/api/versions.json", stop);
    if (!versions.is_array() || versions.empty() || !versions[0].is_string()) return;  // offline: the names on disk (if any) stay
    const std::string version = versions[0].get<std::string>();
    if (version != cache.value("version", std::string())) {
        const std::string base = "https://ddragon.leagueoflegends.com/cdn/" + version + "/data/en_US/";
        const nlohmann::json champ = fetchJson(base + "champion.json", stop), spell = fetchJson(base + "summoner.json", stop),
                             rune = fetchJson(base + "runesReforged.json", stop);
        if (!champ.contains("data") || !spell.contains("data") || !rune.is_array()) return;
        std::map<int, std::string> c, s, r;
        for (const auto& [k, v] : champ["data"].items()) c[std::atoi(v.value("key", "0").c_str())] = v.value("name", k);
        for (const auto& [k, v] : spell["data"].items()) s[std::atoi(v.value("key", "0").c_str())] = v.value("name", k);
        for (const auto& style : rune) {
            if (!style.is_object()) continue;
            r[style.value("id", 0)] = style.value("name", "");
            for (const auto& slot : style.value("slots", nlohmann::json::array()))
                for (const auto& p : slot.value("runes", nlohmann::json::array())) r[p.value("id", 0)] = p.value("name", "");
        }
        cache["version"] = version;
        cache["champions"] = writeMap(c);
        cache["spells"] = writeMap(s);
        cache["runes"] = writeMap(r);
        LOG_INFO("league: Data Dragon %s: %zu champions", version.c_str(), c.size());
    }
    cache["checked"] = now;
    apply(cache);
    std::error_code ec;
    fs::create_directories(folder, ec);
    const fs::path tmp = file.string() + ".tmp";
    if (std::ofstream out(tmp); out) {
        out << cache.dump();
        out.close();
        fs::rename(tmp, file, ec);
    }
}

std::string Names::champion(int id) const {
    std::lock_guard<std::mutex> lock(m_);
    auto it = champions_.find(id);
    return it == champions_.end() ? (id > 0 ? "#" + std::to_string(id) : "") : mcduText(it->second);
}

std::string Names::spell(int id) const {
    std::lock_guard<std::mutex> lock(m_);
    auto it = spells_.find(id);
    return it == spells_.end() ? "" : mcduText(it->second);
}

std::string Names::rune(int id) const {
    std::lock_guard<std::mutex> lock(m_);
    auto it = runes_.find(id);
    return it == runes_.end() ? "" : mcduText(it->second);
}

// ---------------------------------------------------------------- text

std::string urlEncode(const std::string& text) {
    std::string out;
    for (unsigned char c : text) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else {
            char buf[4];
            std::snprintf(buf, sizeof buf, "%%%02X", c);
            out += buf;
        }
    }
    return out;
}

namespace {
// U+00C0..U+017F: the plain letters of each accented Latin letter ("" for the two signs there: × ÷)
const char* const kLatinFold[192] = {
    "A", "A", "A", "A", "A", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I", "I",  // U+00C0
    "D", "N", "O", "O", "O", "O", "O", "", "O", "U", "U", "U", "U", "Y", "TH", "SS",  // U+00D0
    "A", "A", "A", "A", "A", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I", "I",  // U+00E0
    "D", "N", "O", "O", "O", "O", "O", "", "O", "U", "U", "U", "U", "Y", "TH", "Y",  // U+00F0
    "A", "A", "A", "A", "A", "A", "C", "C", "C", "C", "C", "C", "C", "C", "D", "D",  // U+0100
    "D", "D", "E", "E", "E", "E", "E", "E", "E", "E", "E", "E", "G", "G", "G", "G",  // U+0110
    "G", "G", "G", "G", "H", "H", "H", "H", "I", "I", "I", "I", "I", "I", "I", "I",  // U+0120
    "I", "I", "IJ", "IJ", "J", "J", "K", "K", "K", "L", "L", "L", "L", "L", "L", "L",  // U+0130
    "L", "L", "L", "N", "N", "N", "N", "N", "N", "N", "N", "N", "O", "O", "O", "O",  // U+0140
    "O", "O", "OE", "OE", "R", "R", "R", "R", "R", "R", "S", "S", "S", "S", "S", "S",  // U+0150
    "S", "S", "T", "T", "T", "T", "T", "T", "U", "U", "U", "U", "U", "U", "U", "U",  // U+0160
    "U", "U", "U", "U", "W", "W", "Y", "Y", "Y", "Z", "Z", "Z", "Z", "Z", "Z", "S",  // U+0170
};
// what the unit's font has besides ASCII: ° ← ↑ → ↓ ☐ Δ ▶ ◀ ⬡
bool unitHas(char32_t c) {
    switch (c) {
        case 0xB0: case 0x2190: case 0x2191: case 0x2192: case 0x2193: case 0x2610: case 0x394: case 0x25B6: case 0x25C0: case 0x2B21: return true;
        default: return false;
    }
}
}  // namespace

std::string mcduText(const std::string& utf8) {
    std::string out;
    for (size_t i = 0; i < utf8.size();) {
        const unsigned char c = static_cast<unsigned char>(utf8[i]);
        if (c < 0x80) {
            out += c < 0x20 ? ' ' : static_cast<char>(std::toupper(c));
            ++i;
            continue;
        }
        size_t len = (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 1;
        if (i + len > utf8.size()) len = 1;
        char32_t cp = len == 2 ? (c & 0x1Fu) : len == 3 ? (c & 0x0Fu) : (c & 0x07u);
        for (size_t k = 1; k < len; ++k) cp = (cp << 6) | (static_cast<unsigned char>(utf8[i + k]) & 0x3Fu);
        if (len == 1) cp = 0xFFFD;
        if (cp >= 0x300 && cp <= 0x36F) {  // an accent written apart from its letter: dropped
        } else if (cp >= 0xC0 && cp <= 0x17F && *kLatinFold[cp - 0xC0]) {
            out += kLatinFold[cp - 0xC0];
        } else if (unitHas(cp)) {
            out.append(utf8, i, len);
        } else {
            out += "\xe2\x98\x90";  // ☐: a letter of another alphabet, a symbol, an emoji
        }
        i += len;
    }
    return out;
}

}  // namespace league
