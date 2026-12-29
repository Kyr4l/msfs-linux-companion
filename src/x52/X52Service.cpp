// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "x52/X52Service.hpp"

#include <fcntl.h>
#include <linux/input.h>
#include <linux/usbdevice_fs.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <ctime>
#include <tuple>

#include "util/Isolated.hpp"
#include "util/Log.hpp"

namespace lr::x52 {

namespace {
using namespace std::chrono_literals;
constexpr auto kReopenDelay = 3s;
constexpr auto kSimRefresh = 100ms;     // the sim's values: a knob's turn shows at once
constexpr auto kDesktopRefresh = 500ms;
constexpr auto kPcInterval = 2s;        // load, temperature, memory, volume (only while the PC page shows)
constexpr auto kDarkRestart = 300ms;  // the i dark through the blink: restarted this often (0.4 s held in a test on the unit)
constexpr int kTimeoutMs = 1000;
}  // namespace

X52Service::X52Service(Hooks hooks) : hooks_(std::move(hooks)) { wakeFd_ = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC); }

X52Service::~X52Service() {
    stop();
    if (wakeFd_ >= 0) ::close(wakeFd_);
}

void X52Service::wake() {
    if (wakeFd_ < 0) return;
    const uint64_t one = 1;
    const ssize_t n = ::write(wakeFd_, &one, sizeof one);
    (void)n;
}

void X52Service::configure(const desktop::X52Config& cfg) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (cfg == cfg_) return;
        cfg_ = cfg;
    }
    updateThread();
    wake();
}

void X52Service::setUnit(const std::optional<Unit>& unit) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (unit == unit_) return;
        unit_ = unit;
        if (unit) LOG_INFO("X52: %s found (%s, %s)", productLabel(unit->productId), unit->usbPath.c_str(), unit->eventPath.c_str());
        else LOG_INFO("X52: unplugged");
    }
    updateThread();
    wake();
}

void X52Service::setSim(const fcu::SimState& sim) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (sim == sim_) return;
        sim_ = sim;
    }
    wake();
}

void X52Service::simValuesChanged() {
    if (!simChanged_.exchange(true)) wake();
}

ServiceStatus X52Service::status() const {
    std::lock_guard<std::mutex> lock(m_);
    return status_;
}

bool X52Service::applyRuntimePrefs(desktop::X52Config& cfg) {
    std::lock_guard<std::mutex> lock(m_);
    if (!runtimeChanged_) return false;
    runtimeChanged_ = false;
    cfg.fuelUnit = runtimeFuel_;
    cfg.baroInHg = runtimeInHg_;
    cfg_.fuelUnit = runtimeFuel_;  // so that configure() with the saved settings is no change
    cfg_.baroInHg = runtimeInHg_;
    return true;
}

void X52Service::updateThread() {
    bool want;
    {
        std::lock_guard<std::mutex> lock(m_);
        want = unit_.has_value() && cfg_.enabled;
    }
    if (want && !running_.load()) {
        if (thread_.joinable()) thread_.join();
        running_ = true;
        thread_ = std::thread([this] { run(); });
    } else if (!want && running_.load()) {
        stop();
    }
}

void X52Service::stop() {
    running_ = false;
    wake();
    if (thread_.joinable()) thread_.join();
}

// ---------------------------------------------------------------- the unit

bool X52Service::openUnit(const Unit& u) {
    retryAt_ = Clock::now() + kReopenDelay;
    if (isolatedRun()) return false;  // a test run never touches a real unit
    auto fail = [&](const char* what, const std::string& path) {
        std::string why = strerror(errno);
        if (errno == EACCES) why += " (see docs/X52.md)";
        std::lock_guard<std::mutex> lock(m_);
        if (status_.error != why) LOG_WARN("X52: cannot open %s %s: %s", what, path.c_str(), why.c_str());
        status_.error = why;
    };
    usbFd_ = ::open(u.usbPath.c_str(), O_RDWR | O_CLOEXEC);
    if (usbFd_ < 0) {
        fail("the MFD at", u.usbPath);
        return false;
    }
    eventFd_ = ::open(u.eventPath.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (eventFd_ < 0) {
        fail("the joystick at", u.eventPath);
        ::close(usbFd_);
        usbFd_ = -1;
        return false;
    }
    open_ = u;
    stick_ = Stick{};
    pageHeld_ = false;
    inputDropped_ = false;
    shownValid_ = false;
    shift_.reset(), blink_.reset();
    ledsSent_.clear();
    ledLevelSent_ = mfdPercentSent_ = -1;
    clockMinute_ = -1;
    requests_ = 0;
    LOG_INFO("X52: %s opened", productLabel(u.productId));
    std::lock_guard<std::mutex> lock(m_);
    status_.deviceOpen = true;
    unitOpen_ = true;
    status_.productId = u.productId;
    status_.usbPath = u.usbPath;
    status_.error.clear();
    return true;
}

void X52Service::closeUnit(const char* reason) {
    if (usbFd_ >= 0) ::close(usbFd_);
    if (eventFd_ >= 0) ::close(eventFd_);
    usbFd_ = eventFd_ = -1;
    if (open_ && reason) LOG_INFO("X52: closed (%s)", reason);
    open_.reset();
    retryAt_ = Clock::now() + kReopenDelay;
    std::lock_guard<std::mutex> lock(m_);
    status_.deviceOpen = false;
    unitOpen_ = false;
}

bool X52Service::send(const Command& c) {
    if (usbFd_ < 0) return false;
    usbdevfs_ctrltransfer t{};
    t.bRequestType = 0x40;  // vendor, to the device, host to device
    t.bRequest = kRequest;
    t.wValue = c.value;
    t.wIndex = c.index;
    t.wLength = 0;
    t.timeout = 1000;
    t.data = nullptr;
    if (::ioctl(usbFd_, USBDEVFS_CONTROL, &t) >= 0) {
        ++requests_;
        return true;
    }
    const int err = errno;
    const std::string why = strerror(err);
    {
        std::lock_guard<std::mutex> lock(m_);
        if (status_.error != why) LOG_WARN("X52: request %02x=%04x failed: %s", c.index, c.value, why.c_str());
        status_.error = why;
    }
    if (err == ENODEV || err == ENOENT || err == ESHUTDOWN || err == EIO) closeUnit("the unit went away");
    return false;
}

void X52Service::blank() {
    for (int i = 0; i < kLines; ++i) send(encodeLine(i, "").front());  // the clear request alone
    send(shiftIndicator(false));
    send(blink(false));
}

// ---------------------------------------------------------------- the thread

Context X52Service::context(Clock::time_point now) {
    Context c;
    c.now = now;
    c.simUp = activeSim_.active;
    c.kind = activeSim_.kind;
    if (hooks_.readCode) c.read = hooks_.readCode;
    if (c.simUp && waypointsWanted_ && hooks_.waypoints) std::tie(c.prevWp, c.nextWp) = hooks_.waypoints();
    c.pc = pc_;
    c.fuelUnit = active_.fuelUnit;
    c.baroInHg = active_.baroInHg;
    c.vfrSquawk = active_.vfrSquawk;
    return c;
}

void X52Service::run() {
    {
        std::lock_guard<std::mutex> lock(m_);
        status_.running = true;
    }
    while (running_) {
        std::optional<Unit> want;
        {
            std::lock_guard<std::mutex> lock(m_);
            want = unit_;
            active_ = cfg_;
            if (activeSim_ != sim_) {
                activeSim_ = sim_;
                nextRefresh_ = {};
            }
        }
        std::vector<PageId> on;
        for (PageId p : allPages())
            if (active_.pageOn(pageId(p))) on.push_back(p);
        pages_.setPages(std::move(on));

        const auto now = Clock::now();
        if (open_ && (!want || !(*open_ == *want))) closeUnit("another unit");
        if (!open_ && want && now >= retryAt_) {
            if (openUnit(*want)) refresh(now, true);
        }

        // what to read from the sim, and the waypoint names while FLIGHT PLAN shows
        std::vector<std::string> watch;
        Context probe = context(now);
        if (open_ && activeSim_.active) {
            watch = Pages::codes(activeSim_.kind);
            for (const auto& r : active_.ledRules)
                if (!r.code.empty() && std::find(watch.begin(), watch.end(), r.code) == watch.end()) watch.push_back(r.code);
        }
        if (watch != watched_ && hooks_.watchCodes) {
            hooks_.watchCodes(watch);
            watched_ = watch;
        }
        const bool wp = open_ && activeSim_.active && pages_.current(probe) == PageId::Fpln;
        if (wp != waypointsWanted_ && hooks_.wantWaypoints) hooks_.wantWaypoints(wp);
        waypointsWanted_ = wp;

        // sleep until the stick moves, a sim value changes, a held key repeats or a refresh is due
        int timeout = kTimeoutMs;
        auto until = [&](Clock::time_point t) {
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(t - Clock::now()).count();
            timeout = std::clamp(static_cast<int>(ms), 0, timeout);
        };
        if (open_) {
            until(nextRefresh_);
            if (const auto due = pages_.nextDue()) until(*due);
            if (blink_.value_or(false) && lightLevel_ >= 0) until(blinkSince_ + kDarkRestart);  // a long dark part of a pattern
        } else if (want) {
            until(retryAt_);
        }
        pollfd fds[2] = {{wakeFd_, POLLIN, 0}, {eventFd_, POLLIN, 0}};
        const int n = ::poll(fds, eventFd_ >= 0 ? 2 : 1, timeout);
        if (!running_) break;
        if (n > 0 && (fds[0].revents & POLLIN)) {
            uint64_t v;
            const ssize_t r = ::read(wakeFd_, &v, sizeof v);
            (void)r;
        }
        if (!open_) continue;
        Context ctx = context(Clock::now());
        if (n > 0 && eventFd_ >= 0 && (fds[1].revents & (POLLIN | POLLERR | POLLHUP))) {
            if (fds[1].revents & (POLLERR | POLLHUP)) {
                closeUnit("the joystick went away");
                continue;
            }
            readInput(ctx);
        }
        if (!open_) continue;
        apply(pages_.tick(ctx));
        const bool changed = simChanged_.exchange(false);
        refresh(Clock::now(), changed);
        if (open_) sendLightLevel(false);  // a pattern of the dynamic lights: every wake, not at the pages' rate
    }
    if (open_) blank();
    closeUnit(nullptr);
    if (hooks_.watchCodes && !watched_.empty()) hooks_.watchCodes({});
    watched_.clear();
    if (waypointsWanted_ && hooks_.wantWaypoints) hooks_.wantWaypoints(false);
    waypointsWanted_ = false;
    if (systemHeld_) systemInfo_.release();
    systemHeld_ = false;
    std::lock_guard<std::mutex> lock(m_);
    status_ = ServiceStatus{};
}

void X52Service::readInput(Context& ctx) {
    input_event ev[32];
    for (;;) {
        const ssize_t got = ::read(eventFd_, ev, sizeof ev);
        if (got <= 0) {
            if (got < 0 && errno != EAGAIN && errno != EINTR) closeUnit("the joystick went away");
            return;
        }
        for (size_t i = 0; i < static_cast<size_t>(got) / sizeof(input_event); ++i) {
            const input_event& e = ev[i];
            if (e.type == EV_SYN && e.code == SYN_DROPPED) {  // the kernel's buffer for us overflowed: events were lost
                inputDropped_ = true;
                continue;
            }
            if (inputDropped_) {  // partial up to the next report: read the state from the device instead
                if (e.type == EV_SYN && e.code == SYN_REPORT) {
                    inputDropped_ = false;
                    resyncInput(ctx);
                }
                continue;
            }
            if (e.type == EV_KEY && e.code == kKeyPage && (e.value == 0 || e.value == 1)) {
                pageHeld_ = e.value == 1;
                apply(pages_.pageButton(e.value == 1, ctx));
                nextRefresh_ = {};
            } else if (e.type == EV_ABS && (e.code == kAbsStickX || e.code == kAbsStickY)) {
                for (const NavEvent& nav : stick_.update(e.code, e.value)) {
                    apply(pages_.nav(nav, ctx));
                    nextRefresh_ = {};
                }
            }
        }
    }
}

void X52Service::resyncInput(Context& ctx) {
    unsigned char keys[KEY_MAX / 8 + 1]{};
    if (::ioctl(eventFd_, EVIOCGKEY(sizeof keys), keys) >= 0) {
        const bool down = keys[kKeyPage / 8] & (1 << (kKeyPage % 8));
        if (down != pageHeld_) {
            pageHeld_ = down;
            apply(pages_.pageButton(down, ctx));
            nextRefresh_ = {};
        }
    }
    for (const int axis : {kAbsStickX, kAbsStickY}) {
        input_absinfo ai{};
        if (::ioctl(eventFd_, EVIOCGABS(axis), &ai) != 0) continue;
        for (const NavEvent& nav : stick_.update(axis, ai.value)) {  // only a change makes an event
            apply(pages_.nav(nav, ctx));
            nextRefresh_ = {};
        }
    }
    LOG_INFO("X52: input events were dropped, state read again");
}

void X52Service::apply(const Effects& e) {
    if (e.empty()) return;
    if (hooks_.fireCode)
        for (const auto& code : e.codes) hooks_.fireCode(code);
    if (e.volumeDelta) {
        if (const auto v = audio_.stepPcVolume(e.volumeDelta)) pc_.volume = *v;
    }
    if (e.toggleMute && audio_.togglePcMute()) pc_.muted = !pc_.muted;
    if (e.fuelUnit || e.baroInHg) {
        if (e.fuelUnit) active_.fuelUnit = *e.fuelUnit;
        if (e.baroInHg) active_.baroInHg = *e.baroInHg;
        std::lock_guard<std::mutex> lock(m_);
        cfg_.fuelUnit = active_.fuelUnit;
        cfg_.baroInHg = active_.baroInHg;
        runtimeFuel_ = active_.fuelUnit;
        runtimeInHg_ = active_.baroInHg;
        runtimeChanged_ = true;
    }
    nextRefresh_ = {};
}

void X52Service::sendClock(bool force) {
    const std::time_t t = std::time(nullptr);
    std::tm lt{};
    localtime_r(&t, &lt);
    if (!force && lt.tm_min == clockMinute_ && zuluSent_ == active_.zuluClock) return;
    clockMinute_ = lt.tm_min;
    zuluSent_ = active_.zuluClock;
    // clock 2 is an offset from clock 1: UTC is local time minus the zone's offset
    const int offset = active_.zuluClock ? static_cast<int>(-lt.tm_gmtoff / 60) : 0;
    sendAll({clock1(lt.tm_hour, lt.tm_min), clockOffset(2, offset), clockOffset(3, 0), date(lt.tm_mday, lt.tm_mon + 1), year(lt.tm_year + 1900)});
}

void X52Service::setLightLevel(int level, bool iDark) {
    const bool changed = lightLevel_.exchange(level) != level;
    if (lightBlink_.exchange(iDark) != iDark || changed) wake();
}

void X52Service::sendLightLevel(bool force) {
    // the level of the dynamic lights while they draw (a pattern changes it every 30 ms), else the settings' one
    const int dyn = lightLevel_;
    int level = dyn >= 0 ? static_cast<int>(std::lround(std::clamp(dyn, 0, 255) * 128 / 255.0)) : ledBrightness(active_.ledPercent).value;
    if (open_ && !isPro(open_->productId)) level = level ? 128 : 0;  // the X52: on or off only
    if (force || ledLevelSent_ != level) {
        if (send({0xb2, static_cast<uint16_t>(level)})) ledLevelSent_ = level;
    }
    // The i has no light of its own: the unit's blink starts dark, so switching it on darkens the i at once and switching it off
    // lights it. A dark part longer than kDarkRestart is made of restarts, before the blink would light the i (tried: 0.4 s holds).
    const bool wantBlink = dyn >= 0 && lightBlink_;
    const auto now = Clock::now();
    if (wantBlink && blink_.value_or(false) && !force && now - blinkSince_ >= kDarkRestart) {
        if (send(blink(false)) && send(blink(true))) blinkSince_ = now;
    } else if (force || blink_ != wantBlink) {
        if (send(blink(wantBlink))) blink_ = wantBlink, blinkSince_ = now;
    }
}

void X52Service::sendLeds(const Context& ctx, bool force) {
    sendLightLevel(force);
    if (!open_ || !isPro(open_->productId)) return;  // the X52 sets its LEDs itself (the mode selector)
    for (const ProLed& l : proLeds()) {
        std::optional<LedColor> want = colorFromId(active_.ledColor(l.id));
        if (ctx.simUp)
            for (const auto& r : active_.ledRules)
                if (r.led == l.id && !r.code.empty()) {
                    const auto v = ctx.read(r.code);
                    if (v) want = colorFromId(*v > 0.5 ? r.on : r.off);
                }
        if (!want) continue;  // left as the unit has it
        for (const Command& c : ledColor(l, *want)) {
            const int number = c.value >> 8;
            const bool on = c.value & 1;
            const auto it = ledsSent_.find(number);
            if (!force && it != ledsSent_.end() && it->second == on) continue;
            if (send(c)) ledsSent_[number] = on;
        }
    }
}

void X52Service::refresh(Clock::time_point now, bool force) {
    if (!open_) return;
    if (!force && now < nextRefresh_) {
        return;
    }
    nextRefresh_ = now + (activeSim_.active ? kSimRefresh : kDesktopRefresh);
    const bool full = !shownValid_;
    Context ctx = context(now);

    // the PC's values, only while its page shows
    if (pages_.pcShown(ctx)) {
        if (now >= nextPc_) {
            nextPc_ = now + kPcInterval;
            const mcdu::SystemSample s = systemInfo_.read();
            systemHeld_ = true;
            pc_.cpuPercent = s.cpuPercent < 0 ? -1 : static_cast<int>(std::lround(s.cpuPercent));
            pc_.cpuTempC = s.cpuTempC;
            pc_.memUsedGb = s.memUsedGb;
            pc_.memTotalGb = s.memTotalGb;
            pc_.swapUsedGb = s.swapUsedGb;
            pc_.swapTotalGb = s.swapTotalGb;
            pc_.uptimeSeconds = s.uptimeSeconds;
            if (!s.gpus.empty()) {
                pc_.gpuLoadPercent = s.gpus[0].loadPercent;
                pc_.gpuTempC = s.gpus[0].tempC;
                pc_.gpuMemUsedGb = s.gpus[0].memUsedGb;
                pc_.gpuMemTotalGb = s.gpus[0].memTotalGb;
            }
            if (!s.disks.empty()) {
                pc_.diskFreeGb = s.disks[0].freeGb;
                pc_.diskTotalGb = s.disks[0].totalGb;
            }
            pc_.netDownMbps = s.downBytesPerSecond >= 0 ? s.downBytesPerSecond / (1024.0 * 1024.0) : -1;
            pc_.netUpMbps = s.upBytesPerSecond >= 0 ? s.upBytesPerSecond / (1024.0 * 1024.0) : -1;
            const desktop::PcSound snd = audio_.pcSound();
            pc_.volume = snd.known ? snd.volume : -1;
            pc_.muted = snd.muted;
            ctx.pc = pc_;
        }
    } else if (systemHeld_) {
        systemInfo_.release();
        systemHeld_ = false;
        nextPc_ = {};
    }

    if (full || mfdPercentSent_ != active_.mfdPercent) {
        Command c = mfdBrightness(active_.mfdPercent);
        if (!isPro(open_->productId)) c.value = c.value ? 128 : 0;  // the X52: on or off only
        if (send(c)) mfdPercentSent_ = active_.mfdPercent;
    }
    if (!open_) return;
    sendClock(full);
    const auto lines = pages_.render(ctx);
    for (int i = 0; i < kLines && open_; ++i) {
        const std::string text = mfdText(lines[i]);
        if (shownValid_ && !lineFailed_[i] && shown_[i] == text) continue;
        lineFailed_[i] = !sendAll(encodeLine(i, text));  // a timeout leaves the line blank or cut: not taken as shown
        if (!lineFailed_[i]) shown_[i] = text;
    }
    if (!open_) return;
    shownValid_ = true;
    const bool shift = pages_.apEngaged(ctx);
    if (full || shift_ != shift) {
        if (send(shiftIndicator(shift))) shift_ = shift;
    }
    sendLeds(ctx, full);
    std::lock_guard<std::mutex> lock(m_);
    status_.simOwns = activeSim_.active;
    status_.kind = activeSim_.kind;
    status_.aircraft = activeSim_.aircraft;
    const auto page = pages_.current(ctx);
    status_.page = page ? pageTitle(*page) : "";
    status_.lines = shown_;
    status_.shift = shift_.value_or(false);
    status_.blinking = blink_.value_or(false);
    status_.requests = requests_;
}

}  // namespace lr::x52
