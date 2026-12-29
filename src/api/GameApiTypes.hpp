// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The Game API's settings: whether it listens, where, and the programs (game mods) paired with it and what each may do. Saved in the
// config file. The protocol itself is in docs/GAME_API.md.
#include <algorithm>
#include <string>
#include <vector>

namespace lr::api {

// What a paired program may do. Only these exist so far; a name the program asks for that is not here is ignored.
inline constexpr const char* kScopeScreen = "screen";  // show its pages on the MCDU
inline constexpr const char* kScopeKeys = "keys";      // be told the MCDU keys pressed while its pages are on screen
inline constexpr const char* kScopeFcu = "fcu";        // show values and lamps on the FCU, and be told its buttons, while on screen
inline constexpr const char* kScopeStatus = "status";  // be told what is connected to the companion: MSFS, other programs, plugins, devices
inline constexpr const char* kScopes[] = {kScopeScreen, kScopeKeys, kScopeFcu, kScopeStatus};

inline constexpr int kDefaultPort = 52200;
inline constexpr size_t kMaxApps = 16;

struct ApiApp {
    std::string name;    // as the program says it in its hello, at most 24 characters
    std::string token;   // given at pairing: 32 hex digits
    std::string paired;  // the day it was paired, YYYY-MM-DD
    std::vector<std::string> scopes;
    bool has(const char* scope) const { return std::find(scopes.begin(), scopes.end(), scope) != scopes.end(); }
    bool operator==(const ApiApp&) const = default;
};

struct ApiConfig {
    bool enabled = false;
    int port = kDefaultPort;
    bool network = false;  // listen on every network interface, not only on this computer (127.0.0.1)
    std::vector<ApiApp> apps;
    bool operator==(const ApiConfig&) const = default;
    bool isDefault() const { return *this == ApiConfig{}; }
};

}  // namespace lr::api
