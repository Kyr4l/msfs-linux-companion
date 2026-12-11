// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// Drives the MCDU: on the desktop its own pages, with the simulator the aircraft's screen and keys. Its thread only exists while a unit is plugged in or
// the panel on the MCDU page is open, and sleeps until a key, a page refresh or a screen update is due.
#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "api/GameApi.hpp"
#include "desktop/AudioControl.hpp"
#include "desktop/DesktopLauncher.hpp"
#include "desktop/DesktopTypes.hpp"
#include "desktop/ProgressWatcher.hpp"
#include "mcdu/AvionicsPages.hpp"
#include "fcu/FcuApp.hpp"
#include "mcdu/McduApp.hpp"
#include "mcdu/McduPages.hpp"
#include "mcdu/McduProtocol.hpp"
#include "mcdu/McduSimLink.hpp"
#include "mcdu/ScreenMirror.hpp"
#include "mcdu/WeatherClient.hpp"

namespace lr::mcdu {

struct ServiceStatus {
    bool running = false;
    bool deviceOpen = false;
    std::string devicePath, seat, error;
    bool simMode = false, simScreen = false, sleeping = false;
    bool desktopInSim = false;  // MSFS runs but the switch key gave the unit to the desktop pages
    std::string owner;          // who has the screen: "MSFS", "Desktop" or a Game API program's name
    bool bindingKey = false;    // waiting for a key to bind (bindKey())
    int ambientPercent = -1;
    int screenLevelPercent = -1;  // the screen level sent last (Automatic included)
    int keysLevelPercent = -1, ledLevelPercent = -1;  // the key backlight and lamp levels sent last (0 while asleep); -1: no unit
    int brightnessOffset = 0;     // what BRT and DIM add to the screen level, in %
    uint64_t screensSent = 0;
    SideLabels sideLabels;  // what the side keys do on the page on screen
    LampState lamps{};      // in the order of kLamps
};

struct SimState {
    bool active = false;           // the simulator runs: the unit belongs to the aircraft
    std::string aircraft;          // shown while there is no screen
    std::string hEventPrefix;      // keys become H events <prefix><key>; empty: this aircraft's keys are not known
    bool simBridge = false;        // the aircraft has a SimBridge screen (the A32NX)
    bool iniBuildsKeys = false;    // the keys are the L: variables of the iniBuilds Airbuses
    bool wt21 = false;             // the CJ4: its FMC keys are H events (wt21KeyEvent), its screen is read off the pop-out
    bool g3000 = false;            // a G3000 with touch controllers (the Vision Jet): the avionics pages offer the GTCs instead of a G1000
    bool g3000Vertical = false;    // the ES-30: two vertical touch controllers (left, right) and traction batteries
    bool g1000Pad = false;         // a G1000 with its control pad (the Corvalis): the MCDU's letters can type into it
    bool hasLamps = false;         // the aircraft says which lamps are lit (iniBuilds: L:INI_FMC<n>_*)
    LampState lamps{};
    bool operator==(const SimState&) const = default;
};

class McduService final : private PageActions {
public:
    struct Hooks {
        std::function<void(const std::vector<int>&)> tapKeys;
        std::function<void(const std::string& hEvent)> fireHEvent;
        std::function<void(const std::string& code)> fireCode;  // calculator code
        // values read as calculator code (the avionics pages): the codes to keep reading ({} for none), the last value of one
        std::function<void(const std::vector<std::string>& codes)> watchCodes;
        std::function<std::optional<double>(const std::string& code)> readCode;
        // the GPS's previous and next waypoint names (text, which calculator code cannot return): asked only while F-PLN shows them
        std::function<void(bool)> wantWaypoints;
        std::function<std::pair<std::string, std::string>()> readWaypoints;
        // what the owner of the screen (a plugin's pages, a Game API program) shows on the FCU, when it changes: nullopt gives the
        // FCU back to the aircraft or the desktop
        std::function<void(const std::string& owner, const std::optional<fcu::AppView>& view)> fcuView;
    };

    explicit McduService(Hooks hooks);
    ~McduService() override;

    void configure(const desktop::McduConfig& cfg);  // a changed screen brightness also clears the BRT / DIM offset
    // The Game API whose programs can have the screen (set once, before the first device or panel; it outlives this service's thread).
    void setApi(api::GameApi* api) { api_ = api; }
    void notifyApi() { wake(); }  // the API changed something the screen may show
    // Pages of a plugin (Host::addMcduPages): listed in MCDU MENU under `name`. Any thread.
    void addApp(const std::string& name, std::shared_ptr<McduApp> app);
    // Takes them off again (a plugin being reloaded): when it returns, the MCDU's thread is not in them and never calls them again.
    void removeApp(const McduApp* app);
    void clearBrightnessOffset();
    void setDevice(const std::string& hidrawPath, uint16_t productId);  // "" when no unit is plugged in
    void setSim(const SimState& sim);
    void setPanelOpen(bool open);  // the on-screen panel of the MCDU page
    void pressKey(Key key);        // a key of that panel
    void fcuPress(fcu::Button b);  // an FCU button or knob click while the owner of the screen has the FCU (any thread)
    // Press-to-bind: the next key pressed on the unit or the panel (not BRT or DIM) is kept instead of acting; takeBoundKey()
    // gives its number once (from 1; 0 while there is none).
    void bindKey(bool on);
    int takeBoundKey();

    Screen screen() const;
    ServiceStatus status() const;

    // Learning the characters of an MCDU read off its pop-out (mcdu/GlyphLearn.hpp, mcdu/ScreenMirror.hpp).
    struct TypingLearn {
        bool running = false, failed = false;
        int step = 0, steps = 0;  // for a progress bar
        std::string status;       // what it does now, or how it ended
    };
    // Types the letters, digits and . / - into the scratchpad a row at a time, learns each row, clears it again. Only
    // scratchpad keys and CLR are pressed, and only as many CLR as characters it typed.
    void startTypingLearn();
    void cancelTypingLearn();  // stops after clearing what it typed
    TypingLearn typingLearn() const;
    std::string screenReading() const;  // the MCDU read off a pop-out now: "Airbus" (iniBuilds), "CJ4"; "" for none
    void holdPage() { mirror_.hold(); }
    void releasePage() { mirror_.release(); }
    bool heldRows(std::vector<std::u32string>& rows) const { return mirror_.heldRows(rows); }
    void learnPage(std::map<int, std::u32string> rows);  // the held page as it really reads
    void undoLearn() { mirror_.undoLearn(); }
    std::optional<LearnReport> takeLearnReport();  // nothing while the typing runs: it takes them
    SampleFileInfo sampleFile() const { return mirror_.sampleFile(); }
    // What the keys of the unit changed (the disk shown, the refresh rate ...; not BRT and DIM) goes into `cfg`; true when there was something.
    bool applyRuntimePrefs(desktop::McduConfig& cfg);
    void stop();

private:
    using Clock = std::chrono::steady_clock;
    void tapKeys(const std::vector<int>& keys) override;
    void media(desktop::MediaCommand command) override;
    void sleepScreen() override;
    void terminalInput(const std::string& bytes) override { terminal_.write(bytes); }
    void terminalRestart() override;
    bool runnerQuery(const std::string& text) override;
    bool openUrl(const std::string& url) override;
    void dismissTask(const std::string& key) override;
    void discord(const std::string& action) override;
    void updateDiscord(Clock::time_point now);  // ATC COMM: the call, and what became of the last key
    void noteRuntimePrefs();

    void updateThread();
    void wake();
    void run();
    void openDevice(const std::string& path);
    void closeDevice(const char* reason);
    bool write(const uint8_t* data, size_t size);
    void readDevice();
    void handleKey(Key key);
    void renderScreen(Clock::time_point now);
    void sendScreen(Clock::time_point now);
    void applyLights(bool force);
    void blankDevice();
    void applyFont();  // sends the chosen font when it is not the one the unit has
    void stepBrightness(bool up);  // BRT / DIM: one step of brightnessOffset_
    int screenBase(int& lowest) const;  // the screen level as set (manual or on its curve), and the lowest one allowed
    void typingStep(Clock::time_point now);  // the typing of startTypingLearn(), a step at a time
    bool keyWorks(Key key) const;            // the loaded aircraft has this key

    Hooks hooks_;
    mutable std::mutex m_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    int wakeFd_ = -1;

    // set by other threads, read by the service thread under m_
    desktop::McduConfig cfg_;
    bool cfgChanged_ = true;
    bool clearOffset_ = false;
    std::string wantedPath_;
    uint16_t productId_ = 0;
    SimState sim_;
    bool panelOpen_ = false;
    std::deque<Key> queuedKeys_;
    std::deque<fcu::Button> queuedFcu_;
    bool binding_ = false;
    Clock::time_point bindingSince_{};
    static constexpr auto kBindTimeout = std::chrono::seconds(20);
    int boundKey_ = 0;
    bool tryBind(Key key);  // a key while binding: kept (true), or BRT / DIM, which act as always
    Screen shown_;
    ServiceStatus status_;
    desktop::McduConfig runtimePrefs_;
    bool runtimeChanged_ = false;
    bool typingWanted_ = false, typingCancel_ = false;
    TypingLearn typingStatus_;

    // the service thread only
    PageHost pages_;
    SimLink link_;
    ScreenMirror mirror_;  // the iniBuilds Airbuses: the text read off their pop-out window
    bool mirrorShown_ = false;
    enum class TypePhase { Idle, Check, Press, WaitShown, WaitLearned, Settle, Clear, WaitCleared };
    struct Typing {
        TypePhase phase = TypePhase::Idle;
        std::vector<std::u32string> chunks;  // what is typed, a row at a time
        size_t chunk = 0, pressed = 0;
        int baseline = 0, clearCount = 0, stable = 0, added = 0;
        std::u32string lastRow;
        std::string failure;                 // set: say this once the scratchpad is clear again
        bool cancel = false;
        Clock::time_point next{}, deadline{};
    } typing_;
    AvionicsPages avionics_;  // an aircraft without an MCDU: the companion's own pages
    bool waypointsWanted_ = false;  // the F-PLN page asked the sim for the waypoint names
    bool avionicsWatched_ = false;
    bool avionicsMode() const;
    // Who has the screen: MSFS, a Game API program or the desktop pages, in that order of priority. The switch key goes through the
    // ones there are, in that order (MSFS, the programs in the order they connected, the desktop).
    enum class Owner { Sim, App, Plugin, Desktop };
    struct Mode {
        Owner owner = Owner::Desktop;
        int app = 0;  // Owner::App: the program's id in the API; Owner::Plugin: the pages' id
        std::string name;
        bool operator==(const Mode& o) const { return owner == o.owner && app == o.app; }
    };
    std::vector<Mode> modes() const;
    void setOwner(const Mode& m);
    void pickOwner(const Mode& m);  // picked by hand (switch key, MCDU MENU): what to go back to is forgotten
    void reconcileOwner(const std::vector<Mode>& before, const std::vector<Mode>& now);
    void cycleOwner();  // the switch key
    // What had the screen before MSFS or a program took it by itself, the last one on top: when that one goes away, the screen goes
    // back there (or to the desktop pages when nothing is noted). Emptied by a pick by hand; a few at most.
    std::vector<Mode> returnTo_;
    static constexpr size_t kMaxReturnTo = 8;
    void publishOwner();  // into status_, for the window
    bool switchable() const { return lastModes_.size() > 1; }
    void renderPrompt(Screen& s) const;
    void renderMenu(Screen& s) const;
    void menuKey(Key key);
    Owner owner_ = Owner::Desktop;
    int ownerApp_ = 0;
    std::vector<Mode> lastModes_;
    api::GameApi* api_ = nullptr;
    uint64_t apiVersion_ = 0;
    std::vector<api::Source> sources_;
    struct PluginPages {
        int id = 0;  // stays the same while the pages are there (Mode::app)
        std::string name;
        std::shared_ptr<McduApp> app;
    };
    std::vector<PluginPages> addedPages_;  // under m_: what addApp() was given
    uint64_t pagesVersion_ = 0, pagesSeen_ = 0;  // pagesVersion_ under m_
    int nextPagesId_ = 1;
    std::vector<PluginPages> pluginPages_;  // the service thread's copy
    std::string lostPages_;          // pages that had the screen when they were removed (a plugin reload): theirs again if they come back
    Clock::time_point lostUntil_{};
    std::mutex appsMutex_;  // held by the service thread while it may call plugin pages (every loop but its wait)
    McduApp* ownerPages() const;            // the plugin pages on screen, or nullptr
    // The plugin pages last told shown(true): the owner while a unit is plugged in or the panel is open. Kept in step by syncShown().
    McduApp* shownTo_ = nullptr;
    void syncShown(bool visible);
    void publishFcu(bool visible);  // the owner's FCU view to hooks_.fcuView, when it changed
    std::optional<fcu::AppView> fcuSent_;
    std::string fcuOwnerSent_;
    bool fcuSentValid_ = false;
    std::optional<api::PairRequest> prompt_;  // a program asks for access: on the screen (not over MSFS) until answered
    bool menuOpen_ = false;                   // MCDU MENU over a program's pages: the list of modes
    std::string toast_;                       // the mode switched to, a moment on the scratchpad row
    Clock::time_point toastUntil_{};
    // The aircraft has the unit: MSFS runs and the switch key has not given it to something else.
    bool simOwns() const { return activeSim_.active && owner_ == Owner::Sim; }
    bool desktopInSim() const { return activeSim_.active && owner_ == Owner::Desktop; }
    std::optional<Key> switchKey() const { return keyFromNumber(active_.switchKey); }
    SwitchKey switch_;
    SystemInfo systemInfo_;
    desktop::MediaControl mediaControl_;
    WeatherClient weather_;
    desktop::ProgressWatcher progress_;
    desktop::AudioControl audioControl_;
    Terminal terminal_;  // SEC F-PLN on the desktop: started when the page first shows, kept while the companion runs
    desktop::DiscordKeys discordKeys_;
    DiscordView discord_;
    std::string discordLabel_;  // the key on its way: MUTE, DEAFEN
    Clock::time_point nextDiscordCall_{}, discordStatusUntil_{};
    desktop::MediaInfo media_;           // the media page's player as last read
    Clock::time_point nextMediaMute_{};  // when to ask the sound server again whether that player is muted
    bool mediaMuted_ = false, mediaPcMuted_ = false, mediaShown_ = false;
    int mediaAppVolume_ = -1, mediaPcVolume_ = -1;
    std::string mediaSoundApp_;  // the player whose sound was read last
    Clock::time_point nextWeather_{};
    desktop::McduConfig active_;
    SimState activeSim_;
    int fd_ = -1;
    std::string openPath_;
    Clock::time_point retryOpenAt_{};
    KeyBits keysDown_;
    Screen desired_, sent_;
    bool sentValid_ = false;
    std::string fontSent_ = "built-in";  // the font the unit has now
    Clock::time_point nextSend_{}, nextRefresh_{}, nextSystem_{}, nextMedia_{}, lastKey_{};
    bool sleeping_ = false;
    int ambient_ = -1;
    int lastLevels_[3] = {-1, -1, -1};
    int screenShown_ = -1, keysShown_ = -1, ledsShown_ = -1;
    int brightnessOffset_ = 0;  // BRT / DIM, on top of the set level: never saved, 0 when the companion starts
    Clock::time_point holdStart_{}, nextRepeat_{};  // BRT / DIM held down
    Clock::time_point clrLongAt_{};  // the CJ4: CLR held until then clears the whole scratchpad (CLR_LONG); {} when not held
    LampState lastLamps_{};
    bool lampsValid_ = false;
};

}  // namespace lr::mcdu
