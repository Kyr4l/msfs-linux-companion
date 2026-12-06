// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "mcdu/WeatherClient.hpp"

#include "util/Http.hpp"
#include "util/Isolated.hpp"
#include "util/Log.hpp"

namespace lr::mcdu {

namespace {
constexpr size_t kMaxBody = 4096;   // one METAR is about a hundred characters
constexpr long kTimeoutSeconds = 10, kConnectSeconds = 6;

}  // namespace

void WeatherClient::fetch(const std::string& airport) {
    if (!validAirportCode(airport) || busy_.exchange(true)) return;
    if (thread_.joinable()) thread_.join();
    cancelled_ = false;
    thread_ = std::thread([this, airport] { run(airport); });
}

bool WeatherClient::take(WeatherResult& out) {
    std::lock_guard<std::mutex> lock(m_);
    if (!hasResult_) return false;
    hasResult_ = false;
    out = result_;
    return true;
}

void WeatherClient::cancel() {
    cancelled_ = true;
    if (thread_.joinable()) thread_.join();
    busy_ = false;
}

void WeatherClient::run(std::string airport) {
    WeatherResult r;
    http::Request request;
    request.url = "https://aviationweather.gov/api/data/metar?ids=" + airport + "&format=raw";
    request.maxBody = kMaxBody;
    request.timeoutSeconds = kTimeoutSeconds;
    request.connectSeconds = kConnectSeconds;
    request.cancel = &cancelled_;
    const http::Response response = http::get(request);
    if (!response.available) {
        r.status = isolatedRun() ? WeatherStatus::Offline : WeatherStatus::Unavailable;
    } else if (response.curlError != 0) {
        r.status = WeatherStatus::Offline;
        LOG_INFO("MCDU: no weather for %s (curl error %d)", airport.c_str(), response.curlError);
    } else if (response.status == 200 && response.body.find_first_not_of(" \r\n\t") != std::string::npos) {
        r.status = WeatherStatus::Ok;
        r.report = parseMetar(response.body);
    } else {
        r.status = WeatherStatus::NoReport;
    }
    {
        std::lock_guard<std::mutex> lock(m_);
        result_ = std::move(r);
        hasResult_ = true;
    }
    busy_ = false;
    if (onDone_) onDone_();
}

}  // namespace lr::mcdu
