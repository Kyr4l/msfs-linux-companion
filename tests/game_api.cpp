// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The Game API: the page model (templates, fields, colours, limits), then the server over a socket of this computer, talked to as a
// game mod would: pairing, a second connection with the token, pages, keys, scopes, and what it does with bad or oversized input.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <thread>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include "api/GameApi.hpp"

using namespace lr;
using json = nlohmann::json;

static int failures = 0;
#define CHECK(cond)                                                                                 \
    do {                                                                                            \
        if (!(cond)) { std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; } \
    } while (0)

static std::string row(const mcdu::Screen& s, int r) {
    std::string out;
    for (int c = 0; c < mcdu::kCols; ++c) out += static_cast<char>(s.at(r, c).ch < 0x80 ? s.at(r, c).ch : '?');
    return out;
}

// A game mod: a blocking socket with a time limit on every read, so a broken server fails the test instead of hanging it.
struct Mod {
    int fd = -1;
    std::string buf;
    explicit Mod(int port) {
        fd = ::socket(AF_INET, SOCK_STREAM, 0);
        timeval tv{2, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(static_cast<uint16_t>(port));
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (::connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
            ::close(fd);
            fd = -1;
        }
    }
    ~Mod() {
        if (fd >= 0) ::close(fd);
    }
    void sendRaw(const std::string& s) const {
        const ssize_t n = ::send(fd, s.data(), s.size(), MSG_NOSIGNAL);
        (void)n;
    }
    void send(const json& j) const { sendRaw(j.dump() + "\n"); }
    json next() {  // the next message, or null after 2 s / when the server closed the connection
        for (;;) {
            if (const size_t nl = buf.find('\n'); nl != std::string::npos) {
                const std::string line = buf.substr(0, nl);
                buf.erase(0, nl + 1);
                return json::parse(line, nullptr, false);
            }
            char tmp[4096];
            const ssize_t n = ::recv(fd, tmp, sizeof tmp, 0);
            if (n <= 0) return nullptr;
            buf.append(tmp, static_cast<size_t>(n));
        }
    }
    json nextOf(const std::string& type) {  // skips the others (pong, scopes ...)
        for (int i = 0; i < 20; ++i) {
            const json j = next();
            if (j.is_null() || j.value("t", "") == type) return j;
        }
        return nullptr;
    }
    bool closed() {
        for (int i = 0; i < 20; ++i)
            if (next().is_null()) return true;
        return false;
    }
};

template <typename F>
static bool waitFor(F f) {  // up to 2 s
    for (int i = 0; i < 200; ++i) {
        if (f()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

static void pageModel() {
    api::Page p;
    std::string err;
    CHECK(api::parsePage(json::parse(R"({"t":"page","id":"crew","rows":[
        {"r":0,"a":"c","t":"CREW"},
        {"r":1,"x":1,"s":true,"t":"NAME"},
        {"r":2,"f":"hp","c":"g"},
        {"r":2,"a":"r","f":"af"},
        {"r":12,"t":"<SHIP"},
        {"r":12,"a":"r","x":23,"t":"SONAR>"},
        {"r":13,"x":20,"t":"TOO LONG FOR THE ROW"}]})"), p, err));
    CHECK(err.empty());
    CHECK(api::applyFields(json::parse(R"({"hp":" 96%","af":["BLEEDING","r"]})"), p, err));
    mcdu::Screen s;
    api::renderPage(p, s);
    CHECK(row(s, 0) == "          CREW          ");
    CHECK(row(s, 1) == " NAME                   " && s.at(1, 1).small && !s.at(0, 10).small);
    CHECK(row(s, 2) == " 96%            BLEEDING");
    CHECK(s.at(2, 1).color == mcdu::Color::Green && s.at(2, 23).color == mcdu::Color::Red);
    CHECK(row(s, 12) == "<SHIP             SONAR>");
    CHECK(row(s, 13) == "                    TOO ");  // cut at the edge
    // a field with no value shows nothing; numbers become text; width cuts
    CHECK(api::applyFields(json::parse(R"({"hp":42})"), p, err));
    api::renderPage(p, s);
    CHECK(row(s, 2).substr(0, 3) == "42 ");
    api::Page w;
    CHECK(api::parsePage(json::parse(R"({"rows":[{"r":3,"x":2,"w":4,"t":"ABCDEFG"},{"r":4,"f":"none"}]})"), w, err));
    api::renderPage(w, s);
    CHECK(row(s, 3) == "  ABCD                  " && row(s, 4) == std::string(24, ' '));
    // bad input is refused, not guessed at
    CHECK(!api::parsePage(json::parse(R"({"rows":[{"r":1,"c":"purple","t":"X"}]})"), w, err) && !err.empty());
    CHECK(!api::parsePage(json::parse(R"({"rows":"no"})"), w, err));
    CHECK(!api::applyFields(json::parse(R"({"a":{"b":1}})"), w, err));
    json many = json::object();
    for (int i = 0; i < 300; ++i) many["f" + std::to_string(i)] = "x";
    CHECK(!api::applyFields(many, w, err));
    // key names
    CHECK(std::string(api::apiKeyName(mcdu::Key::L1)) == "L1" && std::string(api::apiKeyName(mcdu::Key::R6)) == "R6");
    CHECK(std::string(api::apiKeyName(mcdu::Key::Dir)) == "DIR" && std::string(api::apiKeyName(mcdu::Key::Blank2)) == "BLANK2");
    CHECK(std::string(api::apiKeyName(mcdu::Key::A)) == "A" && std::string(api::apiKeyName(mcdu::Key::D0)) == "0");
    CHECK(!*api::apiKeyName(mcdu::Key::Brt) && !*api::apiKeyName(mcdu::Key::Dim) && !*api::apiKeyName(mcdu::Key::Menu));
    CHECK(api::cleanAppName("  Baro\ttrauma  ") == "Barotrauma" && api::cleanAppName("\x01\x02").empty());
}

static void fcuModel() {
    std::optional<fcu::AppView> v;
    std::string err;
    CHECK(api::parseFcu(json::parse(R"({"t":"fcu","spd":"42","hdg":"3-1","alt":"41-37","vs":"45","sign":"-","lamps":["ap1","loc"],"flash":["athr"]})"), v, err));
    CHECK(v && v->spd == "42" && v->hdg == "3-1" && v->alt == "41-37" && v->vs == "45" && v->vsSign == -1);
    CHECK(v && v->lamps == (fcu::kLampAp1 | fcu::kLampLoc) && v->flash == fcu::kLampAthr);
    CHECK(api::parseFcu(json::parse(R"({"t":"fcu","alt":"otp"})"), v, err) && v && v->alt == "OTP");  // lower case is shown upper case
    CHECK(api::parseFcu(json::parse(R"({"t":"fcu","off":true})"), v, err) && !v);
    CHECK(!api::parseFcu(json::parse(R"({"t":"fcu","spd":"1234"})"), v, err) && !err.empty());  // 3 digits at most
    CHECK(!api::parseFcu(json::parse(R"({"t":"fcu","hdg":"W"})"), v, err) && !err.empty());     // no W on 7 segments
    CHECK(!api::parseFcu(json::parse(R"({"t":"fcu","sign":"x"})"), v, err));
    CHECK(!api::parseFcu(json::parse(R"({"t":"fcu","lamps":["fd"]})"), v, err));
    CHECK(fcu::appText("12345", 3) == "345" && fcu::appText("a*b", 3) == "A B");
}

static void server() {
    api::GameApi api;
    int changes = 0;
    api.setOnChange([&changes] { ++changes; });
    api::ApiConfig cfg;
    cfg.enabled = true;
    cfg.port = 0;  // any free port
    api.configure(cfg);
    CHECK(waitFor([&] { return api.boundPort() > 0; }));
    const int port = api.boundPort();

    // 1. a new program asks; the user allows; it gets a token
    std::string token;
    {
        Mod m(port);
        CHECK(m.fd >= 0);
        m.send({{"t", "hello"}, {"v", 1}, {"app", "Barotrauma"}, {"code", "4721"}, {"want", {"screen", "keys", "lights"}}});
        CHECK(m.nextOf("waiting").is_object());
        CHECK(waitFor([&] { return api.pending().has_value(); }));
        const auto req = api.pending();
        CHECK(req && req->name == "Barotrauma" && req->code == "4721");
        CHECK(req && req->scopes == std::vector<std::string>({"screen", "keys"}));  // "lights" does not exist yet
        CHECK(api.sources().empty());  // not before it is allowed
        api.answer(true);
        const json paired = m.nextOf("paired");
        token = paired.value("token", "");
        CHECK(token.size() == 32);
        CHECK(waitFor([&] { return api.sources().size() == 1; }));
        api::ApiConfig saved;
        CHECK(api.takeConfig(saved) && saved.apps.size() == 1 && saved.apps[0].token == token);
        CHECK(!api.takeConfig(saved));
        cfg.apps = saved.apps;
        m.send({{"t", "bye"}});
        CHECK(m.closed());
    }
    CHECK(waitFor([&] { return api.sources().empty(); }));

    // 2. the next time it comes with its token: straight in; pages, shown, keys
    {
        Mod m(port);
        m.send({{"t", "hello"}, {"v", 1}, {"app", "Barotrauma"}, {"token", token}});
        const json ok = m.nextOf("ok");
        CHECK(ok.is_object() && ok["scopes"].size() == 2);
        CHECK(waitFor([&] { return api.sources().size() == 1; }));
        const int id = api.sources()[0].id;
        mcdu::Screen s;
        api.render(id, s);
        CHECK(row(s, 7).find("WAITING FOR A PAGE") != std::string::npos);
        m.send({{"t", "page"}, {"id", "crew"}, {"rows", {{{"r", 0}, {"a", "c"}, {"t", "CREW"}}, {{"r", 2}, {"f", "hp"}}}}});
        m.send({{"t", "set"}, {"page", "crew"}, {"f", {{"hp", "96%"}}}});
        m.send({{"t", "show"}, {"page", "crew"}});
        m.send({{"t", "ping"}});
        CHECK(m.nextOf("pong").is_object());  // everything before it has been handled
        api.render(id, s);
        CHECK(row(s, 0) == "          CREW          " && row(s, 2).substr(0, 3) == "96%");
        api.setShown(id);
        CHECK(m.nextOf("shown").is_object());
        const int before = changes;
        m.send({{"t", "set"}, {"page", "crew"}, {"f", {{"hp", "95%"}}}});
        m.send({{"t", "ping"}});
        CHECK(m.nextOf("pong").is_object());
        CHECK(waitFor([&] { return changes > before; }));  // the shown page changed: the MCDU is woken

        // the FCU: refused without its scope, shown once the user allows it, its buttons sent back
        m.send({{"t", "fcu"}, {"spd", "42"}});
        CHECK(m.nextOf("error").is_object());
        CHECK(!api.fcuView(id));
        cfg.apps[0].scopes.push_back("fcu");
        api.configure(cfg);
        CHECK(m.nextOf("scopes").is_object());
        m.send({{"t", "fcu"}, {"spd", "42"}, {"alt", "3450"}, {"sign", "+"}, {"vs", "12"}, {"lamps", {"ap1"}}});
        m.send({{"t", "ping"}});
        CHECK(m.nextOf("pong").is_object());
        const auto view = api.fcuView(id);
        CHECK(view && view->spd == "42" && view->alt == "3450" && view->vsSign == 1 && view->lamps == fcu::kLampAp1);
        api.sendFcu(id, fcu::Button::HdgInc);
        const json fcuKey = m.nextOf("fcu_key");
        CHECK(fcuKey.value("k", "") == "HDG_INC");
        m.send({{"t", "fcu"}, {"off", true}});
        m.send({{"t", "ping"}});
        CHECK(m.nextOf("pong").is_object());
        CHECK(!api.fcuView(id));
        api.sendKey(id, mcdu::Key::L3);
        const json key = m.nextOf("key");
        CHECK(key.value("k", "") == "L3");
        api.sendKey(id, mcdu::Key::Brt);  // never sent
        api.sendKey(id, mcdu::Key::Clr);
        CHECK(m.nextOf("key").value("k", "") == "CLR");
        api.setShown(0);
        CHECK(m.nextOf("hidden").is_object());

        // the user takes the keys away: told at once, and no key is sent any more
        cfg.apps[0].scopes = {"screen"};
        api.configure(cfg);
        const json scopes = m.nextOf("scopes");
        CHECK(scopes.is_object() && scopes["scopes"].size() == 1);
        api.sendKey(id, mcdu::Key::L1);
        m.send({{"t", "ping"}});
        const json after = m.next();
        CHECK(after.value("t", "") == "pong");  // no key before it
        // and removes the program: disconnected
        cfg.apps.clear();
        api.configure(cfg);
        CHECK(m.nextOf("revoked").is_object());
        CHECK(m.closed());
    }

    // 3. the "status" scope: told what is connected, at once and on every change, and only that program
    {
        const std::string watcherToken(32, 'b'), gameToken(32, 'c');
        cfg.apps = {api::ApiApp{"Watcher", watcherToken, "", {"status"}}, api::ApiApp{"Game", gameToken, "", {"screen"}}};
        api.configure(cfg);
        Mod w(port);
        w.send({{"t", "hello"}, {"v", 1}, {"app", "Watcher"}, {"token", watcherToken}});
        CHECK(w.nextOf("ok").is_object());
        json st = w.nextOf("status");
        CHECK(st.is_object() && st["msfs"].value("running", true) == false && st["programs"].empty() && st["devices"].empty());
        api.setSim(true, true, {"mcdu"});
        st = w.nextOf("status");
        CHECK(st["msfs"].value("running", false) && st["msfs"].value("connected", false) && st["devices"] == json({"mcdu"}));
        api.setSim(true, true, {"mcdu"});  // nothing changed: nothing sent
        w.send({{"t", "ping"}});
        CHECK(w.next().value("t", "") == "pong");
        api.setPlugins({{"league", "League", "1.0"}});
        st = w.nextOf("status");
        CHECK(st["plugins"].size() == 1 && st["plugins"][0].value("id", "") == "league");
        {
            Mod g(port);
            g.send({{"t", "hello"}, {"v", 1}, {"app", "Game"}, {"token", gameToken}});
            CHECK(g.nextOf("ok").is_object());
            st = w.nextOf("status");
            CHECK(st["programs"] == json({"Game"}));
            g.send({{"t", "ping"}});
            CHECK(g.next().value("t", "") == "pong");  // no "status" without the scope
            g.send({{"t", "bye"}});
        }
        st = w.nextOf("status");
        CHECK(st["programs"].empty());
        cfg.apps[0].scopes.clear();  // the scope taken away: no more messages
        api.configure(cfg);
        CHECK(w.nextOf("scopes").is_object());
        api.setSim(false, false, {});
        w.send({{"t", "ping"}});
        CHECK(w.next().value("t", "") == "pong");
        cfg.apps.clear();
        api.configure(cfg);
        CHECK(w.nextOf("revoked").is_object());
    }

    // 4. refused, and a wrong token is a new request, not a way in
    {
        Mod m(port);
        m.send({{"t", "hello"}, {"v", 1}, {"app", "Other"}, {"token", std::string(32, 'a')}});
        CHECK(m.nextOf("waiting").is_object());
        CHECK(waitFor([&] { return api.pending().has_value(); }));
        api.answer(false);
        CHECK(m.nextOf("denied").is_object());
        CHECK(m.closed());
        Mod again(port);  // asking again at once is refused without bothering the user
        again.send({{"t", "hello"}, {"v", 1}, {"app", "Other"}});
        CHECK(again.nextOf("denied").is_object());
        CHECK(!api.pending().has_value());
    }

    // 5. bad input: dropped, never a crash
    {
        Mod m(port);
        m.sendRaw("this is not json\n");
        CHECK(m.nextOf("error").is_object());
        CHECK(m.closed());
    }
    {
        Mod m(port);
        m.send({{"t", "hello"}, {"v", "one"}, {"app", "Typed"}});  // a field of the wrong type
        CHECK(m.nextOf("error").is_object());
        CHECK(m.closed());
    }
    {
        Mod m(port);
        m.send({{"t", "page"}, {"id", "x"}, {"rows", json::array()}});  // before hello
        CHECK(m.nextOf("error").is_object());
        CHECK(m.closed());
    }
    {
        Mod m(port);
        m.sendRaw(std::string(200 * 1024, 'x'));  // a line that never ends
        CHECK(m.closed());
    }
    // 6. at most kMaxClients at a time
    {
        Mod a(port), b(port), c(port), d(port);
        for (Mod* m : {&a, &b, &c, &d}) m->send({{"t", "ping"}});
        for (Mod* m : {&a, &b, &c, &d}) CHECK(m->nextOf("pong").is_object());
        Mod e(port);
        CHECK(e.nextOf("error").is_object());
    }
    api.stop();
    CHECK(api.boundPort() == 0);
}

int main() {
    pageModel();
    fcuModel();
    server();
    if (failures) {
        std::printf("game_api: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("game_api: all checks passed\n");
    return 0;
}
