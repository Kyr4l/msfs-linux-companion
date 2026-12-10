// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The latency to a host, for a display of the FCU: a TCP connection is timed every 2 s while a host is set. A refused connection is an
// answer too (a router with no open port still replies), so no root and no ICMP are needed. Its own thread, which sleeps while no host
// is set; the address is looked up again every 5 minutes.
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

namespace lr::desktop {

// "host", "host:port", "[v6 address]:port" -> host and port (443 when none). False when there is no host or the port is not a number.
bool splitHostPort(const std::string& text, std::string& host, std::string& port);

class Pinger {
public:
    Pinger() = default;
    ~Pinger();
    Pinger(const Pinger&) = delete;
    Pinger& operator=(const Pinger&) = delete;

    void setHost(const std::string& text);  // as splitHostPort takes it; "" stops
    int latencyMs() const { return latency_.load(); }  // the last answer; -1: none (lost, not found, not measured yet)

private:
    void run();

    std::mutex m_;
    std::condition_variable cv_;
    std::thread thread_;
    std::string host_;
    bool stop_ = false;
    std::atomic<int> latency_{-1};
};

}  // namespace lr::desktop
