// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "desktop/DesktopLauncher.hpp"

#include <cctype>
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

}  // namespace lr::desktop
