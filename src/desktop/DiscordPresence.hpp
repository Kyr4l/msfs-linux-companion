// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The Discord status while MSFS runs: talks to the Discord client on this computer (its local socket, "discord-ipc-0"; GoofCord and Vesktop
// offer the same one) as the game's own Discord entry, so no Discord application of ours and no login are needed. Its own thread, which
// sleeps while the status is off or the sim is not running; once a second while it is on, and at most one update every 15 s (Discord's pace).
// The status is cleared when the sim stops, when it is turned off and when the program quits.
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "desktop/DiscordActivity.hpp"
#include "desktop/DesktopTypes.hpp"

namespace lr::sim { class SimBridge; }

namespace lr::desktop {

enum class DiscordState { Off, WaitingForSim, NotFound, Connected };

struct DiscordStatus {
    DiscordState state = DiscordState::Off;
    std::string details, stateLine;  // what the status says now (Connected)
};

class DiscordPresence {
public:
    explicit DiscordPresence(sim::SimBridge& bridge) : bridge_(bridge) {}
    ~DiscordPresence();
    DiscordPresence(const DiscordPresence&) = delete;
    DiscordPresence& operator=(const DiscordPresence&) = delete;

    void configure(const DiscordConfig& cfg);
    void setPhotos(std::vector<discord::Photo> photos);
    void setSimUp(bool up);  // MSFS is running (DesktopService's poll, once a second)
    void stop();
    DiscordStatus status() const;

private:
    void run();
    bool connect(const std::string& appId);  // false: no Discord client answered
    void disconnect(bool clear);
    bool send(uint32_t op, const std::string& json);
    bool drain();  // reads what Discord sent (answers we do not need); false when it closed the socket
    bool sendActivity(const discord::Activity* a);  // null clears the status

    sim::SimBridge& bridge_;
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::thread thread_;
    DiscordConfig cfg_;
    std::vector<discord::Photo> photos_;
    bool simUp_ = false, stop_ = false, changed_ = false;
    DiscordStatus status_;

    // the thread's own
    int fd_ = -1;
    std::string appId_;
    discord::Tracker tracker_;
    discord::Activity sent_;
    bool hasSent_ = false;
    int64_t sentAt_ = 0, nextConnect_ = 0;
    uint64_t nonce_ = 0;
};

}  // namespace lr::desktop
