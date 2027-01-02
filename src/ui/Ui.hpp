// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
#include <atomic>
#include <deque>
#include <filesystem>
#include <future>
#include <map>
#include <optional>
#include <set>
// Dear ImGui front-end. Everything here runs on the main (GLFW) thread.
#include <memory>
#include <functional>
#include <string>
#include <vector>

#include "app/Catalog.hpp"
#include "app/CockpitWatch.hpp"
#include "app/Guide.hpp"
#include "app/LeverZones.hpp"
#include "app/MsfsControls.hpp"
#include "app/Keypad.hpp"
#include "app/DynamicLights.hpp"
#include "app/Lights.hpp"
#include "app/Engine.hpp"
#include "app/Profile.hpp"
#include "app/SimPackages.hpp"
#include "fcu/FcuAircraft.hpp"
#include "fcu/FcuMapping.hpp"
#include "haptics/Haptics.hpp"
#include "haptics/WinwingHid.hpp"
#include "input/Evdev.hpp"
#include "sim/SimBridge.hpp"
#include "util/Log.hpp"

namespace lr::plugin { class PluginManager; struct PluginRecord; }
namespace lr::desktop { class DesktopService; }

namespace lr::app {

// The keys a binding or an MCDU shortcut can press.
struct ShortcutKeyChoice {
    const char* label;
    int code;
};
const std::vector<ShortcutKeyChoice>& shortcutKeyChoices();

struct AppContext {
    Settings settings;
    std::string configPath;
    CatalogSet catalogs;  // one per aircraft: data/*_catalog.json, what the sim reported, and the standard events
    std::deque<Guide> guides;               // data/*_guide.json
    std::vector<LeverRecipe> leverRecipes;  // data/*levers.json, then the user's own <config>/my_levers.json (userMade)
    std::string userLeverRecipesPath() const;
    KeypadSet keypads;                      // data/*_keypads.json: the keyboards the guides point at
    std::vector<GuideProbe> guideProbes;    // what the open guide page wants read from the sim
    const Guide* guideFor(const std::string& aircraft) const;
    void refreshWatches();                  // the profile's L: vars / input events plus the open guide page's probes
    sim::SimBridge& bridge;
    Engine& engine;
    input::InputManager& input;
    haptics::HapticsEngine& haptics;
    haptics::WinwingHidManager& winwing;
    plugin::PluginManager* plugins = nullptr;  // what the plugins added (tabs, menus, commands ...); set by main()
    desktop::DesktopService* desktop = nullptr;  // desktop controls and the MCDU; set by main()
    void pushDesktopConfig();
    std::optional<desktop::GamepadConfig> gamepadPreview;  // the Gamepad page's unsaved edits: the pad runs them while they exist
    // What the HOTAS drives: MSFS (its bindings) while the sim runs; the desktop controls, the virtual pad or nothing while it does not.
    enum class Hotas { Off, Msfs, Desktop, Gamepad };
    bool simRunning() const;
    Hotas hotas() const;
    void setHotas(Hotas h);  // a choice that does not fit (Desktop while MSFS runs) does nothing
    void useGamepadProfile(const std::string& name);
    bool dirty = false;
    std::string startTab;  // --tab NAME: tab selected on the first frame
    int startEditBinding = -1;  // --edit-binding N: the editor opens on binding N of the active profile
    bool quitRequested = false;
    std::string lastSaveError;

    AppContext(sim::SimBridge& b, Engine& e, input::InputManager& i, haptics::HapticsEngine& h, haptics::WinwingHidManager& w)
        : bridge(b), engine(e), input(i), haptics(h), winwing(w), lights(std::make_unique<DynamicLights>(b, w)) {
        lights->setHoldingSource([&e] { return e.holding(); });  // the engine outlives the lights (main)
    }
    // Dynamic lights: the lights of the active profile's bound buttons follow the sim (app/DynamicLights.hpp)
    std::unique_ptr<DynamicLights> lights;
    std::vector<LightDevice> lightDevices;  // data/*_lights.json, read once
    bool lightDevicesLoaded = false;
    std::string pushedLights_;
    std::vector<LightProfile> lightProfilesCache_;  // light-profiles.json, read again only when the file changed
    std::filesystem::file_time_type lightProfilesStamp_{};
    void pushLights();
    // The light of a binding's button: the device and the key it is (nullptr / -1 when the button has no light).
    const LightDevice* lightKeyFor(const Binding& b, int& keyIndex);
    // Range the first sim event of an axis binding expects (catalog first, then the name), if it is an axis event.
    bool suggestedAxisRange(const Binding& b, double& lo, double& hi) const;
    int fixAxisRanges(Profile& p);              // applies the suggestion to every wrong binding, returns how many
    void warnAxisRanges() const;                // log one line per wrong binding (startup)
    const Catalog* catalogFor(const std::string& aircraft) const;  // exact match, else the standard events, else the first
    void loadLiveCaches();                                          // ~/.config/msfs-linux-companion/live/*.json from earlier sessions
    void syncLive();                                                // folds the sim's current lists into the catalog, saves the cache
    // When the loaded aircraft changes and the active profile is not made for it: the first profile with "switch automatically" that is.
    void autoSwitchProfile();
    // After a device was plugged or unplugged: moves the bindings of a device that now reports another name (app/Profile.hpp)
    void adoptRenamedDevices();
    int devicesScanSeen = -1;
    std::string autoSwitchSeen;  // the aircraft the last check was for
    std::string autoSwitchedTo;  // the profile the last automatic switch chose (Home says "switched automatically")
    std::vector<MsfsControlProfile> msfsProfiles;  // the sim's own control profiles (app/MsfsControls.hpp), read when first needed
    bool msfsProfilesRead = false;
    void forgetLive(const std::string& aircraft);
    // An aircraft without a hand-made catalog: labels its controls from their names and its package's tooltips, and makes a guide from
    // its package's checklist when there is one (app/AutoCatalog.hpp)
    void autoLabel(const std::string& aircraft);
    std::optional<std::vector<std::string>> packageRoots;                    // found on first use (app/SimPackages.hpp)
    std::map<std::string, std::shared_ptr<const PackageText>> packageTexts;  // by aircraft key; null when the package was not found
    uint64_t liveSeen = ~0ull;
    std::string pushedFingerprint_;  // what the engine was last given (see engineFingerprint)
    void pushProfileToEngine();
    void pushHapticsConfig();
    void markDirty();
    bool save();
};

class Ui {
public:
    explicit Ui(AppContext& ctx);
    const std::string& settingsPage() const { return settingsPage_; }  // kept with the window, to open there the next time
    void setSettingsPage(const std::string& page) { if (!page.empty()) settingsPage_ = page; }
    void draw();
    void closing();  // the window goes away: nothing it asked the simulator for stays running

private:
    void drawMenuBar();
    void drawStatusBar();
    // the page shown: a built-in one by name ("Bindings"), or a plugin's tab (pagePlugin_ = its plugin id)
    std::string page_ = "Home", pagePlugin_;
    void drawHomeTab();      // status, "bind a control", what needs a look
    void drawRail();         // the pages, as icons down the left
    void drawTopBar();       // the brand, the state of everything, the profile, the bindings switch
    std::vector<DoubleBinding> doubleBindings();             // buttons the sim's own control profile also binds
    void drawBindingsTab();
    void drawProfilesTab();  // every profile in a table: its aircraft, the automatic switch, its theme
    void drawDevicesTab();
    void drawCatalogTab();
    void drawCockpitFinder();  // on the Catalog page: which input event is the control I just clicked in the cockpit?
    void stopCockpitWatch();
    void drawGuidesTab();
    void drawGuideNode(const Guide& g, const Catalog* cat);
    void drawGuideCard(const Catalog& cat, const std::vector<int>& targets);
    void drawKeypad(const Keypad& pad, const std::vector<std::string>& sequence);
    std::optional<double> readProbe(const GuideProbe& p) const;
    void drawLogTab();
    void drawSettingsTab();
    void drawPluginsSection();
    void drawGeneralSettings();
    void drawConnectionSection();
    void drawAboutSection();
    void drawSettingsNav();
    void drawPluginPage(const std::string& id);
    void drawPluginSwitch(const plugin::PluginRecord& r, bool onPage);
    void savePage();
    std::string settingsPage_ = "general";  // "general", "connections", "plugins" (the installed ones), "about" or "plugin:<id>"
    int pageChanges(const std::string& page) const;
    bool pageValid(const std::string& page) const;
    // The Settings page: edited here (the look shows at once while the page is shown), changed ones framed, kept by one Save
    struct SettingsDraft {
        double uiScale = 1.0;
        desktop::TrayIcon trayIcon = desktop::TrayIcon::Colour;
        std::string uiTheme, uiDensity;
        int idleFps = 4;
        bool themeFromProfile = false;
        std::string host;
        int port = 0;
        bool autoConnect = true;
        std::vector<std::string> disabledPlugins;  // sorted
        std::vector<std::string> hiddenTabs;       // sorted
        bool allPanelTabs = false;
        desktop::DiscordConfig discord;
        bool operator==(const SettingsDraft&) const = default;
    };
    SettingsDraft settingsDraft_, settingsBase_;
    bool settingsInit_ = false, settingsDrawn_ = false, settingsShownLastFrame_ = false;
    SettingsDraft settingsFromSaved() const;
    int settingsChanges() const;
    void drawGameApiSection();
    void syncApiDraft();
    void drawDiscordSection();
    int apiChanges() const;
    api::ApiConfig apiDraft_, apiBase_;
    bool apiInit_ = false;
    std::vector<std::string> apiRemoved_;  // apps to remove on Save, by name
    std::string apiConfirmRemove_;
    void drawVibrationTab();
    // The Vibration page's settings: edited here (felt at once while the page is shown), kept by its Save
    haptics::HapticsConfig vibDraft_, vibBase_;
    bool vibInit_ = false, vibDrawn_ = false, vibPreview_ = false;
    int vibChanges() const;
    void drawDesktopTab();   // joystick to mouse and keyboard while the simulator is not running
    void drawGamepadTab();   // the HOTAS as a virtual Xbox pad (desktop/Gamepad.hpp)
    void drawGamepadToolbar();
    std::string padSourceText(const input::InputId& id) const;
    void padForAll(const std::function<void(desktop::GamepadConfig&)>& fn);
    desktop::GamepadConfig padDraft_, padBase_;  // the profiles as edited on the page / as saved
    bool padInit_ = false, padDrawn_ = false, padRenameFocus_ = false, padLearnHint_ = false;
    int padSel_ = 0;        // the part of the pad picked (UiGamepad.cpp)
    int padLearn_ = -1;     // the control waiting for an input, -1 none
    int padRenaming_ = -1;  // the profile being renamed
    std::string padRenameText_, padDeleteName_;
    // the toolbars right of the page titles (Ui.cpp)
    void drawBindingsToolbar();
    std::string bindingsPopup_;  // a popup of the Bindings page the toolbar asked for
    void drawProfilesToolbar();
    void drawDevicesToolbar();
    void drawGuidesToolbar();
    const Guide* currentGuide();  // the guide shown: the one picked, else the active profile's
    void drawCatalogToolbar();
    void drawVibrationToolbar();
    void drawDesktopToolbar();
    void drawLogToolbar();
    std::map<std::string, float> toolbarWidth_;  // by page, as drawn at the last frame
    void drawPanelsTab();    // EFIS: a tab per WINCTRL panel (MCDU, FCU), their settings saved together
    void drawMcduTab();      // the WINCTRL MCDU and a panel on screen
    void drawFcuTab();       // the WINCTRL FCU and a picture of it
    void drawFcuPicture(float width);
    void drawX52Tab();       // the Saitek X52: its MFD's pages, clock and LEDs (UiX52.cpp)
    static int x52Changes(const desktop::X52Config& a, const desktop::X52Config& b);  // settings that differ (UiX52.cpp)
    // EFIS › FCU › Mapping (UiFcuMapping.cpp): the active profile's FCU readings and FCU bindings, kept by the EFIS page's Save
    static constexpr int kFcuMappingTab = 1;
    void drawFcuMapping();
    void drawFcuPartEditor(fcu::AircraftKind kind, bool connected);
    void syncFcuMapping();  // the profile's mapping, taken in when it changed and nothing is being edited
    int fcuMappingChanges() const;
    bool fcuButtonChanged(int code) const;
    bool fcuReadingChanged(const std::string& part) const;
    void saveFcuMapping();
    void revertFcuMapping();
    void openFcuPart(const std::string& part);  // the Mapping tab with this part selected (a binding of the FCU on the Bindings page)
    void watchFcuMapping(const std::vector<std::string>& shown);
    void stopFcuMappingWatch();
    void startFcuLearn();
    void updateFcuLearn();
    void previewPanels();    // the services run the EFIS page's edits from now on
    void drawLightsTab();    // the lights of the devices that have a data/*_lights.json: stored colours and settings, live levels, profiles
    struct LightsRead {
        std::string key;                             // the device read
        std::vector<std::vector<LightRgb>> states;   // per state, per LED
        std::vector<int> settings;                   // per stored setting, its byte (-1: not read)
        std::string error;
    };
    struct LightLevelState {
        int percent = -1;  // the value wanted on the device live, 0..255 (-1: none)
        int sent = -1;     // what the device was last sent
    };
    std::vector<int> lightPending_;                  // per stored setting: the value it will be saved as (-1: unchanged)
    std::vector<std::vector<std::optional<LightRgb>>> lightColorEdits_;  // per state, per LED: the colour it will be saved as
    std::string lightLevelsKey_;                     // the device the edits and sliders belong to
    std::vector<LightLevelState> lightLevels_;
    std::future<void> lightLevelSending_;            // one light command at a time, off the UI thread (it waits up to 150 ms for the echo)
    std::future<std::string> lightSaving_;           // a save to the device, off the UI thread; "" when it worked, else what went wrong
    std::string lightSaveResult_;
    std::string lightSaveKey_;                       // the device the save is for
    bool lightSaveColors_ = false;                   // the save running (or last run) wrote colours
    std::shared_ptr<std::atomic<int>> lightSaveDone_, lightSaveTotal_;  // the save's progress: requests to the device done, planned
    std::future<std::string> lightRestarting_;       // a device restart, off the UI thread; "" when it went out
    std::string lightRestartKey_;
    // after a restart the device needs a few seconds before it answers: the first read waits, a failed one is tried again until then
    std::chrono::steady_clock::time_point lightWaitUntil_{}, lightNextRead_{};
    void startLightRestart(const std::string& key);
    // Live preview: while colours are being edited, the device shows them live (light mode 3, nothing stored). It ends when the edits
    // are gone (Discard, Save) or the page is left: the mode read before is written back and the stored colours show again. After a
    // save the device would still show its old colours until it restarts, so the saved ones are kept live instead ("hold").
    struct LightLive {
        std::string key;                                   // the device in live mode ("" none)
        int device = 0, family = 0;
        int originalMode = -1;                             // written back at the end
        std::vector<std::optional<LightRgb>> shown;        // what the device shows live, per LED
        bool hold = false;
    };
    struct LightLiveResult {
        bool ok = false, ended = false;
        int originalMode = -1;
        std::vector<std::optional<LightRgb>> shown;
    };
    LightLive lightLive_;
    std::future<LightLiveResult> lightLiveTask_;
    std::chrono::steady_clock::time_point lightLiveNext_{};
    std::string lightLiveError_;
    int lightsDrawnFrame_ = -1;
    void drawLightPicture(const LightDevice& dev, const std::function<std::optional<LightRgb>(int)>& colorOf, float picW, float picH);
    void drawLightsDynamic(const LightDevice& dev, const std::string& key, bool usable);
    // a light with a level only, its conditions and patterns: the stick's (dev), or the X52's LEDs (dev null, key kX52LightsKey)
    void drawLightsLevel(const LightDevice* dev, const std::string& key);
    std::string lightLevelKey_;                // the device and scope the edits below belong to
    LevelLights lightLevelEdit_;
    int lightLevelScope_ = 0;                  // 0 all profiles, 1 this profile only
    bool lightLevelDirty_ = false;
    const Catalog* lightKnownCatalog_ = nullptr;  // the variable suggestions of the Dynamic tab, built once per catalog revision
    unsigned lightKnownRev_ = ~0u;
    std::vector<std::string> lightKnown_;
    int lightTab_ = 0;                         // 0 Colours, 1 Dynamic
    int lightDynKey_ = 0;                      // the key picked on the Dynamic tab
    int lightDynBinding_ = -1;                 // the binding its edits belong to
    std::optional<BindingLight> lightDynEdit_;  // the light being edited (nullopt: none)
    bool lightDynDirty_ = false;
    struct LightChip { std::string key; size_t index = 0; LightRgb colour; std::chrono::steady_clock::time_point until{}; };
    LightChip lightChip_;                      // a state's colour shown on the device for a moment (Dynamic tab)
    std::string lightEditingKey_;              // the device the dynamic lights were told is being previewed
    void syncLightEditing();
    void pollLightLive();
    void endLightLive();
    void updateLightLive(const LightDevice& dev, const std::string& key, bool usable);
public:
    void lightsTick();  // each frame: the preview ends when the Lights page is no longer shown
    ~Ui();
private:
    std::vector<LightProfile> lightProfiles_;
    bool lightProfilesLoaded_ = false;
    char lightProfileName_[64] = "";
    char lightProfileRename_[64] = "";
    std::string lightProfileNote_;                   // what the last profile action did, or why it failed
    size_t lightProfileDelete_ = 0;                  // the profile the Delete question is about
    void drawLightSettings(const LightDevice& dev, const std::string& key, bool usable);
    void drawLightSaveRow(const LightDevice& dev, const std::string& key, bool usable);
    void drawLightLive(const LightDevice& dev, const std::string& key, bool usable);
    void drawLightProfiles(const LightDevice& dev, const std::string& key);
    void sendLightLevel(const LightDevice& dev, const std::string& key, size_t level, int value, bool usable);
    const std::vector<LightRgb>* lightStoredColors(const std::string& key, size_t state) const;
    void startLightSave(const std::string& key, const std::vector<std::pair<LightSetting, int>>& changes, const LightDevice& dev,
                        const std::vector<haptics::WinwingHidManager::ConfigWord>& colorWords);
    std::vector<LightDevice> lightDevices_;
    bool lightsLoaded_ = false;
    size_t lightDevice_ = 0, lightState_ = 1;
    bool lightX52_ = false;                          // the Saitek X52 is shown (it has no light file)
    int lightSelected_ = 0;                          // LED id shown in detail
    std::future<LightsRead> lightsReading_;          // a read runs off the UI thread (up to 36 requests to the device)
    std::optional<LightsRead> lightsRead_;
    void drawMcduPanel(float width);
    void drawMcduLearn();     // "Screen reading": the samples of an MCDU read off its pop-out, Learn font, Fix page, Undo
    void drawMcduFixPage();   // the Fix page window: the kept page as a grid of characters to correct
    struct McduFix {
        bool open = false, rowsIn = false, waiting = false;
        double openedAt = 0;
        std::vector<std::u32string> read, now;  // as the reader saw the kept page; as corrected
        int row = -1, col = 0;                  // the cell typed into
        std::string result;
        bool resultOk = true;
    } mcduFix_;
    enum class McduAsked { None, Undo, Page } mcduAsked_ = McduAsked::None;  // what the next learning report answers
    std::string mcduLearnResult_;  // under the section: the last Undo or Learn font
    bool mcduLearnResultOk_ = true;
    bool mcduTypingSeen_ = false;  // Learn font was running at the last frame
    void listenForDesktopInput();
    bool mcduPanelDrawn_ = false, fcuPanelDrawn_ = false, panelsDrawn_ = false;
    int panelTab_ = 0, mcduSub_ = 0, fcuSub_ = 0;   // the EFIS page's panel tab and each panel's settings tab
    bool panelLinked_ = false;                      // panelTab_ was opened by a link: shown though its panel is unplugged
    // The EFIS page's settings: edited here (the panels run them while the page is shown), kept by Save, undone by Revert
    desktop::McduConfig mcduDraft_, mcduBase_;
    desktop::FcuConfig fcuDraft_, fcuBase_;
    desktop::X52Config x52Draft_, x52Base_;
    int x52Sub_ = 0;
    bool panelsInit_ = false, panelsPreview_ = false;  // the services run the edits (not the saved settings)
    float fcuKnobDrag_ = 0;                            // mouse travel not yet turned into knob steps
    std::string fcuPart_;                              // Mapping: the selected part ("spd", "ap1", "hdg_push" ...)
    bool fcuMapDrawn_ = false;                         // the Mapping tab was drawn this frame (a click on the picture selects a part)
    bool fcuPickMode_ = false;                         // ... and at the frame before: the picture is drawn before the tab
    std::string fcuMapProfile_;                        // the profile the edits below belong to
    fcu::Readings fcuReadDraft_, fcuReadBase_;
    std::vector<Binding> fcuBindDraft_, fcuBindBase_;  // the profile's bindings of the FCU's buttons
    bool fcuMapInit_ = false;
    std::vector<std::string> fcuMapWatched_;           // what the tab asks the bridge to read (owner "fcu-map")
    std::vector<std::string> fcuLvarList_;             // Browse: the aircraft's L: vars, copied when it opens
    std::string fcuBrowseFilter_, fcuLearnFilter_;
    struct FcuLearn {
        bool on = false;
        std::string part;      // the part it runs for
        double startedAt = 0;  // ImGui time
        std::vector<std::string> codes;
        bool lvarsKnown = false;
        size_t lvarsTotal = 0, lvarsMatching = 0, lvarsWatched = 0;
        std::map<std::string, double> last;  // each code's value seen last
        std::set<std::string> noisy;         // changed in the quiet seconds at the start: hidden
        struct Hit {
            std::string code;
            std::vector<double> values;  // the value before, then each new one (the last few)
        };
        std::vector<Hit> hits;  // the newest change first, a few dozen at most
    } fcuLearn_;
    bool fcuBinding_ = false;                          // the FCU's switch button waits for a press
    int mcduCurve_ = 0, mcduCurveDrag_ = -1, fcuCurve_ = 0, fcuCurveDrag_ = -1;  // the brightness curve picked on the MCDU page, the point being dragged
    std::string desktopImportPath_, desktopImportError_;
    std::vector<std::string> desktopImportNotes_;
    bool desktopImportDone_ = false, desktopListening_ = false, desktopShowAll_ = false, desktopHasSelection_ = false;
    std::vector<input::DeviceSnapshot> desktopBaseline_;
    std::string desktopDevice_;     // the device listed on the Desktop page
    input::InputId desktopSelected_;
    void drawDesktopList(float width);
    void drawDesktopAxis(const input::InputId& axis);
    void drawDesktopButton(const input::InputId& button);
    void drawBindingEditor();
    void drawActionList(const char* id, std::vector<Action>& actions, int listIndex);
    void drawCatalogBrowser(const char* id, bool pickMode);
    void openEditor(int bindingIndex);
    void openEditorWith(std::vector<Action> press, const std::string& label);  // a new binding that does this; its button or axis is chosen next
    void openEditorCopy(int bindingIndex);  // a new binding with everything the given one does; its button or axis is chosen next
    bool bindingMatches(const Binding& b, const std::vector<std::string>& words) const;  // the filter box of the Bindings tab
    std::string deviceDisplayName(const std::string& key) const;
    bool inputIsPressed(const input::InputId& id) const;
    float axisNow(const input::InputId& id) const;  // live position 0..1 of an axis input, or -1 when the device is absent
    std::string editionCaveat(const std::string& aircraftId, bool guide) const;  // shown when connected to MSFS 2024 and the data was made on MSFS 2020
    void drawAxisOptions();
    void drawAxisTargetPicker();  // quick setup: one of the flight controls every aircraft has, with its range
    void drawDetentOptions();  // lever with gates: calibration state, range, stages, presets
    void drawLeverRecipes(const AxisCalibration* cal);  // recipe cards, "changed since the recipe", save as recipe
    void drawCutoffZone();     // what the cut-off zone does: nothing, reverse thrust, custom actions
    // The output of a lever over its travel, with the zones, the stages (dragged to move them) and the live position; true when a stage moved.
    bool drawLeverGraph(AxisDetents& d, const AxisCalibration& cal, float now, float width, float height);
    int leverDrag_ = -1;  // the stage being dragged in the lever graph
    void drawGateBar(const AxisCalibration& cal, float now, float width, const bool* gateSet = nullptr);  // the zones of a calibrated lever with its live position
    Engine::GateState gateStateNow(const AxisCalibration& cal) const;  // which gate buttons of a calibrated lever are closed right now
    void openCalibration(const input::InputId& axis);
    void drawCalibrationWizard();
    std::vector<Action>& catalogTargetList();  // the draft list the catalog picker adds to

    AppContext& ctx_;
    std::vector<input::DeviceSnapshot> devices_;
    sim::SimStatus status_;

    // binding editor state
    bool editorOpen_ = false;
    bool homeListening_ = false;  // Home's "bind a control" waits for a press
    int pendingSelect_ = -2;      // a row clicked while the open binding had unsaved changes (-2: none)
    bool draftChanged() const;    // the open binding differs from what is saved
    void saveDraft();             // writes the open binding into the profile and keeps it open
    void selectBinding(int index);  // opens it in the inspector, asking first when the open one has changes
    std::string bindingsFilter_;  // the Bindings list shows only: "" all, "twice"
    int editIndex_ = -1;      // the binding being edited, or -1 for a new one
    int insertAt_ = -1;       // where a new binding goes in the list (a copy goes right after its original); -1 = the end
    bool draftIsCopy_ = false;
    Binding draft_;
    Binding* pickDraft_ = nullptr;  // while another editor (EFIS › FCU › Mapping) draws its action lists: where "From catalog" adds
    Binding& pickDraft() { return pickDraft_ ? *pickDraft_ : draft_; }
    bool cutoffCustom_ = false;        // the cut-off zone was set to "Custom actions" (its lists may still be empty)
    int recipeEngine_ = 0;             // the engine the recipes fill in ({n}); 0 = from the binding
    std::string newRecipeTitle_;
    std::string sharedText_;           // the reverse zone's "Shared with levers" field while typed in
    bool sharedEditing_ = false;
    std::string bindingFilter_;  // Bindings tab: only the rows with all of these words

    // cockpit tab
    CockpitWatch cockpit_;
    uint64_t cockpitSerial_ = 0;       // the last change of the bridge that was taken over
    bool cockpitShowNoisy_ = false;
    bool cockpitOpen_ = false;         // "Find by clicking" is on (the Catalog page)
    bool cockpitDrawn_ = false;        // the tab was drawn in this frame: watching ends when it is not
    // 0 = press, 1 = release, 2 / 3 = enters / leaves the cut-off zone, 4 / 5 = enters / leaves the afterburner zone
    int catalogTarget_ = 0;
    bool catalogPopupOpen_[6] = {false, false, false, false, false, false};  // one per list
    static const char* catalogTargetName(int target);

    // axis calibration wizard (gates of a lever)
    bool calOpen_ = false, calJustOpened_ = false, calWasEnabled_ = true;
    input::InputId calAxis_;
    AxisCalibration calDraft_;
    bool calSet_[4] = {false, false, false, false};  // which gates the user has pointed out in this run of the wizard
    int calListening_ = -1;                          // the gate whose button is being listened for (0 cut-off .. 3 afterburner), or -1
    int calSig_ = 0;                                 // the gate buttons the engine is learning positions for
    std::string calMessage_;

    // catalog panel view: the catalog regrouped into panels (cards) of controls, rebuilt when the catalog changes
    enum class CatalogView { List, Panels };
    struct PanelGroup {
        std::string function;
        std::vector<int> entries;  // indices into Catalog::entries
        int preferred = -1;        // entry used when the control is clicked
        int style = 0;             // 0 button, 1 knob, 2 selector
    };
    struct PanelCard {
        std::string region, section, reference;
        std::vector<PanelGroup> groups;
    };
    struct PanelModel {
        const Catalog* cat = nullptr;
        size_t entryCount = 0;
        unsigned revision = 0;
        std::vector<std::string> regions;  // in order of first appearance
        std::vector<PanelCard> cards;
    };
    CatalogView catalogView_ = CatalogView::Panels;
    PanelModel panelModel_;
    void rebuildPanelModel(const Catalog& cat);
    void drawPanelsView(const Catalog& cat, bool pickMode, const std::vector<std::string>& words, float reserveBelow);

    // catalog state
    std::string viewAircraft_;  // catalog tab: aircraft being browsed; empty = follow the active profile
    const Catalog& currentCatalog() const;
    const Catalog& pickerCatalog() const;  // the active profile's aircraft
    std::string detectAircraft(const std::string& cfgPath) const;  // "A32NX"/"A380X" from the loaded .cfg path, or empty
    std::string uniqueProfileName(const std::string& wanted) const;
    std::string newProfileAircraft_ = kDefaultAircraft;
    std::string catalogFilter_;
    int catalogSelected_ = -1;
    bool catalogBothSides_ = false;  // add the first-officer twin of captain-side EFIS entries too
    std::vector<Action> catalogActions(const CatalogEntry& e) const;
    void newBindingFrom(const CatalogEntry& e);

    // profile management
    std::string newProfileName_;
    bool renamingProfile_ = false;
    std::string profRenameOf_, profRenameText_;  // Profiles page: the row whose name is being edited
    bool profRenameFocus_ = false;
    std::string profAircraftSearch_;
    std::string profDelete_;  // the profile the delete question is about

    std::string startTab_;

    // guides
    GuideRun guideRun_;
    std::string guideAircraft_;
    std::set<std::string> guideTicked_;  // steps the user ticked by hand: "node:index"
    std::string guideWatchSig_;
    std::vector<std::pair<std::string, std::string>> guideDetected_;  // questions answered from the simulator: node id, "question  ->  answer"
    double guideNodeSince_ = 0;                                       // when the open page appeared (ImGui time)

    // log
    int logMinLevel_ = 1;
    bool logAutoScroll_ = true;
    uint64_t logSerialSeen_ = 0;
    std::vector<LogEntry> logEntries_;  // the log as it was when it last changed: copying it is not done every frame
    std::vector<size_t> logShown_;      // the entries at or above logMinLevel_
    uint64_t logCacheSerial_ = ~0ull;
    int logCacheLevel_ = -1;
};

}  // namespace lr::app
