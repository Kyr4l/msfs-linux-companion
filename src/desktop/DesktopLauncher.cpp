// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "desktop/DesktopLauncher.hpp"

#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cctype>
#include <cerrno>
#include <cstdio>

#include "desktop/SdBus.hpp"
#include "util/Isolated.hpp"

namespace lr::desktop {

namespace {
constexpr uint64_t kCallTimeoutUs = 3'000'000;  // KRunner may have to start first

std::string encoded(const std::string& text) {
    std::string out;
    for (unsigned char c : text) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            char hex[4];
            snprintf(hex, sizeof hex, "%%%02X", c);
            out += hex;
        }
    }
    return out;
}

// One call on a connection of its own: these are rare, and the thread that makes them keeps no bus open.
template <typename Fill>
bool callOnce(const char* destination, const char* path, const char* interface, const char* member, Fill&& fill) {
    if (isolatedRun()) return false;
    const sdbus::Api* api = sdbus::api();
    if (!api) return false;
    sdbus::Bus* bus = nullptr;
    if (api->open_user(&bus) < 0) return false;
    sdbus::Message* m = nullptr;
    bool ok = false;
    if (api->message_new_method_call(bus, &m, destination, path, interface, member) >= 0) {
        fill(*api, m);
        sdbus::Error err;
        ok = api->call(bus, m, kCallTimeoutUs, &err, nullptr) >= 0;
        api->error_free(&err);
        api->message_unref(m);
    }
    api->flush_close_unref(bus);
    return ok;
}
}  // namespace

bool showInKRunner(const std::string& text) {
    return callOnce("org.kde.krunner", "/App", "org.kde.krunner.App", "query", [&](const sdbus::Api& a, sdbus::Message* m) { a.message_append(m, "s", text.c_str()); });
}

bool openWebAddress(const std::string& url) {
    return callOnce("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.OpenURI", "OpenURI", [&](const sdbus::Api& a, sdbus::Message* m) {
        a.message_append(m, "ss", "", url.c_str());
        a.message_open_container(m, 'a', "{sv}");
        a.message_close_container(m);
    });
}

std::string searchAddress(const std::string& address, const std::string& text) {
    const std::string q = encoded(text);
    std::string out;
    bool placed = false;
    for (size_t i = 0; i < address.size(); ++i) {
        if (address[i] == '%' && i + 1 < address.size() && address[i + 1] == 's') {
            out += q;
            placed = true;
            ++i;
        } else {
            out += address[i];
        }
    }
    return placed ? out : out + q;
}

// ---- Discord through GoofCord

namespace {
constexpr int kNotOpen = 3;  // the exit code of the command when GoofCord is not running
}

std::vector<std::string> goofcordCommand(const std::string& action, bool sandboxed) {
    std::vector<std::string> args;
    if (sandboxed) args = {"flatpak-spawn", "--host"};
    // only while it runs: `flatpak run` alone would start GoofCord
    const std::string script = "flatpak ps --columns=application | grep -qx \"$1\" || exit " + std::to_string(kNotOpen) +
                               "; exec flatpak run \"$1\" --keybind=\"$2\"";
    args.insert(args.end(), {"sh", "-c", script, "sh", kGoofCordId, action});
    return args;
}

DiscordKeys::~DiscordKeys() {
    if (pid_ <= 0) return;
    ::kill(pid_, SIGKILL);
    while (::waitpid(pid_, nullptr, 0) < 0 && errno == EINTR) {}
}

bool DiscordKeys::send(const std::string& action) {
    if (pid_ > 0 || isolatedRun()) return false;  // a test run never reaches the real Discord
    std::vector<std::string> text = goofcordCommand(action, ::access("/.flatpak-info", F_OK) == 0);
    std::vector<char*> argv;
    for (auto& a : text) argv.push_back(a.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t files;
    posix_spawn_file_actions_init(&files);
    posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&files, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&files, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    pid_t pid = -1;
    const int rc = posix_spawnp(&pid, argv[0], &files, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&files);
    if (rc != 0) return false;
    pid_ = pid;
    started_ = Clock::now();
    return true;
}

DiscordResult DiscordKeys::poll(Clock::time_point now) {
    if (pid_ <= 0) return DiscordResult::None;
    int status = 0;
    pid_t done = ::waitpid(pid_, &status, WNOHANG);
    if (done == 0) {
        if (now - started_ < std::chrono::seconds(15)) return DiscordResult::None;
        ::kill(pid_, SIGKILL);  // hung: never left behind
        while ((done = ::waitpid(pid_, &status, 0)) < 0 && errno == EINTR) {}
        pid_ = -1;
        return DiscordResult::Failed;
    }
    pid_ = -1;
    if (done < 0 || !WIFEXITED(status)) return DiscordResult::Failed;
    if (WEXITSTATUS(status) == kNotOpen) return DiscordResult::NotOpen;
    return WEXITSTATUS(status) == 0 ? DiscordResult::Sent : DiscordResult::Failed;
}

}  // namespace lr::desktop
