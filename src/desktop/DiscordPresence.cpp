// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "desktop/DiscordPresence.hpp"

#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include <nlohmann/json.hpp>

#include "sim/AircraftId.hpp"
#include "sim/SimBridge.hpp"
#include "util/Log.hpp"

namespace lr::desktop {

namespace {

// Discord's replies carry "evt": null (a SET_ACTIVITY answer does): json::value() throws on a
// non-string, which killed the whole app (2026-12-14), so read the event name this way only.
std::string evtOf(const nlohmann::json& j) {
    if (!j.is_object()) return {};
    const auto it = j.find("evt");
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string{};
}
constexpr int64_t kMinUpdateSec = 15;     // Discord takes about one status update every 15 s
constexpr int64_t kRetrySec = 15;         // no Discord client: looked for again this often
constexpr int kHandshakeMs = 3000;
constexpr uint32_t kOpHandshake = 0, kOpFrame = 1, kOpClose = 2, kOpPing = 3, kOpPong = 4;
constexpr uint32_t kMaxFrame = 64 * 1024;  // Discord's answers are a few hundred bytes; anything bigger is not read whole

int64_t unixNow() { return static_cast<int64_t>(std::time(nullptr)); }

// Where a Discord client listens: its runtime folder (the Flatpak of this program sees it through xdg-run/discord-ipc-0), the folders of the
// Discord Flatpak and Snap, then the temporary folders.
std::vector<std::string> socketPaths() {
    std::vector<std::string> dirs;
    if (const char* r = std::getenv("XDG_RUNTIME_DIR"); r && *r) {
        dirs.push_back(r);
        dirs.push_back(std::string(r) + "/app/com.discordapp.Discord");
        dirs.push_back(std::string(r) + "/app/dev.vencord.Vesktop");
        dirs.push_back(std::string(r) + "/snap.discord");
    }
    for (const char* v : {"TMPDIR", "TMP", "TEMP"})
        if (const char* t = std::getenv(v); t && *t) dirs.push_back(t);
    dirs.push_back("/tmp");
    std::vector<std::string> out;
    for (const auto& d : dirs)
        for (int i = 0; i < 10; ++i) out.push_back(d + "/discord-ipc-" + std::to_string(i));
    return out;
}

bool readAll(int fd, void* buf, size_t n, int timeoutMs) {
    auto* p = static_cast<uint8_t*>(buf);
    while (n > 0) {
        pollfd pfd{fd, POLLIN, 0};
        if (::poll(&pfd, 1, timeoutMs) <= 0) return false;
        const ssize_t r = ::recv(fd, p, n, 0);
        if (r <= 0) return false;
        p += r;
        n -= static_cast<size_t>(r);
    }
    return true;
}

// One frame: op and length (little-endian), then the JSON. False when the socket closed or nothing came in time.
bool readFrame(int fd, uint32_t& op, std::string& body, int timeoutMs) {
    uint32_t hdr[2];
    if (!readAll(fd, hdr, sizeof hdr, timeoutMs)) return false;
    op = hdr[0];
    if (hdr[1] > kMaxFrame) return false;
    body.assign(hdr[1], '\0');
    return hdr[1] == 0 || readAll(fd, body.data(), hdr[1], timeoutMs);
}
}  // namespace

DiscordPresence::~DiscordPresence() { stop(); }

void DiscordPresence::configure(const DiscordConfig& cfg) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (stop_) return;
        cfg_ = cfg;
        changed_ = true;
        if (!thread_.joinable() && cfg.enabled) thread_ = std::thread([this] {
            try {  // Rich Presence is optional: an error ends it, never the app
                run();
                return;
            } catch (const std::exception& e) {
                LOG_ERROR("Discord: stopped after an error: %s", e.what());
            } catch (...) {
                LOG_ERROR("Discord: stopped after an unknown error");
            }
            disconnect(false);
            std::lock_guard<std::mutex> lock(m_);
            status_ = {DiscordState::NotFound, {}, {}};
        });
    }
    cv_.notify_all();
}

void DiscordPresence::setPhotos(std::vector<discord::Photo> photos) {
    std::lock_guard<std::mutex> lock(m_);
    photos_ = std::move(photos);
}

void DiscordPresence::setSimUp(bool up) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (simUp_ == up) return;
        simUp_ = up;
        changed_ = true;
    }
    cv_.notify_all();
}

void DiscordPresence::stop() {
    {
        std::lock_guard<std::mutex> lock(m_);
        stop_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

DiscordStatus DiscordPresence::status() const {
    std::lock_guard<std::mutex> lock(m_);
    return status_;
}

void DiscordPresence::run() {
    for (;;) {
        DiscordConfig cfg;
        std::vector<discord::Photo> photos;
        bool on;
        {
            std::unique_lock<std::mutex> lock(m_);
            if (stop_) break;
            on = cfg_.enabled && simUp_;
            if (!on) {  // off, or MSFS is not running: the status goes, then the thread sleeps until something changes
                lock.unlock();
                disconnect(true);
                bridge_.setPresenceWanted(false);
                tracker_.reset();
                lock.lock();
                status_ = {cfg_.enabled ? DiscordState::WaitingForSim : DiscordState::Off, {}, {}};
                cv_.wait(lock, [this] { return stop_ || changed_; });
                changed_ = false;
                continue;
            }
            changed_ = false;
            cfg = cfg_;
            photos = photos_;  // a few dozen entries, once a second
        }
        bridge_.setPresenceWanted(true);

        const sim::SimStatus st = bridge_.status();
        discord::Input in;
        in.connected = st.state == sim::ConnState::Connected;
        in.simRunning = st.simRunning;
        in.paused = st.paused;
        in.edition = st.edition;
        if (!st.aircraft.empty()) {
            const sim::AircraftId id = sim::identifyAircraft(st.aircraft);
            in.aircraftId = id.id;
            in.aircraftLabel = id.label;
        }
        in.data = bridge_.presence();
        const int64_t now = unixNow();
        const discord::Activity act = tracker_.update(in, cfg, photos, now);

        if (fd_ >= 0 && act.appId != appId_) disconnect(true);  // the edition became known: the other game's entry
        if (fd_ >= 0 && !drain()) disconnect(false);
        if (fd_ < 0 && now >= nextConnect_) {
            if (connect(act.appId)) LOG_INFO("Discord: connected (as %s)", act.appId.c_str());
            else nextConnect_ = now + kRetrySec;
        }
        if (fd_ >= 0 && (!hasSent_ || !(act == sent_)) && (!hasSent_ || now - sentAt_ >= kMinUpdateSec)) {
            if (sendActivity(&act)) {
                sent_ = act;
                hasSent_ = true;
                sentAt_ = now;
            } else disconnect(false);
        }
        {
            std::unique_lock<std::mutex> lock(m_);
            if (fd_ >= 0) status_ = {DiscordState::Connected, hasSent_ ? sent_.details : std::string(), hasSent_ ? sent_.state : std::string()};
            else status_ = {DiscordState::NotFound, {}, {}};
            cv_.wait_for(lock, std::chrono::seconds(1), [this] { return stop_ || changed_; });
        }
    }
    disconnect(true);
    bridge_.setPresenceWanted(false);
}

bool DiscordPresence::connect(const std::string& appId) {
    for (const std::string& path : socketPaths()) {
        if (path.size() >= sizeof(sockaddr_un::sun_path)) continue;
        const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) return false;
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
        if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0) {
            ::close(fd);
            continue;
        }
        fd_ = fd;
        appId_ = appId;
        uint32_t op = 0;
        std::string body;
        if (send(kOpHandshake, nlohmann::json{{"v", 1}, {"client_id", appId}}.dump()) && readFrame(fd_, op, body, kHandshakeMs) && op == kOpFrame) {
            const auto j = nlohmann::json::parse(body, nullptr, false);
            if (evtOf(j) == "READY") {
                hasSent_ = false;
                return true;
            }
        }
        LOG_WARN("Discord: %s did not accept the handshake (op %u: %s)", path.c_str(), op, body.substr(0, 200).c_str());
        ::close(fd_);
        fd_ = -1;
    }
    return false;
}

void DiscordPresence::disconnect(bool clear) {
    if (fd_ < 0) return;
    if (clear && hasSent_) sendActivity(nullptr);
    ::close(fd_);
    fd_ = -1;
    hasSent_ = false;
    LOG_INFO("Discord: disconnected");
}

bool DiscordPresence::send(uint32_t op, const std::string& json) {
    std::string frame(8 + json.size(), '\0');
    const uint32_t hdr[2] = {op, static_cast<uint32_t>(json.size())};
    std::memcpy(frame.data(), hdr, 8);
    std::memcpy(frame.data() + 8, json.data(), json.size());
    size_t off = 0;
    while (off < frame.size()) {
        const ssize_t w = ::send(fd_, frame.data() + off, frame.size() - off, MSG_NOSIGNAL);
        if (w <= 0) return false;
        off += static_cast<size_t>(w);
    }
    return true;
}

bool DiscordPresence::drain() {
    for (;;) {
        pollfd pfd{fd_, POLLIN, 0};
        const int r = ::poll(&pfd, 1, 0);
        if (r == 0) return true;
        if (r < 0 || (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) return false;
        uint32_t op = 0;
        std::string body;
        if (!readFrame(fd_, op, body, 500)) return false;
        if (op == kOpClose) {
            LOG_WARN("Discord: closed the connection: %s", body.substr(0, 200).c_str());
            return false;
        }
        if (op == kOpPing && !send(kOpPong, body)) return false;
        if (op == kOpFrame) {
            const auto j = nlohmann::json::parse(body, nullptr, false);
            if (evtOf(j) == "ERROR") LOG_WARN("Discord: %s", body.substr(0, 300).c_str());
        }
    }
}

bool DiscordPresence::sendActivity(const discord::Activity* a) {
    nlohmann::json args{{"pid", static_cast<int>(::getpid())}};
    if (a) {
        nlohmann::json act{{"details", a->details}};
        if (!a->state.empty()) act["state"] = a->state;
        nlohmann::json assets = nlohmann::json::object();
        if (!a->largeImage.empty()) assets["large_image"] = a->largeImage;
        if (!a->largeText.empty()) assets["large_text"] = a->largeText;
        if (!a->smallImage.empty()) assets["small_image"] = a->smallImage;
        if (!a->smallText.empty()) assets["small_text"] = a->smallText;
        if (!assets.empty()) act["assets"] = assets;
        if (a->start) act["timestamps"] = {{"start", a->start}};
        else if (a->end) act["timestamps"] = {{"end", a->end}};
        args["activity"] = act;
    }
    const nlohmann::json msg{{"cmd", "SET_ACTIVITY"}, {"args", args}, {"nonce", std::to_string(++nonce_)}};
    return send(kOpFrame, msg.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
}

}  // namespace lr::desktop
