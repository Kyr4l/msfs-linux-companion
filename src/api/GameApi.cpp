// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "api/GameApi.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <ctime>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/random.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "util/Log.hpp"

namespace lr::api {

using json = nlohmann::json;

namespace {
constexpr int kProtocol = 1;
constexpr size_t kMaxLine = 64 * 1024;         // one message
constexpr size_t kMaxOut = 64 * 1024;          // waiting to be sent: a program that stops reading is dropped, never piled up
constexpr int kMaxLinesPerSecond = 1000;       // the pages need a few a second; this only stops a runaway program
constexpr auto kSilence = std::chrono::seconds(15);    // a program sends a ping every few seconds (docs/GAME_API.md)
constexpr auto kPendingFor = std::chrono::seconds(120);
constexpr auto kDeniedFor = std::chrono::seconds(10);
constexpr auto kRetryListen = std::chrono::seconds(5);
constexpr uint64_t kListenTag = 0, kWakeTag = 1;  // epoll data; a client is its id + 1 shifted above these

std::string newToken() {
    unsigned char raw[16];
    size_t got = 0;
    while (got < sizeof raw) {
        const ssize_t n = getrandom(raw + got, sizeof raw - got, 0);
        if (n > 0) got += static_cast<size_t>(n);
        else if (errno != EINTR) break;
    }
    static const char* hex = "0123456789abcdef";
    std::string t;
    for (unsigned char b : raw) {
        t += hex[b >> 4];
        t += hex[b & 15];
    }
    return got == sizeof raw ? t : std::string();
}

bool sameToken(const std::string& a, const std::string& b) {  // in a time that does not depend on where they differ
    if (a.size() != b.size() || a.empty()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0;
}

std::string today() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_r(&t, &tm);
    char buf[16];
    std::strftime(buf, sizeof buf, "%Y-%m-%d", &tm);
    return buf;
}

std::vector<std::string> knownScopes(const json& want) {
    std::vector<std::string> out;
    if (!want.is_array()) return {kScopeScreen, kScopeKeys};
    for (const char* s : kScopes)
        for (const auto& w : want)
            if (w.is_string() && w.get<std::string>() == s) {
                out.emplace_back(s);
                break;
            }
    return out;
}

uint64_t clientTag(int id) { return static_cast<uint64_t>(id) + 2; }
}  // namespace

GameApi::GameApi() = default;

GameApi::~GameApi() { stop(); }

void GameApi::setOnChange(std::function<void()> onChange) {
    std::lock_guard<std::mutex> lock(m_);
    onChange_ = std::move(onChange);
}

void GameApi::changed() {
    ++version_;
    notifyPending_ = true;
}

void GameApi::wake() {
    if (wakeFd_ < 0) return;
    const uint64_t one = 1;
    const ssize_t n = ::write(wakeFd_, &one, sizeof one);
    (void)n;
}

void GameApi::configure(const ApiConfig& wanted) {
    std::function<void()> notify;
    bool start = false, stopNow = false;
    {
        std::lock_guard<std::mutex> lock(m_);
        ApiConfig cfg = wanted;
        cfg.port = std::clamp(cfg.port, 0, 65535);
        for (const ApiApp& a : pairedSinceTake_) {  // paired a moment ago: the window has not seen it yet
            auto it = std::find_if(cfg.apps.begin(), cfg.apps.end(), [&](const ApiApp& x) { return x.name == a.name; });
            if (it == cfg.apps.end()) cfg.apps.push_back(a);
            else *it = a;
        }
        const bool wasOn = cfg_.enabled;
        cfg_ = cfg;
        start = cfg_.enabled && !running_.load();
        stopNow = !cfg_.enabled && wasOn;
        if (cfg_.enabled && (cfg_.port != listenPort_ || cfg_.network != listenNetwork_)) {
            retryListenAt_ = Clock::time_point{};  // the thread listens again on its next turn
            listenPort_ = -2;
        }
        // the programs connected now: removed ones go, the others hear their scopes again
        std::vector<int> gone;
        for (auto& [id, c] : clients_) {
            if (c.state != State::Ready) continue;
            if (!appOf(c)) gone.push_back(id);
            else sendScopes(c);
        }
        for (int id : gone) {
            send(clients_[id], json{{"t", "revoked"}});
            drop(id, "removed in Settings");
        }
        pushStatus();  // a "status" scope given or taken away
        changed();
        if (notifyPending_) notify = onChange_;
        notifyPending_ = false;
    }
    wake();
    if (stopNow) stop();
    if (start) {
        if (thread_.joinable()) thread_.join();
        epollFd_ = epoll_create1(EPOLL_CLOEXEC);
        wakeFd_ = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
        if (epollFd_ >= 0 && wakeFd_ >= 0) {
            epoll_event ev{};
            ev.events = EPOLLIN;
            ev.data.u64 = kWakeTag;
            epoll_ctl(epollFd_, EPOLL_CTL_ADD, wakeFd_, &ev);
            running_ = true;
            thread_ = std::thread([this] { run(); });
        } else {
            LOG_ERROR("Game API: cannot start (%s)", strerror(errno));
        }
    }
    if (notify) notify();
}

void GameApi::stop() {
    running_ = false;
    wake();
    if (thread_.joinable()) thread_.join();
    std::function<void()> notify;
    {
        std::lock_guard<std::mutex> lock(m_);
        std::vector<int> ids;
        for (const auto& [id, c] : clients_) ids.push_back(id);
        for (int id : ids) drop(id, "API off");
        closeListener();
        if (notifyPending_) notify = onChange_;
        notifyPending_ = false;
    }
    if (epollFd_ >= 0) ::close(epollFd_);
    if (wakeFd_ >= 0) ::close(wakeFd_);
    epollFd_ = wakeFd_ = -1;
    if (notify) notify();
}

void GameApi::closeListener() {
    if (listenFd_ >= 0) {
        if (epollFd_ >= 0) epoll_ctl(epollFd_, EPOLL_CTL_DEL, listenFd_, nullptr);
        ::close(listenFd_);
        LOG_INFO("Game API: stopped listening");
    }
    listenFd_ = -1;
    boundPort_ = 0;
}

void GameApi::openListener() {
    closeListener();
    listenPort_ = cfg_.port;
    listenNetwork_ = cfg_.network;
    const int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        error_ = strerror(errno);
        return;
    }
    const int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(cfg_.port));
    addr.sin_addr.s_addr = htonl(cfg_.network ? INADDR_ANY : INADDR_LOOPBACK);
    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0 || ::listen(fd, 4) != 0) {
        const std::string why = errno == EADDRINUSE ? "port " + std::to_string(cfg_.port) + " in use" : strerror(errno);
        if (error_ != why) LOG_WARN("Game API: cannot listen on port %d: %s", cfg_.port, why.c_str());
        error_ = why;
        ::close(fd);
        retryListenAt_ = Clock::now() + kRetryListen;
        return;
    }
    socklen_t len = sizeof addr;
    getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len);
    boundPort_ = ntohs(addr.sin_port);
    listenFd_ = fd;
    error_.clear();
    epoll_event ev{};
    ev.events = EPOLLIN;
    ev.data.u64 = kListenTag;
    epoll_ctl(epollFd_, EPOLL_CTL_ADD, fd, &ev);
    LOG_INFO("Game API: listening on %s:%d", cfg_.network ? "every interface" : "127.0.0.1", boundPort_);
}

void GameApi::acceptClients() {
    for (;;) {
        const int fd = ::accept4(listenFd_, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (fd < 0) return;
        if (clients_.size() >= kMaxClients) {
            static const char kBusy[] = "{\"t\":\"error\",\"msg\":\"too many programs connected\"}\n";
            const ssize_t n = ::send(fd, kBusy, sizeof kBusy - 1, MSG_NOSIGNAL | MSG_DONTWAIT);
            (void)n;
            ::close(fd);
            continue;
        }
        const int one = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);  // a key press goes out at once
        Client c;
        c.id = nextId_++;
        c.fd = fd;
        c.lastHeard = c.windowStart = Clock::now();
        epoll_event ev{};
        ev.events = EPOLLIN | EPOLLRDHUP;
        ev.data.u64 = clientTag(c.id);
        epoll_ctl(epollFd_, EPOLL_CTL_ADD, fd, &ev);
        clients_.emplace(c.id, std::move(c));
    }
}

void GameApi::drop(int id, const char* why) {
    const auto it = clients_.find(id);
    if (it == clients_.end()) return;
    Client& c = it->second;
    if (c.fd >= 0) {
        flush(c);  // a last word (denied, revoked ...) usually fits in the socket at once
        if (epollFd_ >= 0) epoll_ctl(epollFd_, EPOLL_CTL_DEL, c.fd, nullptr);
        ::close(c.fd);
    }
    if (c.state != State::Hello) LOG_INFO("Game API: %s disconnected (%s)", c.name.empty() ? "a program" : c.name.c_str(), why);
    if (pendingId_ == id) pendingId_ = 0;
    if (shownId_ == id) shownId_ = 0;
    const bool wasReady = c.state == State::Ready;
    clients_.erase(it);
    if (wasReady) pushStatus();  // the others no longer list it
    changed();
}

void GameApi::send(Client& c, const json& msg) {
    if (c.fd < 0) return;
    std::string line = msg.dump(-1, ' ', false, json::error_handler_t::replace);
    line += '\n';
    if (c.out.size() + line.size() > kMaxOut) {
        c.out.clear();
        ::shutdown(c.fd, SHUT_RDWR);  // the thread sees the hang-up and drops it
        return;
    }
    c.out += line;
    flush(c);
}

void GameApi::flush(Client& c) {
    while (!c.out.empty()) {
        const ssize_t n = ::send(c.fd, c.out.data(), c.out.size(), MSG_NOSIGNAL | MSG_DONTWAIT);
        if (n > 0) {
            c.out.erase(0, static_cast<size_t>(n));
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        break;
    }
    const bool want = !c.out.empty();
    if (want != c.writing && epollFd_ >= 0) {
        epoll_event ev{};
        ev.events = EPOLLIN | EPOLLRDHUP | (want ? EPOLLOUT : 0u);
        ev.data.u64 = clientTag(c.id);
        epoll_ctl(epollFd_, EPOLL_CTL_MOD, c.fd, &ev);
        c.writing = want;
    }
}

const ApiApp* GameApi::appOf(const Client& c) const {
    for (const ApiApp& a : cfg_.apps)
        if (sameToken(a.token, c.token)) return &a;
    return nullptr;
}

bool GameApi::canShow(const Client& c) const {
    const ApiApp* a = c.state == State::Ready ? appOf(c) : nullptr;
    return a && a->has(kScopeScreen);
}

void GameApi::sendScopes(Client& c) {
    const ApiApp* a = appOf(c);
    send(c, json{{"t", "scopes"}, {"scopes", a ? a->scopes : std::vector<std::string>{}}});
}

json GameApi::statusFor(const Client& c) const {
    json programs = json::array();
    for (const auto& [id, other] : clients_)
        if (id != c.id && other.state == State::Ready) programs.push_back(other.name);
    json plugins = json::array();
    for (const PluginInfo& p : plugins_) plugins.push_back({{"id", p.id}, {"name", p.name}, {"version", p.version}});
    return json{{"t", "status"},
                {"msfs", {{"running", simRunning_}, {"connected", simConnected_}}},
                {"programs", programs},
                {"plugins", plugins},
                {"devices", devices_}};
}

void GameApi::pushStatus() {
    for (auto& [id, c] : clients_) {
        if (c.state != State::Ready) continue;
        const ApiApp* a = appOf(c);
        if (!a || !a->has(kScopeStatus)) {
            c.lastStatus.clear();  // sent in full again if the scope comes back
            continue;
        }
        const json msg = statusFor(c);
        std::string line = msg.dump(-1, ' ', false, json::error_handler_t::replace);
        if (line == c.lastStatus) continue;
        c.lastStatus = std::move(line);
        send(c, msg);
    }
}

void GameApi::setSim(bool running, bool connected, std::vector<std::string> devices) {
    std::lock_guard<std::mutex> lock(m_);
    if (running == simRunning_ && connected == simConnected_ && devices == devices_) return;
    simRunning_ = running;
    simConnected_ = connected;
    devices_ = std::move(devices);
    pushStatus();
}

void GameApi::setPlugins(std::vector<PluginInfo> plugins) {
    std::lock_guard<std::mutex> lock(m_);
    if (plugins == plugins_) return;
    plugins_ = std::move(plugins);
    pushStatus();
}

void GameApi::readClient(Client& c) {
    char buf[16384];
    for (;;) {
        const ssize_t n = ::recv(c.fd, buf, sizeof buf, MSG_DONTWAIT);
        if (n > 0) {
            c.in.append(buf, static_cast<size_t>(n));
            if (c.in.size() > kMaxLine * 2) return drop(c.id, "message too long");
            continue;
        }
        if (n == 0) return drop(c.id, "closed");
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) break;
        return drop(c.id, strerror(errno));
    }
    const int id = c.id;
    size_t start = 0;
    for (;;) {
        const size_t nl = c.in.find('\n', start);
        if (nl == std::string::npos) break;
        const std::string line = c.in.substr(start, nl - start);
        start = nl + 1;
        handleLine(c, line);
        if (!clients_.count(id)) return;  // dropped by that line
    }
    c.in.erase(0, start);
    if (c.in.size() > kMaxLine) drop(id, "message too long");
}

void GameApi::handleLine(Client& c, const std::string& line) {
    const auto now = Clock::now();
    c.lastHeard = now;
    if (now - c.windowStart >= std::chrono::seconds(1)) {
        c.windowStart = now;
        c.linesInWindow = 0;
    }
    if (++c.linesInWindow > kMaxLinesPerSecond) return drop(c.id, "too many messages");
    if (line.empty() || line == "\r") return;
    const json msg = json::parse(line, nullptr, false);
    if (msg.is_discarded() || !msg.is_object()) {
        send(c, json{{"t", "error"}, {"msg", "not a JSON object"}});
        return drop(c.id, "bad message");
    }
    try {
        handleMessage(c, msg);
    } catch (const json::exception&) {  // a field of the wrong type: value() throws
        send(c, json{{"t", "error"}, {"msg", "a field has the wrong type"}});
        drop(c.id, "bad message");
    }
}

void GameApi::handleMessage(Client& c, const json& msg) {
    const std::string t = msg.value("t", std::string());
    if (t == "ping") return send(c, json{{"t", "pong"}});
    if (t == "bye") return drop(c.id, "said bye");
    if (c.state == State::Hello) {
        if (t != "hello") {
            send(c, json{{"t", "error"}, {"msg", "say hello first"}});
            return drop(c.id, "no hello");
        }
        return handleHello(c, msg);
    }
    if (c.state != State::Ready) return;  // waiting for an answer: only pings count
    const bool shown = c.id == shownId_;
    std::string err;
    if (t == "page" || t == "set" || t == "show") {
        const std::string page = msg.value(t == "page" ? "id" : "page", std::string());
        if (page.empty() || page.size() > kMaxNameBytes) err = "a page name must be 1 to 32 characters";
        else if (t == "show") {
            if (c.shownPage != page) {
                c.shownPage = page;
                if (shown) changed();
            }
        } else {
            auto it = c.pages.find(page);
            if (it == c.pages.end() && c.pages.size() >= kMaxPages) err = "more than 32 pages";
            else {
                Page& p = c.pages[page];
                const bool ok = t == "page" ? parsePage(msg, p, err) : applyFields(msg.value("f", json::object()), p, err);
                if (ok && shown && page == c.shownPage) changed();
            }
        }
    } else if (t == "fcu") {
        const ApiApp* a = appOf(c);
        std::optional<fcu::AppView> view;
        if (!a || !a->has(kScopeFcu)) err = "the \"fcu\" scope is not allowed";
        else if (parseFcu(msg, view, err) && view != c.fcu) {
            c.fcu = view;
            if (shown) changed();
        }
    }  // anything else is from a newer protocol: ignored
    if (!err.empty()) send(c, json{{"t", "error"}, {"msg", err}});
}

void GameApi::handleHello(Client& c, const json& msg) {
    c.name = cleanAppName(msg.value("app", std::string()));
    if (c.name.empty()) {
        send(c, json{{"t", "error"}, {"msg", "\"app\" is missing"}});
        return drop(c.id, "no name");
    }
    if (msg.value("v", 0) < kProtocol) {
        send(c, json{{"t", "error"}, {"msg", "protocol version 1 or later"}});
        return drop(c.id, "old protocol");
    }
    const std::string token = msg.value("token", std::string());
    for (const ApiApp& a : cfg_.apps)
        if (sameToken(a.token, token)) {
            c.token = a.token;
            c.name = a.name;  // the name it was paired under
            c.state = State::Ready;
            send(c, json{{"t", "ok"}, {"v", kProtocol}, {"scopes", a.scopes}});
            LOG_INFO("Game API: %s connected", c.name.c_str());
            pushStatus();  // its own first "status", and the others now list it
            if (a.has(kScopeScreen)) changed();
            return;
        }
    // not paired (or an old token): ask the user
    const auto now = Clock::now();
    if (pendingId_ && pendingId_ != c.id) {
        send(c, json{{"t", "error"}, {"msg", "another program is waiting for an answer"}});
        return drop(c.id, "busy");
    }
    if (const auto d = deniedAt_.find(c.name); d != deniedAt_.end() && now - d->second < kDeniedFor) {
        send(c, json{{"t", "denied"}});
        return drop(c.id, "denied a moment ago");
    }
    std::string code = msg.value("code", std::string());
    if (code.size() != 4 || !std::all_of(code.begin(), code.end(), [](unsigned char ch) { return std::isdigit(ch); })) code = "----";
    c.code = code;
    c.want = knownScopes(msg.value("want", json()));
    c.state = State::Pending;
    pendingId_ = c.id;
    pendingSince_ = now;
    send(c, json{{"t", "waiting"}});
    LOG_INFO("Game API: %s asks for access (code %s)", c.name.c_str(), c.code.c_str());
    changed();
}

std::vector<Source> GameApi::sources() const {
    std::lock_guard<std::mutex> lock(m_);
    std::vector<Source> out;
    for (const auto& [id, c] : clients_)
        if (canShow(c)) out.push_back(Source{id, c.name});
    return out;
}

void GameApi::render(int id, mcdu::Screen& out) const {
    std::lock_guard<std::mutex> lock(m_);
    out.clear();
    const auto it = clients_.find(id);
    if (it == clients_.end()) return;
    const Client& c = it->second;
    const auto p = c.pages.find(c.shownPage);
    if (p != c.pages.end()) return renderPage(p->second, out);
    std::string name = c.name;
    for (char& ch : name) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    out.putCentered(5, name);
    out.putCentered(7, "WAITING FOR A PAGE", mcdu::Color::Amber, true);
}

void GameApi::setShown(int id) {
    std::lock_guard<std::mutex> lock(m_);
    if (id == shownId_) return;
    if (const auto it = clients_.find(shownId_); it != clients_.end() && it->second.state == State::Ready) send(it->second, json{{"t", "hidden"}});
    shownId_ = 0;
    if (const auto it = clients_.find(id); it != clients_.end() && canShow(it->second)) {
        shownId_ = id;
        send(it->second, json{{"t", "shown"}});
    }
}

void GameApi::sendKey(int id, mcdu::Key key) {
    const char* name = apiKeyName(key);
    if (!*name) return;
    std::lock_guard<std::mutex> lock(m_);
    const auto it = clients_.find(id);
    if (it == clients_.end() || it->second.state != State::Ready) return;
    const ApiApp* a = appOf(it->second);
    if (!a || !a->has(kScopeKeys)) return;
    send(it->second, json{{"t", "key"}, {"k", name}});
}

std::optional<fcu::AppView> GameApi::fcuView(int id) const {
    std::lock_guard<std::mutex> lock(m_);
    const auto it = clients_.find(id);
    if (it == clients_.end() || it->second.state != State::Ready) return std::nullopt;
    const ApiApp* a = appOf(it->second);
    if (!a || !a->has(kScopeFcu)) return std::nullopt;
    return it->second.fcu;
}

void GameApi::sendFcu(int id, fcu::Button b) {
    std::string name = fcu::buttonId(b);  // "ap1", "hdg_inc" ... as "AP1", "HDG_INC"
    for (char& ch : name) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    std::lock_guard<std::mutex> lock(m_);
    const auto it = clients_.find(id);
    if (it == clients_.end() || it->second.state != State::Ready) return;
    const ApiApp* a = appOf(it->second);
    if (!a || !a->has(kScopeFcu)) return;
    send(it->second, json{{"t", "fcu_key"}, {"k", name}});
}

std::optional<PairRequest> GameApi::pending() const {
    std::lock_guard<std::mutex> lock(m_);
    const auto it = clients_.find(pendingId_);
    if (it == clients_.end()) return std::nullopt;
    return PairRequest{it->first, it->second.name, it->second.code, it->second.want};
}

void GameApi::answer(bool allow) {
    std::function<void()> notify;
    {
        std::lock_guard<std::mutex> lock(m_);
        const auto it = clients_.find(pendingId_);
        if (it == clients_.end()) return;
        Client& c = it->second;
        pendingId_ = 0;
        if (!allow) {
            deniedAt_[c.name] = Clock::now();
            if (deniedAt_.size() > 32) deniedAt_.erase(deniedAt_.begin());
            send(c, json{{"t", "denied"}});
            LOG_INFO("Game API: %s refused", c.name.c_str());
            drop(c.id, "refused");
        } else {
            ApiApp app;
            app.name = c.name;
            app.token = newToken();
            app.paired = today();
            app.scopes = c.want;
            if (app.token.empty()) {
                send(c, json{{"t", "error"}, {"msg", "no random numbers for a token"}});
                drop(c.id, "no token");
            } else {
                auto same = [&](const ApiApp& x) { return x.name == app.name; };
                if (auto a = std::find_if(cfg_.apps.begin(), cfg_.apps.end(), same); a != cfg_.apps.end()) *a = app;  // paired again
                else if (cfg_.apps.size() < kMaxApps) cfg_.apps.push_back(app);
                if (auto a = std::find_if(pairedSinceTake_.begin(), pairedSinceTake_.end(), same); a != pairedSinceTake_.end()) *a = app;
                else pairedSinceTake_.push_back(app);
                configChanged_ = true;
                c.token = app.token;
                c.state = State::Ready;
                send(c, json{{"t", "paired"}, {"v", kProtocol}, {"token", app.token}, {"scopes", app.scopes}});
                LOG_INFO("Game API: %s paired", c.name.c_str());
                pushStatus();
            }
        }
        changed();
        notify = onChange_;
        notifyPending_ = false;
    }
    if (notify) notify();
}

ApiStatus GameApi::status() const {
    std::lock_guard<std::mutex> lock(m_);
    ApiStatus s;
    s.listening = listenFd_ >= 0;
    s.port = boundPort_;
    s.error = error_;
    for (const auto& [id, c] : clients_)
        if (c.state == State::Ready) s.connected.push_back(c.name);
    if (const auto it = clients_.find(pendingId_); it != clients_.end()) s.pending = PairRequest{it->first, it->second.name, it->second.code, it->second.want};
    return s;
}

bool GameApi::takeConfig(ApiConfig& cfg) {
    std::lock_guard<std::mutex> lock(m_);
    if (!configChanged_) return false;
    configChanged_ = false;
    for (const ApiApp& a : pairedSinceTake_) {
        auto it = std::find_if(cfg.apps.begin(), cfg.apps.end(), [&](const ApiApp& x) { return x.name == a.name; });
        if (it == cfg.apps.end()) cfg.apps.push_back(a);
        else *it = a;
    }
    pairedSinceTake_.clear();
    return true;
}

int GameApi::boundPort() const {
    std::lock_guard<std::mutex> lock(m_);
    return boundPort_;
}

void GameApi::run() {
    setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), 5);  // a little work, a moment after the game asks
    epoll_event events[16];
    while (running_) {
        int timeout = -1;
        std::function<void()> notify;
        {
            std::lock_guard<std::mutex> lock(m_);
            const auto now = Clock::now();
            if (cfg_.enabled && (listenFd_ < 0 || listenPort_ == -2) && now >= retryListenAt_) openListener();
            // the heartbeat, and requests nobody answered
            std::vector<int> silent;
            for (const auto& [id, c] : clients_)
                if (now - c.lastHeard > kSilence) silent.push_back(id);
            for (int id : silent) drop(id, "went silent");
            if (const auto it = clients_.find(pendingId_); it != clients_.end() && now - pendingSince_ > kPendingFor) {
                send(it->second, json{{"t", "denied"}});
                drop(pendingId_, "nobody answered");
            }
            if (!clients_.empty()) timeout = 1000;
            if (cfg_.enabled && listenFd_ < 0) timeout = 1000;
            if (notifyPending_) notify = onChange_;
            notifyPending_ = false;
        }
        if (notify) notify();
        const int n = epoll_wait(epollFd_, events, 16, timeout);
        if (n < 0 && errno != EINTR) break;
        {
            std::lock_guard<std::mutex> lock(m_);
            for (int i = 0; i < n; ++i) {
                const uint64_t tag = events[i].data.u64;
                if (tag == kWakeTag) {
                    uint64_t drained;
                    const ssize_t r = ::read(wakeFd_, &drained, sizeof drained);
                    (void)r;
                    continue;
                }
                if (tag == kListenTag) {
                    if (listenFd_ >= 0) acceptClients();
                    continue;
                }
                const int id = static_cast<int>(tag - 2);
                const auto it = clients_.find(id);
                if (it == clients_.end()) continue;
                if (events[i].events & EPOLLOUT) flush(it->second);
                if (events[i].events & (EPOLLIN | EPOLLRDHUP | EPOLLHUP | EPOLLERR)) readClient(it->second);
            }
            if (notifyPending_) notify = onChange_;
            notifyPending_ = false;
        }
        if (notify) notify();
    }
}

}  // namespace lr::api
