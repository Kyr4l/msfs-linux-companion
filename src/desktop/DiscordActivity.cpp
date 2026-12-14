// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "desktop/DiscordActivity.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include <nlohmann/json.hpp>

#include "sim/AircraftId.hpp"

namespace lr::desktop::discord {

namespace {
constexpr int64_t kLandedShownSec = 180;  // "Landed" stays this long after the touchdown
constexpr int64_t kEndJitterSec = 120;    // a new "time left" is sent only when the estimate moved more than this
constexpr size_t kMaxText = 128;          // Discord's limit for each line and each picture's text
constexpr size_t kMaxPhotos = 500;
constexpr int64_t kAwayEndsFlightSec = 300;  // out of the flight's view this long (a menu): the next flight starts afresh

std::string withThousands(long v) {
    std::string digits = std::to_string(v < 0 ? -v : v), out;
    for (size_t i = 0; i < digits.size(); ++i) {
        if (i && (digits.size() - i) % 3 == 0) out += ',';
        out += digits[i];
    }
    return (v < 0 ? "-" : "") + out;
}

std::string speedText(const sim::PresenceData& d, bool onGround) {
    if (onGround) return std::to_string(static_cast<long>(std::lround(d.groundSpeedKt))) + " kt";
    if (d.mach >= 0.4 && d.altitudeFt >= 24000) {
        char buf[48];
        std::snprintf(buf, sizeof buf, "M.%02ld · %ld kt GS", std::lround(d.mach * 100) % 100, std::lround(d.groundSpeedKt));
        return buf;
    }
    return std::to_string(std::lround(d.iasKt / 5.0) * 5) + " kt";
}
}  // namespace

bool parsePhotos(const std::string& text, std::vector<Photo>& out, std::string& err) {
    out.clear();
    const nlohmann::json j = nlohmann::json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object() || !j.contains("types") || !j["types"].is_array()) {
        err = "not a photo list";
        return false;
    }
    for (const auto& t : j["types"]) {
        if (!t.is_object() || out.size() >= kMaxPhotos) continue;
        Photo p;
        for (const auto& k : t.value("keys", nlohmann::json::array()))
            if (k.is_string() && !sim::aircraftKey(k.get<std::string>()).empty()) p.keys.push_back(sim::aircraftKey(k.get<std::string>()));
        p.name = cutUtf8(t.value("name", ""), 64);
        p.photo = t.value("photo", "");
        p.credit = t.value("credit", "");
        if (p.photo.rfind("https://", 0) != 0) p.photo.clear();  // Discord shows only public https links
        if (!p.keys.empty() && !p.name.empty()) out.push_back(std::move(p));
    }
    return true;
}

bool loadPhotos(const std::string& path, std::vector<Photo>& out, std::string& err) {
    std::ifstream f(path);
    if (!f) {
        err = "cannot open " + path;
        return false;
    }
    std::stringstream ss;
    ss << f.rdbuf();
    return parsePhotos(ss.str(), out, err);
}

const Photo* findPhoto(const std::vector<Photo>& photos, const std::string& aircraftId, const std::string& title) {
    for (const std::string& where : {sim::aircraftKey(aircraftId), sim::aircraftKey(title)}) {
        if (where.empty()) continue;
        for (const Photo& p : photos)
            for (const std::string& k : p.keys)
                if (where.find(k) != std::string::npos) return &p;
    }
    return nullptr;
}

const char* appIdFor(int edition) { return edition == 2020 ? "750925046729670796" : "1308492082369003631"; }

const char* iconFor(int edition) {
    return edition == 2020 ? "https://cdn.discordapp.com/app-icons/750925046729670796/d82578c6150138e1cd8714e19a47e449.png"
                           : "https://cdn.discordapp.com/app-icons/1308492082369003631/5b0d7f702b9bd2424e779342c250ee8b.png";
}

std::string altitudeText(double feet) {
    if (feet >= 18000) return "FL" + std::to_string(std::lround(feet / 1000.0) * 10);
    return withThousands(std::max(0L, std::lround(feet / 500.0) * 500)) + " ft";
}

std::string rateText(int fpm) { return (fpm < 0 ? "\xE2\x88\x92" : "") + std::to_string(fpm < 0 ? -fpm : fpm) + " fpm"; }  // U+2212 minus

std::string cutUtf8(const std::string& s, size_t maxBytes) {
    if (s.size() <= maxBytes) return s;
    size_t n = maxBytes;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;  // not inside a character
    return s.substr(0, n);
}

void Tracker::newFlight() {
    flightStart_ = takeoffAt_ = touchdownAt_ = end_ = 0;
    sampled_ = false;
    wasOnGround_ = true;
    airborneSeen_ = false;
    lastAirborneVs_ = 0;
    landingFpm_ = 0;
}

Activity Tracker::update(const Input& in, const DiscordConfig& cfg, const std::vector<Photo>& photos, int64_t now) {
    Activity a;
    a.appId = appIdFor(in.edition);
    const std::string icon = iconFor(in.edition);
    if (!sessionStart_) sessionStart_ = now;
    const bool timer = cfg.timer != DiscordTimer::Off;

    auto menu = [&] {
        a.details = "In the menu";
        a.largeImage = icon;
        a.largeText = "Microsoft Flight Simulator";
        if (timer) a.start = sessionStart_;
        return a;
    };
    if (!in.connected || !in.simRunning || !in.data.valid) {  // the main menu, a loading screen, or the sim still starting
        newFlight();
        return menu();
    }
    const sim::PresenceData& d = in.data;
    if (sim::aircraftKey(in.aircraftId) != sim::aircraftKey(aircraft_)) {
        aircraft_ = in.aircraftId;
        newFlight();
    }
    // Not a flight's camera: the pause menu, or MSFS 2024's menus with their aircraft behind them. A flight left alone that long is over.
    const int camera = static_cast<int>(d.cameraState);
    const bool flightView = camera == 0 || (camera >= 2 && camera <= 10);
    if (flightView) awaySince_ = 0;
    else if (!awaySince_) awaySince_ = now;
    if (!flightView && (!flightStart_ || now - awaySince_ > kAwayEndsFlightSec)) {
        newFlight();
        return menu();
    }
    if (!flightStart_) flightStart_ = now;
    const bool paused = in.paused || !flightView;
    const bool onGround = d.onGround > 0.5;
    const bool heli = d.rotorRpmPct > 0.05 || static_cast<int>(d.engineType) == 3;

    // takeoff and touchdown, from one second to the next (the data stands still while paused)
    if (paused) {
    } else if (!sampled_) {
        sampled_ = true;
        if (!onGround) airborneSeen_ = true, takeoffAt_ = now;  // the flight started in the air
    } else if (wasOnGround_ && !onGround) {
        if (!airborneSeen_ || !takeoffAt_ || (touchdownAt_ && now - touchdownAt_ > 60)) takeoffAt_ = now;  // a bounce keeps the takeoff
        airborneSeen_ = true;
    } else if (!wasOnGround_ && onGround && airborneSeen_) {
        touchdownAt_ = now;
        const double fps = std::fabs(d.touchdownFps);
        landingFpm_ = fps > 0.01 ? -static_cast<int>(std::lround(fps * 60.0)) : static_cast<int>(std::lround(std::min(0.0, lastAirborneVs_)));
    }
    if (!paused) {
        if (!onGround) lastAirborneVs_ = d.verticalSpeedFpm;
        wasOnGround_ = onGround;
    }

    // the phase
    std::string phase, extra;
    if (onGround) {
        if (touchdownAt_ && now - touchdownAt_ < kLandedShownSec) {
            phase = "Landed";
            if (cfg.landingRate && landingFpm_) extra = rateText(landingFpm_);
        } else if (d.groundSpeedKt < 2) phase = "Parked";
        else if (d.groundSpeedKt < 40 || heli) phase = "Taxi";
        else phase = "Takeoff";
    } else {
        if (heli && d.groundSpeedKt < 15) {
            phase = "Hover";
            if (cfg.altitude) extra = std::to_string(std::lround(d.altAglFt / 10.0) * 10) + " ft AGL";
        } else {
            if (d.verticalSpeedFpm > 400) phase = "Climb";
            else if (d.verticalSpeedFpm < -400) phase = d.altAglFt < 3000 ? "Approach" : "Descent";
            else phase = heli || d.altAglFt < 1500 ? "Flying" : "Cruise";
            if (cfg.altitude) extra = altitudeText(d.altitudeFt);
        }
    }
    if (paused) phase = "Paused", extra = cfg.altitude && !onGround ? altitudeText(d.altitudeFt) : "";
    a.state = cutUtf8(extra.empty() ? phase : phase + " · " + extra, kMaxText);

    // the aircraft
    const Photo* photo = findPhoto(photos, in.aircraftId, d.title);
    std::string name = photo ? photo->name : !d.title.empty() ? d.title : !in.aircraftLabel.empty() ? in.aircraftLabel : in.aircraftId;
    if (!cfg.aircraft) name = "In a flight";
    if (cfg.callsign && !d.callsign.empty()) name += " · " + d.callsign;
    a.details = cutUtf8(name, kMaxText);
    if (a.details.size() < 2) a.details = "In a flight";  // Discord refuses a line of one character

    // the pictures: the type's photo with the game's icon in its corner, or the game's icon alone
    const std::string speed = cfg.speed && !paused ? speedText(d, onGround) : phase;
    if (photo && !photo->photo.empty() && cfg.aircraft) {
        a.largeImage = photo->photo;
        a.largeText = cutUtf8(photo->name + (photo->credit.empty() ? "" : " · Photo: " + photo->credit), kMaxText);
        a.smallImage = icon;
        a.smallText = cutUtf8(speed, kMaxText);
    } else {
        a.largeImage = icon;
        a.largeText = cutUtf8(speed, kMaxText);
    }

    // the timer: flight time from the takeoff (before it, from the start of the flight), or the GPS's time left; none while paused
    if (paused || !timer) return a;
    if (cfg.timer == DiscordTimer::Left && !onGround && d.eteSec > 60) {
        const int64_t end = now + static_cast<int64_t>(d.eteSec);
        if (!end_ || std::llabs(end - end_) > kEndJitterSec) end_ = end;
        a.end = end_;
        return a;
    }
    end_ = 0;
    a.start = airborneSeen_ && takeoffAt_ ? takeoffAt_ : flightStart_;
    return a;
}

}  // namespace lr::desktop::discord
