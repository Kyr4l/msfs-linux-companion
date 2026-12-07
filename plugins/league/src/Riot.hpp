// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// Riot's web API with the user's key, and the champion / spell / rune names of Data Dragon (no key needed).
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace league {

struct Region {
    const char* name;      // shown: EUW
    const char* platform;  // euw1
    const char* regional;  // match-v5: europe
    const char* account;   // account-v1: europe (no "sea" there)
};
const std::vector<Region>& regions();
const Region& findRegion(const std::string& name);  // EUW for an unknown name

enum class Result { Ok, NotFound, Refused, Offline, NoCurl, Stopped, Error };

class Riot {
public:
    void configure(const std::string& key, const std::string& region);
    // GET with the key, within Riot's request limits (waits for a free slot). `regional`: the regional host (account, match) instead of the
    // platform one. `account` picks account-v1's host.
    Result get(const std::string& path, nlohmann::json& out, bool regional = false, bool account = false);
    bool waiting() const { return waiting_; }
    // When fewer than `share` requests will have been sent in Riot's 2-minute window: background work (the match history) waits for
    // that, so it never takes the room a live game needs.
    std::chrono::steady_clock::time_point roomAt(size_t share);
    void stop();
    void restart() { stop_ = false; }
    const std::atomic<bool>& stopFlag() const { return stop_; }

private:
    bool waitSlot();  // false: stopped
    std::mutex m_;
    std::condition_variable cv_;
    std::string key_;
    Region region_ = regions().front();
    std::deque<std::chrono::steady_clock::time_point> sent_;  // the last 120 s, at most kLong entries
    std::chrono::steady_clock::time_point blockedUntil_{};
    std::atomic<bool> stop_{false}, waiting_{false};
};

// Names by id, from Data Dragon; kept on disk and read again once a day.
class Names {
public:
    void load(const std::string& folder, const std::atomic<bool>& stop);
    std::string champion(int id) const;
    std::string spell(int id) const;
    std::string rune(int id) const;

private:
    mutable std::mutex m_;
    std::map<int, std::string> champions_, spells_, runes_;
};

std::string urlEncode(const std::string& text);
std::string mcduText(const std::string& utf8);  // upper case, accents dropped, what the MCDU cannot draw as a square (☐)

}  // namespace league
