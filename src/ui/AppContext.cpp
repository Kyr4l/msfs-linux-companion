// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "ui/Ui.hpp"
#include "app/AxisTargets.hpp"
#include "ui/UiCommon.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>

#include <linux/input.h>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "app/AutoCatalog.hpp"
#include "app/Paths.hpp"
#include "desktop/DesktopService.hpp"
#include "sim/AircraftId.hpp"
#include "util/Log.hpp"

namespace lr::app {

using namespace uidetail;

// ---------------------------------------------------------------- AppContext

void AppContext::pushProfileToEngine() {
    // Every edit of anything calls this; the engine forgets where each lever is when it is given a profile, so a lever resting in a gate
    // would fire that gate's actions again at its next movement. Only a change of what the engine uses is passed on.
    const std::string fingerprint = engineFingerprint(settings.ensureActive(), settings.calibrations);
    if (fingerprint != pushedFingerprint_) {
        pushedFingerprint_ = fingerprint;
        engine.setCalibrations(settings.calibrations);
        engine.setProfile(std::make_shared<Profile>(settings.ensureActive()));
    }
    if (desktop) {  // the FCU: the profile's own readings, and the buttons its bindings take over
        const Profile& p = settings.ensureActive();
        uint32_t bound = 0;
        for (const auto& b : p.bindings)
            if (b.enabled && b.input.device == fcu::kInputDevice && b.input.kind == input::InputKind::Button && b.input.code >= 0 && b.input.code < fcu::kButtonCount)
                bound |= 1u << static_cast<unsigned>(b.input.code);
        desktop->fcu().setMapping(p.fcuReadings, bound);
    }
    refreshWatches();
    pushLights();
}

const LightDevice* AppContext::lightKeyFor(const Binding& b, int& keyIndex) {
    keyIndex = -1;
    if (!lightDevicesLoaded) {
        lightDevices = loadLightDevices();
        lightDevicesLoaded = true;
    }
    if (b.input.kind != input::InputKind::Button) return nullptr;
    for (const auto& d : lightDevices) {
        if (d.keys.empty() || !d.liveColors) continue;
        char prefix[16];
        snprintf(prefix, sizeof prefix, "%04x:%04x:", d.vendor, d.product);
        if (b.input.device.rfind(prefix, 0) != 0) continue;
        int idx = input.buttonIndex(b.input.device, b.input.code);
        if (idx < 0 && b.input.code >= BTN_JOYSTICK) idx = b.input.code - BTN_JOYSTICK;  // the device is not plugged in right now
        for (size_t k = 0; k < d.keys.size(); ++k)
            if (d.keys[k].button == idx + 1) {
                keyIndex = static_cast<int>(k);
                return &d;
            }
    }
    return nullptr;
}

// The variable a binding sets, which its light's bound states read: the first L: variable it sets or toggles.
static std::string boundVariable(const Binding& b) {
    for (const auto& a : b.onPress)
        if ((a.kind == ActionKind::LVarSet || a.kind == ActionKind::LVarToggle) && !a.name.empty()) return a.name;
    return {};
}

void AppContext::pushLights() {
    if (!lights) return;  // a one-shot run (main.cpp)
    if (!lightDevicesLoaded) {
        lightDevices = loadLightDevices();
        lightDevicesLoaded = true;
    }
    std::vector<DynamicLights::Device> devices;
    const Profile& p = settings.ensureActive();
    for (const auto& b : p.bindings) {
        if (!b.enabled || !b.light) continue;
        int k = -1;
        const LightDevice* d = lightKeyFor(b, k);
        if (!d || k < 0 || d->states.empty()) continue;
        const std::string key = [&] { char s[16]; snprintf(s, sizeof s, "%04x:%04x", d->vendor, d->product); return std::string(s); }();
        auto dev = std::find_if(devices.begin(), devices.end(), [&](const auto& x) { return x.key == key; });
        if (dev == devices.end()) {
            DynamicLights::Device nd;
            nd.key = key;
            nd.device = d->device;
            nd.family = d->family;
            nd.savedOffset = d->states[d->normalState].offset;
            nd.ledCount = d->leds.size();
            nd.normalMode = static_cast<int>(d->normalState);
            devices.push_back(nd);
            dev = devices.end() - 1;
        }
        DynamicLights::Led led;
        for (size_t i = 0; i < d->leds.size(); ++i)
            if (d->leds[i].id == d->keys[static_cast<size_t>(k)].led) led.index = i;
        const std::string bound = boundVariable(b);
        led.states = b.light->states;
        if (!led.states.empty() && led.states.back().variable.empty()) led.states.back().variable = bound;  // the last state (ON) reads the binding's variable; another one left empty never lights
        led.input = b.input;
        led.otherwise = b.light->otherwise;
        led.other = {b.light->r, b.light->g, b.light->b, b.light->level};
        auto same = std::find_if(dev->lit.begin(), dev->lit.end(), [&](const auto& x) { return x.index == led.index; });
        if (same == dev->lit.end()) dev->lit.push_back(led);  // two bindings on one key: the first one lights it
    }
    // the profile's light profile: the colours of every LED while it flies (the state the device normally shows)
    if (!p.lightProfile.empty()) {
        std::error_code ec;  // every edit passes here: the file is read again only when it changed
        const auto stamp = std::filesystem::last_write_time(configDir() + "/light-profiles.json", ec);
        if (!ec && stamp != lightProfilesStamp_) {
            lightProfilesCache_ = loadLightProfiles();
            lightProfilesStamp_ = stamp;
        }
        for (const auto& lp : lightProfilesCache_) {
            if (lp.name != p.lightProfile) continue;
            for (const auto& d : lightDevices) {
                char key[16];
                snprintf(key, sizeof key, "%04x:%04x", d.vendor, d.product);
                if (lp.device != key || !d.liveColors || d.states.empty() || lp.states.size() != d.states.size() || lp.states[d.normalState].size() != d.leds.size()) continue;
                auto dev = std::find_if(devices.begin(), devices.end(), [&](const auto& x) { return x.key == key; });
                if (dev == devices.end()) {
                    DynamicLights::Device nd;
                    nd.key = key;
                    nd.device = d.device;
                    nd.family = d.family;
                    nd.savedOffset = d.states[d.normalState].offset;
                    nd.ledCount = d.leds.size();
                    nd.normalMode = static_cast<int>(d.normalState);
                    devices.push_back(nd);
                    dev = devices.end() - 1;
                }
                dev->base = lp.states[d.normalState];
            }
        }
    }
    // passed on only when it changed
    std::string fp = settings.dynamicLights ? "1" : "0";
    for (const auto& d : devices) {
        fp += "|base";
        for (const auto& c : d.base) fp += "," + std::to_string(c.r) + "." + std::to_string(c.g) + "." + std::to_string(c.b) + "." + std::to_string(c.level);
    }
    for (const auto& d : devices)
        for (const auto& l : d.lit) {
            fp += "|" + d.key + ":" + std::to_string(l.index) + ":" + l.otherwise;
            for (const auto& s : l.states) fp += "," + s.variable + (s.invert ? "!" : "") + std::to_string(s.r) + "." + std::to_string(s.g) + "." + std::to_string(s.b) + "." + std::to_string(s.level);
            fp += "," + std::to_string(l.other.r) + "." + std::to_string(l.other.g) + "." + std::to_string(l.other.b) + "." + std::to_string(l.other.level);
        }
    // lights with a brightness only (the stick): the profile's own conditions, else everyone's, else the defaults
    std::vector<DynamicLights::LevelDevice> levels;
    auto levelPrint = [&fp](const DynamicLights::LevelDevice& ld) {
        fp += "|level:" + ld.key + ":" + ld.cfg.otherwise + std::to_string(ld.cfg.otherLevel) + (ld.cfg.followPanel ? "f" : "") + std::to_string(ld.cfg.lowest) + "s" + std::to_string(ld.cfg.strobeRate);
        for (const auto& r : ld.cfg.rules) fp += "," + std::to_string(r.on) + r.variable + r.pattern + std::to_string(r.level) + r.name;
    };
    for (const auto& d : lightDevices) {
        if (d.driver != "winwing" || d.levels.empty() || !d.keys.empty()) continue;
        char key[16];
        snprintf(key, sizeof key, "%04x:%04x", d.vendor, d.product);
        const LightLevel& lv = d.levels.front();
        DynamicLights::LevelDevice ld;
        ld.key = key;
        ld.device = lv.device, ld.family = lv.family, ld.index = lv.index;
        for (const auto& s : d.settings)
            if (s.name == lv.setting && s.kind == "percent") ld.savedDevice = s.device, ld.savedFamily = s.family, ld.savedOffset = s.offset, ld.savedByte = s.byte;
        auto own = p.levelLights.find(key);
        auto all = settings.levelLights.find(key);
        ld.cfg = own != p.levelLights.end() ? own->second : all != settings.levelLights.end() ? all->second : defaultLevelLights();
        levelPrint(ld);
        levels.push_back(ld);
    }
    // the Saitek X52's LEDs: one level and the clutch and hat LEDs' blink, set by its service (the desktop service outlives the lights)
    if (desktop) {
        DynamicLights::LevelDevice ld;
        ld.key = kX52LightsKey;
        auto own = p.levelLights.find(ld.key);
        auto all = settings.levelLights.find(ld.key);
        ld.cfg = own != p.levelLights.end() ? own->second : all != settings.levelLights.end() ? all->second : defaultX52LevelLights();
        desktop::DesktopService* ds = desktop;
        ld.isOpen = [ds] { return ds->x52().unitOpen(); };
        ld.send = [ds](int level, bool blink) {
            ds->x52().setLightLevel(level, blink);
            return true;
        };
        levelPrint(ld);
        levels.push_back(std::move(ld));
    }
    if (fp == pushedLights_) return;
    pushedLights_ = fp;
    lights->setConfig(std::move(devices), settings.dynamicLights);
    lights->setLevelConfig(std::move(levels));
}

const Guide* AppContext::guideFor(const std::string& aircraft) const {
    for (const auto& g : guides)
        if (sim::sameAircraft(g.aircraft, aircraft)) return &g;
    return nullptr;
}

std::string AppContext::userLeverRecipesPath() const {
    return (std::filesystem::path(configPath).parent_path() / "my_levers.json").string();
}

void AppContext::refreshWatches() {
    const Profile& p = settings.ensureActive();
    std::vector<std::string> vars;
    for (const auto& b : p.bindings)
        for (const auto* list : {&b.onPress, &b.onRelease})
            for (const auto& a : *list)
                if ((a.kind == ActionKind::LVarSet || a.kind == ActionKind::LVarToggle) && !a.name.empty()) vars.push_back(a.name);
    std::vector<std::string> inputs;
    for (const auto& b : p.bindings)
        for (const auto* list : {&b.onPress, &b.onRelease})
            for (const auto& a : *list)
                if ((a.kind == ActionKind::InputEvent || a.kind == ActionKind::InputEventToggle) && !a.name.empty()) inputs.push_back(a.name);
    for (const auto& pr : guideProbes) {
        if (!pr.inputEvent.empty()) for (auto& n : pr.inputEvents()) inputs.push_back(std::move(n));
        else if (!pr.code.empty()) vars.push_back(pr.code);
    }
    bridge.watchLVars(vars);
    bridge.watchInputEvents(inputs);
}

bool AppContext::suggestedAxisRange(const Binding& b, double& lo, double& hi) const {
    // the active profile's own catalog speaks first (the same event takes other ranges in other cockpits), then the controls every
    // aircraft has, then any catalog, then the name
    const Profile* active = settings.active();
    const Catalog* own = active ? catalogs.forAircraft(active->aircraft) : nullptr;
    for (const auto& a : b.onPress) {
        const bool input = a.kind == ActionKind::InputEvent || a.kind == ActionKind::InputEventToggle;
        if (a.kind != ActionKind::SimEvent && !input) continue;
        auto fromCatalog = [&](const Catalog& cat) {
            for (const auto& e : cat.entries)
                if (e.hasAxisRange && e.name == a.name && (e.kind == "input_event") == input) { lo = e.axisMin; hi = e.axisMax; return true; }
            return false;
        };
        if (own && fromCatalog(*own)) return true;
        if (!input) {
            if (const AxisTarget* t = findAxisTarget(a.name)) { lo = t->lo; hi = t->hi; return true; }
        }
        for (const auto& cat : catalogs)
            if (fromCatalog(cat)) return true;
        if (!input && axisEventRange(a.name, lo, hi)) return true;
    }
    return false;
}

int AppContext::fixAxisRanges(Profile& p) {
    int n = 0;
    for (auto& b : p.bindings) {
        double lo, hi;
        if (b.input.kind != input::InputKind::Axis || !suggestedAxisRange(b, lo, hi) || !axisRangeLooksWrong(b.axis, lo, hi)) continue;
        b.axis.outMin = lo;
        b.axis.outMax = hi;
        b.axis.integer = true;
        ++n;
    }
    if (n) markDirty();
    return n;
}

void AppContext::warnAxisRanges() const {
    for (const auto& p : settings.profiles)
        for (const auto& b : p.bindings) {
            double lo, hi;
            if (b.input.kind == input::InputKind::Axis && suggestedAxisRange(b, lo, hi) && axisRangeLooksWrong(b.axis, lo, hi))
                LOG_WARN("Profile \"%s\", binding \"%s\": the axis event expects %g..%g but the output range is %g..%g, so the control barely moves "
                         "(open the binding and press 'Set range', or use the banner in the Bindings tab)",
                         p.name.c_str(), b.label.c_str(), lo, hi, b.axis.outMin, b.axis.outMax);
        }
}

const Catalog* AppContext::catalogFor(const std::string& aircraft) const { return catalogs.forAircraft(aircraft); }

static std::string liveCacheFile(const std::string& aircraft) {
    std::string safe;
    for (char c : aircraft) safe += (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_') ? c : '_';
    return (std::filesystem::path(configDir()) / "live" / (safe + ".json")).string();
}

void AppContext::loadLiveCaches() {
    std::error_code ec;
    const std::filesystem::path dir = std::filesystem::path(configDir()) / "live";
    if (!std::filesystem::is_directory(dir, ec)) return;
    std::vector<std::filesystem::path> files;
    for (const auto& f : std::filesystem::directory_iterator(dir, ec))
        if (f.path().extension() == ".json") files.push_back(f.path());
    std::sort(files.begin(), files.end());  // the directory has no order of its own: the same files give the same catalogs every start
    for (const auto& file : files) {
        Catalog cached;
        std::string err;
        if (!Catalog::loadLive(file.string(), cached, err)) { LOG_WARN("Ignoring %s: %s", file.string().c_str(), err.c_str()); continue; }
        if (sim::genericFolderName(cached.aircraft)) {
            // MSFS 2024 reports a path that older versions turned into the aircraft "config"; the file can be deleted
            LOG_WARN("Ignoring %s: \"%s\" is not an aircraft (written by an older version on MSFS 2024)", file.string().c_str(), cached.aircraft.c_str());
            continue;
        }
        catalogs.applyLive(cached.aircraft, cached.title, cached.entries);
        autoLabel(cached.aircraft);
        LOG_INFO("Cached controls for %s: %zu entries", cached.aircraft.c_str(), cached.entries.size());
    }
    catalogs.refreshStandard();
}

void AppContext::autoSwitchProfile() {
    const std::string id = sim::identifyAircraft(bridge.status().aircraft).id;
    if (id == autoSwitchSeen) return;  // only on a change of aircraft: a profile picked by hand afterwards stays
    autoSwitchSeen = id;
    if (id.empty()) return;
    if (const Profile* to = autoSwitchTarget(settings, id)) {
        LOG_INFO("Aircraft %s loaded: switched to the profile \"%s\"", id.c_str(), to->name.c_str());
        settings.activeProfile = to->name;
        autoSwitchedTo = to->name;
        markDirty();
        pushProfileToEngine();
    }
}

void AppContext::adoptRenamedDevices() {
    const int scans = input.scanCount();
    if (scans == 0 || scans == devicesScanSeen) return;
    devicesScanSeen = scans;
    std::vector<std::string> plugged;
    for (const auto& d : input.devices()) plugged.push_back(d.key);
    const auto renamed = app::adoptRenamedDevices(settings, plugged);
    if (renamed.empty()) return;
    for (const auto& r : renamed) LOG_INFO("Device renamed: the bindings of \"%s\" now use \"%s\"", r.from.c_str(), r.to.c_str());
    markDirty();
    pushDesktopConfig();
}

void AppContext::syncLive() {
    const uint64_t rev = bridge.liveRevision();
    if (rev == liveSeen) return;
    liveSeen = rev;
    const sim::LiveSnapshot snap = bridge.liveSnapshot();
    if (snap.aircraftId.empty()) return;
    std::vector<std::pair<std::string, bool>> events;
    for (const auto& e : snap.inputEvents) events.emplace_back(e.name, e.isString);
    auto fresh = CatalogSet::liveEntriesFor(events, snap.lvars, snap.aircraftId);
    const bool changed = catalogs.applyLive(snap.aircraftId, snap.aircraftLabel, fresh);
    if (!changed) return;
    autoLabel(snap.aircraftId);
    if (const Catalog* c = catalogs.find(snap.aircraftId)) {
        std::string err;
        if (!c->saveLive(liveCacheFile(c->aircraft), err)) LOG_WARN("Could not cache the controls of %s: %s", c->aircraft.c_str(), err.c_str());
    }
}

void AppContext::autoLabel(const std::string& aircraft) {
    Catalog* cat = catalogs.find(aircraft);
    // a curated catalog keeps its own entries; the live input events it does not list are labelled like any other aircraft's
    if (!cat || cat->aircraft == kStandardCatalogId) return;
    const std::string key = sim::aircraftKey(aircraft);
    auto it = packageTexts.find(key);
    if (it == packageTexts.end()) {
        if (!packageRoots) packageRoots = simPackageRoots();
        std::shared_ptr<const PackageText> text;
        if (const auto pkg = findAircraftPackage(*packageRoots, aircraft)) {
            auto t = std::make_shared<PackageText>(readPackageText(*pkg));
            LOG_INFO("Package of %s: %s (%zu tooltip strings%s)", aircraft.c_str(), pkg->dir.c_str(), t->strings.size(), t->checklistXml.empty() ? "" : ", checklist");
            text = std::move(t);
        }
        it = packageTexts.emplace(key, std::move(text)).first;
    }
    const PackageText* text = it->second.get();
    applyAutoLabels(*cat, text, text && !cat->curated ? text->title : std::string());
    if (text && !text->checklistXml.empty() && !guideFor(aircraft)) {
        Guide g;
        std::string err;
        if (buildAutoGuide(cat->aircraft, text->title.empty() ? cat->label() : text->title, *text, *cat, g, err)) {
            LOG_INFO("Guide %s: %zu topics from the sim's checklist", g.aircraft.c_str(), g.topics.size());
            guides.push_back(std::move(g));
        } else {
            LOG_WARN("No guide from the checklist of %s: %s", aircraft.c_str(), err.c_str());
        }
    }
}

void AppContext::forgetLive(const std::string& aircraft) {
    catalogs.forgetLive(aircraft);
    // every file of that aircraft, whatever the spelling of its name ("asobo_cj4.json" and "Asobo_CJ4.json" are the same aircraft)
    std::error_code ec;
    const std::filesystem::path dir = std::filesystem::path(configDir()) / "live";
    std::vector<std::filesystem::path> files;
    for (const auto& f : std::filesystem::directory_iterator(dir, ec))
        if (f.path().extension() == ".json" && sim::sameAircraft(f.path().stem().string(), aircraft)) files.push_back(f.path());
    for (const auto& f : files) std::filesystem::remove(f, ec);
}

void AppContext::pushHapticsConfig() {
    haptics.setConfig(settings.haptics);
}

void AppContext::pushDesktopConfig() {
    if (desktop) desktop->configure(settings.desktop, settings.mcdu, settings.fcu, settings.x52);
    if (desktop) desktop->configureApi(settings.api);
    if (desktop) {
        desktop::GamepadConfig pad = gamepadPreview ? *gamepadPreview : settings.gamepad;
        pad.enabled = settings.gamepad.enabled;  // on / off and the profile in use are never part of the page's edits
        pad.active = settings.gamepad.active;
        desktop->configureGamepad(pad);
    }
}

bool AppContext::simRunning() const {
    return desktop ? desktop->status().simRunning : bridge.status().state == sim::ConnState::Connected;
}

AppContext::Hotas AppContext::hotas() const {
    if (simRunning()) return engine.enabled() ? Hotas::Msfs : Hotas::Off;
    return settings.gamepad.enabled ? Hotas::Gamepad : settings.desktop.enabled ? Hotas::Desktop : Hotas::Off;
}

void AppContext::setHotas(Hotas h) {
    if (simRunning()) {
        if (h == Hotas::Off || h == Hotas::Msfs) engine.setEnabled(h == Hotas::Msfs);
        return;
    }
    if (h == Hotas::Msfs) return;
    const bool desk = h == Hotas::Desktop, pad = h == Hotas::Gamepad;
    if (settings.desktop.enabled == desk && settings.gamepad.enabled == pad) return;
    settings.desktop.enabled = desk;
    settings.gamepad.enabled = pad;
    pushDesktopConfig();
    markDirty();
}

void AppContext::useGamepadProfile(const std::string& name) {
    if (settings.gamepad.active == name) return;
    settings.gamepad.active = name;
    pushDesktopConfig();
    markDirty();
}

void AppContext::markDirty() {
    dirty = true;
    pushProfileToEngine();
}

bool AppContext::save() {
    std::string err;
    if (!saveSettings(configPath, settings, err)) {
        lastSaveError = err;
        LOG_ERROR("Saving %s failed: %s", configPath.c_str(), err.c_str());
        return false;
    }
    lastSaveError.clear();
    dirty = false;
    return true;
}

}  // namespace lr::app
