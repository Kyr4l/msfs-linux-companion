// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The Game API: a small local server that game mods connect to (newline-delimited JSON over TCP, docs/GAME_API.md), to show pages on the
// MCDU and hear its keys. Its thread exists only while the API is on, and sleeps until a program sends something (and once a second while
// one is connected, for the heartbeat). Everything a program sends is bounded: a few clients, a capped buffer each, capped pages and fields.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "api/GameApiPages.hpp"
#include "api/GameApiTypes.hpp"
#include "fcu/FcuApp.hpp"
#include "mcdu/McduProtocol.hpp"

namespace lr::api {

inline constexpr size_t kMaxClients = 4;

struct Source {  // a connected program whose pages may be shown, in the order they connected
    int id = 0;
    std::string name;
    bool operator==(const Source&) const = default;
};

struct PairRequest {  // a program that is not paired yet asks for access
    int id = 0;
    std::string name, code;
    std::vector<std::string> scopes;
};

struct PluginInfo {  // a loaded plugin, as the "status" message lists it
    std::string id, name, version;
    bool operator==(const PluginInfo&) const = default;
};

struct ApiStatus {
    bool listening = false;
    int port = 0;
    std::string error;
    std::vector<std::string> connected;  // the paired programs connected now
    std::optional<PairRequest> pending;
};

class GameApi {
public:
    GameApi();
    ~GameApi();
    GameApi(const GameApi&) = delete;
    GameApi& operator=(const GameApi&) = delete;

    // Starts or stops the server, listens again when the port or the interface changed, and tells connected programs what changed
    // (a program removed from the list is disconnected). Apps paired since the last takeConfig() are kept even when `cfg` lacks them.
    void configure(const ApiConfig& cfg);
    void stop();
    // Called on the API's thread when what the MCDU shows may have changed (a source came or went, the shown page changed, a request).
    void setOnChange(std::function<void()> onChange);

    // What is connected to the companion, for the programs with the "status" scope: they are sent it again whenever it changes.
    // MSFS (running: the process or the connection, connected: SimConnect) and the units that are open ("mcdu", "fcu", "x52").
    void setSim(bool running, bool connected, std::vector<std::string> devices);
    void setPlugins(std::vector<PluginInfo> plugins);  // the plugins loaded now

    // For the MCDU (any thread).
    uint64_t version() const { return version_.load(); }
    std::vector<Source> sources() const;
    void render(int id, mcdu::Screen& out) const;  // the program's page on screen (a waiting note until it shows one)
    void setShown(int id);                         // the program now on the MCDU (0: none): it is told shown / hidden
    void sendKey(int id, mcdu::Key key);           // only with the "keys" scope, and never BRT, DIM or MCDU MENU
    std::optional<fcu::AppView> fcuView(int id) const;  // what the program shows on the FCU (the "fcu" scope; nullopt: nothing)
    void sendFcu(int id, fcu::Button b);           // an FCU button or knob click, with the "fcu" scope
    std::optional<PairRequest> pending() const;
    void answer(bool allow);                       // to the pending request

    // For the window.
    ApiStatus status() const;
    // The apps a pairing added or changed since the last call: copied into `cfg.apps`; true when there was something.
    bool takeConfig(ApiConfig& cfg);

    int boundPort() const;  // the port listened on (the tests ask for port 0, any free port)

private:
    using Clock = std::chrono::steady_clock;
    enum class State { Hello, Pending, Ready };
    struct Client {
        int id = 0, fd = -1;
        State state = State::Hello;
        std::string in, out;
        Clock::time_point lastHeard{}, windowStart{};
        int linesInWindow = 0;
        std::string name, token, code;
        std::vector<std::string> want;
        std::map<std::string, Page> pages;
        std::string shownPage;
        std::optional<fcu::AppView> fcu;  // its last "fcu" message
        bool writing = false;  // waiting for room to send the rest of `out`
        std::string lastStatus;  // the "status" message sent last (empty: none yet, or no "status" scope)
    };

    void run();
    void openListener();
    void closeListener();
    void acceptClients();
    void readClient(Client& c);
    void handleLine(Client& c, const std::string& line);
    void handleMessage(Client& c, const nlohmann::json& msg);
    void handleHello(Client& c, const nlohmann::json& msg);
    void send(Client& c, const nlohmann::json& msg);
    void flush(Client& c);
    void drop(int id, const char* why);
    void wake();
    void changed();  // bumps version_; the callback runs once the lock is let go (notifyPending_)
    const ApiApp* appOf(const Client& c) const;
    bool canShow(const Client& c) const;
    void sendScopes(Client& c);
    nlohmann::json statusFor(const Client& c) const;
    void pushStatus();  // sends "status" to each program with the scope whose view of it changed

    mutable std::mutex m_;
    ApiConfig cfg_;
    bool simRunning_ = false, simConnected_ = false;
    std::vector<std::string> devices_;
    std::vector<PluginInfo> plugins_;
    std::vector<ApiApp> pairedSinceTake_;
    bool configChanged_ = false;
    std::map<int, Client> clients_;  // by id; ids only grow, so the map is in the order of connection
    int nextId_ = 1, shownId_ = 0, pendingId_ = 0;
    Clock::time_point pendingSince_{};
    std::map<std::string, Clock::time_point> deniedAt_;  // a program refused may not ask again at once
    int listenFd_ = -1, boundPort_ = 0, listenPort_ = -1;
    bool listenNetwork_ = false;
    std::string error_;
    Clock::time_point retryListenAt_{};

    std::thread thread_;
    std::atomic<bool> running_{false};
    int epollFd_ = -1, wakeFd_ = -1;
    std::atomic<uint64_t> version_{1};
    bool notifyPending_ = false;
    std::function<void()> onChange_;
};

}  // namespace lr::api
