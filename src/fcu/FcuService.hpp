// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// Drives the WINCTRL 32 FCU: in flight the aircraft's autopilot (fcu/FcuAircraft.hpp), on the desktop what the settings give each
// display, knob and button (PC load and temperatures, a clock, a timer, the microphone, the voice app, the media player, the MCDU's
// lists). Its thread only exists while a unit is plugged in or the FCU tab is open; it sleeps until the unit sends something or a
// display is due (ten times a second in flight, four times on the desktop), and only what changed is sent.
#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "desktop/AudioControl.hpp"
#include "desktop/DesktopTypes.hpp"
#include "desktop/MediaControl.hpp"
#include "fcu/FcuAircraft.hpp"
#include "fcu/FcuProtocol.hpp"
#include "mcdu/McduProtocol.hpp"
#include "mcdu/SystemInfo.hpp"

namespace lr::fcu {

struct SimState {
    bool active = false;  // MSFS runs: the FCU belongs to the aircraft (until the switch button gives it to the desktop)
    AircraftKind kind = AircraftKind::Generic;
    std::string aircraft;
    bool operator==(const SimState&) const = default;
};

// The MCDU's light levels, for "Follow MCDU" (-1: no unit plugged in).
struct McduLevels {
    int screen = -1, keys = -1, leds = -1;
};

struct ServiceStatus {
    bool running = false, deviceOpen = false;
    std::string devicePath, error;
    uint16_t productId = 0;
    bool simOwns = false;       // the aircraft has the FCU
    bool desktopInSim = false;  // MSFS runs but the switch button gave the FCU to the desktop
    std::string owner;          // "MSFS" or "Desktop"
    std::string aircraft;
    AircraftKind kind = AircraftKind::Generic;
    Display display;  // what the displays show now (drawn on the page too)
    Lamps lamps;
    int backlight = -1, screen = -1, lights = -1;  // the levels sent last, in %
    bool followingMcdu = false;                    // the levels come from the MCDU right now
    bool binding = false;
    bool timerRunning = false, timerDone = false;
    int timerSeconds = 0;
    uint32_t buttonsDown = 0;  // bits of fcu::Button held now (the page shows them)
};

class FcuService {
public:
    struct Hooks {
        std::function<void(const std::string& code)> fireCode;  // calculator code, once
        std::function<void(const std::vector<std::string>& codes)> watchCodes;  // values to keep reading ({} for none)
        std::function<std::optional<double>(const std::string& code)> readCode;
        std::function<void(mcdu::Key)> mcduKey;  // a key of the MCDU's desktop pages
        std::function<McduLevels()> mcduLevels;
    };

    explicit FcuService(Hooks hooks);
    ~FcuService();

    void configure(const desktop::FcuConfig& cfg, const std::string& commsApp);
    void setDevice(const std::string& hidrawPath, uint16_t productId);  // "" when no unit is plugged in
    void setSim(const SimState& sim);
    void setPanelOpen(bool open);  // the FCU tab is shown: the displays are worked out without a unit too
    void pressButton(Button b);    // a click on the page's picture: a press and release
    // Press-to-bind: the next button pressed on the unit is kept instead of acting; takeBoundButton() gives its id once ("" before).
    void bindButton(bool on);
    std::string takeBoundButton();
    ServiceStatus status() const;
    void stop();

private:
    using Clock = std::chrono::steady_clock;
    void updateThread();
    void wake();
    void run();
    void openDevice(const std::string& path);
    void closeDevice(const char* reason);
    bool write(const uint8_t* data, size_t size);
    void readDevice();
    void onButtons(uint32_t bits, Clock::time_point now);
    void act(Button b, bool pressed);  // one press (or release) for whoever has the FCU
    void desktopPress(Button b);
    void timerKnob(Button b);
    void timerToggle();
    void refresh(Clock::time_point now);  // display, lamps and levels
    Display desktopDisplay(Clock::time_point now);
    std::string desktopValue(const std::string& what, size_t width, Clock::time_point now);
    Lamps desktopLamps(Clock::time_point now);
    void readDesktopSources(Clock::time_point now);
    void sendDisplay(const Display& d, bool force);
    void sendLamps(const Lamps& l, bool force);
    void sendLevels(bool force);
    void blank();
    bool simOwns() const { return active_.active && !desktopInSim_; }

    Hooks hooks_;
    mutable std::mutex m_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    int wakeFd_ = -1;

    // set by other threads, read by the service thread under m_
    desktop::FcuConfig cfg_;
    std::string commsApp_;
    std::string wantedPath_;
    uint16_t productId_ = 0;
    SimState sim_;
    bool panelOpen_ = false;
    std::deque<Button> clicks_;
    bool binding_ = false;
    Clock::time_point bindingSince_{};
    std::string boundButton_;
    ServiceStatus status_;

    // the service thread only
    desktop::FcuConfig active_cfg_;
    SimState active_;
    std::string activeComms_;
    int fd_ = -1;
    std::string openPath_;
    Clock::time_point retryOpenAt_{};
    uint8_t seq_ = 1;
    uint32_t bits_ = 0;
    bool bitsValid_ = false;
    bool alt1000_ = false;
    bool desktopInSim_ = false;
    Clock::time_point switchDownAt_{};
    bool switchDown_ = false, switchUsed_ = false;
    std::vector<std::string> watched_;
    Display shown_, lastSent_;
    bool sentValid_ = false;
    Lamps lamps_, lastLamps_;
    bool lampsValid_ = false;
    int lastLevels_[3] = {-1, -1, -1};
    int levels_[3] = {-1, -1, -1};
    bool following_ = false;
    Clock::time_point nextRefresh_{};
    // the desktop's sources, read only while a display or lamp shows them
    mcdu::SystemInfo systemInfo_;
    bool systemHeld_ = false;
    mcdu::SystemSample sample_;
    Clock::time_point nextSample_{};
    desktop::AudioControl audio_;
    desktop::AudioState audioState_;
    Clock::time_point nextAudio_{};
    bool deafenMutedVoice_ = false;
    desktop::MediaControl media_;
    bool mediaOpen_ = false;
    // the timer
    int timerSet_ = 5 * 60;  // seconds set with the knob
    bool timerRunning_ = false, timerDone_ = false;
    Clock::time_point timerEnd_{}, timerDoneAt_{};
    int timerLeft_ = 0;  // while stopped
};

}  // namespace lr::fcu
