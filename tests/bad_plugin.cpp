// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// Test plugins (tests/plugins.sh). Ones that must not take the program down: with BAD_API one built for another plugin API, with
// BAD_MINOR one built for a newer API minor, without either one whose load function throws after it registered a tab. With OLD_BUILD one
// built for an older version of the program, before the API minor existed: it loads, and only its use of host.app() is warned about.
#include "plugin/Plugin.hpp"

#ifdef BAD_API
extern "C" __attribute__((visibility("default"))) const lr::plugin::Info* companion_plugin_info() {
    static const lr::plugin::Info info{lr::plugin::kApiVersion + 100, IMGUI_VERSION_NUM, COMPANION_VERSION, "bad_api", "Bad API", "1", ""};
    return &info;
}
extern "C" __attribute__((visibility("default"))) bool companion_plugin_load(lr::plugin::Host&) { return true; }
#elif defined(BAD_MINOR)
extern "C" __attribute__((visibility("default"))) int companion_plugin_api_minor() { return lr::plugin::kApiMinor + 1; }
extern "C" __attribute__((visibility("default"))) const lr::plugin::Info* companion_plugin_info() {
    static const lr::plugin::Info info{lr::plugin::kApiVersion, IMGUI_VERSION_NUM, COMPANION_VERSION, "bad_minor", "Bad minor", "1", ""};
    return &info;
}
extern "C" __attribute__((visibility("default"))) bool companion_plugin_load(lr::plugin::Host&) { return true; }
#elif defined(OLD_BUILD)
#include "util/Log.hpp"
// no companion_plugin_api_minor(): as built before it existed
extern "C" __attribute__((visibility("default"))) const lr::plugin::Info* companion_plugin_info() {
    static const lr::plugin::Info info{lr::plugin::kApiVersion, IMGUI_VERSION_NUM, "0.9.0", "old_build", "Old build", "1", ""};
    return &info;
}
extern "C" __attribute__((visibility("default"))) bool companion_plugin_load(lr::plugin::Host& host) {
    lr::plugin::Host* h = &host;
    host.addCommand("inside", "", [h](double) {
        h->app();
        h->app();  // warned about once
        LOG_INFO("old_build: inside");
    });
    return true;
}
#else
#include <stdexcept>
COMPANION_PLUGIN("bad_load", "Bad load", "1", "") {
    host.addTab("Bad", [] {});
    host.addCommand("x", "", [](double) {});
    throw std::runtime_error("no device here");
}
#endif
