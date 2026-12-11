// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "mcdu/McduService.hpp"

#include "fcu/FcuApp.hpp"

#include "mcdu/ScreenReader.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>
#include <utility>

#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "app/Paths.hpp"
#include "desktop/DesktopLauncher.hpp"
#include "mcdu/McduFont.hpp"
#include "util/Isolated.hpp"
#include "util/Log.hpp"

namespace lr::mcdu {

namespace {
constexpr auto kScreenInterval = std::chrono::milliseconds(150);  // the panel garbles a screen when the next one follows too soon
constexpr auto kReopenDelay = std::chrono::seconds(3);
constexpr auto kWeatherInterval = std::chrono::minutes(10);  // airports publish a report every 30 or 60 minutes
constexpr auto kWeatherRetry = std::chrono::minutes(1);
constexpr auto kMediaInterval = std::chrono::milliseconds(1500);
constexpr int kBrightnessStep = 10;
constexpr int kAvionicsRefreshMs = 250;  // the avionics pages follow the sim's values
constexpr auto kRepeatDelay = std::chrono::milliseconds(500), kRepeatEvery = std::chrono::milliseconds(150);  // BRT / DIM held
constexpr auto kClrLong = std::chrono::milliseconds(1000);  // the CJ4's FMC: CLR held this long clears the scratchpad (checked 2026-11-26)
constexpr size_t kMaxQueuedKeys = 32;
constexpr int kReadCoalesceMs = 25;  // the light sensors report all the time: reports are read in small batches, not one wake-up each

uint8_t percentToLevel(int percent) { return static_cast<uint8_t>(std::clamp(percent, 0, 100) * 255 / 100); }
}  // namespace

McduService::McduService(Hooks hooks) : hooks_(std::move(hooks)), pages_(*this), mirror_([this] { wake(); }), weather_([this] { wake(); }) {
    wakeFd_ = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
}

McduService::~McduService() {
    stop();
    {
        std::lock_guard<std::mutex> lock(m_);
        for (PluginPages& p : addedPages_) p.app->attach(nullptr);
    }
    if (wakeFd_ >= 0) ::close(wakeFd_);
}

void McduService::wake() {
    if (wakeFd_ < 0) return;
    const uint64_t one = 1;
    const ssize_t n = ::write(wakeFd_, &one, sizeof one);
    (void)n;
}

void McduService::addApp(const std::string& name, std::shared_ptr<McduApp> app) {
    if (!app) return;
    app->attach([this] { wake(); });
    {
        std::lock_guard<std::mutex> lock(m_);
        addedPages_.push_back({nextPagesId_++, name, std::move(app)});
        ++pagesVersion_;
    }
    wake();
}

void McduService::removeApp(const McduApp* app) {
    if (!app) return;
    std::lock_guard<std::mutex> apps(appsMutex_);  // the service thread is waiting (or not running): not in any pages
    if (shownTo_ == app) shownTo_ = nullptr;
    if (const McduApp* shown = ownerPages(); shown == app) {
        for (const PluginPages& p : pluginPages_)
            if (p.app.get() == app) lostPages_ = p.name;
        lostUntil_ = Clock::now() + std::chrono::seconds(10);
    }
    {
        std::lock_guard<std::mutex> lock(m_);
        for (auto it = addedPages_.begin(); it != addedPages_.end();) {
            if (it->app.get() == app) {
                it->app->attach(nullptr);
                it = addedPages_.erase(it);
            } else {
                ++it;
            }
        }
        ++pagesVersion_;
    }
    std::erase_if(pluginPages_, [app](const PluginPages& p) { return p.app.get() == app; });  // its next loop hands the screen on
    wake();
}

void McduService::syncShown(bool visible) {
    McduApp* want = visible ? ownerPages() : nullptr;
    if (want == shownTo_) return;
    if (shownTo_) shownTo_->shown(false);
    shownTo_ = want;
    if (shownTo_) shownTo_->shown(true);
}

McduApp* McduService::ownerPages() const {
    if (owner_ != Owner::Plugin) return nullptr;
    for (const PluginPages& p : pluginPages_)
        if (p.id == ownerApp_) return p.app.get();
    return nullptr;
}

void McduService::configure(const desktop::McduConfig& cfg) {
    {
        std::lock_guard<std::mutex> lock(m_);
        cfg_ = cfg;
        cfgChanged_ = true;
    }
    wake();
}

void McduService::clearBrightnessOffset() {
    {
        std::lock_guard<std::mutex> lock(m_);
        clearOffset_ = true;
    }
    wake();
}

void McduService::setDevice(const std::string& path, uint16_t productId) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (wantedPath_ == path && productId_ == productId) return;
        wantedPath_ = path;
        productId_ = productId;
    }
    updateThread();
    wake();
}

void McduService::setSim(const SimState& sim) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (sim_ == sim) return;
        sim_ = sim;
    }
    wake();
}

void McduService::setPanelOpen(bool open) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (panelOpen_ == open) return;
        panelOpen_ = open;
        if (!open) {  // binding belongs to the page: a key pressed later must reach the aircraft
            binding_ = false;
            boundKey_ = 0;
            status_.bindingKey = false;
        }
    }
    updateThread();
}

void McduService::pressKey(Key key) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (queuedKeys_.size() < kMaxQueuedKeys) queuedKeys_.push_back(key);
    }
    wake();
}

void McduService::fcuPress(fcu::Button b) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (queuedFcu_.size() < kMaxQueuedKeys) queuedFcu_.push_back(b);
    }
    wake();
}

void McduService::publishFcu(bool visible) {
    std::optional<fcu::AppView> view;
    if (visible && owner_ == Owner::App && api_) {
        view = api_->fcuView(ownerApp_);
    } else if (auto* fcu = visible ? dynamic_cast<fcu::FcuClient*>(ownerPages()) : nullptr) {
        fcu::AppView v;
        if (fcu->fcuView(v)) view = v;
    }
    std::string owner;
    if (view) {
        std::lock_guard<std::mutex> lock(m_);
        owner = status_.owner;
    }
    if (fcuSentValid_ && view == fcuSent_ && owner == fcuOwnerSent_) return;
    fcuSent_ = view;
    fcuOwnerSent_ = owner;
    fcuSentValid_ = true;
    if (hooks_.fcuView) hooks_.fcuView(owner, view);
}

void McduService::bindKey(bool on) {
    std::lock_guard<std::mutex> lock(m_);
    binding_ = on;
    boundKey_ = 0;
    bindingSince_ = Clock::now();
    status_.bindingKey = on;
}

int McduService::takeBoundKey() {
    std::lock_guard<std::mutex> lock(m_);
    return std::exchange(boundKey_, 0);
}

bool McduService::tryBind(Key key) {
    if (key == Key::Brt || key == Key::Dim) return false;
    std::lock_guard<std::mutex> lock(m_);
    if (binding_ && Clock::now() - bindingSince_ > kBindTimeout) {  // nobody pressed a key: the next one acts as always
        binding_ = false;
        status_.bindingKey = false;
    }
    if (!binding_) return false;
    binding_ = false;
    status_.bindingKey = false;
    boundKey_ = static_cast<int>(key) + 1;
    return true;
}

Screen McduService::screen() const {
    std::lock_guard<std::mutex> lock(m_);
    return shown_;
}

ServiceStatus McduService::status() const {
    std::lock_guard<std::mutex> lock(m_);
    return status_;
}

bool McduService::applyRuntimePrefs(desktop::McduConfig& cfg) {
    std::lock_guard<std::mutex> lock(m_);
    if (!runtimeChanged_) return false;
    runtimeChanged_ = false;
    cfg.diskMount = runtimePrefs_.diskMount;
    cfg.gpuIndex = runtimePrefs_.gpuIndex;
    cfg.refreshSeconds = runtimePrefs_.refreshSeconds;
    cfg.clockUtc = runtimePrefs_.clockUtc;
    cfg.clock12h = runtimePrefs_.clock12h;
    cfg.mediaVolumeAll = runtimePrefs_.mediaVolumeAll;
    cfg.homeAirport = runtimePrefs_.homeAirport;
    cfg.netBits = runtimePrefs_.netBits;
    cfg_ = cfg;
    return true;
}

void McduService::noteRuntimePrefs() {
    pages_.exportPrefs(active_);
    std::lock_guard<std::mutex> lock(m_);
    runtimePrefs_ = active_;
    runtimeChanged_ = true;
}

void McduService::updateThread() {
    bool want;
    {
        std::lock_guard<std::mutex> lock(m_);
        want = !wantedPath_.empty() || panelOpen_;
    }
    if (want && !running_.load()) {
        if (thread_.joinable()) thread_.join();
        running_ = true;
        thread_ = std::thread([this] { run(); });
    } else if (!want) {
        stop();
    }
}

void McduService::stop() {
    running_ = false;
    wake();
    if (thread_.joinable()) thread_.join();
    mirror_.setWanted(nullptr);  // before the wake-up descriptor goes: the mirror's thread uses it
}

void McduService::tapKeys(const std::vector<int>& keys) {
    if (hooks_.tapKeys) hooks_.tapKeys(keys);
}

void McduService::media(desktop::MediaCommand command) {
    using C = desktop::MediaCommand;
    const std::vector<std::string> names{media_.app, media_.player};
    constexpr int kStep = 5;  // percent per press
    bool sound = true;
    switch (command) {  // the sound server: the player's program, or the PC's output
        case C::Mute:  // the player's program; a player that makes no sound (or none at all): the PC
            if (!media_.present || !audioControl_.toggleAppMuted(names)) audioControl_.togglePcMute();
            break;
        case C::AppVolumeUp: audioControl_.stepAppVolume(names, kStep); break;
        case C::AppVolumeDown: audioControl_.stepAppVolume(names, -kStep); break;
        case C::PcVolumeUp: audioControl_.stepPcVolume(kStep); break;
        case C::PcVolumeDown: audioControl_.stepPcVolume(-kStep); break;
        case C::PcMute: audioControl_.togglePcMute(); break;
        default: sound = false; break;
    }
    if (sound) {
        nextMediaMute_ = Clock::time_point{};  // read the new levels at once
        nextMedia_ = Clock::time_point{};
        return;
    }
    mediaControl_.command(command);
    nextMedia_ = Clock::time_point{};  // the page shows the new state at once
}

void McduService::terminalRestart() {
    terminal_.start(app::configDir() + "/mcdu-bashrc");
    nextRefresh_ = Clock::time_point{};
}

bool McduService::runnerQuery(const std::string& text) { return desktop::showInKRunner(text); }
bool McduService::openUrl(const std::string& url) { return desktop::openWebAddress(url); }

void McduService::dismissTask(const std::string& key) {
    progress_.tracker().dismiss(key);
    nextRefresh_ = Clock::time_point{};
}

void McduService::discord(const std::string& action) {
    const std::string label = action == "TOGGLE_MUTE" ? "MUTE" : action == "TOGGLE_DEAFEN" ? "DEAFEN" : action;
    if (discordKeys_.busy()) {
        discord_.status = "WAIT";
    } else if (discordKeys_.send(action)) {
        discordLabel_ = label;
        discord_.status = label + "...";
    } else {
        discord_.status = "NOT SENT";
    }
    discordStatusUntil_ = Clock::now() + std::chrono::seconds(15);
    nextRefresh_ = Clock::time_point{};
}

void McduService::updateDiscord(Clock::time_point now) {
    switch (discordKeys_.poll(now)) {  // the command runs about a second: GoofCord starts again, hands the key over, ends
        case desktop::DiscordResult::Sent: discord_.status = discordLabel_ + " SENT"; break;
        case desktop::DiscordResult::NotOpen: discord_.status = "GOOFCORD NOT OPEN"; break;
        case desktop::DiscordResult::Failed: discord_.status = discordLabel_ + " FAILED"; break;
        case desktop::DiscordResult::None: break;
    }
    if (!discordKeys_.busy() && discordStatusUntil_ > now + std::chrono::seconds(4)) discordStatusUntil_ = now + std::chrono::seconds(4);
    if (now >= discordStatusUntil_) discord_.status.clear();
    if (pages_.wantsDiscord() && now >= nextDiscordCall_) {
        const std::optional<desktop::StreamSummary> voice = audioControl_.appVoice("goofcord");
        discord_.known = voice.has_value();
        discord_.inCall = voice && !voice->indexes.empty();
        nextDiscordCall_ = now + std::chrono::seconds(3);
    }
    if (!pages_.wantsDiscord()) nextDiscordCall_ = Clock::time_point{};
    pages_.setDiscord(discord_);
}

void McduService::sleepScreen() {
    sleeping_ = true;
    nextRefresh_ = Clock::time_point{};
}

void McduService::openDevice(const std::string& path) {
    retryOpenAt_ = Clock::now() + kReopenDelay;
    if (isolatedRun()) return;  // a test run never touches a real unit
    fd_ = ::open(path.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd_ < 0) {
        const std::string why = strerror(errno);
        std::lock_guard<std::mutex> lock(m_);
        if (status_.error != why) LOG_WARN("MCDU: cannot open %s: %s", path.c_str(), why.c_str());
        status_.error = why;
        return;
    }
    openPath_ = path;
    keysDown_.reset();
    sentValid_ = false;
    lampsValid_ = false;
    std::fill(std::begin(lastLevels_), std::end(lastLevels_), -1);
    for (const Report& r : initReports())
        if (!write(r.data(), r.size())) return;
    fontSent_ = "built-in";  // the set-up gives the unit its own font back
    applyLights(true);
    LOG_INFO("MCDU: %s opened", path.c_str());
    std::lock_guard<std::mutex> lock(m_);
    status_.deviceOpen = true;
    status_.devicePath = path;
    status_.seat = seatName(productId_);
    status_.error.clear();
}

void McduService::closeDevice(const char* reason) {
    if (fd_ >= 0) {
        ::close(fd_);
        LOG_INFO("MCDU: closed (%s)", reason);
    }
    fd_ = -1;
    openPath_.clear();
    sentValid_ = false;
    std::lock_guard<std::mutex> lock(m_);
    status_.deviceOpen = false;
    status_.devicePath.clear();
}

bool McduService::write(const uint8_t* data, size_t size) {
    if (fd_ < 0) return false;
    for (int attempt = 0; attempt < 4; ++attempt) {
        const ssize_t n = ::write(fd_, data, size);
        if (n == static_cast<ssize_t>(size)) return true;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            pollfd p{fd_, POLLOUT, 0};
            ::poll(&p, 1, 20);
            continue;
        }
        break;
    }
    const std::string why = strerror(errno);
    closeDevice(why.c_str());  // unplugged, or it stopped answering: tried again later, never in a loop
    retryOpenAt_ = Clock::now() + kReopenDelay;
    return false;
}

void McduService::readDevice() {
    uint8_t buf[64];
    KeyBits previous = keysDown_;
    bool got = false;
    InputState input;
    for (int i = 0; i < 32; ++i) {
        const ssize_t n = ::read(fd_, buf, sizeof buf);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) break;
            closeDevice("read failed");
            retryOpenAt_ = Clock::now() + kReopenDelay;
            return;
        }
        if (n == 0) break;
        InputState s;
        if (!parseInputReport(buf, static_cast<size_t>(n), s)) continue;
        // every report is looked at: a key pressed and let go within one batch still counts
        const KeyBits pressed = s.keys & ~previous, released = previous & ~s.keys;
        for (int k = 0; k < kKeyCount; ++k) {
            const Key key = static_cast<Key>(k);
            if (pressed.test(static_cast<size_t>(k)) && tryBind(key)) continue;
            if (switchable() && switch_.is(key) && !sleeping_) {  // the switch key exists only while there is more than one mode
                if (pressed.test(static_cast<size_t>(k)) && switch_.down(Clock::now()) == SwitchKey::Action::Toggle) cycleOwner();
                // let go before it switched: an ordinary press (MCDU MENU stays the aircraft's; a blank key does nothing)
                if (released.test(static_cast<size_t>(k)) && switch_.up() == SwitchKey::Action::Press) handleKey(key);
                continue;
            }
            if (pressed.test(static_cast<size_t>(k))) handleKey(key);
        }
        previous = s.keys;
        input = s;
        got = true;
        if (fd_ < 0) return;
    }
    if (!got) return;
    keysDown_ = previous;
    // The sensors span a huge range (about 2,700 of 4,095 in afternoon light indoors, 38 to 61 in the evening, seen on a
    // unit with firmware 1.09): a logarithmic scale, as the eye judges light, keeps ordinary rooms off the bottom of it.
    const double raw = (input.lightLeft + input.lightRight) / 2.0;
    ambient_ = static_cast<int>(std::lround(100.0 * std::log1p(std::max(raw, 0.0)) / std::log1p(4095.0)));
}

std::vector<McduService::Mode> McduService::modes() const {
    std::vector<Mode> out;
    if (activeSim_.active) out.push_back(Mode{Owner::Sim, 0, "MSFS"});
    for (const api::Source& s : sources_) {
        std::string name = s.name;
        for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        out.push_back(Mode{Owner::App, s.id, name});
    }
    for (const PluginPages& p : pluginPages_) out.push_back(Mode{Owner::Plugin, p.id, p.name});
    out.push_back(Mode{Owner::Desktop, 0, "DESKTOP"});
    return out;
}

void McduService::setOwner(const Mode& m) {
    if (m.owner == owner_ && m.app == ownerApp_) return;
    if (owner_ == Owner::Desktop) {  // what the desktop pages used is let go again
        mediaControl_.close();
        systemInfo_.release();
        mediaShown_ = false;
    }
    owner_ = m.owner;
    ownerApp_ = m.owner == Owner::App || m.owner == Owner::Plugin ? m.app : 0;
    if (api_) api_->setShown(owner_ == Owner::App ? ownerApp_ : 0);
    LOG_INFO("MCDU: %s has the screen", m.name.c_str());
    menuOpen_ = false;
    sleeping_ = false;
    lastKey_ = Clock::now();
    toast_ = m.name;
    toastUntil_ = lastKey_ + std::chrono::milliseconds(1500);
    nextRefresh_ = Clock::time_point{};
    publishOwner();
}

void McduService::publishOwner() {
    std::lock_guard<std::mutex> lock(m_);
    status_.simMode = simOwns();
    status_.desktopInSim = desktopInSim();
    status_.owner = owner_ == Owner::Sim ? "MSFS" : "Desktop";
    for (const api::Source& s : sources_)
        if (owner_ == Owner::App && s.id == ownerApp_) status_.owner = s.name;
    for (const PluginPages& p : pluginPages_)
        if (owner_ == Owner::Plugin && p.id == ownerApp_) status_.owner = p.name;
}

void McduService::pickOwner(const Mode& m) {
    returnTo_.clear();
    setOwner(m);
}

// What changed in the modes there are: MSFS starting takes the screen, a program connecting takes it from the desktop pages (both note
// what they took it from), and an owner that went away gives it back to what it was taken from, or to the desktop pages.
void McduService::reconcileOwner(const std::vector<Mode>& before, const std::vector<Mode>& now) {
    const auto has = [](const std::vector<Mode>& list, const Mode& m) { return std::find(list.begin(), list.end(), m) != list.end(); };
    const Mode current{owner_, ownerApp_, ""};
    const auto takeOver = [&](const Mode& m) {
        if (!(m == current)) {
            if (returnTo_.size() >= kMaxReturnTo) returnTo_.erase(returnTo_.begin());
            returnTo_.push_back(current);
        }
        setOwner(m);
    };
    if (activeSim_.active && !has(before, now.front())) return takeOver(now.front());
    if (owner_ == Owner::Desktop)
        for (const Mode& m : now)
            if (m.owner == Owner::App && !has(before, m)) return takeOver(m);
    if (has(now, current)) return;
    while (!returnTo_.empty()) {  // the last one noted that is still there; ones gone since are dropped
        const Mode back = returnTo_.back();
        returnTo_.pop_back();
        if (const auto it = std::find(now.begin(), now.end(), back); it != now.end()) return setOwner(*it);
    }
    setOwner(now.back());  // the desktop pages
}

void McduService::cycleOwner() {
    const std::vector<Mode> list = modes();
    if (list.size() < 2) return;
    const auto it = std::find(list.begin(), list.end(), Mode{owner_, ownerApp_, ""});
    const size_t i = it == list.end() ? 0 : static_cast<size_t>(it - list.begin()) + 1;
    pickOwner(list[i % list.size()]);
}

void McduService::renderPrompt(Screen& s) const {
    std::string name = prompt_->name, scopes;
    for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (const std::string& sc : prompt_->scopes) {
        std::string word = sc;
        for (char& c : word) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        scopes += (scopes.empty() ? "" : " ") + word;
    }
    s.putCentered(0, "API ACCESS");
    s.put(1, 1, "APP", Color::White, true);
    s.put(2, 0, name);
    s.put(3, 1, "CODE", Color::White, true);
    s.put(4, 0, prompt_->code, Color::Green);
    s.put(5, 1, "ASKS FOR", Color::White, true);
    s.put(6, 0, scopes.empty() ? "NOTHING" : scopes, Color::Green);
    s.put(12, 0, "<DENY");
    s.putRight(12, "ALLOW*", Color::Amber);
}

void McduService::renderMenu(Screen& s) const {
    s.putCentered(0, "MCDU MENU");
    const std::vector<Mode> list = modes();
    for (size_t i = 0; i < list.size() && i < 6; ++i) {
        const bool current = list[i].owner == owner_ && list[i].app == ownerApp_;
        const std::string text = "<" + list[i].name;
        s.put(2 + 2 * static_cast<int>(i), 0, text, current ? Color::Green : Color::White);
        if (current) s.put(2 + 2 * static_cast<int>(i), static_cast<int>(utf8Length(text)) + 1, "(SEL)", Color::Green, true);
    }
    s.put(13, 0, "SELECT DESIRED SYSTEM");
}

void McduService::menuKey(Key key) {
    nextRefresh_ = Clock::time_point{};
    if (key == Key::Menu) {
        menuOpen_ = false;
        return;
    }
    const int index = static_cast<int>(key) - static_cast<int>(Key::L1);
    const std::vector<Mode> list = modes();
    if (key < Key::L1 || key > Key::L6 || index >= static_cast<int>(list.size())) return;
    menuOpen_ = false;
    pickOwner(list[static_cast<size_t>(index)]);
}

void McduService::handleKey(Key key) {
    lastKey_ = Clock::now();
    if (sleeping_) {  // the key that wakes the unit does nothing else
        sleeping_ = false;
        nextRefresh_ = Clock::time_point{};
        return;
    }
    if (key == Key::Brt || key == Key::Dim) {
        stepBrightness(key == Key::Brt);
        holdStart_ = Clock::now();  // held on: more steps from kRepeatDelay (see run())
        nextRepeat_ = holdStart_ + kRepeatDelay;
        return;
    }
    if (prompt_ && owner_ != Owner::Sim) {  // a program asks for access: only L6 (deny) and R6 (allow) do something
        if ((key == Key::L6 || key == Key::R6) && api_) {
            api_->answer(key == Key::R6);
            prompt_.reset();
        }
        nextRefresh_ = Clock::time_point{};
        return;
    }
    if (menuOpen_) return menuKey(key);
    if (owner_ == Owner::App) {  // the program's: every key but BRT, DIM, the switch key (handled before) and MCDU MENU
        if (key == Key::Menu) {
            menuOpen_ = true;
            nextRefresh_ = Clock::time_point{};
        } else if (api_) {
            api_->sendKey(ownerApp_, key);
        }
        return;
    }
    if (McduApp* pages = ownerPages()) {  // a plugin's: the same keys as a program's
        if (key == Key::Menu) menuOpen_ = true;
        else pages->onKey(key);
        nextRefresh_ = Clock::time_point{};
        return;
    }
    if (avionicsMode()) {
        const auto read = [this](const std::string& code) { return hooks_.readCode ? hooks_.readCode(code) : std::nullopt; };
        for (const auto& code : avionics_.onKey(key, read))
            if (hooks_.fireCode) hooks_.fireCode(code);
        nextRefresh_ = Clock::time_point{};
        return;
    }
    if (simOwns()) {
        if (activeSim_.iniBuildsKeys) {
            uint16_t product;
            {
                std::lock_guard<std::mutex> lock(m_);
                product = productId_;
            }
            const std::string code = iniBuildsKeyCode(key, product);
            if (!code.empty() && hooks_.fireCode) hooks_.fireCode(code);
            mirror_.boost();
            return;
        }
        if (activeSim_.wt21) {
            uint16_t product;
            {
                std::lock_guard<std::mutex> lock(m_);
                product = productId_;
            }
            const std::string event = wt21KeyEvent(key, product);
            if (!event.empty() && hooks_.fireHEvent) hooks_.fireHEvent(event);
            if (key == Key::Clr) clrLongAt_ = Clock::now() + kClrLong;  // held on: run() clears the whole scratchpad
            mirror_.boost();
            return;
        }
        const char* id = keyId(key);
        if (!*id) return;
        if (link_.connected()) link_.sendKey(id);
        else if (!activeSim_.hEventPrefix.empty() && hooks_.fireHEvent) hooks_.fireHEvent(activeSim_.hEventPrefix + id);
        return;
    }
    pages_.onKey(key);
    if (const int pick = pages_.takeModePick(); pick >= 0) {  // MCDU MENU of the desktop pages: another mode
        std::vector<Mode> others = modes();
        std::erase_if(others, [](const Mode& m) { return m.owner == Owner::Desktop; });
        if (pick < static_cast<int>(others.size())) pickOwner(others[static_cast<size_t>(pick)]);
    }
    if (pages_.takePrefsChanged()) noteRuntimePrefs();
    nextRefresh_ = Clock::time_point{};  // the page shows the key at once
}

bool McduService::avionicsMode() const {
    return simOwns() && !activeSim_.aircraft.empty() && !activeSim_.simBridge && !activeSim_.iniBuildsKeys && !activeSim_.wt21 && activeSim_.hEventPrefix.empty();
}

int McduService::screenBase(int& lowest) const {
    const bool curve = active_.autoBrightness && ambient_ >= 0;
    lowest = curve ? 5 : 10;
    return curve ? desktop::curveAt(active_.autoScreen, ambient_) : active_.screenPercent;
}

void McduService::applyLights(bool force) {
    if (fd_ < 0) return;
    int lowest = 0;
    const int base = screenBase(lowest);
    int screen = std::clamp(base + brightnessOffset_, lowest, 100), keys = active_.keysPercent, leds = active_.ledPercent;
    if (active_.autoBrightness && ambient_ >= 0) {  // the keys and lamps on their curves too
        keys = std::clamp(desktop::curveAt(active_.autoKeys, ambient_), 0, 100);
        leds = std::clamp(desktop::curveAt(active_.autoLeds, ambient_), 0, 100);
    }
    if (sleeping_) screen = keys = leds = 0;
    screenShown_ = screen;
    keysShown_ = keys;
    ledsShown_ = leds;
    const int levels[3] = {percentToLevel(keys), percentToLevel(screen), percentToLevel(leds)};
    const Light ids[3] = {Light::Keys, Light::Screen, Light::Leds};
    for (int i = 0; i < 3; ++i) {
        if (!force && levels[i] == lastLevels_[i]) continue;
        const auto report = encodeLight(ids[i], static_cast<uint8_t>(levels[i]));
        if (!write(report.data(), report.size())) return;
        lastLevels_[i] = levels[i];
    }
    LampState lamps{};
    if (simOwns() && link_.hasScreen()) lamps = link_.lamps();  // otherwise every lamp stays off: only an aircraft lights them
    else if (simOwns() && activeSim_.hasLamps) lamps = activeSim_.lamps;
    if (force || !lampsValid_ || lamps != lastLamps_) {
        for (size_t i = 0; i < kLamps.size(); ++i) {
            const auto report = encodeLight(kLamps[i], lamps[i] ? 1 : 0);
            if (!write(report.data(), report.size())) return;
        }
        lastLamps_ = lamps;
        lampsValid_ = true;
    }
}

// The lamps as the on-screen panel draws them, with or without a unit plugged in.
static LampState panelLamps(const SimState& simState, bool sim, const SimLink& link) {
    LampState lamps{};
    if (sim && link.hasScreen()) lamps = link.lamps();
    else if (sim && simState.hasLamps) lamps = simState.lamps;
    return lamps;
}

void McduService::renderScreen(Clock::time_point now) {
    Screen next;
    const bool prompt = prompt_ && owner_ != Owner::Sim;
    if (sleeping_) {
        next.clear();
    } else if (prompt) {
        renderPrompt(next);
    } else if (menuOpen_) {
        renderMenu(next);
    } else if (owner_ == Owner::App && api_) {
        api_->render(ownerApp_, next);
    } else if (McduApp* pages = ownerPages()) {
        pages->render(next);
    } else if (simOwns()) {
        mirrorShown_ = false;
        if (link_.hasScreen()) next = link_.screen();
        else if ((activeSim_.iniBuildsKeys || activeSim_.wt21) && mirror_.screen(next)) mirrorShown_ = true;
        else if (avionicsMode()) {
            // the waypoint names only while F-PLN is on screen (a SimConnect request once a second)
            const bool fpln = avionics_.page() == AvionicsPage::Fpln;
            if (fpln != waypointsWanted_ && hooks_.wantWaypoints) {
                waypointsWanted_ = fpln;
                hooks_.wantWaypoints(fpln);
            }
            if (fpln && hooks_.readWaypoints) {
                const auto [prev, nextWp] = hooks_.readWaypoints();
                avionics_.setWaypoints(prev, nextWp);
            }
            avionics_.render(next, [this](const std::string& code) { return hooks_.readCode ? hooks_.readCode(code) : std::nullopt; });
        } else {
            next.putCentered(0, "MSFS");
            next.putCentered(4, activeSim_.aircraft.empty() ? "NO AIRCRAFT" : activeSim_.aircraft, Color::Green);
            if (activeSim_.simBridge) next.putCentered(7, link_.connected() ? "WAITING FOR AIRCRAFT" : "WAITING FOR SIMBRIDGE", Color::Amber);
            else next.putCentered(7, activeSim_.hEventPrefix.empty() && !activeSim_.iniBuildsKeys && !activeSim_.wt21 ? "NO MCDU DATA" : "KEYS ONLY", Color::Amber);
            if (activeSim_.iniBuildsKeys || activeSim_.wt21) {
                const std::string hint = mirror_.hint();
                next.putCentered(9, hint.empty() ? "READING THE SCREEN" : hint, Color::White, true);
                if (hint.rfind("POP OUT THE ", 0) == 0) next.putCentered(10, "RIGHT ALT + CLICK IT", Color::White, true);
                if (hint == "POP-OUT TOO SMALL") next.putCentered(10, "MAKE THE WINDOW BIGGER", Color::White, true);
            }
        }
    } else {
        if (pages_.wantsSystem()) {
            if (now >= nextSystem_) {
                pages_.setSystem(systemInfo_.read());
                nextSystem_ = now + std::chrono::seconds(std::clamp(active_.refreshSeconds, 1, 5));
            }
        } else {
            systemInfo_.release();
            nextSystem_ = Clock::time_point{};
        }
        if (pages_.wantsTasks()) pages_.setTasks(progress_.tracker().tasks(now), progress_.available());
        updateDiscord(now);
        if (pages_.wantsTerminal()) {
            if (!terminal_.running() && !terminal_.ended()) terminalRestart();  // the first time the page shows
            pages_.setTerminal(terminal_.view());
        }
        const bool mediaPage = pages_.page() == PageId::Media;
        if (mediaPage && !mediaShown_) mediaControl_.unpin();  // the page opens on the player that is playing
        mediaShown_ = mediaPage;
        if (mediaPage && now >= nextMedia_) {
            media_ = mediaControl_.read();
            if (now >= nextMediaMute_ || media_.app != mediaSoundApp_) {
                // pactl calls: every few seconds while the page shows (and at once for another player), not with every read
                const desktop::StreamSummary app = media_.present ? audioControl_.appSound({media_.app, media_.player}) : desktop::StreamSummary{};
                mediaMuted_ = app.allMuted;
                mediaAppVolume_ = app.volume;
                const desktop::PcSound pc = audioControl_.pcSound();
                mediaPcVolume_ = pc.volume;
                mediaPcMuted_ = pc.muted;
                mediaSoundApp_ = media_.app;
                nextMediaMute_ = now + std::chrono::seconds(3);
            }
            media_.muted = mediaMuted_;
            media_.appVolume = mediaAppVolume_;
            media_.pcVolume = mediaPcVolume_;
            media_.pcMuted = mediaPcMuted_;
            pages_.setMedia(media_);
            nextMedia_ = now + kMediaInterval;
        } else if (pages_.page() != PageId::Media) {
            mediaControl_.close();
        }
        const std::time_t t = std::time(nullptr);
        std::tm tm{};
        localtime_r(&t, &tm);
        pages_.render(next, tm);
    }
    if (!sleeping_ && now < toastUntil_) {  // the mode just switched to, on the scratchpad row
        for (int c = 0; c < kCols; ++c) next.at(kRows - 1, c) = Cell{};
        next.putCentered(kRows - 1, toast_);
    }
    desired_ = next;
    SideLabels labels{};
    if (prompt) {
        labels[5] = "Deny";
        labels[11] = "Allow";
    } else if (menuOpen_) {
        const std::vector<Mode> list = modes();
        for (size_t i = 0; i < list.size() && i < 6; ++i) labels[i] = list[i].name;
    } else if (!sleeping_ && !simOwns() && owner_ != Owner::App && owner_ != Owner::Plugin) {
        labels = pages_.sideLabels();
    }
    std::lock_guard<std::mutex> lock(m_);
    shown_ = next;
    status_.sideLabels = labels;
    status_.lamps = panelLamps(activeSim_, simOwns(), link_);
}

void McduService::sendScreen(Clock::time_point now) {
    if (fd_ < 0 || (sentValid_ && sent_ == desired_) || now < nextSend_) return;
    for (const Report& r : encodeScreen(desired_))
        if (!write(r.data(), r.size())) return;
    sent_ = desired_;
    sentValid_ = true;
    nextSend_ = now + kScreenInterval;
    std::lock_guard<std::mutex> lock(m_);
    ++status_.screensSent;
}

void McduService::stepBrightness(bool up) {
    int lowest = 0;
    const int base = screenBase(lowest);
    brightnessOffset_ = desktop::stepOffset(base, brightnessOffset_, up, kBrightnessStep, lowest);
    {
        std::lock_guard<std::mutex> lock(m_);
        status_.brightnessOffset = brightnessOffset_;
    }
    applyLights(false);
}

void McduService::applyFont() {
    if (fd_ < 0 || active_.font == fontSent_) return;
    const std::string wanted = active_.font;
    fontSent_ = wanted;  // tried once: a font that cannot be sent is not tried again on every turn
    if (wanted == "b612" || wanted == "aircraft") {
        auto readFile = [](const std::string& suffix, std::string& out) {
            for (const auto& path : app::listDataFiles(suffix)) {
                std::ifstream f(path, std::ios::binary);
                std::stringstream ss;
                ss << f.rdbuf();
                out = ss.str();
                if (!out.empty()) return true;
            }
            return false;
        };
        std::string fontText, mapText, err;
        FontUpload up;
        // B612 ships with the program; "aircraft" is made on this machine from captures of the aircraft's own MCDU (never shipped)
        if (!readFile(wanted + "-font-21x31.json", fontText) || !readFile("WinWingFontPacketMap-3x31.json", mapText)) err = "font files not found";
        else if (!buildFontUpload(fontText, mapText, percentToLevel(active_.screenPercent), up, err)) err = "font files: " + err;
        if (!err.empty()) {
            LOG_WARN("MCDU: font %s not sent: %s", wanted.c_str(), err.c_str());
            return;
        }
        Screen empty;  // the unit shows the font as it arrives: an empty screen meanwhile
        for (const Report& r : encodeScreen(empty))
            if (!write(r.data(), r.size())) return;
        for (const auto& p : up.packets)
            if (!write(p.data(), p.size())) return;
        LOG_INFO("MCDU: font %s sent (%zu packets)", up.name.c_str(), up.packets.size());
    } else {
        // The unit keeps a sent font until it loses power: its set-up sent again does not bring its own font back cleanly (the
        // screen moved by a few pixels, stray lines at the top, seen on firmware 1.09). Nothing is sent: unplugging it does.
        LOG_INFO("MCDU: built-in font from the next time the unit is plugged in");
        return;
    }
    sentValid_ = false;  // the screen and the lights again, as after opening
    std::fill(std::begin(lastLevels_), std::end(lastLevels_), -1);
    lampsValid_ = false;
    applyLights(true);
}

void McduService::blankDevice() {
    if (fd_ < 0) return;
    Screen empty;
    for (const Report& r : encodeScreen(empty))
        if (!write(r.data(), r.size())) return;
    for (Light l : {Light::Screen, Light::Keys, Light::Leds}) {
        const auto report = encodeLight(l, 0);
        if (!write(report.data(), report.size())) return;
    }
}

// ---- learning the characters of a pop-out (mcdu/GlyphLearn.hpp) ----

namespace {
constexpr auto kTypeGap = std::chrono::milliseconds(150);      // between two key presses: each must reach the aircraft
constexpr auto kTypeWait = std::chrono::seconds(4);            // for the scratchpad to show what was typed, or to clear
constexpr auto kLearnWait = std::chrono::seconds(6);
constexpr int kScratchRow = 13;                                // the scratchpad: the Airbus's last row, the CJ4's row 13
const char32_t* const kTypedRows[] = {U"ABCDEFGHIJKLM", U"NOPQRSTUVWXYZ", U"1234567890./-"};

std::optional<Key> keyForChar(char32_t c) {
    if (c >= U'A' && c <= U'Z') return static_cast<Key>(static_cast<int>(Key::A) + static_cast<int>(c - U'A'));
    if (c >= U'1' && c <= U'9') return static_cast<Key>(static_cast<int>(Key::D1) + static_cast<int>(c - U'1'));
    if (c == U'0') return Key::D0;
    if (c == U'.') return Key::Dot;
    if (c == U'/') return Key::Slash;
    if (c == U'-') return Key::PlusMinus;  // its first press on an empty or typed scratchpad is a minus
    return std::nullopt;
}
int glyphsIn(const std::u32string& row) {
    int n = 0;
    for (char32_t c : row) n += c != U' ';
    return n;
}
}  // namespace

void McduService::startTypingLearn() {
    {
        std::lock_guard<std::mutex> lock(m_);
        typingWanted_ = true;
        typingCancel_ = false;
        typingStatus_ = TypingLearn{true, false, 0, 0, "Starting"};
    }
    wake();
}

void McduService::cancelTypingLearn() {
    {
        std::lock_guard<std::mutex> lock(m_);
        typingCancel_ = true;
    }
    wake();
}

McduService::TypingLearn McduService::typingLearn() const {
    std::lock_guard<std::mutex> lock(m_);
    return typingStatus_;
}

std::string McduService::screenReading() const {
    std::lock_guard<std::mutex> lock(m_);
    if (!sim_.active || !status_.simMode) return {};
    return sim_.wt21 ? wt21Layout().name : sim_.iniBuildsKeys ? airbusLayout().name : "";
}

void McduService::learnPage(std::map<int, std::u32string> rows) {
    LearnRequest r;
    r.rows = std::move(rows);
    r.fromHeld = true;
    mirror_.learn(std::move(r));
}

std::optional<LearnReport> McduService::takeLearnReport() {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (typingStatus_.running) return std::nullopt;
    }
    return mirror_.takeLearnReport();
}

bool McduService::keyWorks(Key key) const {
    uint16_t product;
    {
        std::lock_guard<std::mutex> lock(m_);
        product = productId_;
    }
    if (activeSim_.iniBuildsKeys) return !iniBuildsKeyCode(key, product).empty();
    if (activeSim_.wt21) return !wt21KeyEvent(key, product).empty();
    return false;
}

void McduService::typingStep(Clock::time_point now) {
    bool want, cancel;
    {
        std::lock_guard<std::mutex> lock(m_);
        want = std::exchange(typingWanted_, false);
        cancel = std::exchange(typingCancel_, false);
    }
    Typing& t = typing_;
    if (want && t.phase == TypePhase::Idle) {
        t = Typing{};
        t.phase = TypePhase::Check;
        t.next = now;
    }
    if (t.phase == TypePhase::Idle) return;
    if (cancel) t.cancel = true;
    if (now < t.next) return;
    auto setStatus = [&](const std::string& text, bool running, bool failed = false) {
        std::lock_guard<std::mutex> lock(m_);
        typingStatus_.status = text;
        typingStatus_.running = running;
        typingStatus_.failed = failed;
        typingStatus_.step = static_cast<int>(t.chunk);
        typingStatus_.steps = static_cast<int>(t.chunks.size());
    };
    auto finish = [&](const std::string& text, bool failed) {
        t.phase = TypePhase::Idle;
        setStatus(text, false, failed);
        mirror_.takeLearnReport();  // the typing's own: not for the page
    };
    if (!simOwns() || !(activeSim_.iniBuildsKeys || activeSim_.wt21)) return finish("Aircraft not loaded", true);
    std::vector<std::u32string> rows;
    const bool have = mirror_.rows(rows) && static_cast<int>(rows.size()) > kScratchRow;
    const int glyphs = have ? glyphsIn(rows[kScratchRow]) : -1;
    const std::u32string& chunk = t.chunk < t.chunks.size() ? t.chunks[t.chunk] : std::u32string();
    auto label = [&] { return activeSim_.wt21 ? U"[" + chunk + U"]" : chunk; };  // the CJ4 draws its scratchpad between brackets
    auto clearThen = [&](const std::string& failure) {  // wait for the last key to show, then clear what is there
        if (!failure.empty() && t.failure.empty()) t.failure = failure;
        t.phase = TypePhase::Settle;
        t.next = now + std::chrono::milliseconds(600);
    };
    switch (t.phase) {
    case TypePhase::Idle: break;
    case TypePhase::Check: {
        if (!have) return finish("Pop out the MCDU first", true);
        // an empty scratchpad: nothing on the Airbus, the two brackets on the CJ4
        t.baseline = glyphs;
        if (glyphs != (activeSim_.wt21 ? 2 : 0)) return finish("Clear the scratchpad first", true);
        for (const char32_t* text : kTypedRows) {
            std::u32string row;
            for (const char32_t* c = text; *c; ++c)
                if (const auto k = keyForChar(*c); k && keyWorks(*k)) row += *c;
            if (!row.empty()) t.chunks.push_back(row);
        }
        if (t.chunks.empty()) return finish("Keys not known for this aircraft", true);
        t.phase = TypePhase::Press;
        t.pressed = 0;
        setStatus("Typing", true);
        break;
    }
    case TypePhase::Press:
        if (t.cancel) { clearThen(""); break; }
        if (t.pressed < chunk.size()) {
            handleKey(*keyForChar(chunk[t.pressed]));
            ++t.pressed;
            t.next = now + kTypeGap;
        } else {
            t.phase = TypePhase::WaitShown;
            t.deadline = now + kTypeWait;
            t.stable = 0;
            t.lastRow.clear();
            t.next = now + kTypeGap;
            setStatus("Reading", true);
        }
        break;
    case TypePhase::WaitShown:
        if (have && glyphs == t.baseline + static_cast<int>(chunk.size())) {
            t.stable = rows[kScratchRow] == t.lastRow ? t.stable + 1 : 0;  // the same twice: the page has settled
            t.lastRow = rows[kScratchRow];
            if (t.stable >= 2) {
                LearnRequest r;
                r.rows[kScratchRow] = label();
                r.smallFromLarge = true;
                mirror_.takeLearnReport();
                mirror_.learn(std::move(r));
                t.phase = TypePhase::WaitLearned;
                t.deadline = now + kLearnWait;
            }
        } else if (now >= t.deadline) {
            clearThen("Letters not shown: pop out your seat's MCDU");
        }
        t.next = now + std::chrono::milliseconds(100);
        break;
    case TypePhase::WaitLearned:
        if (auto r = mirror_.takeLearnReport()) {
            t.added += r->added + r->replaced;
            if (!r->error.empty()) clearThen(r->error);
            else if (r->rowsUsed == 0) clearThen("Letters misread");
            else clearThen("");
        } else if (now >= t.deadline) {
            clearThen("Save failed");
        } else {
            t.next = now + std::chrono::milliseconds(100);
        }
        break;
    case TypePhase::Settle:
        t.clearCount = have ? std::max(0, glyphs - t.baseline) : 0;  // what is there, not what was typed: a lost key press is not cleared twice
        t.pressed = 0;
        t.phase = TypePhase::Clear;
        setStatus("Clearing", true);
        break;
    case TypePhase::Clear:
        if (t.pressed < static_cast<size_t>(t.clearCount)) {
            handleKey(Key::Clr);
            ++t.pressed;
            t.next = now + kTypeGap;
        } else {
            t.phase = TypePhase::WaitCleared;
            t.deadline = now + kTypeWait;
            t.next = now + kTypeGap;
        }
        break;
    case TypePhase::WaitCleared:
        if (have && glyphs == t.baseline) {
            if (!t.failure.empty()) return finish(t.failure, true);
            if (t.cancel) return finish("Cancelled", false);
            if (++t.chunk < t.chunks.size()) {
                t.phase = TypePhase::Press;
                t.pressed = 0;
                setStatus("Typing", true);
                t.next = now + kTypeGap;
            } else {
                return finish(std::to_string(t.added) + " samples added", false);
            }
        } else if (now >= t.deadline) {
            return finish("Scratchpad not cleared: check the MCDU", true);
        } else {
            t.next = now + std::chrono::milliseconds(100);
        }
        break;
    }
}

void McduService::run() {
    setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), 10);  // the simulator goes first
    lastKey_ = Clock::now();
    nextRefresh_ = Clock::time_point{};
    {
        std::lock_guard<std::mutex> lock(m_);
        status_.running = true;
        cfgChanged_ = true;
    }
    while (running_) {
        std::unique_lock<std::mutex> apps(appsMutex_);  // let go only while waiting: removeApp() waits for that
        const auto now = Clock::now();
        std::string wanted;
        std::deque<Key> keys;
        std::deque<fcu::Button> fcuPresses;
        bool reconfigure = false, simChanged = false;
        {
            std::lock_guard<std::mutex> lock(m_);
            wanted = wantedPath_;
            keys.swap(queuedKeys_);
            fcuPresses.swap(queuedFcu_);
            if (cfgChanged_) {
                // set anew on the MCDU page: the screen shows exactly that
                if (active_.autoBrightness != cfg_.autoBrightness || active_.screenPercent != cfg_.screenPercent || active_.autoScreen != cfg_.autoScreen) brightnessOffset_ = 0;
                active_ = cfg_;
                cfgChanged_ = false;
                reconfigure = true;
            }
            if (std::exchange(clearOffset_, false)) brightnessOffset_ = 0;
            if (!(activeSim_ == sim_)) {
                SimState lampsAside = activeSim_;  // a lamp turning on or off is not another aircraft: it must not wake or reset anything
                lampsAside.lamps = sim_.lamps;
                lampsAside.hasLamps = sim_.hasLamps;
                simChanged = !(lampsAside == sim_);
                activeSim_ = sim_;
            }
            status_.simMode = simOwns();
            status_.desktopInSim = desktopInSim();
            status_.simScreen = simOwns() && (link_.hasScreen() || mirrorShown_ || avionicsMode());
            status_.sleeping = sleeping_;
            status_.ambientPercent = ambient_;
            status_.screenLevelPercent = screenShown_;
            status_.keysLevelPercent = fd_ >= 0 ? keysShown_ : -1;
            status_.ledLevelPercent = fd_ >= 0 ? ledsShown_ : -1;
            status_.brightnessOffset = brightnessOffset_;
        }
        // the Game API's programs, and who has the screen now
        if (api_) {
            if (const uint64_t v = api_->version(); v != apiVersion_) {
                apiVersion_ = v;
                sources_ = api_->sources();
                prompt_ = api_->pending();
                nextRefresh_ = Clock::time_point{};
            }
        }
        // the plugins' pages: new ones, a redraw they asked for, and the screen when something they wait for happened
        {
            std::lock_guard<std::mutex> lock(m_);
            if (pagesVersion_ != pagesSeen_) {
                pluginPages_ = addedPages_;
                pagesSeen_ = pagesVersion_;
            }
        }
        for (const PluginPages& p : pluginPages_) {
            if (p.app->takeDirty() && p.app.get() == ownerPages()) nextRefresh_ = Clock::time_point{};
            if (p.app->takeScreenRequest() && owner_ == Owner::Desktop && !activeSim_.active) setOwner(Mode{Owner::Plugin, p.id, p.name});
        }
        if (const std::vector<Mode> now_modes = modes(); now_modes != lastModes_) {
            reconcileOwner(lastModes_, now_modes);
            lastModes_ = now_modes;
            std::vector<std::string> names;
            for (const Mode& m : now_modes)
                if (m.owner != Owner::Desktop) names.push_back(m.name);
            pages_.setModes(std::move(names));
            nextRefresh_ = Clock::time_point{};
            if (!lostPages_.empty() && now > lostUntil_) lostPages_.clear();
            for (const PluginPages& p : pluginPages_)
                if (!lostPages_.empty() && p.name == lostPages_ && !activeSim_.active) {  // reloaded: the screen is theirs again
                    setOwner(Mode{Owner::Plugin, p.id, p.name});
                    lostPages_.clear();
                }
        }
        publishOwner();
        if (reconfigure) {
            pages_.configure(active_);
            switch_.configure(switchKey(), active_.switchHold);
            avionics_.setTemperatures(active_.avionicsTemp);
            avionics_.setFuelUnit(active_.avionicsFuel);
            applyLights(false);
            nextRefresh_ = Clock::time_point{};
        }
        // Also while the aircraft has the unit: a job says its name only when it starts, and may say nothing more until it ends.
        // It costs next to nothing while no program reports progress.
        progress_.setWanted(true);
        progress_.process();
        if (simChanged) {
            link_.setWanted(activeSim_.active && activeSim_.simBridge);
            if (simOwns()) {
                mediaControl_.close();
                systemInfo_.release();
            }
            sleeping_ = false;
            lastKey_ = now;
            nextRefresh_ = Clock::time_point{};
            avionics_.reset();
            avionics_.setG3000(activeSim_.g3000, activeSim_.g3000Vertical);
            avionics_.setElectric(activeSim_.g3000Vertical);
            avionics_.setControlPad(activeSim_.g1000Pad);
        }
        // the avionics pages' values: read only while they can be on screen
        if (avionicsMode() != avionicsWatched_) {
            avionicsWatched_ = avionicsMode();
            if (hooks_.watchCodes) hooks_.watchCodes(avionicsWatched_ ? AvionicsPages::codes() : std::vector<std::string>{});
            if (!avionicsWatched_ && waypointsWanted_ && hooks_.wantWaypoints) {
                waypointsWanted_ = false;
                hooks_.wantWaypoints(false);
            }
        }
        if (!openPath_.empty() && openPath_ != wanted) closeDevice("unplugged");
        if (fd_ < 0 && !wanted.empty() && now >= retryOpenAt_) openDevice(wanted);

        for (Key k : keys) {  // the on-screen panel: a click cannot be held, so a free switch key switches on the click
            if (tryBind(k)) continue;
            if (switchable() && switch_.is(k) && keyIsFree(k)) cycleOwner();
            else handleKey(k);
        }
        for (fcu::Button b : fcuPresses) {  // the FCU, given to the owner of the screen by publishFcu()
            if (menuOpen_ || (prompt_ && owner_ != Owner::Sim)) continue;
            if (owner_ == Owner::App && api_) api_->sendFcu(ownerApp_, b);
            else if (auto* fcu = dynamic_cast<fcu::FcuClient*>(ownerPages())) fcu->onFcu(b);
            nextRefresh_ = Clock::time_point{};
            lastKey_ = now;  // someone is there: the screen stays awake
            sleeping_ = false;
        }
        // the switch key held long enough
        if (switch_.tick(now) == SwitchKey::Action::Toggle) cycleOwner();
        typingStep(now);

        // sleep: never while the aircraft or a game owns the unit
        const bool canSleep = !simOwns() && owner_ != Owner::App && !(ownerPages() && ownerPages()->keepAwake()) && active_.sleepMinutes > 0;
        const auto sleepAt = lastKey_ + std::chrono::minutes(active_.sleepMinutes);
        if (canSleep && !sleeping_ && now >= sleepAt) {
            sleeping_ = true;
            nextRefresh_ = Clock::time_point{};
        }
        if (link_.takeChanged()) nextRefresh_ = Clock::time_point{};
        bool panelOpen;
        {
            std::lock_guard<std::mutex> lock(m_);
            panelOpen = panelOpen_;
        }
        const ScreenLayout* layout = activeSim_.iniBuildsKeys ? &airbusLayout() : activeSim_.wt21 ? &wt21Layout() : nullptr;
        mirror_.setWanted(simOwns() && (fd_ >= 0 || panelOpen) ? layout : nullptr);
        syncShown(fd_ >= 0 || panelOpen);  // plugin pages: told when they are on a screen someone sees (they may stop their work when not)
        if (mirror_.takeChanged()) nextRefresh_ = Clock::time_point{};

        // the weather: asked for only while its page is on screen
        WeatherResult weatherResult;
        if (weather_.take(weatherResult)) {
            pages_.setWeather(weatherResult);
            nextWeather_ = now + (weatherResult.status == WeatherStatus::Ok || weatherResult.status == WeatherStatus::NoReport ? kWeatherInterval : kWeatherRetry);
            nextRefresh_ = Clock::time_point{};
        }
        if (!simOwns() && !sleeping_ && pages_.wantsWeather() && !pages_.homeAirport().empty() && (pages_.takeWeatherRequest() || now >= nextWeather_)) {
            WeatherResult loading;
            loading.status = WeatherStatus::Loading;
            pages_.setWeather(loading);
            weather_.fetch(pages_.homeAirport());
            nextWeather_ = now + kWeatherRetry;
            nextRefresh_ = Clock::time_point{};
        }

        if (now >= nextRefresh_) {
            renderScreen(now);
            publishFcu(fd_ >= 0 || panelOpen);
            applyLights(false);
            const bool own = !simOwns() && owner_ != Owner::App && owner_ != Owner::Plugin && !menuOpen_ && !(prompt_ && owner_ != Owner::Sim);  // the desktop pages
            const bool plugin = ownerPages() && !menuOpen_ && !(prompt_ && owner_ != Owner::Sim);
            const int refresh = sleeping_ ? 0 : avionicsMode() ? kAvionicsRefreshMs : own ? pages_.refreshMs() : plugin ? ownerPages()->refreshMs() : 0;
            nextRefresh_ = refresh > 0 ? now + std::chrono::milliseconds(refresh) : Clock::time_point::max();
            if (now < toastUntil_) nextRefresh_ = std::min(nextRefresh_, toastUntil_);  // the toast goes away again
        }
        // BRT or DIM held down: a step every kRepeatEvery after kRepeatDelay
        const bool brtHeld = keysDown_.test(static_cast<size_t>(Key::Brt)), dimHeld = keysDown_.test(static_cast<size_t>(Key::Dim));
        if (fd_ >= 0 && (brtHeld != dimHeld) && !sleeping_ && holdStart_ != Clock::time_point{}) {
            if (now >= nextRepeat_) {
                stepBrightness(brtHeld);
                nextRepeat_ = now + kRepeatEvery;
            }
        } else {
            holdStart_ = Clock::time_point{};
        }
        // the CJ4: CLR held down clears the whole scratchpad, as on the real FMC (one CLR already went out on the press)
        if (clrLongAt_ != Clock::time_point{}) {
            if (fd_ < 0 || !keysDown_.test(static_cast<size_t>(Key::Clr)) || !simOwns() || !activeSim_.wt21) {
                clrLongAt_ = Clock::time_point{};
            } else if (now >= clrLongAt_) {
                clrLongAt_ = Clock::time_point{};
                uint16_t product;
                {
                    std::lock_guard<std::mutex> lock(m_);
                    product = productId_;
                }
                const std::string event = wt21KeyEvent(Key::Clr, product) + "_LONG";
                if (hooks_.fireHEvent) hooks_.fireHEvent(event);
                mirror_.boost();
            }
        }
        applyLights(false);  // the room light changes on its own: only a changed level is sent
        applyFont();
        sendScreen(now);

        // Sleep until something is due.
        auto until = nextRefresh_;
        if (fd_ >= 0 && (!sentValid_ || !(sent_ == desired_))) until = std::min(until, nextSend_);
        if (fd_ < 0 && !wanted.empty()) until = std::min(until, retryOpenAt_);
        if (canSleep && !sleeping_) until = std::min(until, sleepAt);
        if (holdStart_ != Clock::time_point{}) until = std::min(until, nextRepeat_);
        if (clrLongAt_ != Clock::time_point{}) until = std::min(until, clrLongAt_);
        if (const auto due = switch_.due()) until = std::min(until, *due);
        if (typing_.phase != TypePhase::Idle) until = std::min(until, std::max(typing_.next, now + std::chrono::milliseconds(20)));
        if (fd_ >= 0 && active_.autoBrightness) until = std::min(until, now + std::chrono::seconds(1));  // the room light, once a second
        if (!simOwns() && !sleeping_ && pages_.wantsWeather() && !pages_.homeAirport().empty()) until = std::min(until, std::max(nextWeather_, Clock::now() + std::chrono::seconds(1)));
        if (activeSim_.active && activeSim_.simBridge && !link_.connected()) until = std::min(until, now + std::chrono::seconds(1));
        const auto waitMs = std::chrono::duration_cast<std::chrono::milliseconds>(until - Clock::now()).count();
        const int timeout = static_cast<int>(std::clamp<long long>(waitMs, 0, 60000));

        pollfd pfds[5];
        nfds_t count = 0;
        pfds[count++] = {wakeFd_, POLLIN, 0};
        const int hidIndex = fd_ >= 0 ? static_cast<int>(count) : -1;
        if (fd_ >= 0) pfds[count++] = {fd_, POLLIN, 0};
        const int linkIndex = link_.fd() >= 0 ? static_cast<int>(count) : -1;
        if (link_.fd() >= 0) pfds[count++] = {link_.fd(), link_.pollEvents(), 0};
        if (progress_.fd() >= 0) pfds[count++] = {progress_.fd(), progress_.events(), 0};
        const int termIndex = terminal_.fd() >= 0 ? static_cast<int>(count) : -1;
        if (termIndex >= 0) pfds[count++] = {terminal_.fd(), POLLIN, 0};
        apps.unlock();
        const int rc = ::poll(pfds, count, timeout);
        apps.lock();
        if (rc > 0 && (pfds[0].revents & POLLIN)) {
            uint64_t drained;
            const ssize_t n = ::read(wakeFd_, &drained, sizeof drained);
            (void)n;
        }
        if (hidIndex >= 0 && pfds[hidIndex].revents) {
            if (pfds[hidIndex].revents & (POLLERR | POLLHUP | POLLNVAL)) {
                closeDevice("unplugged");
                retryOpenAt_ = Clock::now() + kReopenDelay;
            } else {
                readDevice();
                // The sensors report without pause: wait a moment so that they cost a few wake-ups a second, not hundreds.
                if (fd_ >= 0) {
                    timespec ts{0, kReadCoalesceMs * 1000000L};
                    nanosleep(&ts, nullptr);
                }
            }
        }
        link_.process(linkIndex >= 0 ? pfds[linkIndex].revents : 0);
        // the shell's output: always read (a full terminal would stop it), shown when its page is on screen
        if (termIndex >= 0 && pfds[termIndex].revents && terminal_.read() && pages_.wantsTerminal()) nextRefresh_ = Clock::time_point{};
    }
    if (avionicsWatched_ && hooks_.watchCodes) hooks_.watchCodes({});
    if (waypointsWanted_ && hooks_.wantWaypoints) hooks_.wantWaypoints(false);
    // no unit and no panel: no program is on screen any more (it stops sending its values); the modes are worked out again next time
    if (api_) api_->setShown(0);
    {
        std::lock_guard<std::mutex> apps(appsMutex_);  // removeApp() may be forgetting the same pages
        syncShown(false);
        publishFcu(false);
    }
    owner_ = Owner::Desktop;
    ownerApp_ = 0;
    lastModes_.clear();
    returnTo_.clear();
    apiVersion_ = 0;
    menuOpen_ = false;
    blankDevice();
    closeDevice("stopped");
    link_.setWanted(false);
    mediaControl_.close();
    systemInfo_.release();
    weather_.cancel();
    progress_.setWanted(false);
    terminal_.stop();
    std::lock_guard<std::mutex> lock(m_);
    status_.running = false;
}

}  // namespace lr::mcdu
