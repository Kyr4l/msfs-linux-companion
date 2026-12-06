// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// HTTPS GET through the system's libcurl, loaded when first needed (the program does not need its development files to build, and runs
// without it). Blocking: call it from a thread of its own. Plugins can use it too.
#include <atomic>
#include <cstddef>
#include <string>
#include <vector>

namespace lr::http {

struct Response {
    bool available = true;   // false: no libcurl, or a test run (MSFS_LINUX_COMPANION_ISOLATED), nothing was sent
    int curlError = 0;       // 0 when the server answered
    long status = 0;         // the HTTP status
    long retryAfter = -1;    // the Retry-After header in seconds, -1 without one
    std::string body;        // cut off (and curlError set) past maxBody
    bool ok() const { return available && curlError == 0 && status >= 200 && status < 300; }
};

struct Request {
    std::string url;                    // https only
    std::vector<std::string> headers;   // "Name: value"
    size_t maxBody = 1 << 20;
    long timeoutSeconds = 15, connectSeconds = 8;
    const std::atomic<bool>* cancel = nullptr;  // set: the transfer stops
};

Response get(const Request& request);

}  // namespace lr::http
