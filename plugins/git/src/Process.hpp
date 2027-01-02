// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// One command of the user's computer (git, gh, find), run to its end. In the Flatpak it runs outside the sandbox (flatpak-spawn --host).
#include <chrono>
#include <functional>
#include <string>
#include <vector>

namespace gitp {

struct Result {
    int exit = -1;  // -1: could not start, cancelled or out of time
    bool cancelled = false, timedOut = false;
    std::string out, err;
    bool ok() const { return exit == 0; }
};

struct RunOptions {
    std::string input;  // on its standard input
    std::chrono::seconds timeout{20};
    std::function<bool()> cancel;                        // asked several times a second
    std::function<void(const std::string& line)> onErr;  // each line of stderr, those ended by \r too (git's progress)
};

// argv[0] is looked up in PATH. What a command prints is kept up to 8 MB.
Result run(const std::vector<std::string>& argv, const RunOptions& options = {});

}  // namespace gitp
