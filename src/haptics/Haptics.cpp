// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "haptics/Haptics.hpp"

#include <algorithm>
#include <cmath>
#include <set>

#include "util/Log.hpp"

namespace lr::haptics {

using clock = std::chrono::steady_clock;

const std::vector<RuleInfo>& ruleInfos() {
    static const std::vector<RuleInfo> infos = {
        {"ground_roll", "Ground roll", "On the ground, by speed"},
        {"touchdown", "Touchdown", "Wheels touch the ground"},
        {"stall", "Stall warning", "Stall warning on"},
        {"overspeed", "Overspeed", "Overspeed warning on"},
        {"gear", "Gear transit", "Gear moving or locking"},
        {"flaps", "Flaps moving", "Flaps or slats moving"},
        {"speedbrake", "Speed brake", "Spoilers out in flight"},
        {"reverse", "Reverse thrust", "Reversers deployed"},
        {"engine", "Takeoff thrust", "High thrust on the ground"},
        {"rotor", "Rotor", "Helicopter rotor turning, more with the collective"},
        {"rotor_low", "Low rotor speed", "Helicopter rotor too slow in flight"},
        {"turbulence", "Turbulence / G", "G-force changes in flight"},
        {"brakes", "Wheel braking", "Braking at speed"},
    };
    return infos;
}

HapticsEngine::HapticsEngine(sim::SimBridge& bridge, WinwingHidManager& hid) : bridge_(bridge), hid_(hid) {}
HapticsEngine::~HapticsEngine() { stop(); }

void HapticsEngine::addRule(ExtraRule rule) {
    if (running_) { LOG_ERROR("Vibration rule %s added after the start: ignored", rule.id.c_str()); return; }
    extraRules_.push_back(std::move(rule));
    brokenRules_.push_back(false);
}

void HapticsEngine::addOutput(std::function<void(const HapticsOutputFrame&)> output) {
    if (running_) { LOG_ERROR("Vibration output added after the start: ignored"); return; }
    outputs_.push_back(std::move(output));
    brokenOutputs_.push_back(false);
}

std::vector<RuleInfo> HapticsEngine::rules() const {
    std::vector<RuleInfo> out = ruleInfos();
    for (const auto& r : extraRules_) out.push_back({r.id.c_str(), r.label.c_str(), r.description.c_str()});
    return out;
}

void HapticsEngine::start() {
    if (running_) return;
    running_ = true;
    thread_ = std::thread([this] { threadMain(); });
}

void HapticsEngine::stop() {
    if (!running_) return;
    running_ = false;
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
    hid_.allOff();
}

void HapticsEngine::setConfig(const HapticsConfig& cfg) {
    {
        std::lock_guard<std::mutex> lock(m_);
        cfg_ = cfg;
    }
    cv_.notify_all();  // the thread decides about the sim's telemetry (enabled and a device present)
    for (const auto& [key, dc] : cfg.devices) {
        if (dc.identity.known()) hid_.setIdentity(key, dc.identity);
    }
}

HapticsConfig HapticsEngine::config() const {
    std::lock_guard<std::mutex> lock(m_);
    return cfg_;
}

HapticsStatus HapticsEngine::status() const {
    std::lock_guard<std::mutex> lock(m_);
    return status_;
}

void HapticsEngine::pulse(const std::string& deviceKey, float left, float right, int ms) {
    {
        std::lock_guard<std::mutex> lock(m_);
        pulses_[deviceKey] = {clock::now() + std::chrono::milliseconds(ms), left, right};
    }
    cv_.notify_all();
}

void HapticsEngine::stopAll() {
    {
        std::lock_guard<std::mutex> lock(m_);
        pulses_.clear();
        globalPulses_.clear();
    }
    hid_.allOff();
}

static float clamp01(double v) { return static_cast<float>(std::clamp(v, 0.0, 1.0)); }

void HapticsEngine::evaluate(const sim::Telemetry& t, float& left, float& right, std::map<std::string, float>& contrib) {
    const auto now = clock::now();
    const bool onGround = t.onGround > 0.5;
    const double phase = std::chrono::duration<double>(now.time_since_epoch()).count();

    auto add = [&](const char* id, double level, bool both = true, bool l = true, bool r = true) {
        const RuleConfig rc = cfg_.rule(id);
        if (!rc.enabled) return;
        const float v = clamp01(level * rc.gain);
        contrib[id] = std::max(contrib[id], v);
        if (both || l) left = std::max(left, v);
        if (both || r) right = std::max(right, v);
    };

    // --- state updates ---
    if (!onGround) lastAirborneVs_ = t.verticalSpeedFpm;
    const bool flapsMoving = flaps_.update(t.flapsPct, now);
    gSmooth_ = gSmooth_ * 0.6 + t.gForce * 0.4;

    // --- rules ---
    if (onGround && t.groundSpeedKt > 2) add("ground_roll", 0.08 + 0.45 * std::min(1.0, t.groundSpeedKt / 90.0));

    if (onGround && !prevOnGround_) {
        const double sink = std::fabs(lastAirborneVs_);
        const float level = clamp01(0.25 + 0.75 * std::min(1.0, sink / 700.0));
        globalPulses_.push_back({now + std::chrono::milliseconds(350), level, level});
        LOG_INFO("Touchdown detected (%.0f fpm) -> vibration pulse %.0f%%", sink, level * 100);
    }

    // not on the ground: the sim sets the stall warning there too (the S-64F helicopter with its rotor stopped)
    if (t.stallWarning > 0.5 && !onGround) add("stall", std::fmod(phase * 5.0, 1.0) < 0.5 ? 0.9 : 0.3);
    if (t.overspeedWarning > 0.5) add("overspeed", 0.55);

    const bool gearTransit = t.gearPct > 0.02 && t.gearPct < 0.98;
    if (gearTransit) add("gear", 0.25);
    const bool prevTransit = prevGear_ > 0.02 && prevGear_ < 0.98;
    if (prevTransit && !gearTransit) {
        const RuleConfig rc = cfg_.rule("gear");
        if (rc.enabled) globalPulses_.push_back({now + std::chrono::milliseconds(180), clamp01(0.5 * rc.gain), clamp01(0.5 * rc.gain)});
    }

    if (flapsMoving) add("flaps", 0.15);

    if (const double sb = speedbrakeLevel(t); sb > 0) add("speedbrake", sb);

    const double rev = std::max(t.reverse1, t.reverse2);
    if (rev > 0.05) add("reverse", 0.25 + 0.5 * rev);

    if (const double engine = groundEngineLevel(t); engine > 0) add("engine", engine);

    const float rotor = rotorVibration(t);
    if (rotor > 0.f) add("rotor", rotor);
    if (rotorLow(t)) add("rotor_low", std::fmod(phase * 5.0, 1.0) < 0.5 ? 0.9 : 0.3);

    if (!onGround) {
        const double d = std::fabs(gSmooth_ - 1.0);
        if (d > 0.06) add("turbulence", std::min(1.0, (d - 0.06) * 2.5) * 0.8);
    }

    const double brake = std::max(t.brakeLeft, t.brakeRight);
    if (onGround && t.groundSpeedKt > 15 && brake > 0.25) add("brakes", 0.1 + 0.3 * brake);

    for (size_t i = 0; i < extraRules_.size(); ++i) {  // the rules of the plugins
        if (brokenRules_[i]) continue;
        try {
            add(extraRules_[i].id.c_str(), extraRules_[i].level(t));
        } catch (const std::exception& e) {
            brokenRules_[i] = true;
            LOG_ERROR("Vibration rule %s threw (%s): switched off until the program is restarted", extraRules_[i].id.c_str(), e.what());
        }
    }

    // --- pulses ---
    const RuleConfig td = cfg_.rule("touchdown");
    for (size_t i = 0; i < globalPulses_.size();) {
        if (now >= globalPulses_[i].until) { globalPulses_.erase(globalPulses_.begin() + static_cast<long>(i)); continue; }
        const float gain = td.enabled ? td.gain : 0.f;
        const float l = clamp01(globalPulses_[i].left * gain), r = clamp01(globalPulses_[i].right * gain);
        contrib["touchdown"] = std::max(contrib["touchdown"], std::max(l, r));
        left = std::max(left, l);
        right = std::max(right, r);
        ++i;
    }

    logRuleStarts(t, contrib, now);
    prevOnGround_ = onGround;
    prevGear_ = t.gearPct;
}

// One log line when a rule starts to vibrate, with the flight data behind it, so that a vibration nobody expected can be explained from the
// session log. At most one line per rule every 10 s (turbulence comes and goes).
void HapticsEngine::logRuleStarts(const sim::Telemetry& t, const std::map<std::string, float>& contrib, clock::time_point now) {
    std::set<std::string> active;
    for (const auto& [id, level] : contrib) {
        if (level <= 0.f) continue;
        active.insert(id);
        if (activeRules_.count(id)) continue;
        auto last = ruleLogged_.find(id);
        if (last != ruleLogged_.end() && now - last->second < std::chrono::seconds(10)) continue;
        ruleLogged_[id] = now;
        LOG_INFO("Vibration %s starts (%.0f%%): ground %d, IAS %.0f kt, GS %.0f kt, spoilers %.2f (aircraft has them: %d), flaps %.2f, gear %.2f, "
                 "power %.0f, engine type %.0f, reverse %.2f/%.2f, brakes %.2f/%.2f, G %.2f, stall %d, overspeed %d",
                 id.c_str(), level * 100, t.onGround > 0.5, t.iasKt, t.groundSpeedKt, t.spoilersHandle, t.spoilerAvailable > 0.5, t.flapsPct,
                 t.gearPct, t.enginePower(), t.engineType, t.reverse1, t.reverse2, t.brakeLeft, t.brakeRight, t.gForce, t.stallWarning > 0.5,
                 t.overspeedWarning > 0.5);
    }
    activeRules_ = std::move(active);
}

void HapticsEngine::resetRuleState() {
    globalPulses_.clear();
    prevOnGround_ = true;
    prevGear_ = 1;
    lastAirborneVs_ = 0;
    gSmooth_ = 1.0;
    flaps_.reset();
    activeRules_.clear();
}

void HapticsEngine::threadMain() {
    LOG_INFO("Haptics thread started");
    auto nextScan = clock::now();
    std::map<std::string, std::pair<uint8_t, uint8_t>> lastSent;
    bool telemetryOn = false;
    while (running_) {
        const auto now = clock::now();
        if (now >= nextScan) {
            hid_.rescan();
            // a device plugged in is noticed within seconds while flying; on the desktop the scan is rarer
            nextScan = now + std::chrono::seconds(bridge_.status().state == sim::ConnState::Connected ? 3 : 8);
        }
        HapticsConfig cfg;
        std::map<std::string, Pulse> pulses;
        {
            std::lock_guard<std::mutex> lock(m_);
            cfg = cfg_;
            pulses = pulses_;
        }
        // The sim is asked for flight data (about 20 times a second) only while vibration is enabled and a device is plugged in.
        const auto devices = hid_.devices();
        const bool haveDevice = !devices.empty();
        // a plugin's output counts as a device, and it gets the flight data even while vibration is off (it may not be about vibration)
        const bool haveOutput = haveDevice || !outputs_.empty();
        const bool wantTelemetry = (cfg.enabled && haveDevice) || !outputs_.empty();
        if (wantTelemetry != telemetryOn) {
            bridge_.setTelemetryEnabled(wantTelemetry);
            telemetryOn = wantTelemetry;
        }
        const sim::Telemetry t = bridge_.telemetry();
        // The sim keeps sending the values of its sim objects in a menu on MSFS 2024 (the menu's own aircraft: an overspeed warning, a ground
        // speed), so a flight is what the sim says it is, not what the data looks like: its "Sim" state and, as 2024 also says "in a flight"
        // behind its menus, its camera.
        const bool flying = bridge_.inFlight() && t.flightCamera();
        const bool fresh = flying && t.valid && (now - t.time) < std::chrono::seconds(2);

        float left = 0, right = 0;
        std::map<std::string, float> contrib;
        if (cfg.enabled && fresh) {
            std::lock_guard<std::mutex> lock(m_);
            evaluate(t, left, right, contrib);
        } else {
            std::lock_guard<std::mutex> lock(m_);
            resetRuleState();  // the next flight must not inherit a touchdown or a flaps movement from this one
        }
        left = clamp01(left * cfg.master);
        right = clamp01(right * cfg.master);

        for (const auto& dev : devices) {
            float l = left, r = right;
            auto dc = cfg.devices.find(dev.key);
            const bool devEnabled = dc == cfg.devices.end() ? true : dc->second.enabled;
            if (!cfg.enabled || !devEnabled) { l = r = 0; }
            auto p = pulses.find(dev.key);
            if (p != pulses.end()) {
                if (now < p->second.until) { l = std::max(l, p->second.left); r = std::max(r, p->second.right); }
                else { std::lock_guard<std::mutex> lock(m_); pulses_.erase(dev.key); }
            }
            const uint8_t lb = static_cast<uint8_t>(std::lround(l * 255)), rb = static_cast<uint8_t>(std::lround(r * 255));
            auto& last = lastSent[dev.key];
            if (last.first != lb || last.second != rb) {
                if (hid_.setMotors(dev.key, lb, rb)) last = {lb, rb};  // a lost write is tried again, not taken as done
            }
        }
        for (auto it = lastSent.begin(); it != lastSent.end();)  // a device that was unplugged no longer keeps the loop busy
            it = std::any_of(devices.begin(), devices.end(), [&](const WinwingDeviceInfo& d) { return d.key == it->first; }) ? std::next(it) : lastSent.erase(it);
        if (!outputs_.empty()) {
            HapticsOutputFrame frame;
            frame.enabled = cfg.enabled;
            frame.flying = flying;
            frame.fresh = fresh;
            frame.left = cfg.enabled ? left : 0.f;
            frame.right = cfg.enabled ? right : 0.f;
            frame.contrib = contrib;
            frame.telemetry = t;
            for (size_t i = 0; i < outputs_.size(); ++i) {
                if (brokenOutputs_[i]) continue;
                try {
                    outputs_[i](frame);
                } catch (const std::exception& e) {
                    brokenOutputs_[i] = true;
                    LOG_ERROR("Vibration output %zu of a plugin threw (%s): not called again until the program is restarted", i, e.what());
                }
            }
        }
        {
            std::lock_guard<std::mutex> lock(m_);
            status_.left = left;
            status_.right = right;
            status_.contrib = contrib;
            status_.telemetryFresh = fresh;
            status_.flying = flying;
            status_.telemetry = t;
        }
        // 33 ms while something is vibrating or flight data is arriving (it comes about 20 times a second); otherwise a quarter of a second (a new pulse or
        // configuration wakes the thread at once).
        bool motorsOn = false;
        for (const auto& [key, v] : lastSent) motorsOn = motorsOn || v.first || v.second;
        bool pulsing;
        {
            std::lock_guard<std::mutex> lock(m_);
            pulsing = !pulses_.empty() || !globalPulses_.empty();
        }
        const bool busy = ((cfg.enabled || !outputs_.empty()) && fresh) || motorsOn || pulsing;
        {
            std::unique_lock<std::mutex> lock(m_);
            const bool simUp = bridge_.status().state == sim::ConnState::Connected;
            if (running_) cv_.wait_for(lock, std::chrono::milliseconds(busy ? 33 : !simUp ? 2000 : (haveOutput ? 250 : 500)));
        }
    }
    hid_.allOff();
    LOG_INFO("Haptics thread stopped");
}

}  // namespace lr::haptics
