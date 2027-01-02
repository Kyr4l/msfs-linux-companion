// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "plugin/PluginManager.hpp"

#include <dlfcn.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/sendfile.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <utility>

#include <imgui_internal.h>

#include "app/Paths.hpp"
#include "desktop/DesktopService.hpp"

namespace lr::plugin {

namespace fs = std::filesystem;

namespace {

bool isLibrary(const fs::path& p) { return p.extension() == ".so"; }

// The libraries directly in a folder, in name order.
std::vector<fs::path> librariesIn(const fs::path& dir) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir, ec))
        if (e.is_regular_file(ec) && isLibrary(e.path())) out.push_back(e.path());
    std::sort(out.begin(), out.end());
    return out;
}

bool isPluginFolder(const fs::path& dir) {
    std::error_code ec;
    return !librariesIn(dir).empty() || fs::is_directory(dir / "data", ec) || fs::is_regular_file(dir / "plugin.json", ec);
}

}  // namespace

// ---------------------------------------------------------------- Host

class PluginManager::HostImpl final : public Host {
public:
    HostImpl(PluginManager& mgr, app::AppContext& ctx, std::string id, std::string folder, std::string builtFor)
        : mgr_(mgr), ctx_(ctx), id_(std::move(id)), folder_(std::move(folder)), builtFor_(std::move(builtFor)) {}

    const std::string& id() const override { return id_; }
    const std::string& folder() const override { return folder_; }
    const std::string& dataFolder() override {
        std::call_once(dataOnce_, [this] {
            dataFolder_ = app::stateDir() + "/plugins/" + id_;
            std::error_code ec;
            std::filesystem::create_directories(dataFolder_, ec);
            if (ec) LOG_WARN("Plugin %s: cannot create %s: %s", id_.c_str(), dataFolder_.c_str(), ec.message().c_str());
        });
        return dataFolder_;
    }
    // The program's inside is not part of the API: its types change with every version, so a plugin built for another one may misread them.
    app::AppContext& app() override {
        if (builtFor_ != COMPANION_VERSION)
            std::call_once(appOnce_, [this] {
                LOG_WARN("Plugin %s uses the program's inside (host.app()) and was built for version %s, this is %s: rebuild it if anything goes wrong",
                         id_.c_str(), builtFor_.empty() ? "(unknown)" : builtFor_.c_str(), COMPANION_VERSION);
            });
        return ctx_;
    }

    nlohmann::json settings() const override {
        auto it = ctx_.settings.pluginSettings.find(id_);
        if (it == ctx_.settings.pluginSettings.end()) return nlohmann::json::object();
        return nlohmann::json::parse(it->second, nullptr, false);  // a broken text gives a discarded value, not an exception
    }
    void setSettings(const nlohmann::json& value) override {
        std::string text = value.dump();
        std::string& kept = ctx_.settings.pluginSettings[id_];
        if (kept == text) return;
        kept = std::move(text);
        ctx_.dirty = true;
    }

    void addTab(const std::string& name, std::function<void()> draw) override { if (open("addTab")) tabs.push_back({id_, name, {}, std::move(draw)}); }
    void addMenu(const std::string& name, std::function<void()> draw) override { if (open("addMenu")) menus.push_back({id_, name, {}, std::move(draw)}); }
    void addStatusItem(std::function<void()> draw) override { if (open("addStatusItem")) status.push_back({id_, {}, {}, std::move(draw)}); }
    void addSettingsSection(const std::string& title, std::function<void()> draw) override {
        if (open("addSettingsSection")) sections.push_back({id_, title, {}, std::move(draw)});
    }
    void addSettingsPage(const std::string& title, SettingsPage page) override {
        if (!open("addSettingsPage")) return;
        if (!page.draw || !page.changes || !page.save || !page.revert) {
            LOG_ERROR("Plugin %s: addSettingsPage() needs draw, changes, save and revert", id_.c_str());
            return;
        }
        sections.push_back({id_, title, {}, std::move(page.draw), std::move(page.changes), std::move(page.canSave), std::move(page.save), std::move(page.revert)});
    }
    void addWindow(std::function<void()> draw) override { if (open("addWindow")) windows.push_back({id_, {}, {}, std::move(draw)}); }
    void addCommand(const std::string& name, const std::string& label, std::function<void(double)> run) override {
        if (open("addCommand")) commands.push_back({id_, id_ + "." + name, label.empty() ? name : label, std::move(run)});
    }
    void addInputListener(std::function<void(const input::InputEvent&)> listener) override {
        if (open("addInputListener")) inputListeners.push_back(std::move(listener));
    }
    void addVibrationRule(const std::string& id, const std::string& label, const std::string& description, std::function<float(const sim::Telemetry&)> level) override {
        if (open("addVibrationRule")) rules.push_back({id, label, description, std::move(level)});
    }
    void addVibrationOutput(std::function<void(const HapticsFrame&)> output) override {
        if (open("addVibrationOutput")) outputs.push_back(std::move(output));
    }
    void addMcduPages(const std::string& name, std::shared_ptr<mcdu::McduApp> pages) override {
        if (open("addMcduPages") && pages) mcduPages.emplace_back(name, std::move(pages));
    }
    void onStart(std::function<void()> fn) override { if (open("onStart")) startHooks.push_back(std::move(fn)); }
    void onShutdown(std::function<void()> fn) override { if (open("onShutdown")) shutdownHooks.push_back(std::move(fn)); }

    // What companion_plugin_load() registered: taken over when it succeeded, dropped when it did not.
    void commit() {
        frozen_ = true;
        auto move = [](std::vector<Hook>& from, std::vector<Hook>& to) { for (auto& h : from) to.push_back(std::move(h)); from.clear(); };
        move(tabs, mgr_.tabs_);
        move(menus, mgr_.menus_);
        move(status, mgr_.status_);
        move(sections, mgr_.sections_);
        move(windows, mgr_.windows_);
        {
            std::unique_lock<std::shared_mutex> lock(mgr_.callMutex_);
            for (auto& c : commands) mgr_.commands_.push_back(std::move(c));
            for (auto& l : inputListeners) mgr_.inputListeners_.emplace_back(id_, std::move(l));
        }
        for (auto& f : startHooks) mgr_.startHooks_.emplace_back(id_, std::move(f));
        for (auto& f : shutdownHooks) mgr_.shutdownHooks_.emplace_back(id_, std::move(f));
        for (auto& r : rules) mgr_.attachRule(ctx_, id_, std::move(r));
        for (auto& o : outputs) mgr_.attachOutput(ctx_, id_, std::move(o));
        for (auto& [name, pages] : mcduPages) {
            std::string shown = name;
            for (char& c : shown) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            mgr_.mcduPages_.emplace_back(id_, pages);
            if (ctx_.desktop) ctx_.desktop->mcdu().addApp(shown, std::move(pages));
        }
        commands.clear();
        inputListeners.clear();
        startHooks.clear();
        shutdownHooks.clear();
        rules.clear();
        outputs.clear();
        mcduPages.clear();
    }
    void discard() {
        frozen_ = true;
        tabs.clear(); menus.clear(); status.clear(); sections.clear(); windows.clear();
        commands.clear();
        inputListeners.clear();
        startHooks.clear();
        shutdownHooks.clear();
        rules.clear();
        outputs.clear();
        mcduPages.clear();
    }

private:
    bool open(const char* what) const {
        if (!frozen_) return true;
        LOG_ERROR("Plugin %s: %s() after companion_plugin_load() returned is ignored", id_.c_str(), what);
        return false;
    }

    PluginManager& mgr_;
    app::AppContext& ctx_;
    std::string id_, folder_, builtFor_, dataFolder_;
    std::once_flag dataOnce_, appOnce_;
    bool frozen_ = false;
    std::vector<Hook> tabs, menus, status, sections, windows;
    std::vector<Command> commands;
    std::vector<std::function<void(const input::InputEvent&)>> inputListeners;
    std::vector<haptics::ExtraRule> rules;
    std::vector<std::function<void(const HapticsFrame&)>> outputs;
    std::vector<std::function<void()>> startHooks, shutdownHooks;
    std::vector<std::pair<std::string, std::shared_ptr<mcdu::McduApp>>> mcduPages;
};

// ---------------------------------------------------------------- PluginManager

PluginManager::PluginManager() = default;
PluginManager::~PluginManager() = default;  // the libraries stay loaded: the program ends right after this

void PluginManager::load(app::AppContext& ctx, const std::vector<std::string>& extra, bool scanDefault) {
    ctx_ = &ctx;
    extra_ = extra;
    scanDefault_ = scanDefault;
    if (!loadedOnce_) {  // copies on disk that 0.9.31 made at a reload: plugins are loaded from memory now
        std::error_code ec;
        fs::remove_all(fs::path(app::stateDir()) / "plugin-copies", ec);
    }
    // in the order they are loaded; ownFolder: the folder is the plugin's own (its data/ is the plugin's), not a root of several plugins
    struct Found { fs::path folder, library; bool ownFolder; };
    std::vector<Found> found;
    auto addFolder = [&](const fs::path& dir) {
        const auto libs = librariesIn(dir);
        if (libs.size() > 1) LOG_WARN("Plugin folder %s has %zu libraries: only %s is loaded", dir.c_str(), libs.size(), libs.front().filename().c_str());
        found.push_back({dir, libs.empty() ? fs::path() : libs.front(), true});
    };
    // a root holds plugin folders and single libraries
    auto addRoot = [&](const fs::path& root) {
        std::error_code ec;
        if (!fs::is_directory(root, ec)) return;
        std::vector<fs::path> entries;
        for (const auto& e : fs::directory_iterator(root, ec)) entries.push_back(e.path());
        std::sort(entries.begin(), entries.end());
        for (const auto& p : entries) {
            if (fs::is_directory(p, ec)) {
                if (isPluginFolder(p)) addFolder(p);
            } else if (isLibrary(p)) {
                found.push_back({root, p, false});
            }
        }
    };
    // a path given by the user: a library, a plugin folder, or a root
    auto addGiven = [&](const fs::path& p) {
        std::error_code ec;
        if (fs::is_regular_file(p, ec) && isLibrary(p)) found.push_back({p.parent_path(), p, true});
        else if (fs::is_directory(p, ec) && isPluginFolder(p)) addFolder(p);
        else if (fs::is_directory(p, ec)) addRoot(p);
        else LOG_WARN("Plugin %s: no such file or folder", p.c_str());
    };

    if (scanDefault) {
        addRoot(fs::path(app::configDir()) / "plugins");
        addRoot(app::installedPluginDir());
    }
    if (const char* env = std::getenv("MSFS_LINUX_COMPANION_PLUGIN_PATH"); env && *env) {
        std::string s = env;
        for (size_t start = 0; start <= s.size();) {
            const size_t end = std::min(s.find(':', start), s.size());
            if (end > start) addGiven(fs::absolute(s.substr(start, end - start)));
            start = end + 1;
        }
    }
    for (const auto& e : extra) addGiven(fs::absolute(e));

    std::vector<fs::path> seen;
    for (const auto& f : found) {
        std::error_code ec;
        const fs::path key = fs::weakly_canonical(f.library.empty() ? f.folder : f.library, ec);
        if (std::find(seen.begin(), seen.end(), key) != seen.end()) continue;  // given twice (--plugin and the user's folder)
        seen.push_back(key);
        loadOne(ctx, fs::weakly_canonical(f.folder, ec).string(), f.library.empty() ? std::string() : key.string(), f.ownFolder);
    }
    if (!records_.empty()) {
        const auto loaded = std::count_if(records_.begin(), records_.end(), [](const PluginRecord& r) { return r.state == PluginState::Loaded; });
        LOG_INFO("Plugins: %ld loaded, %zu found", static_cast<long>(loaded), records_.size());
    }
    loadedOnce_ = true;
}

void PluginManager::loadOne(app::AppContext& ctx, const std::string& folder, const std::string& library, bool ownFolder) {
    PluginRecord rec;
    rec.folder = folder;
    rec.library = library;
    std::error_code ec;
    rec.hasData = ownFolder && fs::is_directory(fs::path(folder) / "data", ec);

    const std::string stem = library.empty() ? fs::path(folder).filename().string() : fs::path(library).stem().string();
    rec.id = rec.name = stem;
    if (ownFolder) {
        std::ifstream in(fs::path(folder) / "plugin.json");
        if (in) {
            const nlohmann::json j = nlohmann::json::parse(in, nullptr, false);
            if (j.is_object()) {
                rec.id = j.value("id", rec.id);
                rec.name = j.value("name", rec.id);
                rec.version = j.value("version", "");
                rec.description = j.value("description", "");
            }
        }
    }
    auto fail = [&](const std::string& why) {
        rec.state = PluginState::Failed;
        rec.error = why;
        rec.hasData = false;  // the data of a plugin that did not load is not read either
        LOG_ERROR("Plugin %s (%s): %s", rec.id.c_str(), library.empty() ? folder.c_str() : library.c_str(), why.c_str());
        records_.push_back(rec);
    };
    auto disabled = [&] { return std::find(ctx.settings.disabledPlugins.begin(), ctx.settings.disabledPlugins.end(), rec.id) != ctx.settings.disabledPlugins.end(); };
    auto duplicate = [&]() -> const PluginRecord* {
        for (const auto& r : records_)
            if (r.id == rec.id && r.state == PluginState::Loaded) return &r;
        return nullptr;
    };

    if (library.empty()) {
        if (const PluginRecord* d = duplicate()) return fail("a plugin with the id \"" + rec.id + "\" is already loaded from " + d->folder);
        if (disabled()) { rec.state = PluginState::Disabled; rec.hasData = false; records_.push_back(rec); LOG_INFO("Plugin %s: disabled", rec.id.c_str()); return; }
        rec.state = PluginState::Loaded;
        records_.push_back(rec);
        LOG_INFO("Plugin %s %s: data from %s", rec.id.c_str(), rec.version.c_str(), folder.c_str());
        return;
    }

    // Loaded from a copy in memory, read once: the running code is never the file in the plugin folder, which may be written over
    // (cp, a new build) while the program runs. That changed the code under the running program and crashed it (2026-12-07).
    // A reload also never gets the old code back from a library that could not leave memory. Nothing is written to disk.
    // dlopen() knows a library by its path: the descriptor of one that stays loaded (one that failed may) is never closed, or the
    // next plugin would get the same /proc/self/fd/N and dlopen() would hand back the old library
    struct FdGuard {
        int fd;
        std::string path;
        ~FdGuard() {
            if (fd < 0) return;
            if (void* still = dlopen(path.c_str(), RTLD_NOW | RTLD_NOLOAD)) {
                dlclose(still);
                return;
            }
            ::close(fd);
        }
    } mem{memoryCopy(library), {}};
    if (mem.fd < 0) LOG_WARN("Plugin %s: not loaded into memory: runs from its file (do not write over it while the program runs)", library.c_str());
    const std::string path = mem.fd >= 0 ? "/proc/self/fd/" + std::to_string(mem.fd) : library;
    mem.path = path;
    // RTLD_NOW: a function the plugin needs and this build does not have is reported here, not as a crash when it is first called
    void* handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle) return fail(std::string("cannot load: ") + dlerror());
    using InfoFn = const Info* (*)();
    using LoadFn = bool (*)(Host&);
    auto infoFn = reinterpret_cast<InfoFn>(dlsym(handle, "companion_plugin_info"));
    auto loadFn = reinterpret_cast<LoadFn>(dlsym(handle, "companion_plugin_load"));
    if (!infoFn || !loadFn) { dlclose(handle); return fail("not a plugin (companion_plugin_info / companion_plugin_load missing)"); }
    const Info* info = infoFn();
    if (!info || info->api != kApiVersion) {
        const int api = info ? info->api : 0;
        dlclose(handle);
        return fail("built for plugin API " + std::to_string(api) + ", this program has " + std::to_string(kApiVersion) + ": rebuild it");
    }
    using MinorFn = int (*)();
    auto minorFn = reinterpret_cast<MinorFn>(dlsym(handle, "companion_plugin_api_minor"));
    const int minor = minorFn ? minorFn() : 0;  // none: built before the minor existed
    if (minor > kApiMinor) {
        dlclose(handle);
        return fail("built for plugin API " + std::to_string(kApiVersion) + "." + std::to_string(minor) + ", this program has " +
                    std::to_string(kApiVersion) + "." + std::to_string(kApiMinor) + ": update the program");
    }
    rec.id = info->id && *info->id ? info->id : stem;
    rec.name = info->name && *info->name ? info->name : rec.id;
    rec.version = info->version ? info->version : "";
    rec.description = info->description ? info->description : "";
    rec.builtFor = info->builtFor ? info->builtFor : "";
    if (info->imgui != IMGUI_VERSION_NUM) {
        dlclose(handle);
        return fail("built with Dear ImGui " + std::to_string(info->imgui) + ", this program has " + std::to_string(IMGUI_VERSION_NUM) + ": rebuild it");
    }
    if (const PluginRecord* d = duplicate()) { dlclose(handle); return fail("a plugin with the id \"" + rec.id + "\" is already loaded from " + d->folder); }
    if (disabled()) {
        dlclose(handle);  // nothing of it ran but its static constructors
        rec.state = PluginState::Disabled;
        rec.hasData = false;
        records_.push_back(rec);
        LOG_INFO("Plugin %s: disabled", rec.id.c_str());
        return;
    }
    auto host = std::make_unique<HostImpl>(*this, ctx, rec.id, folder, rec.builtFor);
    bool ok = false;
    std::string why = "companion_plugin_load() returned false";
    try {
        ok = loadFn(*host);
    } catch (const std::exception& e) {
        why = std::string("companion_plugin_load() threw: ") + e.what();
    } catch (...) {
        why = "companion_plugin_load() threw";
    }
    // never dlclose()d from here on: the plugin may have started threads or handed out callbacks
    if (!ok) {
        host->discard();
        hosts_.push_back(std::move(host));
        return fail(why);
    }
    host->commit();
    hosts_.push_back(std::move(host));
    libraries_.push_back({rec.id, path, handle, std::exchange(mem.fd, -1)});
    rec.state = PluginState::Loaded;
    records_.push_back(rec);
    LOG_INFO("Plugin %s %s loaded from %s", rec.id.c_str(), rec.version.c_str(), library.c_str());
}

std::vector<std::string> PluginManager::dataDirs() const {
    std::vector<std::string> out;
    for (const auto& r : records_)
        if (r.state == PluginState::Loaded && r.hasData) out.push_back((fs::path(r.folder) / "data").string());
    return out;
}

void PluginManager::start() {
    for (const auto& [id, fn] : startHooks_) {
        try {
            fn();
        } catch (const std::exception& e) {
            LOG_ERROR("Plugin %s: start hook threw: %s", id.c_str(), e.what());
        }
    }
}

void PluginManager::shutdown() {
    if (shutDown_) return;
    shutDown_ = true;
    for (auto it = shutdownHooks_.rbegin(); it != shutdownHooks_.rend(); ++it) {
        try {
            it->second();
        } catch (const std::exception& e) {
            LOG_ERROR("Plugin %s: shutdown hook threw: %s", it->first.c_str(), e.what());
        }
    }
}

const Command* PluginManager::findCommand(const std::string& name) const {
    for (const auto& c : commands_)
        if (c.name == name) return &c;
    return nullptr;
}

bool PluginManager::runCommand(const std::string& name, double value, const std::string& origin) const {
    std::shared_lock<std::shared_mutex> lock(callMutex_);
    const Command* c = findCommand(name);
    if (!c) return false;
    try {
        c->run(value);
    } catch (const std::exception& e) {
        LOG_ERROR("Plugin command %s (%s) threw: %s", name.c_str(), origin.c_str(), e.what());
    }
    return true;
}

void PluginManager::onInput(const input::InputEvent& ev) const {
    std::shared_lock<std::shared_mutex> lock(callMutex_);
    for (const auto& [id, fn] : inputListeners_) {
        try {
            fn(ev);
        } catch (const std::exception& e) {
            LOG_ERROR("Plugin %s: input listener threw: %s", id.c_str(), e.what());
        }
    }
}

void PluginManager::attachRule(app::AppContext& ctx, const std::string& plugin, haptics::ExtraRule rule) {
    const std::string key = plugin + "/" + rule.id;
    if (auto it = ruleSlots_.find(key); it != ruleSlots_.end()) {
        std::lock_guard<std::mutex> lock(it->second->m);
        it->second->fn = std::move(rule.level);
        return;
    }
    if (loadedOnce_) {
        LOG_WARN("Plugin %s: the new vibration rule %s works after a restart", plugin.c_str(), rule.id.c_str());
        return;
    }
    auto slot = std::make_shared<RuleSlot>();
    slot->fn = std::move(rule.level);
    ruleSlots_[key] = slot;
    rule.level = [slot](const sim::Telemetry& t) {
        std::lock_guard<std::mutex> lock(slot->m);
        return slot->fn ? slot->fn(t) : 0.0f;
    };
    ctx.haptics.addRule(std::move(rule));
}

void PluginManager::attachOutput(app::AppContext& ctx, const std::string& plugin, std::function<void(const HapticsFrame&)> output) {
    if (!outputSlots_) {
        if (loadedOnce_) {
            LOG_WARN("Plugin %s: its vibration output works after a restart", plugin.c_str());
            return;
        }
        outputSlots_ = std::make_shared<OutputSlots>();
        ctx.haptics.addOutput([slots = outputSlots_](const haptics::HapticsOutputFrame& f) {
            HapticsFrame frame;
            frame.enabled = f.enabled;
            frame.flying = f.flying;
            frame.fresh = f.fresh;
            frame.left = f.left;
            frame.right = f.right;
            frame.contrib = &f.contrib;
            frame.telemetry = &f.telemetry;
            std::lock_guard<std::mutex> lock(slots->m);
            for (auto it = slots->list.begin(); it != slots->list.end();) {
                try {
                    it->second(frame);
                    ++it;
                } catch (const std::exception& e) {  // one plugin's output that throws is dropped, the others go on
                    LOG_ERROR("Plugin %s: vibration output threw (%s): switched off until it is reloaded", it->first.c_str(), e.what());
                    it = slots->list.erase(it);
                }
            }
        });
    }
    std::lock_guard<std::mutex> lock(outputSlots_->m);
    outputSlots_->list.emplace_back(plugin, std::move(output));
}

int PluginManager::memoryCopy(const std::string& library) {
    const int src = ::open(library.c_str(), O_RDONLY | O_CLOEXEC);
    if (src < 0) return -1;
    struct stat st {};
    int mem = -1;
    if (::fstat(src, &st) == 0 && st.st_size > 0)
        mem = ::memfd_create(fs::path(library).filename().c_str(), MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (mem >= 0) {
        off_t left = st.st_size;
        while (left > 0) {
            const ssize_t n = ::sendfile(mem, src, nullptr, static_cast<size_t>(left));
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;  // shorter than it was a moment ago: being written, tried again at the next reload
            left -= n;
        }
        if (left == 0) {
            ::fcntl(mem, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL);  // nothing can change it now
        } else {
            ::close(mem);
            mem = -1;
        }
    }
    ::close(src);
    return mem;
}

void PluginManager::reload() {
    if (!ctx_) return;
    LOG_INFO("Plugins: reloading");
    // first what the other threads call: the MCDU, the vibration engine, the input thread
    if (ctx_->desktop)
        for (auto& [id, pages] : mcduPages_) ctx_->desktop->mcdu().removeApp(pages.get());
    mcduPages_.clear();
    for (auto& [key, slot] : ruleSlots_) {
        std::function<float(const sim::Telemetry&)> gone;
        std::lock_guard<std::mutex> lock(slot->m);
        gone.swap(slot->fn);
    }
    if (outputSlots_) {
        std::lock_guard<std::mutex> lock(outputSlots_->m);
        outputSlots_->list.clear();
    }
    {
        std::unique_lock<std::shared_mutex> lock(callMutex_);
        inputListeners_.clear();
        commands_.clear();
    }
    // then the plugins' own threads, then everything else they gave
    shutdown();
    tabs_.clear();
    menus_.clear();
    status_.clear();
    sections_.clear();
    windows_.clear();
    startHooks_.clear();
    shutdownHooks_.clear();
    hosts_.clear();
    for (const Library& lib : libraries_) {
        dlclose(lib.handle);
        bool stays = false;
        if (void* still = dlopen(lib.path.c_str(), RTLD_NOW | RTLD_NOLOAD)) {
            dlclose(still);
            stays = true;
        }
        // its memfd closes with it; one that stays keeps its descriptor, so the path it is known by never names the new build
        if (lib.memFd >= 0 && !stays) ::close(lib.memFd);
        if (stays) {
            LOG_INFO("Plugin %s stays in memory (built without -fno-gnu-unique?): its new build is loaded next to it", lib.id.c_str());
        }
    }
    libraries_.clear();
    records_.clear();
    shutDown_ = false;
    load(*ctx_, extra_, scanDefault_);
    start();
    LOG_INFO("Plugins: reloaded");
}

void PluginManager::draw(const Hook& h) {
    if (h.broken) return;
    ImGuiErrorRecoveryState state;
    ImGui::ErrorRecoveryStoreState(&state);
    auto broke = [&](const char* what) {
        h.broken = true;
        LOG_ERROR("Plugin %s: drawing %s threw (%s); it is not drawn again until the program is restarted", h.plugin.c_str(), h.name.empty() ? "its window" : h.name.c_str(), what);
        // close what the hook left open (windows, ids, styles ...) so the rest of the frame is drawn as usual
        ImGuiIO& io = ImGui::GetIO();
        const bool asserts = io.ConfigErrorRecoveryEnableAssert;
        io.ConfigErrorRecoveryEnableAssert = false;
        ImGui::ErrorRecoveryTryToRecoverState(&state);
        io.ConfigErrorRecoveryEnableAssert = asserts;
    };
    try {
        h.draw();
    } catch (const std::exception& e) {
        broke(e.what());
    } catch (...) {
        broke("unknown exception");
    }
}

namespace {
template <class F>
void guarded(const Hook& h, const char* what, F&& call) {
    if (h.broken) return;
    try {
        call();
    } catch (const std::exception& e) {
        h.broken = true;
        LOG_ERROR("Plugin %s: %s of its settings threw (%s); they are off until the program is restarted", h.plugin.c_str(), what, e.what());
    } catch (...) {
        h.broken = true;
        LOG_ERROR("Plugin %s: %s of its settings threw; they are off until the program is restarted", h.plugin.c_str(), what);
    }
}
}  // namespace

int PluginManager::changes(const Hook& h) {
    int n = 0;
    if (h.changes) guarded(h, "changes()", [&] { n = std::max(0, h.changes()); });
    return n;
}
bool PluginManager::canSave(const Hook& h) {
    bool ok = true;
    if (h.canSave) guarded(h, "canSave()", [&] { ok = h.canSave(); });
    return ok;
}
void PluginManager::save(const Hook& h) {
    if (h.save) guarded(h, "save()", h.save);
}
void PluginManager::revert(const Hook& h) {
    if (h.revert) guarded(h, "revert()", h.revert);
}

}  // namespace lr::plugin
