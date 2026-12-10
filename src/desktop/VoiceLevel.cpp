// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "desktop/VoiceLevel.hpp"

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstring>
#include <thread>
#include <vector>

#include "util/Isolated.hpp"

extern char** environ;

namespace lr::desktop {

namespace {
constexpr size_t kBlock = 400;  // samples: 50 ms at 8 kHz
constexpr auto kHold = std::chrono::milliseconds(400);
constexpr auto kRetry = std::chrono::seconds(10);
constexpr size_t kMaxRead = 64u << 10;  // a call reads at most this much (4 s of sound); the rest waits for the next
}  // namespace

double levelDb(const int16_t* samples, size_t count) {
    if (count == 0) return -120;
    double sum = 0;
    for (size_t i = 0; i < count; ++i) sum += static_cast<double>(samples[i]) * samples[i];
    const double rms = std::sqrt(sum / static_cast<double>(count)) / 32768.0;
    return rms <= 1e-6 ? -120 : std::max(-120.0, 20 * std::log10(rms));
}

bool VoiceLevel::start() {
    if (isolatedRun()) return false;  // a test run never opens the real microphone
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) != 0) return false;
    std::vector<std::string> text{"parec", "--raw", "--format=s16le", "--rate=8000", "--channels=1", "--latency-msec=50",
                                  "--client-name=MSFS Linux Companion", "--stream-name=FCU voice lamp"};
    if (!source_.empty()) text.push_back("--device=" + source_);
    std::vector<char*> argv;
    for (auto& a : text) argv.push_back(a.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    pid_t pid = -1;
    const int spawned = posix_spawnp(&pid, "parec", &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    ::close(fds[1]);
    if (spawned != 0) {
        ::close(fds[0]);
        return false;
    }
    ::fcntl(fds[0], F_SETFL, ::fcntl(fds[0], F_GETFL) | O_NONBLOCK);
    pid_ = pid;
    fd_ = fds[0];  // when the companion goes, parec's next write fails and it ends too
    carried_ = 0;
    return true;
}

void VoiceLevel::stop() {
    if (fd_ >= 0) ::close(fd_), fd_ = -1;
    if (pid_ > 0) {
        ::kill(pid_, SIGTERM);
        for (int i = 0; i < 50; ++i) {  // at most half a second, then for good
            if (::waitpid(pid_, nullptr, WNOHANG) != 0) {
                pid_ = -1;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        if (pid_ > 0) {
            ::kill(pid_, SIGKILL);
            ::waitpid(pid_, nullptr, 0);
            pid_ = -1;
        }
    }
    level_ = -120;
    carried_ = 0;
    talkingUntil_ = {};
}

bool VoiceLevel::update(Clock::time_point now, int thresholdDb, const std::string& source) {
    if (source != source_) {
        stop();
        source_ = source;
        retryAt_ = {};
    }
    if (fd_ < 0) {
        if (now < retryAt_) return false;
        retryAt_ = now + kRetry;
        if (!start()) return false;
    }
    double loudest = -120;
    size_t total = 0;
    bool ended = false;
    uint8_t buf[8192];
    while (total < kMaxRead) {
        std::memcpy(buf, carry_, carried_);
        const ssize_t n = ::read(fd_, buf + carried_, sizeof buf - carried_);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            ended = n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK);
            break;
        }
        total += static_cast<size_t>(n);
        const size_t have = carried_ + static_cast<size_t>(n);
        const size_t blockBytes = kBlock * 2;
        size_t used = 0;
        for (; used + blockBytes <= have; used += blockBytes) {
            int16_t s[kBlock];
            std::memcpy(s, buf + used, blockBytes);
            loudest = std::max(loudest, desktop::levelDb(s, kBlock));
        }
        carried_ = have - used;
        std::memcpy(carry_, buf + used, carried_);
    }
    if (ended) {  // parec stopped (no sound server): try again later
        stop();
        retryAt_ = now + kRetry;
        return false;
    }
    level_ = total ? loudest : level_;
    if (total && loudest > thresholdDb) talkingUntil_ = now + kHold;
    return now < talkingUntil_;
}

}  // namespace lr::desktop
