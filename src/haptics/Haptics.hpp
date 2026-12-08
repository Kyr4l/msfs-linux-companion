// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// Telemetry-driven vibration ("SimAppPro style"): flight data from SimConnect is turned into
// motor levels for Winwing devices. Runs on its own thread at ~50 Hz.
#include <atomic>
#include <chrono>
#include <map>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "haptics/FlapsMotion.hpp"

#include "haptics/RotorRules.hpp"
#include "haptics/SpeedbrakeRule.hpp"
#include "haptics/WinwingHid.hpp"
#include "sim/SimBridge.hpp"

namespace lr::haptics {

struct RuleConfig {
    bool enabled = true;
    float gain = 1.0f;
    bool operator==(const RuleConfig&) const = default;
};

struct RuleInfo {
    const char* id;
    const char* label;
    const char* description;
};
const std::vector<RuleInfo>& ruleInfos();  // the built-in rules

// A rule added by a plugin: flight data -> level 0..1, configured (switch, gain) like the built-in ones under its id.
struct ExtraRule {
    std::string id, label, description;
    std::function<float(const sim::Telemetry&)> level;
};

// What every output (a plugin that vibrates something else) is handed on each turn of the haptics thread.
struct HapticsOutputFrame {
    bool enabled = false, flying = false, fresh = false;
    float left = 0, right = 0;  // after the master strength; 0 while vibration is off
    std::map<std::string, float> contrib;
    sim::Telemetry telemetry;
};

struct DeviceConfig {
    bool enabled = true;
    WinwingIdentity identity;  // unknown fields (-1) fall back to the built-in defaults
    bool operator==(const DeviceConfig&) const = default;
};

struct HapticsConfig {
    bool enabled = false;
    float master = 1.0f;
    std::map<std::string, RuleConfig> rules;
    std::map<std::string, DeviceConfig> devices;  // key "4098:b970"
    RuleConfig rule(const std::string& id) const {
        auto it = rules.find(id);
        return it == rules.end() ? RuleConfig{} : it->second;
    }
};

struct HapticsStatus {
    float left = 0, right = 0;             // last computed level 0..1 (before device gain)
    std::map<std::string, float> contrib;  // per rule 0..1
    bool telemetryFresh = false;
    bool flying = false;                   // not in a menu or a loading screen, not paused
    sim::Telemetry telemetry;
};

class HapticsEngine {
public:
    HapticsEngine(sim::SimBridge& bridge, WinwingHidManager& hid);
    ~HapticsEngine();

    void start();
    void stop();
    void setConfig(const HapticsConfig& cfg);
    HapticsConfig config() const;
    HapticsStatus status() const;

    // Plugins, before start(): more rules, and more things to vibrate.
    void addRule(ExtraRule rule);
    void addOutput(std::function<void(const HapticsOutputFrame&)> output);
    std::vector<RuleInfo> rules() const;  // the built-in rules, then those of the plugins (valid while the engine lives)

    // Manual pulse (test buttons): level 0..1 for ms on the given motors.
    void pulse(const std::string& deviceKey, float left, float right, int ms);
    void stopAll();

private:
    struct Pulse {
        std::chrono::steady_clock::time_point until;
        float left, right;
    };
    void threadMain();
    void evaluate(const sim::Telemetry& t, float& left, float& right, std::map<std::string, float>& contrib);
    void logRuleStarts(const sim::Telemetry& t, const std::map<std::string, float>& contrib, std::chrono::steady_clock::time_point now);

    sim::SimBridge& bridge_;
    WinwingHidManager& hid_;
    mutable std::mutex m_;
    std::condition_variable cv_;  // wakes the thread early: a new pulse, a changed configuration, stop
    HapticsConfig cfg_;
    HapticsStatus status_;
    std::map<std::string, Pulse> pulses_;
    std::vector<Pulse> globalPulses_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::deque<ExtraRule> extraRules_;  // fixed once the thread runs; deque: RuleInfo points into the strings
    std::vector<std::function<void(const HapticsOutputFrame&)>> outputs_;
    std::vector<bool> brokenRules_, brokenOutputs_;  // threw once: not called again (haptics thread)

    // rule state (guarded by m_)
    void resetRuleState();
    bool prevOnGround_ = true;
    double prevGear_ = 1;
    double lastAirborneVs_ = 0;
    double gSmooth_ = 1.0;
    FlapsMotion flaps_;
    std::set<std::string> activeRules_;                                         // the rules that vibrated on the last turn
    std::map<std::string, std::chrono::steady_clock::time_point> ruleLogged_;  // when each rule's start was last logged
};

}  // namespace lr::haptics
