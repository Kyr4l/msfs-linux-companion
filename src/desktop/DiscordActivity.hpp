// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// What the Discord status says about the flight: two lines, two pictures and a timer, made from the sim's data once a second.
// No I/O here (DiscordPresence sends it), so the tests can drive a whole flight.
#include <cstdint>
#include <string>
#include <vector>

#include "desktop/DesktopTypes.hpp"
#include "sim/SimBridge.hpp"

namespace lr::desktop::discord {

// One aircraft type of data/discord_photos.json: the keys found in its id or title, its short name, a free photo (a public link) and its credit.
struct Photo {
    std::vector<std::string> keys;
    std::string name, photo, credit;
};
bool parsePhotos(const std::string& text, std::vector<Photo>& out, std::string& err);
bool loadPhotos(const std::string& path, std::vector<Photo>& out, std::string& err);
// The first type whose key is in the aircraft's id, else in its title (both read as lowercase letters and digits); null when none.
const Photo* findPhoto(const std::vector<Photo>& photos, const std::string& aircraftId, const std::string& title);

// Discord's own entry of the game (its public list of detected games): its name and icon show without an application of our own.
const char* appIdFor(int edition);
const char* iconFor(int edition);

struct Input {
    bool connected = false;   // SimConnect answers
    bool simRunning = false;  // the sim's "Sim" event: a flight is loaded (MSFS 2024 says so in its menus too: the camera tells them apart)
    bool paused = false;
    int edition = 0;         // 2020, 2024, 0 = not known yet
    std::string aircraftId, aircraftLabel;
    sim::PresenceData data;
};

struct Activity {
    std::string appId, details, state, largeImage, largeText, smallImage, smallText;
    int64_t start = 0, end = 0;  // unix seconds; 0 = none
    bool operator==(const Activity&) const = default;
};

// Follows one sim session: when the flight started, the takeoff, the last touchdown.
class Tracker {
public:
    Activity update(const Input& in, const DiscordConfig& cfg, const std::vector<Photo>& photos, int64_t now);
    void reset() { *this = Tracker{}; }

private:
    void newFlight();
    int64_t sessionStart_ = 0, flightStart_ = 0, takeoffAt_ = 0, touchdownAt_ = 0, end_ = 0, awaySince_ = 0;
    std::string aircraft_;
    bool sampled_ = false, wasOnGround_ = true, airborneSeen_ = false;
    double lastAirborneVs_ = 0;
    int landingFpm_ = 0;
};

// Text helpers, shared with the tests: "FL350", "8,500 ft"; "−142 fpm"; a cut that keeps UTF-8 whole.
std::string altitudeText(double feet);
std::string rateText(int fpm);
std::string cutUtf8(const std::string& s, size_t maxBytes);

}  // namespace lr::desktop::discord
