// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "app/DynamicLights.hpp"

#include <algorithm>
#include <cmath>

#include "haptics/WinwingHid.hpp"
#include "sim/SimBridge.hpp"
#include "util/Log.hpp"

namespace lr::app {

namespace {
constexpr auto kTick = std::chrono::milliseconds(150);
constexpr auto kRetry = std::chrono::seconds(2);
bool sameRgb(const LightRgb& a, const LightRgb& b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.level == b.level; }
}  // namespace

DynamicLights::DynamicLights(sim::SimBridge& bridge, haptics::WinwingHidManager& winwing) : bridge_(bridge), winwing_(winwing) {
    thread_ = std::thread([this] { loop(); });
}

DynamicLights::~DynamicLights() {
    stop_ = true;
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
    std::vector<Device> devices;
    {
        std::lock_guard<std::mutex> lock(m_);
        devices = devices_;
    }
    for (const auto& d : devices) {
        auto it = runs_.find(d.key);
        if (it != runs_.end() && it->second.live) endLive(d, it->second);
    }
    std::vector<LevelDevice> levels;
    {
        std::lock_guard<std::mutex> lock(m_);
        levels = levelDevices_;
    }
    for (const auto& d : levels) {
        auto it = levelRuns_.find(d.key);
        if (it == levelRuns_.end() || !it->second.live) continue;
        if (d.send) d.send(-1, false);
        else winwing_.setLevel(d.key, d.device, d.family, d.index, it->second.saved);
    }
}

void DynamicLights::setConfig(std::vector<Device> devices, bool enabled) {
    {
        std::lock_guard<std::mutex> lock(m_);
        devices_ = std::move(devices);
        enabled_ = enabled;
        ++configGen_;
    }
    cv_.notify_all();
}

void DynamicLights::setHoldingSource(std::function<std::vector<input::InputId>()> source) {
    std::lock_guard<std::mutex> lock(m_);
    holdingSource_ = std::move(source);
}

bool DynamicLights::running(const std::string& key) const {
    std::lock_guard<std::mutex> lock(m_);
    auto it = shown_.find(key);
    return it != shown_.end() && !it->second.empty();
}

void DynamicLights::setEditing(const std::string& key, bool editing) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (editing) editing_.insert(key);
        else editing_.erase(key);
        ++configGen_;
    }
    cv_.notify_all();
}

void DynamicLights::reloadSaved(const std::string& key) {
    {
        std::lock_guard<std::mutex> lock(m_);
        reload_.insert(key);
        ++configGen_;
    }
    cv_.notify_all();
}

std::vector<std::optional<LightRgb>> DynamicLights::shown(const std::string& key) const {
    std::lock_guard<std::mutex> lock(m_);
    auto it = shown_.find(key);
    return it == shown_.end() ? std::vector<std::optional<LightRgb>>{} : it->second;
}

void DynamicLights::loop() {
    while (!stop_) {
        step();
        std::unique_lock<std::mutex> lock(m_);
        // a pattern is drawn every 30 ms; otherwise every tick is enough
        const auto wait = animating_ ? std::chrono::milliseconds(30) : idle_ ? std::chrono::milliseconds(500) : std::chrono::milliseconds(kTick);
        const uint64_t gen = configGen_;
        cv_.wait_for(lock, wait, [&] { return stop_.load() || configGen_ != gen; });
    }
}

void DynamicLights::setLevelConfig(std::vector<LevelDevice> devices) {
    {
        std::lock_guard<std::mutex> lock(m_);
        levelDevices_ = std::move(devices);
        ++configGen_;
    }
    cv_.notify_all();
}

int DynamicLights::levelNow(const std::string& key, std::string* why) const {
    std::lock_guard<std::mutex> lock(m_);
    auto it = levelNow_.find(key);
    if (it == levelNow_.end()) return -1;
    if (why) *why = it->second.second;
    return it->second.first;
}

void DynamicLights::levelStep(bool simReady, bool enabled, const std::map<std::string, double>& values) {
    const std::vector<LevelDevice>& devices = cfgLevels_;
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    std::map<std::string, std::pair<int, std::string>> now;
    bool animating = false;
    for (const auto& d : devices) {
        LevelRun& r = levelRuns_[d.key];
        const bool own = static_cast<bool>(d.send);  // the X52: no saved level to read, it keeps its own
        const bool open = own ? (!d.isOpen || d.isOpen()) : winwing_.isOpen(d.key);
        if (own && !open && r.live) d.send(-1, false);  // the X52 forgets the level: plugged in again, it shows the settings' one
        if (!open || !r.wasOpen) r = {};  // unplugged or new: it shows its own level again
        r.wasOpen = open;
        if (!open) continue;
        if (!(enabled && simReady)) {
            if (r.live) {  // its own level back: read again, it may have been saved meanwhile (Settings tab)
                std::vector<uint8_t> bytes;
                if (own) d.send(-1, false);
                else {
                    if (d.savedOffset && winwing_.readConfigBlock(d.key, d.savedDevice, d.savedFamily, d.savedOffset, 4, bytes) && bytes.size() == 4)
                        r.saved = bytes[static_cast<size_t>(std::clamp(d.savedByte, 0, 3))];
                    winwing_.setLevel(d.key, d.device, d.family, d.index, r.saved);
                }
                LOG_INFO("Dynamic lights: %s back to its own level", d.key.c_str());
                r.live = false;
                r.sent = -1;
            }
            continue;
        }
        if (!r.live) {
            std::vector<uint8_t> bytes;
            if (!own && d.savedOffset && winwing_.readConfigBlock(d.key, d.savedDevice, d.savedFamily, d.savedOffset, 4, bytes) && bytes.size() == 4)
                r.saved = bytes[static_cast<size_t>(std::clamp(d.savedByte, 0, 3))];
            r.live = true;
            r.sent = -1;
            LOG_INFO("Dynamic lights: %s follows the simulator (level)", d.key.c_str());
        }
        std::string why;
        bool blink = false;  // the X52: its i dark
        const int v = own ? x52LevelFor(d.cfg, values, seconds, blink, &why) : levelFor(d.cfg, values, seconds, &why);
        for (const auto& rule : d.cfg.rules)
            if (rule.on && rule.pattern != "steady" && why == rule.name) animating = true;
        if (own) {
            if ((v != r.sent || blink != r.blink) && d.send(v, blink)) r.sent = v, r.blink = blink;
        } else if (v != r.sent && winwing_.sendLevel(d.key, d.device, d.family, d.index, v)) {
            r.sent = v;
        }
        now[d.key] = {v, why};
    }
    std::lock_guard<std::mutex> lock(m_);
    levelNow_ = std::move(now);
    animating_ = animating;
    idle_ = !simReady && std::none_of(levelRuns_.begin(), levelRuns_.end(), [](const auto& x) { return x.second.live; }) &&
            std::none_of(runs_.begin(), runs_.end(), [](const auto& x) { return x.second.live; });
}

void DynamicLights::endLive(const Device& d, Run& r) {
    if (r.originalMode >= 0) winwing_.writeLightMode(d.key, d.device, d.family, static_cast<uint8_t>(r.originalMode));
    LOG_INFO("Dynamic lights: %s back to its own colours", d.key.c_str());
    r.live = false;
    r.shown.clear();
}

void DynamicLights::step() {
    std::set<std::string> reload;
    {
        std::lock_guard<std::mutex> lock(m_);
        reload.swap(reload_);
        if (configGen_ != seenGen_) {
            seenGen_ = configGen_;
            cfgDevices_ = devices_;
            cfgLevels_ = levelDevices_;
            cfgEnabled_ = enabled_;
            cfgEditing_ = editing_;
            // the variables every lit LED and level light reads, watched while the sim runs
            cfgVars_.clear();
            auto want = [&](const std::string& v) {
                if (!v.empty() && std::find(cfgVars_.begin(), cfgVars_.end(), v) == cfgVars_.end()) cfgVars_.push_back(v);
            };
            for (const auto& d : cfgDevices_)
                for (const auto& l : d.lit)
                    for (const auto& st : l.states) want(st.variable);
            for (const auto& d : cfgLevels_) {
                for (const auto& r : d.cfg.rules)
                    if (r.on) want(r.variable);
                if (d.cfg.followPanel) {
                    want(kPanelLights);
                    want(kPanelOn);
                }
            }
            if (!cfgEnabled_) cfgVars_.clear();
        }
    }
    const std::vector<Device>& devices = cfgDevices_;
    const bool enabled = cfgEnabled_;
    const std::set<std::string>& editing = cfgEditing_;
    const auto st = bridge_.status();
    const auto clock = std::chrono::steady_clock::now();
    // a short loss of the sim or of MobiFlight does not hand the lights back and take them again
    if (st.state == sim::ConnState::Connected && st.mobiflight == sim::ModuleState::Detected) lastReady_ = clock;
    const bool simReady = lastReady_ != std::chrono::steady_clock::time_point{} && clock - lastReady_ < std::chrono::seconds(3);
    const std::vector<std::string>& vars = cfgVars_;
    // "B:NAME" is a cockpit input event (a switch's own position, polled by the bridge); anything else an L: variable or calculator code
    auto isInputEvent = [](const std::string& v) { return v.rfind("B:", 0) == 0; };
    if (vars != watched_) {
        watched_ = vars;
        std::vector<std::string> lvars, events;
        for (const auto& v : vars) (isInputEvent(v) ? events : lvars).push_back(v);
        bridge_.watchLVars(lvars, "dynamic-lights");
        bridge_.watchInputEvents(events, "dynamic-lights");
    }
    std::map<std::string, double> values;
    if (simReady)
        for (const auto& v : vars)
            if (auto val = isInputEvent(v) ? bridge_.inputEventValue(v) : bridge_.lvarValue(v)) values[v] = *val;
    levelStep(simReady, enabled, values);
    const auto stepNow = std::chrono::steady_clock::now();
    if (stepNow < nextStep_) return;  // the throttle's LEDs: every tick, not at the pattern rate
    nextStep_ = stepNow + kTick;

    const auto now = std::chrono::steady_clock::now();
    std::map<std::string, std::vector<std::optional<LightRgb>>> shown;
    std::function<std::vector<input::InputId>()> source;
    {
        std::lock_guard<std::mutex> lock(m_);
        source = holdingSource_;
    }
    const std::vector<input::InputId> holding = source ? source() : std::vector<input::InputId>{};
    flashOn_ = !holding.empty() && !flashOn_;
    for (const auto& d : devices) {
        Run& r = runs_[d.key];
        const bool open = winwing_.isOpen(d.key);
        if (!open || !r.wasOpen) {  // unplugged or restarted: it shows its own colours again, in its own mode
            r.live = false;
            r.shown.clear();
            r.savedOk = false;
        }
        r.wasOpen = open;
        if (reload.count(d.key)) r.savedOk = false;
        const bool active = open && enabled && simReady && (!d.lit.empty() || !d.base.empty()) && !editing.count(d.key);
        if (!active) {
            if (r.live) endLive(d, r);
            continue;
        }
        if (now < r.retryAt) {
            if (r.live) shown[d.key] = r.shown;
            continue;
        }
        if (d.base.size() == d.ledCount) {  // the profile's own colours instead of the stored ones (the LEDs that differ are sent)
            if (!r.savedOk || !r.fromBase || r.saved.size() != d.base.size() || !std::equal(r.saved.begin(), r.saved.end(), d.base.begin(), sameRgb)) {
                r.saved = d.base;
                r.savedOk = r.fromBase = true;
                if (r.shown.size() != d.ledCount) r.shown.assign(d.ledCount, std::nullopt);
            }
        } else if (r.fromBase) {  // no light profile any more: the stored colours again
            r.savedOk = r.fromBase = false;
        }
        if (!r.savedOk) {  // the colours it would show: the stored ones of its normal state
            std::vector<uint8_t> bytes;
            if (!winwing_.readConfigBlock(d.key, d.device, d.family, d.savedOffset, d.ledCount * 4, bytes)) {
                r.retryAt = now + kRetry;
                continue;
            }
            r.saved.clear();
            for (size_t i = 0; i + 3 < bytes.size(); i += 4) r.saved.push_back({bytes[i], bytes[i + 1], bytes[i + 2], bytes[i + 3]});
            r.savedOk = true;
            r.shown.assign(d.ledCount, std::nullopt);  // send the whole table again
        }
        if (!r.live) {
            uint8_t mode = 0;
            if (!winwing_.readLightMode(d.key, d.device, d.family, mode)) {
                r.retryAt = now + kRetry;
                continue;
            }
            r.originalMode = mode == haptics::kWinwingLiveLightMode ? d.normalMode : mode;
            if (mode != haptics::kWinwingLiveLightMode && !winwing_.writeLightMode(d.key, d.device, d.family, haptics::kWinwingLiveLightMode)) {
                r.retryAt = now + kRetry;
                continue;
            }
            r.live = true;
            r.shown.assign(d.ledCount, std::nullopt);
            LOG_INFO("Dynamic lights: %s follows the simulator (%zu LEDs)", d.key.c_str(), d.lit.size());
        }
        std::vector<LightRgb> want = r.saved;
        for (const auto& l : d.lit) {
            if (l.index >= want.size()) continue;
            want[l.index] = colourFor(l, r.saved[l.index], values);
            if (std::find(holding.begin(), holding.end(), l.input) == holding.end()) continue;
            // held, waiting for its hold time: flashes, in its own colour (an LED that is off now flashes in the colour of its ON state)
            LightRgb lit = want[l.index];
            if (lit.level == 0 || (lit.r == 0 && lit.g == 0 && lit.b == 0)) {
                if (!l.states.empty()) lit = {l.states.back().r, l.states.back().g, l.states.back().b, l.states.back().level};
                if (lit.level == 0 || (lit.r == 0 && lit.g == 0 && lit.b == 0)) lit = {255, 255, 255, 230};
            }
            want[l.index] = flashOn_ ? lit : LightRgb{0, 0, 0, 0};
        }
        std::vector<haptics::LiveLed> diffs;
        for (size_t i = 0; i < want.size() && i < r.shown.size(); ++i)
            if (!r.shown[i] || !sameRgb(*r.shown[i], want[i])) diffs.push_back({static_cast<uint32_t>(i * 4), want[i].r, want[i].g, want[i].b, want[i].level});
        if (!diffs.empty()) {
            if (winwing_.setLiveColors(d.key, d.device, d.family, diffs)) {
                for (const auto& x : diffs) r.shown[x.offset / 4] = want[x.offset / 4];
            } else {
                r.shown.assign(d.ledCount, std::nullopt);  // send everything again shortly
                r.retryAt = now + kRetry;
            }
        }
        shown[d.key] = r.shown;
    }
    std::lock_guard<std::mutex> lock(m_);
    shown_ = std::move(shown);
}

}  // namespace lr::app
