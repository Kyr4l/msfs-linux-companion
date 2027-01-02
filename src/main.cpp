// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// msfs-linux-companion (formerly msfs-linuxrebind): HOTAS bindings, cockpit catalogs, guides and haptics for MSFS 2020, on Linux.
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <ctime>
#include <filesystem>
#include <malloc.h>
#include <poll.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <fstream>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

#include <GLFW/glfw3.h>
#ifdef LR_HAVE_WAYLAND
#define GLFW_EXPOSE_NATIVE_WAYLAND
#include <GLFW/glfw3native.h>
#include <wayland-client.h>
#endif
#include <nlohmann/json.hpp>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include "app/Catalog.hpp"
#include "app/Engine.hpp"
#include "app/Paths.hpp"
#include "app/Profile.hpp"
#include "app/Script.hpp"
#include "desktop/DesktopService.hpp"
#include "desktop/SingleInstance.hpp"
#include "desktop/Tray.hpp"
#include "fcu/FcuMapping.hpp"
#include "fcu/FcuProtocol.hpp"
#include "haptics/Haptics.hpp"
#include "haptics/WinwingHid.hpp"
#include "input/Evdev.hpp"
#include "plugin/PluginManager.hpp"
#include "sim/SimBridge.hpp"
#include "util/AtomicFile.hpp"
#include "util/Isolated.hpp"
#include "ui/AppIcon.hpp"
#include "ui/Theme.hpp"
#include "ui/Ui.hpp"
#ifdef COMPANION_UI_LINT
#include "ui/UiLint.hpp"
#endif
#include "util/Log.hpp"

namespace {

// A whole number in [lo, hi] and nothing else (atoi took "abc" for 0 and a port of 70000 wrapped around to 4464).
bool parseNumber(const char* text, long lo, long hi, int base, long& out) {
    char* end = nullptr;
    errno = 0;
    const long v = std::strtol(text, &end, base);
    if (end == text || *end != '\0' || errno != 0 || v < lo || v > hi) return false;
    out = v;
    return true;
}

volatile std::sig_atomic_t g_signalled = 0;
double g_lastActivity = 0;  // GLFW time of the last input event on the window (main thread only)
// The fastest connected screen's refresh rate: input never draws faster (main thread only; read again when a screen comes or goes).
int g_screenHz = 0;
#ifdef LR_HAVE_WAYLAND
// Wayland: the compositor says when the screen the window is on is ready for the next frame (wl_surface.frame), at that screen's own
// rate, and says nothing while the window is hidden. Asked for before each swap; input draws when it comes (main thread only).
wl_callback* g_frameCb = nullptr;
bool g_frameReady = true;
void onFrameDone(void*, wl_callback* cb, uint32_t) {
    if (cb == g_frameCb) g_frameCb = nullptr;
    wl_callback_destroy(cb);
    g_frameReady = true;
}
const wl_callback_listener kFrameListener = {onFrameDone};
void askForFrame(GLFWwindow* window) {
    if (g_frameCb) return;  // one asked for already
    wl_surface* surface = glfwGetWaylandWindow(window);
    if (!surface) return;
    g_frameCb = wl_surface_frame(surface);
    if (!g_frameCb) return;
    g_frameReady = false;
    wl_callback_add_listener(g_frameCb, &kFrameListener, nullptr);
}
void forgetFrame() {  // the window is going away
    if (g_frameCb) wl_callback_destroy(g_frameCb);
    g_frameCb = nullptr;
    g_frameReady = true;
}
#endif
int fastestScreenHz() {
    int count = 0, best = 0;
    GLFWmonitor** monitors = glfwGetMonitors(&count);
    for (int i = 0; i < count; ++i)
        if (const GLFWvidmode* mode = glfwGetVideoMode(monitors[i])) best = std::max(best, mode->refreshRate);
    return best > 0 ? std::clamp(best, 30, 360) : 60;
}
// what woke the window loop, per kind of event; written to the session log every 10 s (cursor, button, scroll, key, char, focus, enter)
unsigned g_eventCount[7] = {};
void noteActivity(int kind) {
    g_lastActivity = glfwGetTime();
    ++g_eventCount[kind];
}
void onSignal(int) { g_signalled = 1; }
volatile std::sig_atomic_t g_reloadPlugins = 0;
void onReloadSignal(int) { g_reloadPlugins = 1; }  // SIGUSR1: load the plugins again

void usage() {
    std::puts(
        "msfs-linux-companion [options]\n"
        "  --wayland | --x11      force the GLFW platform (default: Wayland if available, else X11)\n"
        "  --headless             no window; run the active profile until SIGINT\n"
        "  --tray                 start in the system tray, without the window\n"
        "  --host HOST            SimConnect host (default from config, 127.0.0.1)\n"
        "  --port PORT            SimConnect TCP port (default from config; 0 = auto-detect)\n"
        "  --profile NAME         activate this profile for the session\n"
        "  --config FILE          config file (default $XDG_CONFIG_HOME/msfs-linux-companion/config.json)\n"
        "  --catalog FILE         extra action catalog JSON (all data/*_catalog.json are loaded automatically)\n"
        "  --tab NAME             start on a tab: Bindings, Devices, Guides, Catalog, Cockpit, Vibration, Lights, EFIS (MCDU, FCU), Log, Settings, or a plugin's tab\n"
        "  --edit-binding N       open the editor on binding N (from 0) of the active profile\n"
        "  --plugin PATH          load this plugin too (a .so, a plugin folder, or a folder of plugins); see docs/PLUGINS.md\n"
        "  --no-plugins           do not load the plugins of the user's and the installed plugin folders\n"
        "  --reload-plugins       tell the running copy to load its plugins again (after rebuilding one), then exit\n"
        "  --quiet                do not echo the log to stderr\n"
        "  --probe-winwing        list Winwing HID devices and the controllers behind them, then exit\n"
        "  --motor-sweep [DEV]    buzz every SET_LEDX index (0..31) on each controller (or only device byte DEV, e.g. 0x04)\n"
        "                         for 0.4 s each, printing which one is being driven; tell the tool which step you felt.\n"
        "                         Lights are driven too (volatile): replug the device afterwards to restore its light profile\n"

        "  --dump-winwing-config  read-only dump of every controller's flash config words to stdout (baseline for diffs)\n"
        "  --fire KIND:NAME[=V]   connect, fire one action and exit. KIND: sim_event, h_event, lvar_set, lvar_toggle, calc_code\n"
        "                         e.g. --fire lvar_toggle:A32NX_OVHD_APU_MASTER_SW_PB_IS_ON   --fire sim_event:A32NX.FCU_AP_1_PUSH\n"
        "  --read NAME            connect, print the value of L:NAME (needs MobiFlight) and exit\n"
        "  --read-input NAME      connect, print the value of the cockpit input event B:NAME of the loaded aircraft and exit\n"
        "  --list-controls        connect, print the aircraft the sim reports and its cockpit input events and L: variables, then exit\n"
        "  --input-params NAME    connect, print how the sim describes the parameters of the cockpit input event B:NAME and exit\n"
        "  --script FILE          connect, run a check script (set a control, read the simulator's own state, compare) and exit; see src/app/Script.hpp\n"
        "  --dump-controls FILE   like --list-controls, but also reads every input event's current value and writes everything to FILE (JSON)\n"

        "  --version, --help");
}

void glfwErrorCallback(int code, const char* desc) { LOG_ERROR("GLFW error %d: %s", code, desc); }
}  // namespace

// The main window as the user left it: maximized or not, and its normal size (kept apart from config.json, which holds the user's settings).
struct WindowState {
    int width = 1280, height = 800;
    bool maximized = false;
    std::string settingsPage;  // the page Settings was last on
};

static WindowState loadWindowState(const std::string& path) {
    WindowState w;
    std::ifstream in(path);
    if (!in) return w;
    try {
        const auto j = nlohmann::json::parse(in);
        w.width = std::clamp(j.value("width", w.width), 400, 16384);
        w.height = std::clamp(j.value("height", w.height), 300, 16384);
        w.maximized = j.value("maximized", false);
        w.settingsPage = j.value("settings_page", std::string());
    } catch (const std::exception& e) {
        LOG_WARN("window.json not read (%s): default window", e.what());
    }
    return w;
}

static void saveWindowState(const std::string& path, const WindowState& w) {
    std::string err;
    const nlohmann::json j{{"width", w.width}, {"height", w.height}, {"maximized", w.maximized}, {"settings_page", w.settingsPage}};
    if (!lr::writeFileAtomically(path, j.dump(1) + "\n", err)) LOG_WARN("window.json not saved: %s", err.c_str());
}

int main(int argc, char** argv) {
    using namespace lr;
    int platform = 0;
    bool headless = false;
    bool startInTray = false;
    bool probeWinwing = false;
    bool motorSweep = false;
    bool dumpConfig = false;
    std::vector<std::string> fireSpecs, readNames, readInputs;
    bool listControls = false;
    std::string dumpControlsPath, scriptPath;
    int editBinding = -1;
    std::vector<std::string> paramNames;
    int sweepDevice = -1;
    std::string hostOverride, profileOverride, configPath, catalogPath, startTab;
    std::vector<std::string> pluginPaths;
    bool noPlugins = false, reloadPlugins = false;
    int portOverride = 0;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&](std::string& out) { if (i + 1 < argc) out = argv[++i]; else { usage(); std::exit(2); } };
        if (a == "--wayland") platform = GLFW_PLATFORM_WAYLAND;
        else if (a == "--x11") platform = GLFW_PLATFORM_X11;
        else if (a == "--headless") headless = true;
        else if (a == "--tray") startInTray = true;
        else if (a == "--probe-winwing") probeWinwing = true;
        else if (a == "--dump-winwing-config") dumpConfig = true;
        else if (a == "--fire") { std::string v; next(v); fireSpecs.push_back(v); }
        else if (a == "--read") { std::string v; next(v); readNames.push_back(v); }
        else if (a == "--read-input") { std::string v; next(v); readInputs.push_back(v); }
        else if (a == "--list-controls") listControls = true;
        else if (a == "--script") next(scriptPath);
        else if (a == "--input-params") { std::string v; next(v); paramNames.push_back(v); }
        else if (a == "--dump-controls") { next(dumpControlsPath); listControls = true; }
        else if (a == "--motor-sweep") {
            motorSweep = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                long dev;
                if (!parseNumber(argv[i + 1], 0, 255, 0, dev)) { std::fprintf(stderr, "--motor-sweep: the device byte must be a number from 0 to 255 (0x04 and 4 are both fine), not \"%s\"\n", argv[i + 1]); return 2; }
                sweepDevice = static_cast<int>(dev);
                ++i;
            }
        }
        else if (a == "--host") next(hostOverride);
        else if (a == "--port") {
            std::string p;
            next(p);
            long port;
            if (!parseNumber(p.c_str(), 1, 65535, 10, port)) { std::fprintf(stderr, "--port: expected a number from 1 to 65535, not \"%s\"\n", p.c_str()); return 2; }
            portOverride = static_cast<int>(port);
        }
        else if (a == "--profile") next(profileOverride);
        else if (a == "--config") next(configPath);
        else if (a == "--catalog") next(catalogPath);
        else if (a == "--tab") next(startTab);
        else if (a == "--edit-binding") {
            std::string v;
            next(v);
            long n = 0;
            if (!parseNumber(v.c_str(), 0, 100000, 10, n)) { std::fprintf(stderr, "--edit-binding: expected a binding number, not \"%s\"\n", v.c_str()); return 2; }
            editBinding = static_cast<int>(n);
        }
        else if (a == "--plugin") { std::string v; next(v); pluginPaths.push_back(v); }
        else if (a == "--no-plugins") noPlugins = true;
        else if (a == "--reload-plugins") reloadPlugins = true;
        else if (a == "--quiet" || a == "-q") Log::instance().echoToStderr = false;
        else if (a == "--version") {
            std::printf("msfs-linux-companion %s\nLicense GPL-3.0-only: free software, no warranty. Source: https://github.com/Kyr4l/msfs-linux-companion\n", COMPANION_VERSION);
            return 0;
        }
        else if (a == "--help" || a == "-h") { usage(); return 0; }
        else { std::fprintf(stderr, "unknown option %s\n", a.c_str()); usage(); return 2; }
    }
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    std::signal(SIGUSR1, onReloadSignal);
    mallopt(M_ARENA_MAX, 2);  // the program runs for days: its threads share their memory pools instead of keeping one each

    // One copy with a window or a tray icon per user: a second one would send every joystick movement to the desktop twice.
    const bool oneShot = dumpConfig || motorSweep || probeWinwing || !fireSpecs.empty() || !readNames.empty() || !readInputs.empty() || listControls ||
                         !paramNames.empty() || !scriptPath.empty();
    if (reloadPlugins) {
        const bool told = desktop::SingleInstance::tell("reload");
        std::puts(told ? "The running copy reloads its plugins (see its log)" : "msfs-linux-companion is not running");
        return told ? 0 : 1;
    }
    desktop::SingleInstance instance;
    if (!oneShot && !headless && (!isolatedRun() || std::getenv("MSFS_LINUX_COMPANION_TEST_TRAY")) && !instance.acquire()) {
        std::puts("msfs-linux-companion is already running: its window was asked to open");
        return 0;
    }
    Log::instance().openFile(app::newSessionLogPath());  // flushed line by line; see docs/TROUBLESHOOTING.md, "When the sim crashes"

    if (dumpConfig) {
        Log::instance().echoToStderr = false;
        haptics::WinwingHidManager ww;
        ww.rescan();
        for (const auto& d : ww.devices()) {
            std::printf("# %s pid %04x %s\n", d.name.c_str(), d.pid, d.path.c_str());
            for (const auto& l : ww.dumpConfig(d.key)) std::printf("%s\n", l.c_str());
        }
        return 0;
    }

    if (motorSweep) {
        Log::instance().echoToStderr = false;
        haptics::WinwingHidManager ww;
        ww.rescan();
        const auto devs = ww.devices();
        if (devs.empty()) { std::printf("no Winwing HID device found\n"); return 1; }
        std::printf("Motor sweep: each step drives one SET_LEDX index at value 150 for 0.4 s. Keep a hand on the grips.\n"
                    "Note: LED indices are driven too. That state is volatile; replug the device afterwards to restore its lights.\n");
        for (const auto& d : devs) {
            if (!d.open) { std::printf("%s: not open (%s)\n", d.name.c_str(), d.error.c_str()); continue; }
            for (const auto& c : d.controllers) {
                if (sweepDevice >= 0 && c.device != sweepDevice) continue;
                std::printf("\n== %s  controller device 0x%02x family 0x%02x \"%s\"\n", d.name.c_str(), c.device, c.family, c.name.c_str());
                for (int idx = 0; idx < 32; ++idx) {
                    std::printf("   index %2d (0x%02x) ... ", idx, idx);
                    std::fflush(stdout);
                    ww.setLevel(d.key, c.device, c.family, idx, 150);
                    std::this_thread::sleep_for(std::chrono::milliseconds(400));
                    ww.setLevel(d.key, c.device, c.family, idx, 0);
                    std::printf("done\n");
                    std::this_thread::sleep_for(std::chrono::milliseconds(700));
                    if (g_signalled) return 0;
                }
            }
        }
        std::printf("\nSweep finished. Report the controller/index that vibrated (and any LED that changed).\n");
        return 0;
    }

    if (probeWinwing) {
        haptics::WinwingHidManager ww;
        ww.rescan();
        const auto devs = ww.devices();
        if (devs.empty()) std::printf("no Winwing HID device found\n");
        for (const auto& d : devs) {
            std::printf("%s  pid %04x  %s  %s\n", d.name.c_str(), d.pid, d.path.c_str(), d.open ? "open" : ("not open: " + d.error).c_str());
            if (!d.open) continue;
            for (const auto& c : d.controllers)
                std::printf("  controller device 0x%02x family 0x%02x type 0x%x  \"%s\"\n", c.device, c.family, c.typeId, c.name.c_str());
            if (d.identity.known())
                std::printf("  motors: family 0x%02x  left device 0x%02x index %d  right device 0x%02x index %d  (%s)\n", d.identity.family,
                            d.identity.left.device, d.identity.left.index, d.identity.right.device, d.identity.right.index,
                            d.identityIsDefault ? "built-in default / auto" : "from config");
            else
                std::printf("  motors: address unknown\n");
        }
        return 0;
    }

    sim::SimBridge bridge;
    app::Engine engine(bridge);
    input::InputManager input;
    haptics::WinwingHidManager winwing;
    haptics::HapticsEngine hapticsEngine(bridge, winwing);
    desktop::DesktopService desktopService(bridge, engine, winwing);
    app::AppContext ctx(bridge, engine, input, hapticsEngine, winwing);
    // A one-shot run (--read, --fire ...) beside the user's own copy leaves the lights alone: its dynamic lights would take the
    // devices' light mode over and give them their stored colours back when it exits, under the running copy's feet.
    if (oneShot) ctx.lights.reset();
    ctx.desktop = &desktopService;
    plugin::PluginManager plugins;
    ctx.plugins = &plugins;
    // Whichever way main() ends from here on: the threads that call into the plugins stop first, then the plugins' shutdown hooks run.
    struct PluginShutdown {
        input::InputManager& input;
        desktop::DesktopService& desktopService;
        haptics::HapticsEngine& haptics;
        plugin::PluginManager& plugins;
        ~PluginShutdown() {
            input.stop();
            desktopService.stop();  // lets go of every key and removes the virtual devices
            haptics.stop();
            plugins.shutdown();
        }
    } pluginShutdown{input, desktopService, hapticsEngine, plugins};
    ctx.configPath = configPath.empty() ? app::configFile() : configPath;
    ctx.startTab = startTab;
    ctx.startEditBinding = editBinding;

    {
        std::string err;
        if (!app::loadSettings(ctx.configPath, ctx.settings, err)) {
            LOG_INFO("No config loaded (%s); starting with defaults", err.c_str());
            // A file that is there but cannot be read (a typo after editing it by hand) would be overwritten by the defaults at the
            // first save: keep it aside, so the bindings in it can be recovered.
            std::error_code ec;
            bool leaveFileAlone = false;  // an unreadable file that was kept aside is not written over until the user changes something
            if (std::filesystem::exists(ctx.configPath, ec)) {
                const std::string kept = ctx.configPath + ".unreadable-" + std::to_string(std::time(nullptr));
                std::filesystem::copy_file(ctx.configPath, kept, ec);
                if (ec) LOG_WARN("The config could not be read and a copy of it could not be kept (%s): it will be overwritten", ec.message().c_str());
                else {
                    LOG_WARN("The config could not be read (%s): kept a copy as %s, starting with defaults", err.c_str(), kept.c_str());
                    leaveFileAlone = true;
                }
            }
            ctx.settings = app::Settings{};
            { app::Profile first; first.name = "A32NX"; first.aircraft = "A32NX"; ctx.settings.profiles.push_back(first); }
            ctx.settings.activeProfile = "A32NX";
            ctx.dirty = !leaveFileAlone;
        }
        ctx.settings.ensureActive();
        if (!hostOverride.empty()) ctx.settings.host = hostOverride;
        if (portOverride > 0) ctx.settings.port = portOverride;
        if (!profileOverride.empty()) {
            bool found = false;
            for (const auto& p : ctx.settings.profiles) found |= p.name == profileOverride;
            if (found) ctx.settings.activeProfile = profileOverride;
            else LOG_WARN("Profile \"%s\" not found in config", profileOverride.c_str());
        }
        LOG_INFO("Config: %s (profile \"%s\", %zu bindings)", ctx.configPath.c_str(), ctx.settings.activeProfile.c_str(), ctx.settings.ensureActive().bindings.size());
    }
    // before the data files are read (a plugin may bring aircraft) and before the threads start (a plugin may add vibration rules)
    plugins.load(ctx, pluginPaths, !noPlugins && !isolatedRun());  // a test run only loads the plugins it names
    app::setPluginDataDirs(plugins.dataDirs());
    // The plugins in use, for Game API programs with the "status" scope: after the first load and after each reload
    auto publishPlugins = [&plugins, &desktopService] {
        std::vector<api::PluginInfo> list;
        for (const plugin::PluginRecord& r : plugins.plugins())
            if (r.state == plugin::PluginState::Loaded) list.push_back({r.id, r.name, r.version});
        desktopService.api().setPlugins(std::move(list));
    };
    publishPlugins();
    engine.setPluginRunner([&plugins](const std::string& name, double value, const std::string& origin) { return plugins.runCommand(name, value, origin); });
    {
        std::vector<std::string> paths = app::listDataFiles("_catalog.json");
        if (!catalogPath.empty()) paths.push_back(catalogPath);  // --catalog adds (or replaces, same aircraft) one more
        for (const auto& path : paths) {
            app::Catalog cat;
            std::string err;
            if (!cat.load(path, err)) { LOG_WARN("Catalog %s not loaded: %s", path.c_str(), err.c_str()); continue; }
            LOG_INFO("Catalog %s: %zu entries from %s", cat.aircraft.c_str(), cat.entries.size(), path.c_str());
            ctx.catalogs.addShipped(std::move(cat));
        }
        // the shipped guides first: loading the live caches labels each cached aircraft and makes a guide from the sim's checklist
        // only for an aircraft that has none (the CJ4 and the Vision Jet got a second, automatic guide that hid the hand-made one)
        for (const auto& path : app::listDataFiles("_guide.json")) {
            app::Guide g;
            std::string err;
            if (!g.load(path, err)) { LOG_WARN("Guide %s not loaded: %s", path.c_str(), err.c_str()); continue; }
            LOG_INFO("Guide %s: %zu topics from %s", g.aircraft.c_str(), g.topics.size(), path.c_str());
            ctx.guides.push_back(std::move(g));
        }
        {   // lever recipes: the shipped ones, then the user's own (saved next to the config)
            const std::string mine = ctx.userLeverRecipesPath();
            for (const auto& path : app::listDataFiles("levers.json")) {
                if (std::filesystem::path(path).filename() == "my_levers.json") continue;
                std::string err;
                if (!app::loadLeverRecipes(path, false, ctx.leverRecipes, err)) LOG_WARN("Lever recipes %s not loaded: %s", path.c_str(), err.c_str());
            }
            std::error_code ec;
            if (std::filesystem::exists(mine, ec)) {
                std::string err;
                if (!app::loadLeverRecipes(mine, true, ctx.leverRecipes, err)) LOG_WARN("Your lever recipes %s not loaded: %s", mine.c_str(), err.c_str());
            }
            LOG_INFO("Lever recipes: %zu", ctx.leverRecipes.size());
        }
        ctx.catalogs.refreshStandard();
        ctx.loadLiveCaches();
        // a profile saved with another spelling of its aircraft ("asobo_cj4" for "Asobo_CJ4") would never match the loaded one
        if (const int n = app::canonicalizeProfileAircraft(ctx.settings, ctx.catalogs)) {
            LOG_INFO("%d profile(s) had their aircraft rewritten to the spelling of its catalog", n);
            ctx.markDirty();
        }
        for (const auto& path : app::listDataFiles("_keypads.json")) {
            std::string err;
            if (!ctx.keypads.load(path, err)) LOG_WARN("Keypads %s not loaded: %s", path.c_str(), err.c_str());
            else LOG_INFO("Keypads: %zu in total after %s", ctx.keypads.pads.size(), path.c_str());
        }
        if (ctx.catalogs.empty()) LOG_WARN("No action catalog found (expected data/*_catalog.json)");
    }

    ctx.warnAxisRanges();
    bridge.setEndpoint(ctx.settings.host, static_cast<uint16_t>(ctx.settings.port));
    bridge.setAutoConnect(ctx.settings.autoConnect);
    bridge.start();
    ctx.pushProfileToEngine();
    hapticsEngine.setConfig(ctx.settings.haptics);  // Winwing discovery runs on the haptics thread
    hapticsEngine.start();
    engine.setProbes([&input](const std::string& dev, int code) { return input.buttonDown(dev, code); },
                     [&input](const std::string& dev, int code) { return input.axisValue(dev, code); });
    desktopService.setAxisProbe([&input](const std::string& dev, int code) { return input.axisValue(dev, code); });
    {   // the FCU's buttons are inputs of their own device: the profile's bindings and Detect see them like a joystick's
        std::vector<std::string> names;
        for (int i = 0; i < fcu::kButtonCount; ++i) names.emplace_back(fcu::buttonLabel(static_cast<fcu::Button>(i)));
        input.setVirtualDevice(fcu::kInputDevice, std::move(names));
        desktopService.setFcuInput([&input](fcu::Button b, bool pressed) {
            input::InputEvent ev;
            ev.id = {fcu::kInputDevice, input::InputKind::Button, static_cast<int>(b), 0};
            ev.pressed = pressed;
            ev.time = std::chrono::steady_clock::now();
            input.inject(ev);
        });
    }
    {
        std::vector<std::pair<std::string, std::string>> prefixes;
        for (const auto& pad : ctx.keypads.pads)
            if (!pad.hEventPrefix.empty()) prefixes.emplace_back(pad.aircraft, pad.hEventPrefix);
        desktopService.setKeypads(std::move(prefixes));
    }
    desktopService.configure(ctx.settings.desktop, ctx.settings.mcdu, ctx.settings.fcu, ctx.settings.x52);
    desktopService.configureApi(ctx.settings.api);
    {   // the Discord status: one photo per aircraft type (data/discord_photos.json; the user's copy wins)
        const auto files = app::listDataFiles("discord_photos.json");
        std::vector<desktop::discord::Photo> photos;
        std::string err;
        if (!files.empty() && !desktop::discord::loadPhotos(files.front(), photos, err)) LOG_WARN("Discord photos not loaded: %s", err.c_str());
        desktopService.discord().setPhotos(std::move(photos));
        desktopService.configureDiscord(ctx.settings.discord);
    }
    input.setDeviceCallback([&engine](const std::string& key, bool connected) { engine.deviceChanged(key, connected); });
    input.start([&engine, &plugins, &desktopService](const input::InputEvent& ev) { plugins.onInput(ev); engine.onInput(ev); desktopService.onInput(ev); },
                [&engine, &desktopService] {
                    const int a = engine.tick(), b = desktopService.tick();
                    return a < 0 ? b : b < 0 ? a : std::min(a, b);
                });
    plugins.start();

    if (!fireSpecs.empty() || !readNames.empty() || !readInputs.empty() || listControls || !paramNames.empty() || !scriptPath.empty()) {
        // One-shot scripting mode: wait for the sim (and the MobiFlight module when needed), act, exit.
        std::vector<std::string> watch;
        for (const auto& r : readNames) watch.push_back(r);
        bridge.watchLVars(watch);
        bool needModule = !readNames.empty();
        bool needInputEvents = !readInputs.empty() || listControls || !paramNames.empty();
        if (!scriptPath.empty()) {
            const app::ScriptNeeds sn = app::scanScript(scriptPath);
            if (!sn.ok) { std::fprintf(stderr, "script: %s\n", sn.error.c_str()); return 2; }
            needInputEvents = true;
            needModule = needModule || sn.calculatorCode;
        }
        bridge.setInitialScanDelayMs(400);  // one-shot mode: a flight that is already loaded has its cockpit registered
        bridge.watchInputEvents(readInputs);
        std::vector<app::Action> actions;
        for (const auto& spec : fireSpecs) {
            app::Action act;
            size_t colon = spec.find(':');
            std::string kind = colon == std::string::npos ? "sim_event" : spec.substr(0, colon);
            std::string rest = colon == std::string::npos ? spec : spec.substr(colon + 1);
            if (!app::actionKindFromName(kind, act.kind)) { std::fprintf(stderr, "unknown action kind %s\n", kind.c_str()); return 2; }
            size_t eq = rest.rfind('=');
            if (eq != std::string::npos && act.kind != app::ActionKind::CalcCode) { act.name = rest.substr(0, eq); act.value = std::atof(rest.c_str() + eq + 1); }
            else act.name = rest;
            needModule |= app::actionNeedsMobiFlight(act.kind);
            needInputEvents |= act.kind == app::ActionKind::InputEvent || act.kind == app::ActionKind::InputEventToggle;
            actions.push_back(act);
        }
        int exitCode = 0;
        const auto startedAt = std::chrono::steady_clock::now();
        const auto deadline = startedAt + std::chrono::seconds(listControls ? 45 : 25);
        for (;;) {
            auto st = bridge.status();
            const auto snapNow = bridge.liveStatus();
            // --list-controls reports whatever there is once the sim has had ~30 s; actions need the event list
            const bool eventsReady = !needInputEvents || snapNow.inputEventsDone ||
                                     (listControls && !snapNow.aircraftId.empty() && std::chrono::steady_clock::now() - startedAt > std::chrono::seconds(30));
            if (st.state == sim::ConnState::Connected && eventsReady && (!needModule || st.mobiflight == sim::ModuleState::Detected)) break;
            if (std::chrono::steady_clock::now() > deadline || g_signalled) { std::fprintf(stderr, "simulator%s not available\n", needModule ? " / MobiFlight module" : ""); return 1; }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        if (!scriptPath.empty()) {
            const int failed = app::runScript(bridge, scriptPath);
            input.stop();
            hapticsEngine.stop();
            plugins.shutdown();
            bridge.stop();
            return failed == 0 ? 0 : 1;
        }
        if (!paramNames.empty()) {
            bridge.requestInputParams(paramNames);
            for (int i = 0; i < 40; ++i) {
                bool all = true;
                for (const auto& n : paramNames) all &= bridge.inputParams(n).has_value();
                if (all) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            for (const auto& n : paramNames) {
                auto t = bridge.inputParams(n);
                std::printf("B:%s params: %s\n", n.c_str(), t ? ("\"" + *t + "\"").c_str() : "(no answer)");
            }
        }
        if (!dumpControlsPath.empty()) {
            // read every event's current value (batched polling), then write one JSON document
            const sim::LiveSnapshot first = bridge.liveSnapshot();
            std::vector<std::string> names;
            for (const auto& e : first.inputEvents) if (!e.isString) names.push_back(e.name);
            bridge.watchInputEvents(names);
            for (int i = 0; i < 300; ++i) {  // up to 30 s
                size_t have = 0;
                for (const auto& n : names) have += bridge.inputEventValue(n).has_value();
                if (have >= names.size()) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            bridge.requestInputParams(names);
            for (int i = 0; i < 100; ++i) {  // up to 10 s for the parameter descriptions
                size_t have = 0;
                for (const auto& n : names) have += bridge.inputParams(n).has_value();
                if (have >= names.size()) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            for (int i = 0; i < 80 && !bridge.liveStatus().lvarsDone; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
            const sim::LiveSnapshot snap = bridge.liveSnapshot();
            nlohmann::json doc;
            doc["aircraft"] = snap.aircraftId;
            doc["label"] = snap.aircraftLabel;
            doc["sim"] = bridge.status().simVersion;
            doc["tool_version"] = COMPANION_VERSION;
            doc["input_events"] = nlohmann::json::array();
            for (const auto& e : snap.inputEvents) {
                nlohmann::json j{{"name", e.name}, {"text", e.isString}};
                if (auto v = bridge.inputEventValue(e.name)) j["value"] = *v;
                if (auto t = bridge.inputParams(e.name)) j["params"] = *t;
                doc["input_events"].push_back(j);
            }
            doc["lvars"] = snap.lvars;
            doc["lvars_listed"] = snap.lvarsDone;
            std::ofstream out(dumpControlsPath);
            out << doc.dump(1) << "\n";
            out.flush();
            if (!out) {
                std::fprintf(stderr, "cannot write %s\n", dumpControlsPath.c_str());
                exitCode = 1;
            } else {
                std::printf("wrote %zu input events (%zu with a value) and %zu L: variables of %s to %s\n", snap.inputEvents.size(),
                            static_cast<size_t>(std::count_if(doc["input_events"].begin(), doc["input_events"].end(), [](const nlohmann::json& j) { return j.contains("value"); })),
                            snap.lvars.size(), snap.aircraftId.c_str(), dumpControlsPath.c_str());
            }
        } else if (listControls) {
            // L: variables come from the MobiFlight module; give it a few seconds, the list is optional
            for (int i = 0; i < 80 && !bridge.liveStatus().lvarsDone; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
            const sim::LiveSnapshot snap = bridge.liveSnapshot();
            std::printf("aircraft: %s (%s)\n", snap.aircraftId.empty() ? "unknown" : snap.aircraftId.c_str(), snap.aircraftLabel.c_str());
            std::printf("cockpit input events (B:): %zu\n", snap.inputEvents.size());
            for (const auto& e : snap.inputEvents) std::printf("  B:%s%s\n", e.name.c_str(), e.isString ? "  (text)" : "");
            if (snap.lvarsDone) {
                std::printf("L: variables: %zu\n", snap.lvars.size());
                for (const auto& n : snap.lvars) std::printf("  L:%s\n", n.c_str());
            } else {
                std::printf("L: variables: not available (MobiFlight module not detected)\n");
            }
        }
        if (!actions.empty()) {
            engine.fire(actions, "cli");
            std::this_thread::sleep_for(std::chrono::milliseconds(900));
        }
        if (!readInputs.empty()) {
            for (int i = 0; i < 40; ++i) {
                bool all = true;
                for (const auto& r : readInputs) all &= bridge.inputEventValue(r).has_value();
                if (all) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            for (const auto& r : readInputs) {
                auto v = bridge.inputEventValue(r);
                if (v) std::printf("B:%s = %g\n", r.c_str(), *v);
                else std::printf("B:%s = (no value received: unknown event for this aircraft?)\n", r.c_str());
            }
        }
        if (!readNames.empty()) {
            // give the module a moment to register and publish the values
            for (int i = 0; i < 40; ++i) {
                bool all = true;
                for (const auto& r : readNames) all &= bridge.lvarValue(r).has_value();
                if (all) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            for (const auto& r : readNames) {
                auto v = bridge.lvarValue(r);
                if (v) std::printf("L:%s = %g\n", r.c_str(), *v);
                else std::printf("L:%s = (no value received)\n", r.c_str());
            }
        }
        input.stop();
        hapticsEngine.stop();
        plugins.shutdown();
        bridge.stop();
        return exitCode;
    }

    // What runs in every mode (window, tray, headless): the panels (MCDU, FCU, X52) and what they change in the settings.
    // All of it returns at once when nothing is due.
    auto backgroundTick = [&] {
        ctx.adoptRenamedDevices();  // before the desktop service and the engine act on a button of a renamed device
        desktopService.poll();
        if (desktopService.mcdu().applyRuntimePrefs(ctx.settings.mcdu)) ctx.dirty = true;
        if (desktopService.x52().applyRuntimePrefs(ctx.settings.x52)) ctx.dirty = true;
        if (desktopService.api().takeConfig(ctx.settings.api)) ctx.save();  // a program was paired: its token must not be lost
        // The last line of defence for a program that runs all the time: leaking memory ends it, it never takes the machine down.
        static auto nextCheck = std::chrono::steady_clock::now();
        if (std::chrono::steady_clock::now() >= nextCheck) {
            nextCheck = std::chrono::steady_clock::now() + std::chrono::seconds(30);
            long pages = 0, resident = 0;
            if (FILE* f = std::fopen("/proc/self/statm", "r")) {
                if (std::fscanf(f, "%ld %ld", &pages, &resident) != 2) resident = 0;
                std::fclose(f);
            }
            constexpr long long kMaxResidentBytes = 3LL << 30;
            if (resident * sysconf(_SC_PAGESIZE) > kMaxResidentBytes) {
                LOG_ERROR("Using %ld MB of memory: quitting to protect the system", resident * sysconf(_SC_PAGESIZE) / (1024 * 1024));
                ctx.quitRequested = true;
            }
        }
    };

    if (headless) {
        LOG_INFO("Headless mode: press Ctrl+C to quit");
        while (!g_signalled && !ctx.quitRequested) {
            backgroundTick();
            if (ctx.dirty) ctx.save();
            ctx.autoSwitchProfile();
            if (g_reloadPlugins) {  // SIGUSR1, as with the window
                g_reloadPlugins = 0;
                plugins.requestReload();
            }
            if (plugins.takeReloadRequest()) {
                plugins.reload();
                app::setPluginDataDirs(plugins.dataDirs());
                publishPlugins();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
    } else {
        bool wantWindow = false;
        desktop::Tray tray;
        {
            const char* flatpak = std::getenv("FLATPAK_ID");
            desktop::Tray::Callbacks callbacks;
            callbacks.open = [&wantWindow] { wantWindow = true; };
            callbacks.quit = [&ctx] { ctx.quitRequested = true; };
            callbacks.hotas = [&ctx](int choice) { ctx.setHotas(static_cast<app::AppContext::Hotas>(std::clamp(choice, 0, 3))); };
            callbacks.gamepadProfile = [&ctx](const std::string& name) { ctx.useGamepadProfile(name); };
            tray.start(std::move(callbacks), flatpak && *flatpak ? flatpak : "msfs-linux-companion");
        }
        // What runs with or without the window. All of it returns at once when nothing is due.
        auto serviceTick = [&] {
            backgroundTick();
            {
                desktop::Tray::HotasState hs;
                hs.simRunning = ctx.simRunning();
                hs.choice = static_cast<int>(ctx.hotas());
                for (const auto& p : ctx.settings.gamepad.profiles) hs.profiles.push_back(p.name);
                const desktop::GamepadProfile* gp = ctx.settings.gamepad.activeProfile();
                hs.activeProfile = gp ? gp->name : std::string();
                tray.setHotas(hs);
            }
            tray.setIcon(ctx.settings.trayIcon);
            tray.process();
            const desktop::SingleInstance::Requests asked = instance.take();
            if (asked.show) wantWindow = true;
            if (asked.reloadPlugins || g_reloadPlugins) plugins.requestReload();
            g_reloadPlugins = 0;
            if (plugins.takeReloadRequest()) {  // here, between two frames: no plugin code is running on this thread
                plugins.reload();
                app::setPluginDataDirs(plugins.dataDirs());
                publishPlugins();
            }
        };

        enum class WindowExit { Hidden, Quit, Failed };
        auto runWindow = [&]() -> WindowExit {
        glfwSetErrorCallback(glfwErrorCallback);
        if (platform != 0) {
            if (!glfwPlatformSupported(platform)) {
                LOG_ERROR("Requested platform is not supported by this GLFW build");
                return WindowExit::Failed;
            }
            glfwInitHint(GLFW_PLATFORM, platform);
        }
        glfwInitHint(GLFW_WAYLAND_LIBDECOR, GLFW_WAYLAND_PREFER_LIBDECOR);
        if (!glfwInit()) {
            LOG_ERROR("glfwInit failed (no display? use --headless)");
            return WindowExit::Failed;
        }
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
        // under Flatpak the desktop file is named after the Flatpak id: the compositor matches the window to it (icon, name) by the app id
        const char* flatpakId = std::getenv("FLATPAK_ID");
        const std::string appId = flatpakId && *flatpakId ? flatpakId : "msfs-linux-companion";
        glfwWindowHintString(GLFW_WAYLAND_APP_ID, appId.c_str());
        glfwWindowHintString(GLFW_X11_CLASS_NAME, appId.c_str());
        glfwWindowHintString(GLFW_X11_INSTANCE_NAME, appId.c_str());
        // next to the config in use: a run with --config (the tests) keeps its own window state
        const std::string winStatePath = (std::filesystem::path(ctx.configPath).parent_path() / "window.json").string();
        WindowState winState = loadWindowState(winStatePath);
        glfwWindowHint(GLFW_MAXIMIZED, winState.maximized ? GLFW_TRUE : GLFW_FALSE);  // reopens maximized when it was closed maximized
        GLFWwindow* window = glfwCreateWindow(winState.width, winState.height, "MSFS Linux Companion", nullptr, nullptr);
        if (!window) {
            LOG_ERROR("Window creation failed");
            glfwTerminate();
            return WindowExit::Failed;
        }
        glfwSetWindowUserPointer(window, &winState);
        const int plat = glfwGetPlatform();
        if (plat == GLFW_PLATFORM_X11) {
            // Wayland has no per-window icon API (GLFW reports an error); compositors use the .desktop icon via the app id.
            GLFWimage icon{ui::kAppIconSize, ui::kAppIconSize, const_cast<unsigned char*>(ui::kAppIconRgba)};
            glfwSetWindowIcon(window, 1, &icon);
        }
        LOG_INFO("GLFW platform: %s", plat == GLFW_PLATFORM_WAYLAND ? "Wayland" : plat == GLFW_PLATFORM_X11 ? "X11" : "other");
        glfwMakeContextCurrent(window);
        // Wayland: a swap that waits for the screen blocks for as long as the window is hidden (covered, another desktop), and the
        // whole window hangs ("not responding"). The loop below paces the frames itself, so the swap does not wait there.
        glfwSwapInterval(plat == GLFW_PLATFORM_WAYLAND ? 0 : 1);

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
#ifdef COMPANION_UI_LINT
        ui::lintInstall();
#endif
        static std::string iniPath = app::imguiIniFile();
        io.IniFilename = iniPath.c_str();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        float xs = 1.f, ys = 1.f;
        glfwGetWindowContentScale(window, &xs, &ys);
        ui::loadFonts();
        ui::setTheme(ctx.settings.uiTheme.c_str());
        ui::setDensity(ui::densityFromId(ctx.settings.uiDensity.c_str()));
        ui::applyTheme(xs, static_cast<float>(ctx.settings.uiScale));
        // Note when the user does something: only then (and for a second after) is the window redrawn at full rate. These
        // callbacks go in first; the ImGui backend installs its own on top and calls ours.
        glfwSetCursorPosCallback(window, [](GLFWwindow*, double, double) { noteActivity(0); });
        glfwSetMouseButtonCallback(window, [](GLFWwindow*, int, int, int) { noteActivity(1); });
        glfwSetScrollCallback(window, [](GLFWwindow*, double, double) { noteActivity(2); });
        glfwSetKeyCallback(window, [](GLFWwindow*, int, int, int, int) { noteActivity(3); });
        glfwSetCharCallback(window, [](GLFWwindow*, unsigned) { noteActivity(4); });
        glfwSetWindowFocusCallback(window, [](GLFWwindow*, int) { noteActivity(5); });
        // the normal (not maximized) size, remembered for the next start
        glfwSetWindowSizeCallback(window, [](GLFWwindow* w, int width, int height) {
            if (!glfwGetWindowAttrib(w, GLFW_MAXIMIZED) && !glfwGetWindowAttrib(w, GLFW_ICONIFIED) && width > 0 && height > 0) {
                auto* st = static_cast<WindowState*>(glfwGetWindowUserPointer(w));
                if (st) { st->width = width; st->height = height; }
            }
        });
        glfwSetCursorEnterCallback(window, [](GLFWwindow*, int) { noteActivity(6); });
        g_screenHz = fastestScreenHz();
#ifdef LR_HAVE_WAYLAND
        const bool waylandFrames = plat == GLFW_PLATFORM_WAYLAND;
#endif
        glfwSetMonitorCallback([](GLFWmonitor*, int) { g_screenHz = fastestScreenHz(); });
        g_lastActivity = glfwGetTime();
        // The window is the least important thread of this program: input, the bridge and vibration keep their priority, the
        // UI yields to the simulator when the machine is busy.
        setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), 10);
        ImGui_ImplGlfw_InitForOpenGL(window, true);
        ImGui_ImplOpenGL3_Init("#version 330");

        app::Ui ui(ctx);
        ui.setSettingsPage(winState.settingsPage);
        // per window: glfwInit starts its clock at 0 again, so a time kept from the window before (closed to the tray) would make
        // the first wait last as long as that window was open (the window hung, drawing nothing, for half an hour)
        double lastFrameAt = 0;
        double statStart = glfwGetTime();
        unsigned frames = 0;
        float lastDpiScale = xs;  // track DPI scale changes (window moved to a different monitor, display settings changed)
        while (!glfwWindowShouldClose(window) && !g_signalled && !ctx.quitRequested) {
            serviceTick();
            if (wantWindow) {  // started again, or the tray icon was clicked, while the window is open
                wantWindow = false;
                if (plat == GLFW_PLATFORM_X11) glfwFocusWindow(window);
                else glfwRequestWindowAttention(window);
            }
            // Bindings run on their own threads; the window only has to look current. Full rate while focused or while the user
            // interacts (and a second after, for hover and tooltips), the idle rate of Settings otherwise (4 by default), none while minimised.
            {   // a line in the session log every 10 s: how many frames were drawn and what woke the window
                ++frames;
                const double now = glfwGetTime();
                if (now - statStart >= 10.0) {
                    LOG_DEBUG("GUI: %u frames in %.0f s; window events cursor %u, button %u, scroll %u, key %u, char %u, focus %u, enter %u", frames,
                              now - statStart, g_eventCount[0], g_eventCount[1], g_eventCount[2], g_eventCount[3], g_eventCount[4], g_eventCount[5], g_eventCount[6]);
                    statStart = now;
                    frames = 0;
                    for (auto& c : g_eventCount) c = 0;
                }
            }
            const double idleFor = glfwGetTime() - g_lastActivity;
            const bool focused = glfwGetWindowAttrib(window, GLFW_FOCUSED) == GLFW_TRUE;
            const bool lively = focused || idleFor < 1.0 || glfwGetTime() < 4.0;  // focused, recent input, or the first seconds: devices and the sim are being found
            // Frames are paced by the clock. A wait also returns for the compositor's own events (on Wayland, every frame shown),
            // which kept the window drawing at the screen's rate with nothing happening; only input ends the wait early.
            {
                const double idleFrame = 1.0 / std::clamp(ctx.settings.idleFps, 1, 30);
                const double fullFrame = 1.0 / std::min<double>(g_screenHz, 60.0);  // focused: full rate, capped at 60
                const double until = std::min(lastFrameAt + (lively ? fullFrame : idleFrame), glfwGetTime() + idleFrame);  // never longer than a frame
                const double activityBefore = g_lastActivity;
                double end = until;
                for (double t = glfwGetTime(); t < end; t = glfwGetTime()) {
                    glfwWaitEventsTimeout(end - t);
                    if (glfwWindowShouldClose(window)) break;
                    // input draws at once, but not faster than the screen refreshes: a moving mouse sends hundreds of events a second.
                    // Wayland: when the compositor says the window's screen is ready (100 ms at most); elsewhere: the fastest screen's rate.
                    if (g_lastActivity != activityBefore) {
#ifdef LR_HAVE_WAYLAND
                        if (waylandFrames) {
                            if (g_frameReady) break;
                            end = std::min(end, lastFrameAt + 0.1);
                            continue;
                        }
#endif
                        end = std::min(end, lastFrameAt + 1.0 / g_screenHz);
                    }
                }
                lastFrameAt = glfwGetTime();
            }
            if (glfwGetWindowAttrib(window, GLFW_ICONIFIED)) {
                if (ctx.dirty) ctx.save();
                ctx.autoSwitchProfile();  // ui.draw() does it otherwise: a new aircraft still gets its profile while minimised
                glfwWaitEventsTimeout(0.5);
                continue;
            }
            {  // DPI scale may have changed (window moved to a different monitor, display settings changed)
                float cx = 1.f, cy = 1.f;
                glfwGetWindowContentScale(window, &cx, &cy);
                if (std::abs(cx - lastDpiScale) > 0.01f) {
                    lastDpiScale = cx;
                    ui::applyTheme(cx, static_cast<float>(ctx.settings.uiScale));
                }
            }
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();
            ui.draw();
#ifdef COMPANION_UI_LINT
            ui::lintEndFrame();
#endif
            ImGui::Render();
            int w, h;
            glfwGetFramebufferSize(window, &w, &h);
            glViewport(0, 0, w, h);
            const ImVec4 clear = ui::themeBackground();
            glClearColor(clear.x, clear.y, clear.z, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
#ifdef LR_HAVE_WAYLAND
            if (waylandFrames) askForFrame(window);  // before the swap: the callback belongs to the frame it commits
#endif
            glfwSwapBuffers(window);
        }
        winState.maximized = glfwGetWindowAttrib(window, GLFW_MAXIMIZED) == GLFW_TRUE;
        winState.settingsPage = ui.settingsPage();
        saveWindowState(winStatePath, winState);
        ui.closing();
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
#ifdef LR_HAVE_WAYLAND
        forgetFrame();
#endif
        glfwDestroyWindow(window);
        glfwTerminate();
        if (ctx.dirty) ctx.save();
        if (g_signalled || ctx.quitRequested) return WindowExit::Quit;
        return ctx.settings.closeToTray && tray.available() ? WindowExit::Hidden : WindowExit::Quit;
        };

        // In the tray there is no window, no GPU context and no font atlas: all of it is created again when the window is opened.
        bool show = !startInTray;
        bool shownOnce = false;
        for (;;) {
            if (show) {
                const WindowExit exit = runWindow();
                if (exit == WindowExit::Quit) break;
                if (exit == WindowExit::Failed && !shownOnce && !startInTray) return 1;
                shownOnce = shownOnce || exit == WindowExit::Hidden;
                show = false;
                wantWindow = false;
                malloc_trim(0);
            }
            while (!g_signalled && !ctx.quitRequested && !wantWindow) {
                serviceTick();
                if (ctx.dirty) ctx.save();
                ctx.autoSwitchProfile();
                pollfd fds[2];
                nfds_t count = 0;
                if (tray.fd() >= 0) fds[count++] = {tray.fd(), tray.events(), 0};
                if (instance.fd() >= 0) fds[count++] = {instance.fd(), POLLIN, 0};
                const bool connected = bridge.status().state == sim::ConnState::Connected;
                int timeout = connected ? 250 : 1000;
                if (const int t = tray.timeoutMs(); t >= 0) timeout = std::min(timeout, t);
                ::poll(fds, count, timeout);
            }
            if (g_signalled || ctx.quitRequested) break;
            show = true;
        }
    }

    input.stop();
    hapticsEngine.stop();
    plugins.shutdown();
    bridge.stop();
    if (ctx.dirty) ctx.save();
    return 0;
}
