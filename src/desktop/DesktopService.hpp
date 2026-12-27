// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// Decides who owns the hardware: the simulator while it runs, the desktop otherwise. poll() runs on the main thread and does its work about once a second.
#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "desktop/DesktopEngine.hpp"
#include "desktop/DesktopTypes.hpp"
#include "desktop/DiscordPresence.hpp"
#include "desktop/Gamepad.hpp"
#include "desktop/Uinput.hpp"
#include "fcu/FcuService.hpp"
#include "mcdu/McduService.hpp"
#include "x52/X52Service.hpp"

namespace lr::sim { class SimBridge; }
namespace lr::app { class Engine; }
namespace lr::haptics { class WinwingHidManager; }

namespace lr::desktop {

struct ServiceStatus {
    bool simRunning = false;      // MSFS is running: the desktop controls wait
    bool controlsActive = false;  // joystick input goes to the desktop right now
    bool gamepadActive = false;   // the virtual Xbox pad is there and follows the HOTAS
    std::string gamepadError;
    std::string error;
};

class DesktopService {
public:
    DesktopService(sim::SimBridge& bridge, app::Engine& engine, haptics::WinwingHidManager& winwing);
    ~DesktopService();

    void setAxisProbe(DesktopEngine::AxisProbe probe) { engine_.setAxisProbe(probe); gamepad_.setAxisProbe(std::move(probe)); }
    // Where the FCU's presses go while the aircraft has it (the input manager, for the profile's bindings). Set once, before poll().
    void setFcuInput(std::function<void(fcu::Button, bool)> fn) { fcuInput_ = std::move(fn); }
    // Which aircraft's MCDU keys are known: aircraft id and the prefix of its H events (data/*_keypads.json).
    void setKeypads(std::vector<std::pair<std::string, std::string>> prefixes);
    void configure(const Config& cfg, const McduConfig& mcdu, const FcuConfig& fcu, const X52Config& x52);
    void configureApi(const api::ApiConfig& cfg) { api_.configure(cfg); }
    void configureDiscord(const DiscordConfig& cfg) { discord_.configure(cfg); }
    // The Gamepad mode: on or off, and the profile it runs (the Gamepad page's unsaved edits while it is open).
    void configureGamepad(const GamepadConfig& cfg);
    PadState gamepadState() const { return gamepad_.state(); }
    void stop();

    void onInput(const input::InputEvent& ev) { engine_.onInput(ev); gamepad_.onInput(ev); }  // input thread
    int tick() { return engine_.tick(); }                               // input thread

    void poll();
    ServiceStatus status() const;
    mcdu::McduService& mcdu() { return mcdu_; }
    fcu::FcuService& fcu() { return fcu_; }
    x52::X52Service& x52() { return x52_; }
    api::GameApi& api() { return api_; }
    DiscordPresence& discord() { return discord_; }

private:
    using Clock = std::chrono::steady_clock;
    void tapKeys(const std::vector<int>& keys);

    sim::SimBridge& bridge_;
    app::Engine& simEngine_;
    haptics::WinwingHidManager& winwing_;
    std::function<void(fcu::Button, bool)> fcuInput_;
    UinputSink sink_;
    DesktopEngine engine_{sink_};
    UinputPad pad_;
    GamepadEngine gamepad_{pad_};
    mcdu::McduService mcdu_;
    api::GameApi api_;  // after mcdu_: gone before it (stop() stops the MCDU's thread first)
    fcu::FcuService fcu_;  // after mcdu_: its hooks press the MCDU's keys (stop() stops the FCU first)
    x52::X52Service x52_;  // the Saitek X52's MFD
    std::atomic<bool> mcduWaypoints_{false}, x52Waypoints_{false};  // who wants the GPS's waypoint names
    void wantWaypoints();
    DiscordPresence discord_{bridge_};  // the Discord status while MSFS runs
    std::atomic<int> mcduRoom_{-1};  // the room light the MCDU reads, for the FCU's automatic brightness (-1: no unit)
    std::atomic<bool> mcduAsleep_{false};

    mutable std::mutex m_;
    bool enabled_ = false, gamepadEnabled_ = false, x52Enabled_ = false;
    std::vector<std::pair<std::string, std::string>> prefixes_;
    bool simUp_ = false, processRunning_ = false, stopped_ = false;
    std::string iniCheckedFor_;  // the aircraft whose L: variables were looked at for the iniBuilds MCDU keys
    bool iniFound_ = false, iniChecked_ = false;
    std::vector<std::string> lampWatch_;  // the iniBuilds lamp variables being watched (empty: none)
    Clock::time_point nextPoll_{}, nextScan_{}, lastSimSeen_{};

    std::mutex tapMutex_;
    UinputSink tapSink_;
    bool tapOpen_ = false;
};

}  // namespace lr::desktop
