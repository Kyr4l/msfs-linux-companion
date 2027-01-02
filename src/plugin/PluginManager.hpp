// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// Finds the plugins, loads them and keeps what they registered (see Plugin.hpp for the plugin's side, docs/PLUGINS.md for the folders).
//
// A plugin is a folder (or a single .so file). In the folder: at most one library (*.so) exporting companion_plugin_info() and
// companion_plugin_load(), and / or a data/ folder with catalogs, guides and keypads, read like the program's own data. A folder with only
// data/ is a plugin too (an aircraft without code); its id is the folder name, or "id" in an optional plugin.json.
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <vector>

#include "plugin/Plugin.hpp"

namespace lr::plugin {

enum class PluginState { Loaded, Disabled, Failed };

struct PluginRecord {
    std::string id, name, version, description, builtFor;
    std::string folder;   // the plugin's folder
    std::string library;  // the .so, or empty for a data-only plugin
    bool hasData = false;
    PluginState state = PluginState::Failed;
    std::string error;    // why it failed
};

struct Hook {
    std::string plugin;  // id of the plugin that registered it
    std::string name;    // tab / menu / section title, or a command's full name "<id>.<name>"
    std::string label;   // commands
    std::function<void()> draw;
    std::function<int()> changes = {};      // a settings page under the page's own Save (SettingsPage), else empty
    std::function<bool()> canSave = {};
    std::function<void()> save = {}, revert = {};
    mutable bool broken = false;  // it threw: not called again
};

struct Command {
    std::string plugin, name, label;
    std::function<void(double)> run;
};

class PluginManager {
public:
    PluginManager();
    ~PluginManager();

    // Looks for plugins in the user's folder ($XDG_CONFIG_HOME/msfs-linux-companion/plugins), the installed one
    // (<prefix>/lib/msfs-linux-companion/plugins) and the folders of MSFS_LINUX_COMPANION_PLUGIN_PATH (colon separated), plus `extra`
    // (--plugin). With `scanDefault` false (--no-plugins, or a test run) only the last two. Each one is loaded unless its id is in
    // ctx.settings.disabledPlugins. Call once, before the threads start.
    void load(app::AppContext& ctx, const std::vector<std::string>& extra, bool scanDefault);
    std::vector<std::string> dataDirs() const;  // the data/ folders of the loaded plugins
    void start();     // the onStart hooks
    void shutdown();  // the onShutdown hooks, last loaded first (once)

    // Loading the plugins again without restarting the program (Settings > Plugins, --reload-plugins): everything they registered is
    // taken off, their shutdown hooks run, the libraries are closed, then the folders are read again and the start hooks run.
    // A vibration rule a plugin did not have at the first start needs a restart (the Vibration tab's list is fixed).
    void requestReload() { reloadWanted_ = true; }  // any thread
    bool takeReloadRequest() { return reloadWanted_.exchange(false); }
    void reload();  // the main thread, between two frames

    const std::vector<PluginRecord>& plugins() const { return records_; }
    const std::vector<Hook>& tabs() const { return tabs_; }
    const std::vector<Hook>& menus() const { return menus_; }
    const std::vector<Hook>& statusItems() const { return status_; }
    const std::vector<Hook>& settingsSections() const { return sections_; }
    const std::vector<Hook>& windows() const { return windows_; }
    const std::vector<Command>& commands() const { return commands_; }
    const Command* findCommand(const std::string& name) const;

    // Called by the binding engine for an action of the kind Plugin. False when there is no such command.
    bool runCommand(const std::string& name, double value, const std::string& origin) const;
    void onInput(const input::InputEvent& ev) const;  // input thread
    // Calls a draw hook; one that throws is logged, the ImGui state is put back, and it is not called again.
    static void draw(const Hook& h);
    // The settings pages' other calls, guarded the same way.
    static int changes(const Hook& h);
    static bool canSave(const Hook& h);
    static void save(const Hook& h);
    static void revert(const Hook& h);

private:
    class HostImpl;
    friend class HostImpl;
    void loadOne(app::AppContext& ctx, const std::string& folder, const std::string& library, bool ownFolder);
    void attachRule(app::AppContext& ctx, const std::string& plugin, haptics::ExtraRule rule);
    void attachOutput(app::AppContext& ctx, const std::string& plugin, std::function<void(const HapticsFrame&)> output);
    // The library read into memory (a sealed memfd): its descriptor, or -1 when that is not possible.
    static int memoryCopy(const std::string& library);
    std::vector<PluginRecord> records_;
    std::vector<std::unique_ptr<HostImpl>> hosts_;
    std::vector<Hook> tabs_, menus_, status_, sections_, windows_;
    std::vector<Command> commands_;
    std::vector<std::pair<std::string, std::function<void(const input::InputEvent&)>>> inputListeners_;
    std::vector<std::pair<std::string, std::function<void()>>> startHooks_, shutdownHooks_;
    bool shutDown_ = false;

    struct Library {
        std::string id, path;
        void* handle = nullptr;
        int memFd = -1;  // the memfd the library was loaded from: open while the library is, so that no other file gets its path
    };
    std::vector<Library> libraries_;  // loaded and started: closed again by reload()
    app::AppContext* ctx_ = nullptr;
    std::vector<std::string> extra_;
    bool scanDefault_ = false, loadedOnce_ = false;
    std::atomic<bool> reloadWanted_{false};
    mutable std::shared_mutex callMutex_;  // commands_ and inputListeners_: the input thread calls them while reload() may change them
    std::vector<std::pair<std::string, std::shared_ptr<mcdu::McduApp>>> mcduPages_;
    // The vibration engine keeps what it was given at the start: each rule, and all the outputs together, go through a slot reload() empties.
    struct RuleSlot {
        std::mutex m;
        std::function<float(const sim::Telemetry&)> fn;
    };
    std::map<std::string, std::shared_ptr<RuleSlot>> ruleSlots_;  // "<plugin>/<rule id>"
    struct OutputSlots {
        std::mutex m;
        std::vector<std::pair<std::string, std::function<void(const HapticsFrame&)>>> list;
    };
    std::shared_ptr<OutputSlots> outputSlots_;
};

}  // namespace lr::plugin
