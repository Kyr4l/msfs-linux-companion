// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// Opens things on the desktop for the Direct To page of the MCDU: KRunner with a text filled in, and web addresses in the default browser.
// Also Discord's keybinds for the ATC COMM page, through GoofCord.
#include <sys/types.h>

#include <chrono>
#include <string>
#include <vector>

namespace lr::desktop {

bool showInKRunner(const std::string& text);
bool openWebAddress(const std::string& url);

// The address of a search: every %s of `address` becomes the text typed, made safe for an address (added at the end when there is none).
std::string searchAddress(const std::string& address, const std::string& text);

// Discord through GoofCord (the Flatpak io.github.milkshiift.GoofCord): started again with --keybind=ACTION, the open window fires the
// user's own Discord keybind for that action (TOGGLE_MUTE, TOGGLE_DEAFEN...: set in Discord's Settings > Keybinds). A real Discord
// mute, not a muted stream. The command never starts GoofCord: it gives up when GoofCord is not open.
inline constexpr const char* kGoofCordId = "io.github.milkshiift.GoofCord";
std::vector<std::string> goofcordCommand(const std::string& action, bool sandboxed);  // through flatpak-spawn --host from a Flatpak

enum class DiscordResult { None, Sent, NotOpen, Failed };

class DiscordKeys {
public:
    using Clock = std::chrono::steady_clock;
    DiscordKeys() = default;
    ~DiscordKeys();  // a command still on its way is stopped
    DiscordKeys(const DiscordKeys&) = delete;
    DiscordKeys& operator=(const DiscordKeys&) = delete;

    bool send(const std::string& action);  // false: the last one is still on its way, or it could not start
    DiscordResult poll(Clock::time_point now);  // the outcome of the last one, once; None meanwhile (stopped after 15 s)
    bool busy() const { return pid_ > 0; }

private:
    pid_t pid_ = -1;
    Clock::time_point started_{};
};

}  // namespace lr::desktop
