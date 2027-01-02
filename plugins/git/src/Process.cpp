// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "Process.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>

extern char** environ;

namespace gitp {
namespace {

constexpr size_t kMaxOutput = 8u << 20;

struct Fd {
    int fd = -1;
    ~Fd() { close(); }
    void close() {
        if (fd >= 0) ::close(fd);
        fd = -1;
    }
};

// Never a question nobody can answer: a missing login fails instead. Status must not take the lock of a git the user runs.
const char* const kEnv[] = {"LC_ALL=C.UTF-8",          "GIT_TERMINAL_PROMPT=0", "GIT_ASKPASS=",         "SSH_ASKPASS_REQUIRE=never",
                            "GIT_OPTIONAL_LOCKS=0",    "GIT_EDITOR=true",       "GIT_PAGER=cat",        "GH_PROMPT_DISABLED=1",
                            "GH_NO_UPDATE_NOTIFIER=1", "NO_COLOR=1"};

}  // namespace

Result run(const std::vector<std::string>& argv, const RunOptions& o) {
    Result r;
    static const bool sandboxed = ::access("/.flatpak-info", F_OK) == 0;
    std::vector<std::string> text;
    if (sandboxed) text = {"flatpak-spawn", "--host", "--watch-bus"};
    text.push_back("env");
    text.insert(text.end(), std::begin(kEnv), std::end(kEnv));
    text.insert(text.end(), argv.begin(), argv.end());
    std::vector<char*> args;
    for (std::string& a : text) args.push_back(a.data());
    args.push_back(nullptr);

    Fd in, outRead, outWrite, errRead, errWrite;
    if (o.input.empty()) {
        in.fd = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    } else {  // a file in memory: a command that does not read it cannot break a pipe
        in.fd = ::memfd_create("git-input", MFD_CLOEXEC);
        size_t done = 0;
        while (in.fd >= 0 && done < o.input.size()) {
            const ssize_t n = ::write(in.fd, o.input.data() + done, o.input.size() - done);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return r;
            done += static_cast<size_t>(n);
        }
        if (in.fd >= 0) ::lseek(in.fd, 0, SEEK_SET);
    }
    int a[2], b[2];
    if (in.fd < 0 || ::pipe2(a, O_CLOEXEC) != 0) return r;
    outRead.fd = a[0], outWrite.fd = a[1];
    if (::pipe2(b, O_CLOEXEC) != 0) return r;
    errRead.fd = b[0], errWrite.fd = b[1];

    posix_spawn_file_actions_t files;
    posix_spawn_file_actions_init(&files);
    posix_spawn_file_actions_adddup2(&files, in.fd, STDIN_FILENO);
    posix_spawn_file_actions_adddup2(&files, outWrite.fd, STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&files, errWrite.fd, STDERR_FILENO);
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    sigset_t none, def;
    sigemptyset(&none);
    sigemptyset(&def);
    for (int s : {SIGPIPE, SIGINT, SIGTERM, SIGHUP, SIGUSR1}) sigaddset(&def, s);
    posix_spawnattr_setsigmask(&attr, &none);
    posix_spawnattr_setsigdefault(&attr, &def);
    posix_spawnattr_setpgroup(&attr, 0);  // its own group: cancelling reaches what git started (ssh, git-remote-https)
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETPGROUP);
    pid_t pid = -1;
    const int rc = ::posix_spawnp(&pid, args[0], &files, &attr, args.data(), environ);
    posix_spawn_file_actions_destroy(&files);
    posix_spawnattr_destroy(&attr);
    outWrite.close();
    errWrite.close();
    if (rc != 0) return r;

    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    Clock::time_point killAt{};
    bool ending = false;
    std::string line;
    char buf[16384];
    while (outRead.fd >= 0 || errRead.fd >= 0) {
        pollfd p[2] = {{outRead.fd, POLLIN, 0}, {errRead.fd, POLLIN, 0}};
        const int n = ::poll(p, 2, 100);
        const auto now = Clock::now();
        if (!ending && (now - start > o.timeout || (o.cancel && o.cancel()))) {
            r.timedOut = now - start > o.timeout;
            r.cancelled = !r.timedOut;
            ending = true;
            killAt = now + std::chrono::seconds(2);
            ::kill(-pid, SIGTERM);  // git removes its lock files
        } else if (ending && now > killAt) {
            ::kill(-pid, SIGKILL);
            break;  // something it started may still hold the pipes
        }
        if (n <= 0) continue;
        for (int i = 0; i < 2; ++i) {
            if (!p[i].revents) continue;
            Fd& from = i == 0 ? outRead : errRead;
            const ssize_t got = ::read(from.fd, buf, sizeof buf);
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) {
                from.close();
                continue;
            }
            std::string& to = i == 0 ? r.out : r.err;
            if (to.size() < kMaxOutput) to.append(buf, static_cast<size_t>(got));
            if (i == 1 && o.onErr) {
                for (ssize_t k = 0; k < got; ++k) {
                    if (buf[k] != '\r' && buf[k] != '\n') {
                        if (line.size() < 1000) line += buf[k];
                    } else if (!line.empty()) {
                        o.onErr(line);
                        line.clear();
                    }
                }
            }
        }
    }
    int status = 0;
    for (;;) {  // it may have closed its output and still run
        const pid_t w = ::waitpid(pid, &status, WNOHANG);
        if (w == pid) break;
        if (w < 0 && errno != EINTR) return r;
        const auto now = Clock::now();
        if (!ending && (now - start > o.timeout || (o.cancel && o.cancel()))) {
            r.timedOut = now - start > o.timeout;
            r.cancelled = !r.timedOut;
            ending = true;
            killAt = now + std::chrono::seconds(2);
            ::kill(-pid, SIGTERM);
        } else if (ending && now > killAt) {
            ::kill(-pid, SIGKILL);
        }
        ::poll(nullptr, 0, 10);
    }
    if (!ending && WIFEXITED(status)) r.exit = WEXITSTATUS(status);
    return r;
}

}  // namespace gitp
