// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "desktop/Pinger.hpp"

#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstring>

namespace lr::desktop {

namespace {
using Clock = std::chrono::steady_clock;
constexpr auto kInterval = std::chrono::seconds(2);
constexpr auto kResolveAgain = std::chrono::minutes(5);
constexpr auto kResolveRetry = std::chrono::seconds(30);
constexpr int kTimeoutMs = 1500;  // no answer by then: lost

// One timed connection; -1 when nothing answered in time
int measure(const sockaddr_storage& addr, socklen_t len) {
    const int fd = ::socket(addr.ss_family, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    const auto start = Clock::now();
    int err = ::connect(fd, reinterpret_cast<const sockaddr*>(&addr), len) == 0 ? 0 : errno;
    if (err == EINPROGRESS) {
        pollfd p{fd, POLLOUT, 0};
        int rc;
        do rc = ::poll(&p, 1, kTimeoutMs);
        while (rc < 0 && errno == EINTR);
        if (rc == 1) {
            socklen_t l = sizeof err;
            if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &l) != 0) err = errno;
        } else {
            err = ETIMEDOUT;
        }
    }
    const auto took = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
    ::close(fd);
    if (err != 0 && err != ECONNREFUSED) return -1;
    return static_cast<int>((took + 500) / 1000);
}
}  // namespace

bool splitHostPort(const std::string& text, std::string& host, std::string& port) {
    std::string t = text;
    while (!t.empty() && t.front() == ' ') t.erase(t.begin());
    while (!t.empty() && t.back() == ' ') t.pop_back();
    host.clear();
    port = "443";
    if (t.empty()) return false;
    std::string rest;
    if (t.front() == '[') {  // [v6]:port
        const size_t close = t.find(']');
        if (close == std::string::npos) return false;
        host = t.substr(1, close - 1);
        rest = t.substr(close + 1);
        if (!rest.empty() && rest.front() != ':') return false;
    } else if (const size_t colon = t.find(':'); colon != std::string::npos && t.find(':', colon + 1) == std::string::npos) {
        host = t.substr(0, colon);
        rest = t.substr(colon);
    } else {
        host = t;  // a plain name, or a v6 address without a port
    }
    if (!rest.empty()) {
        port = rest.substr(1);
        if (port.empty() || port.size() > 5 || port.find_first_not_of("0123456789") != std::string::npos) return false;
    }
    return !host.empty();
}

Pinger::~Pinger() {
    {
        std::lock_guard<std::mutex> lock(m_);
        stop_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void Pinger::setHost(const std::string& text) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (text == host_) return;
        host_ = text;
        latency_ = -1;
        if (!thread_.joinable() && !text.empty()) thread_ = std::thread([this] { run(); });
    }
    cv_.notify_all();
}

void Pinger::run() {
    std::string resolvedFor;
    sockaddr_storage addr{};
    socklen_t len = 0;
    Clock::time_point resolveAt{};
    std::unique_lock<std::mutex> lock(m_);
    while (!stop_) {
        if (host_.empty()) {
            resolvedFor.clear();
            cv_.wait(lock, [this] { return stop_ || !host_.empty(); });
            continue;
        }
        const std::string text = host_;
        lock.unlock();
        const auto now = Clock::now();
        if (text != resolvedFor || now >= resolveAt) {
            len = 0;
            std::string host, port;
            addrinfo hints{};
            hints.ai_family = AF_UNSPEC;
            hints.ai_socktype = SOCK_STREAM;
            addrinfo* found = nullptr;
            if (splitHostPort(text, host, port) && ::getaddrinfo(host.c_str(), port.c_str(), &hints, &found) == 0 && found) {
                std::memcpy(&addr, found->ai_addr, found->ai_addrlen);
                len = found->ai_addrlen;
            }
            if (found) ::freeaddrinfo(found);
            resolvedFor = text;
            resolveAt = now + (len ? kResolveAgain : kResolveRetry);
        }
        const int ms = len ? measure(addr, len) : -1;
        lock.lock();
        if (host_ == text) latency_ = ms;
        cv_.wait_for(lock, kInterval, [&] { return stop_ || host_ != text; });
    }
}

}  // namespace lr::desktop
