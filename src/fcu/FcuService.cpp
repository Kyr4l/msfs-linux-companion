// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "fcu/FcuService.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "haptics/WinwingHid.hpp"
#include "util/Isolated.hpp"
#include "util/Log.hpp"

namespace lr::fcu {

namespace {
constexpr auto kReopenDelay = std::chrono::seconds(3);
constexpr auto kSwitchHold = std::chrono::milliseconds(900);
constexpr auto kBindTimeout = std::chrono::seconds(20);
constexpr auto kSimRefresh = std::chrono::milliseconds(100);   // the aircraft's values: a knob's turn shows at once
constexpr auto kDesktopRefresh = std::chrono::milliseconds(250);
constexpr auto kChangedGap = std::chrono::milliseconds(25);   // a changed sim value is shown at once, but no more than 40 times a second
constexpr auto kSourceInterval = std::chrono::seconds(2);      // PC load, temperatures, the microphone
constexpr auto kTimerDoneFor = std::chrono::seconds(60);       // a finished timer blinks this long

uint32_t bit(Button b) { return 1u << static_cast<unsigned>(b); }
bool isTurn(Button b) {
    switch (b) {
        case Button::SpdDec: case Button::SpdInc: case Button::HdgDec: case Button::HdgInc:
        case Button::AltDec: case Button::AltInc: case Button::VsDec: case Button::VsInc: return true;
        default: return false;
    }
}
// The knob a turn, push or pull belongs to ("spd", "hdg", "alt", "vs"), "" for a button
const char* knobOf(Button b) {
    switch (b) {
        case Button::SpdDec: case Button::SpdInc: case Button::SpdPush: case Button::SpdPull: return "spd";
        case Button::HdgDec: case Button::HdgInc: case Button::HdgPush: case Button::HdgPull: return "hdg";
        case Button::AltDec: case Button::AltInc: case Button::AltPush: case Button::AltPull: return "alt";
        case Button::VsDec: case Button::VsInc: case Button::VsPush: case Button::VsPull: return "vs";
        default: return "";
    }
}
bool isInit(const uint8_t* d, size_t n) {
    if (n != kReportSize || d[0] != 0xF0 || d[1] != 0x02) return false;
    for (size_t i = 2; i < n; ++i)
        if (d[i]) return false;
    return true;
}
}  // namespace

FcuService::FcuService(Hooks hooks) : hooks_(std::move(hooks)) {
    wakeFd_ = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    timerLeft_ = timerSet_;
}

FcuService::~FcuService() {
    stop();
    if (wakeFd_ >= 0) ::close(wakeFd_);
}

void FcuService::wake() {
    if (wakeFd_ < 0) return;
    const uint64_t one = 1;
    const ssize_t n = ::write(wakeFd_, &one, sizeof one);
    (void)n;
}

void FcuService::configure(const desktop::FcuConfig& cfg) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (cfg == cfg_) return;
        cfg_ = cfg;
    }
    wake();
}

void FcuService::setDevice(const std::string& path, uint16_t productId) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (wantedPath_ == path && productId_ == productId) return;
        wantedPath_ = path;
        productId_ = productId;
    }
    updateThread();
    wake();
}

void FcuService::setSim(const SimState& sim) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (sim == sim_) return;
        sim_ = sim;
    }
    wake();
}

void FcuService::setMapping(const Readings& readings, uint32_t boundButtons) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (readings == readings_ && boundButtons == bound_) return;
        readings_ = readings;
        bound_ = boundButtons;
    }
    wake();
}

void FcuService::setPanelOpen(bool open) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (panelOpen_ == open) return;
        panelOpen_ = open;
    }
    updateThread();
}

void FcuService::setApp(const std::string& owner, const std::optional<AppView>& view) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (view == app_ && owner == appOwner_) return;
        app_ = view;
        appOwner_ = owner;
    }
    wake();
}

void FcuService::simValuesChanged() {
    if (!simChanged_.exchange(true)) wake();
}

void FcuService::pressButton(Button b) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (clicks_.size() < 16) clicks_.push_back(b);  // a few at most: the thread takes them at once
    }
    wake();
}

void FcuService::bindButton(bool on) {
    std::lock_guard<std::mutex> lock(m_);
    binding_ = on;
    bindingSince_ = Clock::now();
    if (on) boundButton_.clear();
    status_.binding = on;
}

std::string FcuService::takeBoundButton() {
    std::lock_guard<std::mutex> lock(m_);
    std::string b = std::move(boundButton_);
    boundButton_.clear();
    return b;
}

ServiceStatus FcuService::status() const {
    std::lock_guard<std::mutex> lock(m_);
    return status_;
}

void FcuService::updateThread() {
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

void FcuService::stop() {
    running_ = false;
    wake();
    if (thread_.joinable()) thread_.join();
}

// ---------------------------------------------------------------- the device

void FcuService::openDevice(const std::string& path) {
    retryOpenAt_ = Clock::now() + kReopenDelay;
    if (isolatedRun()) return;  // a test run never touches a real unit
    fd_ = ::open(path.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd_ < 0) {
        const std::string why = strerror(errno);
        std::lock_guard<std::mutex> lock(m_);
        if (status_.error != why) LOG_WARN("FCU: cannot open %s: %s", path.c_str(), why.c_str());
        status_.error = why;
        return;
    }
    openPath_ = path;
    bitsValid_ = false;
    sentValid_ = false;
    lampsValid_ = false;
    std::fill(std::begin(lastLevels_), std::end(lastLevels_), -1);
    const Report init = encodeInit();
    write(init.data(), init.size());
    nextRefresh_ = Clock::time_point{};
    LOG_INFO("FCU: %s opened", path.c_str());
    std::lock_guard<std::mutex> lock(m_);
    status_.deviceOpen = true;
    status_.devicePath = path;
    status_.error.clear();
}

void FcuService::closeDevice(const char* reason) {
    if (fd_ >= 0) {
        ::close(fd_);
        LOG_INFO("FCU: closed (%s)", reason);
    }
    fd_ = -1;
    openPath_.clear();
    std::lock_guard<std::mutex> lock(m_);
    status_.deviceOpen = false;
    status_.devicePath.clear();
    status_.buttonsDown = 0;
}

// Only the frames of haptics/WinwingHid.hpp's lists, to the FCU's own controller, and the set-up report.
bool FcuService::write(const uint8_t* data, size_t size) {
    if (fd_ < 0) return false;
    bool allowed = false;
    if (size == 14) allowed = haptics::winwingFrameAllowed(data) && data[1] == kDevice && data[2] == kFamily;
    else if (size == kReportSize) allowed = isInit(data, size) || haptics::winwingLiveReportAllowed(data, kDevice, kFamily);
    if (!allowed) {
        LOG_WARN("FCU: report 0x%02x refused (not one this program may send)", size ? data[0] : 0);
        return false;
    }
    const ssize_t n = ::write(fd_, data, size);
    if (n == static_cast<ssize_t>(size)) return true;
    if (n < 0 && (errno == ENODEV || errno == EIO || errno == ENXIO)) closeDevice("write failed");
    return false;
}

void FcuService::readDevice() {
    uint8_t buf[256];
    for (int i = 0; i < 64; ++i) {  // what is waiting, a bounded number of reports
        const ssize_t n = ::read(fd_, buf, sizeof buf);
        if (n < 0) {
            if (errno == ENODEV || errno == EIO || errno == ENXIO) closeDevice("unplugged");
            return;
        }
        uint32_t bits = 0;
        if (parseButtons(buf, static_cast<size_t>(n), bits)) onButtons(bits & ((1u << kButtonCount) - 1), Clock::now());
    }
}

// ---------------------------------------------------------------- buttons

void FcuService::onButtons(uint32_t bits, Clock::time_point now) {
    if (!bitsValid_) {  // the first report: only where the 100/1000 switch stands
        bits_ = bits;
        bitsValid_ = true;
        alt1000_ = bits & bit(Button::Alt1000);
        return;
    }
    const uint32_t changed = bits ^ bits_;
    bits_ = bits;
    alt1000_ = bits & bit(Button::Alt1000);
    for (int i = 0; i < kButtonCount; ++i) {
        if (!(changed & (1u << i))) continue;
        const Button b = static_cast<Button>(i);
        const bool pressed = bits & (1u << i);
        {
            std::lock_guard<std::mutex> lock(m_);
            if (binding_ && pressed && !isTurn(b) && b != Button::Alt100 && b != Button::Alt1000) {
                boundButton_ = buttonId(b);
                binding_ = false;
                status_.binding = false;
                continue;
            }
        }
        if (b == Button::Alt100 || b == Button::Alt1000) {  // the switch's new position
            act(b, pressed);
            continue;
        }
        if (active_.active && !activeApp_ && active_cfg_.switchButton == buttonId(b)) {
            if (!active_cfg_.switchHold) {
                if (pressed) {
                    desktopInSim_ = !desktopInSim_;
                    nextRefresh_ = Clock::time_point{};
                }
                continue;
            }
            if (pressed) {  // held: the switch; a short press: what the button does
                switchDown_ = true;
                switchUsed_ = false;
                switchDownAt_ = now;
            } else if (switchDown_) {
                switchDown_ = false;
                if (!switchUsed_) act(b, true), act(b, false);
            }
            continue;
        }
        act(b, pressed);
    }
}

void FcuService::act(Button b, bool pressed) {
    if (activeApp_) {  // every press goes to the owner of the MCDU's screen, the 100 / 1000 switch included
        if (pressed && hooks_.appPress) hooks_.appPress(b);
        nextRefresh_ = Clock::time_point{};
        return;
    }
    if (simOwns()) {
        if (hooks_.input) hooks_.input(b, pressed);
        if (activeBound_ & bit(b)) {  // the profile's binding acts instead
            nextRefresh_ = Clock::time_point{};
            return;
        }
        if (!pressed) return;
        if (std::find(active_cfg_.flightOff.begin(), active_cfg_.flightOff.end(), buttonId(b)) != active_cfg_.flightOff.end()) return;
        const std::string code = actionCode(active_.kind, b, alt1000_);
        if (!code.empty() && hooks_.fireCode) hooks_.fireCode(code);
        nextRefresh_ = Clock::time_point{};
        return;
    }
    if (!pressed) return;
    desktopPress(b);
    nextRefresh_ = Clock::time_point{};
}

void FcuService::desktopPress(Button b) {
    if (const std::string knob = knobOf(b); !knob.empty()) {
        const std::string& fn = knob == "spd" ? active_cfg_.spdKnob : knob == "hdg" ? active_cfg_.hdgKnob : knob == "alt" ? active_cfg_.altKnob : active_cfg_.vsKnob;
        if (fn == "timer") timerKnob(b);
        else if (fn == "mcdu_scroll" && hooks_.mcduKey) {
            if (b == Button::SpdInc || b == Button::HdgInc || b == Button::AltInc || b == Button::VsInc) hooks_.mcduKey(mcdu::Key::DownArrow);
            else if (b == Button::SpdDec || b == Button::HdgDec || b == Button::AltDec || b == Button::VsDec) hooks_.mcduKey(mcdu::Key::UpArrow);
        }
        return;
    }
    const std::string fn = active_cfg_.buttonFunction(buttonId(b));
    if (fn == "mic") {
        audio_.toggleMic();
        nextAudio_ = Clock::time_point{};
    } else if (fn == "deafen") {  // as in a voice app: who cannot hear does not talk either
        audioState_ = audio_.read(activeComms_);
        const bool deafen = !audioState_.soundMuted;
        audio_.setSoundMuted(activeComms_, deafen);
        if (deafen && !audioState_.voiceMuted) {
            audio_.setVoiceMuted(activeComms_, true);
            deafenMutedVoice_ = true;
        } else if (!deafen && deafenMutedVoice_) {
            audio_.setVoiceMuted(activeComms_, false);
            deafenMutedVoice_ = false;
        }
        nextAudio_ = Clock::time_point{};
    } else if (fn == "timer") {
        timerToggle();
    } else if (fn == "voice") {  // the TX lamp's button mutes its microphone, as Mute mic
        audio_.toggleMic(active_cfg_.voiceSource);
        nextAudio_ = Clock::time_point{};
    } else if (fn == "output") {
        const std::string& to = outputNow_ == active_cfg_.outputLit ? active_cfg_.outputUnlit : active_cfg_.outputLit;
        if (!to.empty() && audio_.switchOutput(to)) outputNow_ = to;
        nextOutput_ = Clock::now() + kSourceInterval;
    } else if (fn == "progress") {
        progressDone_ = false;
    } else if (fn == "play_pause" || fn == "next" || fn == "previous") {
        media_.command(fn == "next" ? desktop::MediaCommand::Next : fn == "previous" ? desktop::MediaCommand::Previous : desktop::MediaCommand::PlayPause);
        mediaOpen_ = true;
    }
}

// ---------------------------------------------------------------- the timer

void FcuService::timerKnob(Button b) {
    const auto now = Clock::now();
    const bool up = b == Button::SpdInc || b == Button::HdgInc || b == Button::AltInc || b == Button::VsInc;
    const bool down = b == Button::SpdDec || b == Button::HdgDec || b == Button::AltDec || b == Button::VsDec;
    if (up || down) {
        if (timerRunning_) {  // a minute more or less while it runs
            timerEnd_ += std::chrono::seconds(up ? 60 : -60);
            if (timerEnd_ < now) timerEnd_ = now;
        } else {
            timerSet_ = std::clamp(timerSet_ + (up ? 60 : -60), 60, 99 * 60);
            timerLeft_ = timerSet_;
            timerDone_ = false;
        }
    } else if (b == Button::SpdPush || b == Button::HdgPush || b == Button::AltPush || b == Button::VsPush) {
        timerToggle();
    } else {  // pull: back to the time set
        timerRunning_ = false;
        timerDone_ = false;
        timerLeft_ = timerSet_;
    }
}

void FcuService::timerToggle() {
    const auto now = Clock::now();
    if (timerDone_) {
        timerDone_ = false;
        timerLeft_ = timerSet_;
    } else if (timerRunning_) {
        timerLeft_ = static_cast<int>(std::chrono::ceil<std::chrono::seconds>(timerEnd_ - now).count());
        timerRunning_ = false;
    } else {
        if (timerLeft_ <= 0) timerLeft_ = timerSet_;
        timerEnd_ = now + std::chrono::seconds(timerLeft_);
        timerRunning_ = true;
    }
}

// ---------------------------------------------------------------- what is shown

void FcuService::readDesktopSources(Clock::time_point now) {
    auto shows = [&](const char* what) {
        return active_cfg_.spdShows == what || active_cfg_.hdgShows == what || active_cfg_.altShows == what || active_cfg_.vsShows == what;
    };
    auto button = [&](const char* fn) {
        return std::any_of(active_cfg_.buttons.begin(), active_cfg_.buttons.end(), [&](const auto& p) { return p.second == fn; });
    };
    const bool desk = !simOwns();
    const bool system = desk && (shows("cpu") || shows("cpu_temp") || shows("gpu") || shows("gpu_temp") || shows("ram") || shows("net_down") || shows("net_up"));
    if (system && now >= nextSample_) {
        sample_ = systemInfo_.read();
        systemHeld_ = true;
        nextSample_ = now + kSourceInterval;
    } else if (!system && systemHeld_) {
        systemInfo_.release();  // lets the graphics card sleep again
        systemHeld_ = false;
        sample_ = {};
    }
    pinger_.setHost(desk && shows("ping") ? active_cfg_.pingHost : std::string());
    if (desk && button("output")) {
        if (now >= nextOutput_) outputNow_ = audio_.defaultOutput(), nextOutput_ = now + kSourceInterval;
    } else {
        outputNow_.clear();
        nextOutput_ = Clock::time_point{};
    }
    if (desk && button("voice")) {
        talking_ = voice_.update(now, active_cfg_.voiceDb, active_cfg_.voiceSource);
        voiceOn_ = true;
    } else if (voiceOn_) {
        voice_.stop();  // the microphone is let go at once
        voiceOn_ = talking_ = false;
    }
    const bool progress = desk && (shows("progress") || button("progress"));
    progress_.setWanted(progress);
    if (progress) {
        progress_.process();
        tasks_ = progress_.tracker().tasks(now);
        std::map<std::string, int> seen;
        for (const auto& t : tasks_) {
            const auto was = lastTasks_.find(t.key);
            if (t.percent >= 100 && was != lastTasks_.end() && was->second < 100) progressDone_ = true;
            seen[t.key] = t.percent;
        }
        for (const auto& [key, percent] : lastTasks_)
            if (percent >= 0 && percent < 100 && !seen.count(key)) progressDone_ = true;  // ended without saying 100
        lastTasks_ = std::move(seen);
    } else {
        tasks_.clear();
        lastTasks_.clear();
    }
    bool audio = false;
    for (const auto& [id, fn] : active_cfg_.buttons) audio = audio || fn == "mic" || fn == "deafen";
    if (!simOwns() && audio && now >= nextAudio_) {
        audioState_ = audio_.read(activeComms_);
        nextAudio_ = now + kSourceInterval;
    }
    if (simOwns() && mediaOpen_) {
        media_.close();
        mediaOpen_ = false;
    }
}

std::string FcuService::desktopValue(const std::string& what, size_t width, Clock::time_point now) {
    char buf[24] = "";
    auto number = [&](long v) {
        if (v < 0) return std::string(width, '-');
        std::snprintf(buf, sizeof buf, "%ld", v);
        return std::strlen(buf) > width ? std::string(width, '9') : std::string(buf);  // the display would cut its first digits
    };
    // KB/s, or MB/s when that does not fit
    auto speed = [&](double bytes) {
        if (bytes < 0) return number(-1);
        const long kb = std::lround(bytes / 1000);
        return std::to_string(kb).size() <= width ? number(kb) : number(std::lround(bytes / 1e6));
    };
    const mcdu::GpuSample* gpu = nullptr;
    for (const auto& g : sample_.gpus)
        if (g.loadPercent >= 0 || g.tempC >= 0) { gpu = &g; break; }
    if (what == "cpu") return number(sample_.cpuPercent < 0 ? -1 : std::lround(sample_.cpuPercent));
    if (what == "cpu_temp") return number(sample_.cpuTempC);
    if (what == "gpu") return number(gpu ? gpu->loadPercent : -1);
    if (what == "gpu_temp") return number(gpu ? gpu->tempC : -1);
    if (what == "ping") return number(pinger_.latencyMs());
    if (what == "net_down") return speed(sample_.downBytesPerSecond);
    if (what == "net_up") return speed(sample_.upBytesPerSecond);
    if (what == "progress") return tasks_.empty() ? std::string() : number(std::min(tasks_.front().percent, 100));
    if (what == "ram") return number(sample_.memTotalGb > 0 ? std::lround(100.0 * sample_.memUsedGb / sample_.memTotalGb) : -1);
    if (what == "clock") {
        const std::time_t t = std::time(nullptr);
        std::tm tm{};
        localtime_r(&t, &tm);
        if (width >= 5) std::snprintf(buf, sizeof buf, "%02d %02d", tm.tm_hour, tm.tm_min);
        else if (width == 4) std::snprintf(buf, sizeof buf, "%02d%02d", tm.tm_hour, tm.tm_min);
        else std::snprintf(buf, sizeof buf, "%02d", tm.tm_hour);
        return buf;
    }
    if (what == "timer") {
        const int left = timerRunning_ ? static_cast<int>(std::chrono::ceil<std::chrono::seconds>(timerEnd_ - now).count()) : timerLeft_;
        if (timerDone_ && (std::chrono::duration_cast<std::chrono::milliseconds>(now - timerDoneAt_).count() / 500) % 2) return {};  // blinks
        const int s = std::max(left, 0);
        if (width >= 5) std::snprintf(buf, sizeof buf, "%02d %02d", s / 60, s % 60);
        else if (width == 4) std::snprintf(buf, sizeof buf, "%02d%02d", s / 60, s % 60);
        else std::snprintf(buf, sizeof buf, "%d", (s + 59) / 60);
        return buf;
    }
    return {};
}

Display FcuService::desktopDisplay(Clock::time_point now) {
    Display d;  // no labels on the desktop: they would say SPD or ALT over a temperature
    d.spd = desktopValue(active_cfg_.spdShows, 3, now);
    d.hdg = desktopValue(active_cfg_.hdgShows, 3, now);
    d.alt = desktopValue(active_cfg_.altShows, 5, now);
    d.vs = desktopValue(active_cfg_.vsShows, 4, now);
    return d;
}

Lamps FcuService::desktopLamps(Clock::time_point now) {
    const bool blink = (std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() / 500) % 2;
    auto lit = [&](const char* id) {
        const std::string fn = active_cfg_.buttonFunction(id);
        if (fn == "mic") return audioState_.available && audioState_.micMuted;
        if (fn == "deafen") return audioState_.available && audioState_.soundMuted;
        if (fn == "timer") return timerRunning_ || (timerDone_ && blink);
        if (fn == "voice") return talking_;
        if (fn == "output") return !outputNow_.empty() && outputNow_ == active_cfg_.outputLit;
        if (fn == "progress") return progressDone_ ? blink : !tasks_.empty();  // lit while a task runs, flashes once one ended
        return false;
    };
    Lamps l;
    l.loc = lit("loc"), l.ap1 = lit("ap1"), l.ap2 = lit("ap2"), l.athr = lit("athr"), l.exped = lit("exped"), l.appr = lit("appr");
    return l;
}

Display FcuService::appDisplay(const AppView& v) const {
    Display d;  // no labels: they would say SPD or ALT over something else
    d.spd = appText(v.spd, 3);
    d.hdg = appText(v.hdg, 3);
    d.alt = appText(v.alt, 5);
    d.vs = appText(v.vs, 4);
    d.vsPlus = v.vsSign > 0;
    d.vsMinus = v.vsSign < 0;
    return d;
}

Lamps FcuService::appLamps(const AppView& v, Clock::time_point now) const {
    const bool blink = (std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() / 250) % 2;
    const auto lit = [&](uint8_t bit) { return (v.lamps & bit) != 0 || ((v.flash & bit) != 0 && blink); };
    Lamps l;
    l.loc = lit(kLampLoc), l.ap1 = lit(kLampAp1), l.ap2 = lit(kLampAp2), l.athr = lit(kLampAthr), l.exped = lit(kLampExped), l.appr = lit(kLampAppr);
    return l;
}

void FcuService::sendDisplay(const Display& d, bool force) {
    if (fd_ < 0 || (!force && sentValid_ && d == lastSent_)) return;
    const Report data = encodeDisplay(d, seq_), commit = encodeCommit(seq_);
    if (++seq_ == 0) seq_ = 1;
    if (!write(data.data(), data.size()) || !write(commit.data(), commit.size())) return;
    lastSent_ = d;
    sentValid_ = true;
}

void FcuService::sendLamps(const Lamps& l, bool force) {
    if (fd_ < 0 || (!force && lampsValid_ && l == lastLamps_)) return;
    const std::pair<Led, bool> all[] = {{Led::Loc, l.loc}, {Led::Ap1, l.ap1}, {Led::Ap2, l.ap2}, {Led::Athr, l.athr}, {Led::Exped, l.exped}, {Led::Appr, l.appr}};
    for (const auto& [led, on] : all) {
        const Frame f = encodeLed(led, on ? 1 : 0);
        if (!write(f.data(), f.size())) return;
    }
    lastLamps_ = l;
    lampsValid_ = true;
}

void FcuService::sendLevels(bool force) {
    // Automatic: each light on its curve of the room light the MCDU reads; dark while the MCDU sleeps. No MCDU: the fixed levels.
    const McduLevels m = hooks_.mcduLevels ? hooks_.mcduLevels() : McduLevels{};
    room_ = m.room;
    automatic_ = active_cfg_.autoBrightness && m.room >= 0;
    if (automatic_) {
        levels_[0] = m.asleep ? 0 : std::clamp(desktop::curveAt(active_cfg_.autoBacklight, m.room), 0, 100);
        levels_[1] = m.asleep ? 0 : std::clamp(desktop::curveAt(active_cfg_.autoScreen, m.room), 0, 100);
        levels_[2] = m.asleep ? 0 : std::clamp(desktop::curveAt(active_cfg_.autoLights, m.room), 0, 100);
    } else {
        levels_[0] = std::clamp(active_cfg_.backlightPercent, 0, 100);
        levels_[1] = std::clamp(active_cfg_.screenPercent, 0, 100);
        levels_[2] = std::clamp(active_cfg_.lightsPercent, 0, 100);
    }
    for (int i = 0; i < 3; ++i) levels_[i] = static_cast<int>(std::lround(levels_[i] * std::clamp(scale_[i], 0.0, 1.0)));
    if (fd_ < 0) return;
    const Led ids[3] = {Led::Backlight, Led::Screen, Led::Lights};
    for (int i = 0; i < 3; ++i) {
        if (!force && levels_[i] == lastLevels_[i]) continue;
        const Frame f = encodeLed(ids[i], percentToLevel(levels_[i]));
        if (!write(f.data(), f.size())) return;
        if (ids[i] == Led::Backlight) {  // the EXPED key's own backlight follows the panel's
            const Frame e = encodeLed(Led::ExpedBacklight, percentToLevel(levels_[i]));
            if (!write(e.data(), e.size())) return;
        }
        lastLevels_[i] = levels_[i];
    }
}

void FcuService::refresh(Clock::time_point now) {
    if (timerRunning_ && now >= timerEnd_) {
        timerRunning_ = false;
        timerDone_ = true;
        timerDoneAt_ = now;
        timerLeft_ = 0;
    }
    if (timerDone_ && now - timerDoneAt_ > kTimerDoneFor) timerDone_ = false, timerLeft_ = timerSet_;

    std::vector<std::string> want;
    const bool lighting = simOwns() && active_cfg_.flightDisplays && active_cfg_.aircraftLighting;
    if (simOwns() && active_cfg_.flightDisplays) {
        want = watchedCodes(active_.kind);
        if (lighting)
            for (const std::string& c : lightingCodes(active_.kind)) want.push_back(c);
        for (const auto& [part, r] : activeReadings_)
            if (const std::string src = r.source(); !src.empty() && std::find(want.begin(), want.end(), src) == want.end()) want.push_back(src);
    }
    if (want != watched_) {
        if (hooks_.watchCodes) hooks_.watchCodes(want);
        watched_ = want;
    }
    readDesktopSources(now);
    if (activeApp_) {
        shown_ = appDisplay(*activeApp_);
        lamps_ = appLamps(*activeApp_, now);
    } else if (simOwns()) {
        if (active_cfg_.flightDisplays && hooks_.readCode) {
            shown_ = aircraftDisplay(active_.kind, hooks_.readCode);
            lamps_ = aircraftLamps(active_.kind, hooks_.readCode);
            applyReadings(activeReadings_, shown_, lamps_, hooks_.readCode);
            const AircraftLighting l = lighting ? aircraftLighting(active_.kind, hooks_.readCode) : AircraftLighting{};
            if (l.test) {
                shown_ = testDisplay();
                lamps_ = Lamps{true, true, true, true, true, true};
            } else if (!l.digits) {
                shown_ = {};
            }
            scale_[0] = l.backlight, scale_[1] = l.screen, scale_[2] = l.lamps;
        } else {
            shown_ = {};
            lamps_ = {};
        }
    } else {
        shown_ = desktopDisplay(now);
        lamps_ = desktopLamps(now);
    }
    if (!lighting) scale_[0] = scale_[1] = scale_[2] = 1;
    sendDisplay(shown_, false);
    sendLamps(lamps_, false);
    sendLevels(false);
    lastRefresh_ = now;
    nextRefresh_ = now + (activeApp_ && activeApp_->flash ? std::chrono::milliseconds(250) : simOwns() ? kSimRefresh : kDesktopRefresh);
}

void FcuService::blank() {
    sendDisplay(Display{}, true);
    sendLamps(Lamps{}, true);
    const Led ids[4] = {Led::Backlight, Led::ExpedBacklight, Led::Screen, Led::Lights};
    for (Led id : ids) {
        const Frame f = encodeLed(id, 0);
        write(f.data(), f.size());
    }
}

// ---------------------------------------------------------------- the thread

void FcuService::run() {
    setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), 10);  // the simulator goes first
    {
        std::lock_guard<std::mutex> lock(m_);
        status_.running = true;
    }
    LOG_INFO("FCU: started");
    while (running_.load()) {
        const auto now = Clock::now();
        std::string wanted;
        std::deque<Button> clicks;
        {
            std::lock_guard<std::mutex> lock(m_);
            if (!(cfg_ == active_cfg_)) {
                active_cfg_ = cfg_;
                activeComms_ = cfg_.voiceApp;
                nextRefresh_ = Clock::time_point{};
            }
            if (!(sim_ == active_)) {
                if (!sim_.active) desktopInSim_ = false;  // MSFS closed: the desktop has it, and the next start gives it to the aircraft
                active_ = sim_;
                nextRefresh_ = Clock::time_point{};
            }
            if (app_ != activeApp_ || appOwner_ != activeAppOwner_) {
                if (app_ && appOwner_ != activeAppOwner_) LOG_INFO("FCU: %s has it", appOwner_.c_str());
                else if (!app_ && activeApp_) LOG_INFO("FCU: %s gave it back", activeAppOwner_.c_str());
                activeApp_ = app_;
                activeAppOwner_ = appOwner_;
                nextRefresh_ = Clock::time_point{};
            }
            if (!(readings_ == activeReadings_) || bound_ != activeBound_) {
                activeReadings_ = readings_;
                activeBound_ = bound_;
                nextRefresh_ = Clock::time_point{};
            }
            wanted = wantedPath_;
            clicks.swap(clicks_);
            if (binding_ && now - bindingSince_ > kBindTimeout) binding_ = false, status_.binding = false;
        }
        if (fd_ >= 0 && wanted != openPath_) {
            blank();
            closeDevice(wanted.empty() ? "unplugged" : "another unit");
        }
        if (fd_ < 0 && !wanted.empty() && now >= retryOpenAt_) openDevice(wanted);
        for (Button b : clicks) {
            if (b == Button::Alt100 || b == Button::Alt1000) alt1000_ = b == Button::Alt1000;
            act(b, true);
            act(b, false);  // a click is a press and a release (a binding's release actions)
        }
        if (switchDown_ && !switchUsed_ && now - switchDownAt_ >= kSwitchHold) {
            switchUsed_ = true;
            desktopInSim_ = !desktopInSim_;
            nextRefresh_ = Clock::time_point{};
            LOG_INFO("FCU: %s has it", desktopInSim_ ? "the desktop" : "the aircraft");
        }
        if (simChanged_.exchange(false) && simOwns() && active_cfg_.flightDisplays)
            nextRefresh_ = std::min(nextRefresh_, std::max(lastRefresh_ + kChangedGap, Clock::now()));
        if (Clock::now() >= nextRefresh_) refresh(Clock::now());
        {
            std::lock_guard<std::mutex> lock(m_);
            status_.simOwns = simOwns();
            status_.desktopInSim = active_.active && desktopInSim_;
            status_.owner = activeApp_ ? activeAppOwner_ : simOwns() ? "MSFS" : "Desktop";
            status_.aircraft = active_.aircraft;
            status_.kind = active_.kind;
            status_.productId = productId_;
            status_.display = shown_;
            status_.lamps = lamps_;
            status_.backlight = levels_[0], status_.screen = levels_[1], status_.lights = levels_[2];
            status_.automatic = automatic_;
            status_.room = room_;
            const auto left = timerRunning_ ? std::chrono::ceil<std::chrono::seconds>(timerEnd_ - Clock::now()).count() : timerLeft_;
            status_.timerRunning = timerRunning_, status_.timerDone = timerDone_, status_.timerSeconds = static_cast<int>(std::max<long>(left, 0));
            status_.buttonsDown = bitsValid_ ? bits_ : 0;
            status_.voiceDb = voiceOn_ ? static_cast<int>(std::lround(voice_.levelDb())) : -120;
        }

        pollfd pfds[2];
        int n = 0;
        pfds[n++] = {wakeFd_, POLLIN, 0};
        if (fd_ >= 0) pfds[n++] = {fd_, POLLIN, 0};
        auto wait = std::chrono::duration_cast<std::chrono::milliseconds>(nextRefresh_ - Clock::now()).count();
        if (switchDown_ && !switchUsed_) wait = std::min<long>(wait, 50);
        if (fd_ < 0 && !wanted.empty()) wait = std::min<long>(wait, 1000);
        ::poll(pfds, static_cast<nfds_t>(n), static_cast<int>(std::clamp<long>(wait, 0, 1000)));
        if (pfds[0].revents & POLLIN) {
            uint64_t v;
            const ssize_t r = ::read(wakeFd_, &v, sizeof v);
            (void)r;
        }
        if (n > 1 && fd_ >= 0) {
            if (pfds[1].revents & (POLLERR | POLLHUP | POLLNVAL)) closeDevice("unplugged");
            else if (pfds[1].revents & POLLIN) readDevice();
        }
    }
    if (fd_ >= 0) {
        blank();
        closeDevice("stopped");
    }
    if (!watched_.empty() && hooks_.watchCodes) hooks_.watchCodes({});
    watched_.clear();
    if (systemHeld_) systemInfo_.release(), systemHeld_ = false;
    if (mediaOpen_) media_.close(), mediaOpen_ = false;
    pinger_.setHost({});
    voice_.stop(), voiceOn_ = talking_ = false;
    progress_.setWanted(false);
    std::lock_guard<std::mutex> lock(m_);
    status_.running = false;
    LOG_INFO("FCU: stopped");
}

}  // namespace lr::fcu
