// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// Drives a Saitek X52's MFD (x52/X52Pages.hpp), its clock and its LEDs. Its thread only exists while a unit is plugged in and the
// X52 is on in the settings; it sleeps until the mini stick moves, a sim value changes or a line is due (ten times a second in
// flight, twice on the desktop), and only lines that changed are written. The joystick itself stays with the kernel: the sim and
// the profile's bindings see every button and axis as before (the mini stick and its button too).
#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "desktop/AudioControl.hpp"
#include "desktop/DesktopTypes.hpp"
#include "fcu/FcuService.hpp"
#include "mcdu/SystemInfo.hpp"
#include "x52/X52Pages.hpp"
#include "x52/X52Protocol.hpp"

namespace lr::x52 {

struct ServiceStatus {
    bool running = false, deviceOpen = false;
    uint16_t productId = 0;
    std::string usbPath, error;
    bool simOwns = false;
    fcu::AircraftKind kind = fcu::AircraftKind::Generic;
    std::string aircraft;
    std::string page;                          // the page shown ("" none)
    std::array<std::string, kLines> lines{};   // what the MFD shows now
    bool shift = false, blinking = false;
    uint64_t requests = 0;                     // vendor requests sent since the unit was opened
};

class X52Service {
public:
    struct Hooks {
        std::function<void(const std::string& code)> fireCode;                  // calculator code, once
        std::function<void(const std::vector<std::string>& codes)> watchCodes;  // values to keep reading ({} for none)
        std::function<std::optional<double>(const std::string& code)> readCode;
        std::function<void(bool)> wantWaypoints;                                // the GPS's waypoint names, while FLIGHT PLAN shows
        std::function<std::pair<std::string, std::string>()> waypoints;          // previous, next
    };

    explicit X52Service(Hooks hooks);
    ~X52Service();

    void configure(const desktop::X52Config& cfg);
    void setUnit(const std::optional<Unit>& unit);  // nullopt when none is plugged in
    void setSim(const fcu::SimState& sim);
    void simValuesChanged();  // any thread: the lines follow at once
    // The dynamic lights (DynamicLights, conditions "x52"), any thread: the LEDs' level 0..255 and whether the i (and the stick's
    // hat) is dark: the pattern of a condition plays on it; a level of -1: the settings' level again, the i lit.
    void setLightLevel(int level, bool iDark);
    bool unitOpen() const { return unitOpen_; }
    ServiceStatus status() const;
    // The fuel and baro units changed on the unit since the last call: copied into `cfg` (to be saved), true when there were.
    bool applyRuntimePrefs(desktop::X52Config& cfg);
    void stop();

private:
    using Clock = std::chrono::steady_clock;
    void updateThread();
    void wake();
    void run();
    bool openUnit(const Unit& u);
    void closeUnit(const char* reason);
    bool send(const Command& c);
    bool sendAll(const std::vector<Command>& cs) {
        for (const Command& c : cs)
            if (!send(c)) return false;
        return true;
    }
    void readInput(Context& ctx);
    void resyncInput(Context& ctx);  // after SYN_DROPPED: the page button and the mini stick as the device has them
    void apply(const Effects& e);
    void refresh(Clock::time_point now, bool force);
    void sendClock(bool force);
    void sendLeds(const Context& ctx, bool force);
    void sendLightLevel(bool force);  // the LEDs' level and blink
    Context context(Clock::time_point now);
    void blank();

    Hooks hooks_;
    mutable std::mutex m_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> simChanged_{false};
    std::atomic<bool> unitOpen_{false};
    std::atomic<int> lightLevel_{-1};
    std::atomic<bool> lightBlink_{false};
    int wakeFd_ = -1;

    // set by other threads, read by the service thread under m_
    desktop::X52Config cfg_;
    std::optional<Unit> unit_;
    fcu::SimState sim_;
    ServiceStatus status_;
    bool runtimeChanged_ = false;
    std::string runtimeFuel_;
    bool runtimeInHg_ = false;

    // the service thread only
    desktop::X52Config active_;
    fcu::SimState activeSim_;
    std::optional<Unit> open_;
    int usbFd_ = -1, eventFd_ = -1;
    Clock::time_point retryAt_{};
    Pages pages_;
    Stick stick_;
    bool pageHeld_ = false;      // the page button, as last read
    bool inputDropped_ = false;  // SYN_DROPPED seen: events are skipped up to the next SYN_REPORT
    std::array<std::string, kLines> shown_{};
    bool shownValid_ = false;
    std::array<bool, kLines> lineFailed_{};  // a line whose last write failed part way: sent again at the next refresh
    std::optional<bool> shift_, blink_;
    Clock::time_point blinkSince_{};  // the blink was last started: the i is dark only in its first part
    std::map<int, bool> ledsSent_;  // LED number -> on
    int ledLevelSent_ = -1, mfdPercentSent_ = -1;  // 0xB2's value (0..128), the MFD's percent
    int clockMinute_ = -1;
    bool zuluSent_ = false;
    std::vector<std::string> watched_;
    bool waypointsWanted_ = false;
    Clock::time_point nextRefresh_{};
    uint64_t requests_ = 0;
    // the PC page
    mcdu::SystemInfo systemInfo_;
    bool systemHeld_ = false;
    desktop::AudioControl audio_;
    PcInfo pc_;
    Clock::time_point nextPc_{};
};

}  // namespace lr::x52
