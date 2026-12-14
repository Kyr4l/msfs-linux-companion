// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The Discord status: a whole flight through the tracker (menu, parked, takeoff, climb, cruise, landing), the photo list, and the
// connection itself against a fake Discord client listening on a socket in a temporary folder (no real Discord is touched).
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

#include "desktop/DiscordActivity.hpp"
#include "desktop/DiscordPresence.hpp"
#include "sim/SimBridge.hpp"

using namespace lr::desktop;
using namespace lr::desktop::discord;

static int failures = 0;
#define CHECK(cond)                                                                                     \
    do {                                                                                                \
        if (!(cond)) { std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; }      \
    } while (0)

namespace {

const char* kPhotos = R"({"types": [
  {"keys": ["a32nx", "a320neo"], "name": "A320neo", "photo": "https://upload.wikimedia.org/a320.jpg", "credit": "Someone, CC BY 2.0"},
  {"keys": ["cabri"], "name": "Cabri G2"},
  {"keys": ["c172"], "name": "Cessna 172", "photo": "http://not-https.example/c172.jpg"}
]})";

Input flying(double altFt, double aglFt, double vs, double gs, bool onGround) {
    Input in;
    in.connected = in.simRunning = true;
    in.edition = 2024;
    in.aircraftId = "microsoft-a320neo";
    in.data.valid = true;
    in.data.cameraState = 2;
    in.data.altitudeFt = altFt;
    in.data.altAglFt = aglFt;
    in.data.verticalSpeedFpm = vs;
    in.data.groundSpeedKt = gs;
    in.data.iasKt = gs;
    in.data.onGround = onGround ? 1 : 0;
    in.data.engineType = 1;
    in.data.callsign = "F-WNEO";
    return in;
}

void testTexts() {
    CHECK(altitudeText(35020) == "FL350");
    CHECK(altitudeText(18000) == "FL180");
    CHECK(altitudeText(8420) == "8,500 ft");
    CHECK(altitudeText(-30) == "0 ft");
    CHECK(rateText(-142) == "\xE2\x88\x92" "142 fpm");
    CHECK(cutUtf8("ab\xC3\xA9", 3) == "ab");  // é is two bytes: not cut in half
    CHECK(std::string(appIdFor(2020)) == "750925046729670796");
    CHECK(std::string(appIdFor(2024)) == "1308492082369003631");
    CHECK(std::string(appIdFor(0)) == appIdFor(2024));
}

void testPhotos() {
    std::vector<Photo> photos;
    std::string err;
    CHECK(parsePhotos(kPhotos, photos, err));
    CHECK(photos.size() == 3);
    CHECK(photos[2].photo.empty());  // only https links
    const Photo* p = findPhoto(photos, "microsoft-a320neo", "");
    CHECK(p && p->name == "A320neo");
    p = findPhoto(photos, "asobo_cabri_g2", "");
    CHECK(p && p->name == "Cabri G2" && p->photo.empty());
    p = findPhoto(photos, "some_folder", "Cessna 172 Skyhawk");  // found by title: "c172" is not in "cessna172skyhawk"
    CHECK(!p);
    CHECK(!parsePhotos("[]", photos, err));
}

void testFlight() {
    std::vector<Photo> photos;
    std::string err;
    parsePhotos(kPhotos, photos, err);
    DiscordConfig cfg;
    Tracker t;
    int64_t now = 1'800'000'000;

    Input menu;
    Activity a = t.update(menu, cfg, photos, now);
    CHECK(a.details == "In the menu");
    CHECK(a.start == now);
    CHECK(a.appId == "1308492082369003631");

    // parked: the photo, the game's icon in its corner, the flight's start as the timer
    now += 60;
    a = t.update(flying(400, 0, 0, 0, true), cfg, photos, now);
    CHECK(a.details == "A320neo");
    CHECK(a.state == "Parked");
    CHECK(a.largeImage == "https://upload.wikimedia.org/a320.jpg");
    CHECK(a.largeText == "A320neo · Photo: Someone, CC BY 2.0");
    CHECK(a.smallImage.find("cdn.discordapp.com") != std::string::npos);
    const int64_t flightStart = now;
    CHECK(a.start == flightStart);

    now += 300;
    a = t.update(flying(400, 0, 0, 15, true), cfg, photos, now);
    CHECK(a.state == "Taxi");
    CHECK(a.smallText == "15 kt");
    now += 30;
    a = t.update(flying(400, 0, 0, 120, true), cfg, photos, now);
    CHECK(a.state == "Takeoff");
    CHECK(a.start == flightStart);

    // airborne: the timer restarts at the takeoff
    now += 1;
    a = t.update(flying(450, 50, 2000, 150, false), cfg, photos, now);
    const int64_t takeoff = now;
    CHECK(a.state == "Climb · 500 ft");
    CHECK(a.start == takeoff);
    now += 1200;
    Input cruise = flying(35020, 34000, 0, 452, false);
    cruise.data.mach = 0.78;
    a = t.update(cruise, cfg, photos, now);
    CHECK(a.state == "Cruise · FL350");
    CHECK(a.smallText == "M.78 · 452 kt GS");
    CHECK(a.start == takeoff);

    // paused: no timer, the phase says so
    Input paused = cruise;
    paused.paused = true;
    now += 5;
    a = t.update(paused, cfg, photos, now);
    CHECK(a.state == "Paused · FL350");
    CHECK(a.start == 0 && a.end == 0);

    // time left: the GPS's estimate, kept while it moves less than 2 minutes
    DiscordConfig left = cfg;
    left.timer = DiscordTimer::Left;
    Input withEte = cruise;
    withEte.data.eteSec = 3600;
    now += 5;
    a = t.update(withEte, left, photos, now);
    CHECK(a.end == now + 3600);
    const int64_t end = a.end;
    withEte.data.eteSec = 3600 - 15 + 30;  // 15 s later the estimate grew by 30 s
    now += 15;
    a = t.update(withEte, left, photos, now);
    CHECK(a.end == end);

    // approach and touchdown: the landing rate from the sim's touchdown velocity
    now += 1500;
    a = t.update(flying(1200, 1000, -700, 140, false), cfg, photos, now);
    CHECK(a.state == "Approach · 1,000 ft");
    Input touch = flying(400, 0, -150, 130, true);
    touch.data.touchdownFps = 2.37;
    now += 1;
    a = t.update(touch, cfg, photos, now);
    CHECK(a.state == "Landed · \xE2\x88\x92" "142 fpm");
    CHECK(a.start == takeoff);
    now += 200;
    a = t.update(flying(400, 0, 0, 0, true), cfg, photos, now);
    CHECK(a.state == "Parked");

    // what the settings leave out
    DiscordConfig bare;
    bare.aircraft = bare.altitude = bare.speed = false;
    bare.callsign = true;
    bare.timer = DiscordTimer::Off;
    now += 1;
    a = t.update(flying(9000, 8000, 0, 250, false), bare, photos, now);
    CHECK(a.details == "In a flight · F-WNEO");
    CHECK(a.state == "Cruise");
    CHECK(a.largeImage.find("cdn.discordapp.com") != std::string::npos);  // no photo without the aircraft
    CHECK(a.smallImage.empty());
    CHECK(a.start == 0 && a.end == 0);

    // a menu of MSFS 2024 (not a flight's camera) for 5 minutes: the flight is over
    Input inMenu = flying(400, 0, 0, 0, true);
    inMenu.data.cameraState = 34;
    now += 10;
    a = t.update(inMenu, cfg, photos, now);
    CHECK(a.state == "Paused");
    now += 301;
    a = t.update(inMenu, cfg, photos, now);
    CHECK(a.details == "In the menu");

    // a helicopter hovers
    Input heli = flying(300, 60, 0, 3, false);
    heli.aircraftId = "asobo_cabri_g2";
    heli.data.rotorRpmPct = 1.0;
    now += 10;
    a = t.update(heli, cfg, photos, now);
    CHECK(a.details == "Cabri G2");
    CHECK(a.state == "Hover · 60 ft AGL");
    CHECK(a.smallImage.empty());  // no photo for it: the game's icon is the big picture
}

// The fake Discord client: one frame in, one frame out.
bool readFrame(int fd, uint32_t& op, std::string& body) {
    uint32_t hdr[2];
    size_t got = 0;
    while (got < 8) {
        pollfd p{fd, POLLIN, 0};
        if (::poll(&p, 1, 5000) <= 0) return false;
        const ssize_t r = ::recv(fd, reinterpret_cast<char*>(hdr) + got, 8 - got, 0);
        if (r <= 0) return false;
        got += static_cast<size_t>(r);
    }
    op = hdr[0];
    body.assign(hdr[1], '\0');
    got = 0;
    while (got < hdr[1]) {
        pollfd p{fd, POLLIN, 0};
        if (::poll(&p, 1, 5000) <= 0) return false;
        const ssize_t r = ::recv(fd, body.data() + got, hdr[1] - got, 0);
        if (r <= 0) return false;
        got += static_cast<size_t>(r);
    }
    return true;
}

void writeFrame(int fd, uint32_t op, const std::string& body) {
    const uint32_t hdr[2] = {op, static_cast<uint32_t>(body.size())};
    (void)!::write(fd, hdr, 8);
    (void)!::write(fd, body.data(), body.size());
}

void testConnection() {
    char tmpl[] = "/tmp/discord-test-XXXXXX";
    const char* dir = ::mkdtemp(tmpl);
    CHECK(dir != nullptr);
    if (!dir) return;
    ::setenv("XDG_RUNTIME_DIR", dir, 1);
    ::setenv("TMPDIR", dir, 1);
    const std::string path = std::string(dir) + "/discord-ipc-0";
    const int srv = ::socket(AF_UNIX, SOCK_STREAM, 0);
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, path.c_str(), sizeof addr.sun_path - 1);
    CHECK(::bind(srv, reinterpret_cast<sockaddr*>(&addr), sizeof addr) == 0);
    CHECK(::listen(srv, 2) == 0);

    lr::sim::SimBridge bridge;  // never started: no sim, so the status says "In the menu"
    {
        DiscordPresence presence(bridge);
        DiscordConfig cfg;
        cfg.enabled = true;
        presence.configure(cfg);
        presence.setSimUp(true);

        pollfd p{srv, POLLIN, 0};
        CHECK(::poll(&p, 1, 5000) == 1);
        const int c = ::accept(srv, nullptr, nullptr);
        CHECK(c >= 0);
        uint32_t op = 99;
        std::string body;
        CHECK(readFrame(c, op, body) && op == 0);
        auto hs = nlohmann::json::parse(body, nullptr, false);
        CHECK(!hs.is_discarded() && hs.value("client_id", "") == "1308492082369003631");
        writeFrame(c, 1, R"({"cmd":"DISPATCH","evt":"READY","data":{"v":1}})");

        CHECK(readFrame(c, op, body) && op == 1);
        auto set = nlohmann::json::parse(body, nullptr, false);
        CHECK(!set.is_discarded() && set.value("cmd", "") == "SET_ACTIVITY");
        CHECK(!set.is_discarded() && set["args"]["activity"].value("details", "") == "In the menu");
        // Discord answers every command with "evt": null: reading that once aborted the whole app
        writeFrame(c, 1, R"({"cmd":"SET_ACTIVITY","data":{"details":"In the menu"},"evt":null,"nonce":"1"})");

        for (int i = 0; i < 50 && presence.status().state != DiscordState::Connected; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        CHECK(presence.status().state == DiscordState::Connected);
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));  // one more round (1 s): the reply is read
        CHECK(presence.status().state == DiscordState::Connected);

        // MSFS stops: the status is cleared (SET_ACTIVITY without an activity), then the socket closes
        presence.setSimUp(false);
        CHECK(readFrame(c, op, body) && op == 1);
        auto clear = nlohmann::json::parse(body, nullptr, false);
        CHECK(!clear.is_discarded() && clear.value("cmd", "") == "SET_ACTIVITY" && !clear["args"].contains("activity"));
        char byte;
        pollfd pc{c, POLLIN, 0};
        CHECK(::poll(&pc, 1, 5000) == 1 && ::recv(c, &byte, 1, 0) == 0);
        for (int i = 0; i < 50 && presence.status().state != DiscordState::WaitingForSim; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        CHECK(presence.status().state == DiscordState::WaitingForSim);
        ::close(c);
    }
    ::close(srv);
    std::filesystem::remove_all(dir);
}

}  // namespace

int main() {
    testTexts();
    testPhotos();
    testFlight();
    testConnection();
    if (failures) std::printf("%d check(s) failed\n", failures);
    else std::printf("discord_activity: all checks passed\n");
    return failures ? 1 : 0;
}
