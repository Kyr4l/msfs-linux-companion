// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "haptics/WinwingHid.hpp"
#include "fcu/FcuProtocol.hpp"
#include "mcdu/McduProtocol.hpp"
#include "util/Isolated.hpp"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

#include "util/Log.hpp"

namespace lr::haptics {

namespace {
constexpr uint8_t REPORT_ID = 0x02;
constexpr uint8_t OP_REQUEST_DEVICE_HW = 0x01;
constexpr uint8_t OP_READ_CFG_DATA = 0x05;
constexpr uint8_t OP_WRITE_CFG_DATA = 0x06;  // stored settings: one 4-byte word, acknowledged with [06 offset x3] (SimAppPro2's WWTHID.dll)
constexpr uint32_t CFG_WRITABLE_END = 0x1000;
constexpr uint8_t OP_SET_LEDX = 0x49;
constexpr uint8_t OP_DEVICE_RESTART = 0x04;
constexpr uint8_t OP_READ_PARAM = 0x55, OP_WRITE_PARAM = 0x56;
constexpr uint8_t LIVE_REPORT_ID = 0xF0;
constexpr size_t LIVE_LEN = 64;
constexpr uint32_t FN_LIVE_SET = 258, FN_LIVE_APPLY = 259;
constexpr int ECHO_FAMILY_OFFSET = 0x10;  // echoed family = family + 0x10 (0xb9 -> 0xc9, 0xbf -> 0xcf)
constexpr int BROADCAST_DEVICE = 0x01;
constexpr int BROADCAST_FAMILY = 0x00;
constexpr uint32_t CFG_TYPE_ID = 0x08;
constexpr uint32_t CFG_NAME_START = 0x5c, CFG_NAME_END = 0x88;
constexpr size_t FRAME_LEN = 14;

void buildFrame(uint8_t* f, int device, int family, uint8_t opcode, const uint8_t* args, size_t nargs) {
    std::memset(f, 0, FRAME_LEN);
    f[0] = REPORT_ID;
    f[1] = static_cast<uint8_t>(device);
    f[2] = static_cast<uint8_t>(family);
    f[5] = static_cast<uint8_t>(1 + nargs);
    f[6] = opcode;
    for (size_t i = 0; i < nargs && 7 + i < FRAME_LEN; ++i) f[7 + i] = args[i];
}

}  // namespace

bool winwingFrameAllowed(const uint8_t* f) {
    if (f[0] != REPORT_ID) return false;
    switch (f[6]) {
        case OP_REQUEST_DEVICE_HW:
        case OP_READ_CFG_DATA:
        case OP_WRITE_CFG_DATA:
        case OP_SET_LEDX: return true;
        case OP_DEVICE_RESTART: return f[1] == BROADCAST_DEVICE && f[2] == BROADCAST_FAMILY && f[3] == 0 && f[4] == 0 && f[5] == 1;
        case OP_READ_PARAM: return f[5] == 4 && f[7] == kWinwingLightModeParam && f[8] == 0 && f[9] == 0;
        case OP_WRITE_PARAM: return f[5] == 8 && f[7] == kWinwingLightModeParam && f[8] == 0 && f[9] == 0 && f[10] <= 3 && f[11] == 0 && f[12] == 0 && f[13] == 0;
        default: return false;  // firmware update and boot mode, calibration, the other parameters, saving them, and anything not named above
    }
}

bool winwingLiveReportAllowed(const uint8_t* f, int device, int family) {
    if (f[0] != LIVE_REPORT_ID || f[1] != 0 || f[3] < 17 || f[3] > LIVE_LEN - 4) return false;
    uint32_t target, function, length;
    std::memcpy(&target, f + 4, 4);
    std::memcpy(&function, f + 8, 4);
    std::memcpy(&length, f + 17, 4);
    return target == static_cast<uint32_t>(family << 8 | device) && (function == FN_LIVE_SET || function == FN_LIVE_APPLY) && 17u + length == f[3];
}

namespace {
void buildSetLedx(uint8_t* f, int device, int family, int index, int value) {
    const uint8_t args[2] = {static_cast<uint8_t>(index), static_cast<uint8_t>(value)};
    buildFrame(f, device, family, OP_SET_LEDX, args, 2);
}

std::string readSysfs(const std::string& path) {
    FILE* f = fopen(path.c_str(), "r");
    if (!f) return {};
    char buf[512];
    std::string out;
    while (fgets(buf, sizeof buf, f)) out += buf;
    fclose(f);
    return out;
}

bool endsWith(const std::string& s, const char* suffix) {
    const size_t n = strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}
}  // namespace

WinwingIdentity defaultIdentityForPid(uint16_t pid) {
    WinwingIdentity id;
    switch (pid) {
        case 0xb970:  // URSA MINOR Combat Throttle Metal.EX: grips L=0x04 R=0x08, base 0x40 (verified on hardware).
                      // Left motor answers on the L controller at index 0x0e (0x0f duplicates it), right motor on the
                      // R controller at 0x10 (0x11 duplicates it); the other combinations do nothing.
            id.family = 0xb9;
            id.left = {0x04, 0x0e};
            id.right = {0x08, 0x10};
            break;
        case 0xb920:  // URSA MINOR 32 Throttle Metal L/R (winctrl-xplane-plugin: one controller, two motor indices)
        case 0xb930:
            id.family = 0xb9;
            id.left = {0x10, 0x0e};
            id.right = {0x10, 0x10};
            break;
        case 0xbc27:  // URSA MINOR Airline Joystick L/R
        case 0xbc28:
        case 0xbc29:  // URSA MINOR Fighter Joystick
        case 0xbc2a:
            id.family = 0xbf;
            id.left = {(pid & 0xff) - 0x20, 0};
            id.right = id.left;  // single motor
            break;
        default:
            break;
    }
    return id;
}

WinwingHidManager::WinwingHidManager() = default;
WinwingHidManager::~WinwingHidManager() {
    allOff();
    for (auto& d : devs_)
        if (d.fd >= 0) ::close(d.fd);
}

WinwingHidManager::Dev* WinwingHidManager::find(const std::string& key) {
    for (auto& d : devs_)
        if (d.info.key == key) return &d;
    return nullptr;
}

void WinwingHidManager::setIdentity(const std::string& key, const WinwingIdentity& id) {
    std::lock_guard<std::mutex> lock(m_);
    bool found = false;
    for (auto& [k, v] : overrides_)
        if (k == key) { v = id; found = true; }
    if (!found) overrides_.emplace_back(key, id);
    if (Dev* d = find(key)) {
        d->info.identity = id;
        d->info.identityIsDefault = false;
    }
}

std::vector<std::vector<uint8_t>> WinwingHidManager::collect(Dev& d, int opcode, int ms,
                                                             const std::function<bool(const std::vector<uint8_t>&)>& done) {
    std::vector<std::vector<uint8_t>> out;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    uint8_t buf[256];
    for (;;) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) break;
        pollfd pfd{d.fd, POLLIN, 0};
        const int rem = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
        const int rc = ::poll(&pfd, 1, rem > 0 ? rem : 0);
        if (rc < 0 && errno != EINTR) break;
        if (rc <= 0) continue;
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) break;  // unplugged: poll returns at once, waiting out the deadline would spin
        ssize_t n = ::read(d.fd, buf, sizeof buf);
        if (n < 0 && errno != EAGAIN && errno != EINTR) break;
        if (n <= 0) continue;
        if (buf[0] != REPORT_ID || n < 7) continue;  // joystick report 1 stream
        if (opcode >= 0 && buf[6] != opcode) continue;
        out.emplace_back(buf, buf + n);
        if (done && done(out.back())) break;
    }
    return out;
}

bool WinwingHidManager::readCfg(Dev& d, int device, int family, uint32_t offset, uint8_t out[4]) {
    uint8_t f[FRAME_LEN];
    const uint8_t args[3] = {static_cast<uint8_t>(offset), static_cast<uint8_t>(offset >> 8), static_cast<uint8_t>(offset >> 16)};
    buildFrame(f, device, family, OP_READ_CFG_DATA, args, 3);
    if (!writeFrame(d, f)) return false;
    auto matches = [&](const std::vector<uint8_t>& r) {
        if (r.size() < 14 || r[1] != static_cast<uint8_t>(device)) return false;
        const uint32_t roff = r[7] | (r[8] << 8) | (r[9] << 16);
        return roff == offset;
    };
    for (const auto& r : collect(d, OP_READ_CFG_DATA, 250, matches)) {
        if (!matches(r)) continue;
        std::memcpy(out, r.data() + 10, 4);
        return true;
    }
    return false;
}

bool WinwingHidManager::writeCfg(Dev& d, int device, int family, uint32_t offset, const uint8_t word[4]) {
    if (offset % 4 != 0 || offset >= CFG_WRITABLE_END) return false;
    const WritableWord w{d.info.key, device, family, offset};
    if (offset == kWinwingResetFlag || std::find(writable_.begin(), writable_.end(), w) == writable_.end()) {
        LOG_WARN("Winwing %s: write to 0x%02x/0x%02x @0x%03x refused (not a word the lights files allow)", d.info.name.c_str(), device, family, offset);
        return false;
    }
    uint8_t f[FRAME_LEN];
    const uint8_t args[7] = {static_cast<uint8_t>(offset), static_cast<uint8_t>(offset >> 8), static_cast<uint8_t>(offset >> 16), word[0], word[1], word[2], word[3]};
    buildFrame(f, device, family, OP_WRITE_CFG_DATA, args, 7);
    collect(d, -1, 20);  // flush stale replies
    if (!writeFrame(d, f)) return false;
    auto acked = [&](const std::vector<uint8_t>& r) {
        return r.size() >= 10 && r[1] == static_cast<uint8_t>(device) && r[5] == 4 && static_cast<uint32_t>(r[7] | (r[8] << 8) | (r[9] << 16)) == offset;
    };
    for (const auto& r : collect(d, OP_WRITE_CFG_DATA, 600, acked))
        if (acked(r)) return true;
    return false;
}

bool WinwingHidManager::saveConfigByte(const std::string& key, int device, int family, uint32_t offset, int byte, uint8_t value,
                                       const std::function<void(const std::vector<uint8_t>&, uint32_t)>& keepBackup, std::string& error) {
    std::lock_guard<std::mutex> lock(m_);
    Dev* d = find(key);
    std::vector<uint8_t> before;
    if (!d || d->fd < 0) { error = "Not connected"; return false; }
    if (offset % 4 != 0 || offset >= CFG_WRITABLE_END || byte < 0 || byte > 3) { error = "Not a stored setting"; return false; }
    const uint32_t first = offset >= 0x40 ? offset - 0x40 : 0, last = std::min<uint32_t>(offset + 0x40, CFG_WRITABLE_END);
    auto readSpan = [&](std::vector<uint8_t>& out) {
        out.clear();
        for (uint32_t o = first; o < last; o += 4) {
            uint8_t w[4];
            if (!readCfg(*d, device, family, o, w)) return false;
            out.insert(out.end(), w, w + 4);
        }
        return true;
    };
    if (!readSpan(before)) { error = "No answer"; return false; }
    if (keepBackup) keepBackup(before, first);  // on disk before the device is touched
    const size_t at = offset - first;
    uint8_t original[4], word[4];
    std::memcpy(original, &before[at], 4);
    std::memcpy(word, original, 4);
    word[byte] = value;
    if (std::memcmp(word, original, 4) == 0) return true;  // already stored
    if (!writeCfg(*d, device, family, offset, word)) {
        error = "Not acknowledged";
        LOG_WARN("Winwing %s: save 0x%02x/0x%02x @0x%03x not acknowledged", d->info.name.c_str(), device, family, offset);
        return false;
    }
    std::vector<uint8_t> after;
    bool good = readSpan(after) && after.size() == before.size();
    for (size_t i = 0; good && i < after.size(); ++i) good = after[i] == (i == at + static_cast<size_t>(byte) ? value : before[i]);
    if (!good) {  // something else changed, or the byte did not: put the original word back
        writeCfg(*d, device, family, offset, original);
        error = "Read-back differs: restored";
        LOG_WARN("Winwing %s: save 0x%02x/0x%02x @0x%03x byte %d: read-back differs, original word written back", d->info.name.c_str(), device, family, offset, byte);
        return false;
    }
    LOG_INFO("Winwing %s: saved 0x%02x/0x%02x @0x%03x byte %d = %u (read back, only that byte changed)", d->info.name.c_str(), device, family, offset, byte, value);
    return true;
}

bool WinwingHidManager::saveConfigWords(const std::string& key, int device, int family, const std::vector<ConfigWord>& words, uint32_t checkEnd,
                                        const std::vector<uint32_t>& ignore, const std::function<void(const std::vector<uint8_t>&, uint32_t)>& keepBackup,
                                        const std::function<void(int, int)>& progress, std::string& error) {
    if (words.empty()) return true;
    if (words.size() > 64) { error = "Too many words"; return false; }
    uint32_t lo = CFG_WRITABLE_END, hi = 0;
    for (size_t i = 0; i < words.size(); ++i) {
        const uint32_t o = words[i].offset;
        if (o % 4 != 0 || o >= CFG_WRITABLE_END) { error = "Not a stored setting"; return false; }
        for (size_t k = 0; k < i; ++k)
            if (words[k].offset == o) { error = "Word given twice"; return false; }
        lo = std::min(lo, o);
        hi = std::max(hi, o);
    }
    // The lock is taken word by word (as readConfigBlock), so the window and the vibration keep going during the save; nothing else
    // in the program writes stored settings, and every reply is matched by its opcode and offset.
    std::string name;
    auto onDev = [&](const auto& fn) {
        std::lock_guard<std::mutex> lock(m_);
        Dev* d = find(key);
        if (!d || d->fd < 0) return false;
        name = d->info.name;
        return fn(*d);
    };
    auto read = [&](uint32_t o, uint8_t w[4]) { return onDev([&](Dev& d) { return readCfg(d, device, family, o, w); }); };
    auto write = [&](uint32_t o, const uint8_t w[4]) { return onDev([&](Dev& d) { return writeCfg(d, device, family, o, w); }); };
    if (checkEnd % 4 != 0 || checkEnd > CFG_WRITABLE_END || (checkEnd && checkEnd < hi + 4)) { error = "Check area does not cover the words"; return false; }
    const uint32_t first = checkEnd ? 0 : lo >= 0x40 ? lo - 0x40 : 0;
    const uint32_t last = checkEnd ? checkEnd : std::min<uint32_t>(hi + 4 + 0x40, CFG_WRITABLE_END);
    const int spanWords = static_cast<int>((last - first) / 4);
    int done = 0, total = spanWords * 2 + static_cast<int>(words.size());
    auto step = [&] {
        ++done;
        if (progress) progress(done, total);
    };
    auto readSpan = [&](std::vector<uint8_t>& out) {
        out.clear();
        for (uint32_t o = first; o < last; o += 4) {
            uint8_t w[4];
            if (!read(o, w)) return false;
            out.insert(out.end(), w, w + 4);
            step();
        }
        return true;
    };
    auto same = [&](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {  // the counters aside
        if (a.size() != b.size()) return false;
        for (uint32_t o = first; o < last; o += 4) {
            if (std::find(ignore.begin(), ignore.end(), o) != ignore.end()) continue;
            if (std::memcmp(&a[o - first], &b[o - first], 4) != 0) return false;
        }
        return true;
    };
    if (progress) progress(0, total);
    std::vector<uint8_t> before;
    if (!readSpan(before)) { error = "No answer"; return false; }
    if (keepBackup) keepBackup(before, first);  // on disk before the device is touched
    std::vector<uint8_t> wanted = before;
    std::vector<uint32_t> changed;
    for (const auto& w : words) {
        uint8_t* at = &wanted[w.offset - first];
        if (std::memcmp(at, w.word, 4) == 0) continue;  // already stored
        std::memcpy(at, w.word, 4);
        changed.push_back(w.offset);
    }
    total = spanWords * 2 + static_cast<int>(changed.size());
    if (changed.empty()) {
        if (progress) progress(total, total);
        return true;
    }
    auto putBack = [&](size_t count) {  // the first `count` changed words, as they were
        for (size_t i = 0; i < count; ++i) write(changed[i], &before[changed[i] - first]);
    };
    for (size_t i = 0; i < changed.size(); ++i) {
        step();
        if (!write(changed[i], &wanted[changed[i] - first])) {
            putBack(i + 1);
            error = "Not acknowledged: restored";
            LOG_WARN("Winwing %s: save 0x%02x/0x%02x @0x%03x not acknowledged; %zu word(s) written back", name.c_str(), device, family, changed[i], i + 1);
            return false;
        }
    }
    std::vector<uint8_t> after;
    if (!readSpan(after) || !same(after, wanted)) {  // a word did not take, or something else changed: everything written goes back
        if (after.size() == wanted.size())
            for (uint32_t o = first; o < last; o += 4)
                if (std::memcmp(&after[o - first], &wanted[o - first], 4) != 0 && std::find(ignore.begin(), ignore.end(), o) == ignore.end())
                    LOG_WARN("Winwing %s: 0x%02x/0x%02x @0x%03x reads %02x %02x %02x %02x, expected %02x %02x %02x %02x", name.c_str(), device, family, o,
                             after[o - first], after[o - first + 1], after[o - first + 2], after[o - first + 3],
                             wanted[o - first], wanted[o - first + 1], wanted[o - first + 2], wanted[o - first + 3]);
        putBack(changed.size());
        total += static_cast<int>(changed.size()) + spanWords;
        std::vector<uint8_t> check;
        const bool restored = readSpan(check) && same(check, before);
        error = restored ? "Read-back differs: restored" : "Read-back differs: restore not confirmed";
        LOG_WARN("Winwing %s: save of %zu word(s) on 0x%02x/0x%02x: read-back differs, %s", name.c_str(), changed.size(), device, family,
                 restored ? "original words written back and read back" : "original words written back, read-back still differs");
        return false;
    }
    LOG_INFO("Winwing %s: saved %zu word(s) on 0x%02x/0x%02x from 0x%03x to 0x%03x (read back 0x%03x..0x%03x: nothing else changed)", name.c_str(),
             changed.size(), device, family, lo, hi, first, last - 4);
    return true;
}

bool WinwingHidManager::readLightMode(const std::string& key, int device, int family, uint8_t& mode) {
    std::lock_guard<std::mutex> lock(m_);
    Dev* d = find(key);
    if (!d || d->fd < 0) return false;
    uint8_t f[FRAME_LEN];
    const uint8_t args[3] = {static_cast<uint8_t>(kWinwingLightModeParam), 0, 0};
    buildFrame(f, device, family, OP_READ_PARAM, args, 3);
    collect(*d, -1, 20);
    if (!writeFrame(*d, f)) return false;
    auto matches = [&](const std::vector<uint8_t>& r) { return r.size() >= 14 && r[1] == static_cast<uint8_t>(device) && r[5] == 8 && r[7] == kWinwingLightModeParam; };
    for (const auto& r : collect(*d, OP_READ_PARAM, 300, matches))
        if (matches(r)) {
            mode = r[10];
            return true;
        }
    return false;
}

bool WinwingHidManager::writeLightMode(const std::string& key, int device, int family, uint8_t mode) {
    std::lock_guard<std::mutex> lock(m_);
    Dev* d = find(key);
    if (!d || d->fd < 0 || mode > 3) return false;
    uint8_t f[FRAME_LEN];
    const uint8_t args[7] = {static_cast<uint8_t>(kWinwingLightModeParam), 0, 0, mode, 0, 0, 0};
    buildFrame(f, device, family, OP_WRITE_PARAM, args, 7);
    collect(*d, -1, 20);
    if (!writeFrame(*d, f)) return false;
    auto matches = [&](const std::vector<uint8_t>& r) { return r.size() >= 14 && r[1] == static_cast<uint8_t>(device) && r[7] == kWinwingLightModeParam && r[10] == mode; };
    for (const auto& r : collect(*d, OP_WRITE_PARAM, 300, matches))
        if (matches(r)) {
            LOG_INFO("Winwing %s: light mode %u", d->info.name.c_str(), mode);
            return true;
        }
    LOG_WARN("Winwing %s: light mode %u not acknowledged", d->info.name.c_str(), mode);
    return false;
}

bool WinwingHidManager::sendLive(Dev& d, int device, int family, uint32_t function, const std::vector<uint8_t>& data) {
    if (d.fd < 0 || data.size() > LIVE_LEN - 4 - 17) return false;
    uint8_t f[LIVE_LEN] = {};
    d.liveSeq = static_cast<uint8_t>(d.liveSeq - 1);
    const uint32_t target = static_cast<uint32_t>(family << 8 | device);
    const uint32_t request = static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    const uint32_t length = static_cast<uint32_t>(data.size());
    f[0] = LIVE_REPORT_ID;
    f[2] = d.liveSeq;
    f[3] = static_cast<uint8_t>(17 + data.size());
    std::memcpy(f + 4, &target, 4);
    std::memcpy(f + 8, &function, 4);
    std::memcpy(f + 12, &request, 4);
    f[16] = 1;  // ask for an answer
    std::memcpy(f + 17, &length, 4);
    if (!data.empty()) std::memcpy(f + 21, data.data(), data.size());
    if (!winwingLiveReportAllowed(f, device, family)) {
        LOG_WARN("Winwing %s: live report refused", d.info.name.c_str());
        return false;
    }
    if (::write(d.fd, f, LIVE_LEN) != static_cast<ssize_t>(LIVE_LEN)) return false;
    // the answer (seen on the throttle): [F0 00 n 11][target with the family + 0x10][function][request id][00][length 0]
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
    uint8_t buf[256];
    while (std::chrono::steady_clock::now() < deadline) {
        pollfd pfd{d.fd, POLLIN, 0};
        const int rem = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count());
        if (::poll(&pfd, 1, std::max(rem, 0)) <= 0) continue;
        const ssize_t n = ::read(d.fd, buf, sizeof buf);
        if (n < 21 || buf[0] != LIVE_REPORT_ID || buf[4] != static_cast<uint8_t>(device)) continue;
        uint32_t fn, id;
        std::memcpy(&fn, buf + 8, 4);
        std::memcpy(&id, buf + 12, 4);
        if (fn == function && id == request) return true;
    }
    return false;
}

bool WinwingHidManager::setLiveColors(const std::string& key, int device, int family, const std::vector<LiveLed>& leds) {
    // the lock is taken for each LED: the window and the vibration go on between them, even when the device stops answering
    auto send = [&](uint32_t function, const std::vector<uint8_t>& data) {
        std::lock_guard<std::mutex> lock(m_);
        Dev* d = find(key);
        if (!d || d->fd < 0) return false;
        const bool ok = sendLive(*d, device, family, function, data);
        if (!ok) LOG_WARN("Winwing %s: live colour not acknowledged", d->info.name.c_str());
        return ok;
    };
    for (const auto& l : leds) {
        if (l.offset % 4 != 0 || l.offset >= 0x100) return false;
        if (!send(FN_LIVE_SET, {static_cast<uint8_t>(l.offset), 0, 0, 0, l.r, l.g, l.b, l.level})) return false;
    }
    return send(FN_LIVE_APPLY, {});
}

void WinwingHidManager::setWritableWords(std::vector<WritableWord> words) {
    std::lock_guard<std::mutex> lock(m_);
    writable_ = std::move(words);
}

bool WinwingHidManager::restartDevice(const std::string& key, std::string& error) {
    std::lock_guard<std::mutex> lock(m_);
    Dev* d = find(key);
    if (!d || d->fd < 0) { error = "Not connected"; return false; }
    const auto controllers = discoverLocked(*d);
    if (controllers.empty()) { error = "No answer"; return false; }
    for (const auto& c : controllers) {  // a set reset flag would turn the restart into a factory reset
        uint8_t w[4];
        if (!readCfg(*d, c.device, c.family, kWinwingResetFlag, w)) { error = "No answer: not restarted"; return false; }
        if (w[0] != 0xff || w[1] != 0xff || w[2] != 0xff || w[3] != 0xff) {
            error = "Reset flag set: not restarted";
            LOG_WARN("Winwing %s: 0x%02x/0x%02x word 0xB4 reads %02x %02x %02x %02x: restart refused", d->info.name.c_str(), c.device, c.family, w[0], w[1], w[2], w[3]);
            return false;
        }
    }
    uint8_t f[FRAME_LEN];
    buildFrame(f, BROADCAST_DEVICE, BROADCAST_FAMILY, OP_DEVICE_RESTART, nullptr, 0);
    if (!writeFrame(*d, f)) { error = "Not sent"; return false; }
    LOG_INFO("Winwing %s: restarted (%zu controllers, reset flags clear)", d->info.name.c_str(), controllers.size());
    ::close(d->fd);  // it disconnects: the next rescan opens it again
    d->fd = -1;
    d->info.open = false;
    d->info.controllers.clear();
    return true;
}

std::vector<ControllerInfo> WinwingHidManager::discoverLocked(Dev& d) {
    std::vector<ControllerInfo> found;
    if (d.fd < 0) return found;
    collect(d, -1, 30);  // flush stale replies
    uint8_t f[FRAME_LEN];
    buildFrame(f, BROADCAST_DEVICE, BROADCAST_FAMILY, OP_REQUEST_DEVICE_HW, nullptr, 0);
    if (!writeFrame(d, f)) return found;
    std::vector<std::vector<uint8_t>> replies;
    for (int quiet = 0; quiet < 3; ++quiet) {  // controllers answer within a few ms of each other; stop after 120 ms of silence
        auto batch = collect(d, OP_REQUEST_DEVICE_HW, 120);
        if (batch.empty() && !replies.empty()) break;
        replies.insert(replies.end(), batch.begin(), batch.end());
    }
    for (const auto& r : replies) {
        ControllerInfo c;
        c.device = r[1];
        c.family = (r[2] - ECHO_FAMILY_OFFSET) & 0xff;
        bool dup = false;
        for (const auto& o : found) dup |= o.device == c.device && o.family == c.family;
        if (!dup) found.push_back(c);
    }
    for (auto& c : found) {
        uint8_t v[4];
        if (readCfg(d, c.device, c.family, CFG_TYPE_ID, v)) c.typeId = v[0] | (v[1] << 8) | (v[2] << 16) | (v[3] << 24);
        std::string name;
        for (uint32_t off = CFG_NAME_START; off < CFG_NAME_END; off += 4) {
            if (!readCfg(d, c.device, c.family, off, v)) break;
            bool end = false;
            for (int i = 0; i < 4; ++i) {
                if (v[i] == 0 || v[i] == 0xff) { end = true; break; }
                name.push_back(static_cast<char>(v[i]));
            }
            if (end) break;
        }
        c.name = name;
        LOG_INFO("Winwing %s: controller device=0x%02x family=0x%02x type=0x%x \"%s\"", d.info.name.c_str(), c.device, c.family, c.typeId, c.name.c_str());
    }
    if (found.empty()) LOG_WARN("Winwing %s: no controller answered the broadcast identity request", d.info.name.c_str());
    d.info.controllers = found;
    return found;
}

// Fills a default identity from discovery when the product id is not in the table:
// controllers named "... L" / "... R" become the left/right motors (index 0), a single
// grip-family (0xbf) controller becomes both.
void WinwingHidManager::autoAssign(Dev& d) {
    if (d.info.identity.known() || d.info.controllers.empty()) return;
    WinwingIdentity id;
    for (const auto& c : d.info.controllers) {
        if (endsWith(c.name, " L")) { id.left = {c.device, 0}; id.family = c.family; }
        else if (endsWith(c.name, " R")) { id.right = {c.device, 0}; id.family = c.family; }
        else if (c.family == 0xbf) { id.left = id.right = {c.device, 0}; id.family = c.family; }
    }
    if (id.left.known() && !id.right.known()) id.right = id.left;
    if (id.right.known() && !id.left.known()) id.left = id.right;
    if (id.known()) {
        d.info.identity = id;
        LOG_INFO("Winwing %s: motor address auto-assigned from discovery (family 0x%02x, left 0x%02x, right 0x%02x)", d.info.name.c_str(), id.family, id.left.device, id.right.device);
    }
}

void WinwingHidManager::rescan() {
    if (isolatedRun()) { scans_++; return; }  // tests never open the real devices (the scan still counts as done)
    std::lock_guard<std::mutex> lock(m_);
    DIR* dir = opendir("/sys/class/hidraw");
    if (!dir) { scans_++; return; }  // no hidraw class (a sandbox): nothing to find, but the scan is done
    std::vector<std::string> seen;
    std::pair<std::string, uint16_t> mcdu{"", 0}, fcu{"", 0};
    while (dirent* e = readdir(dir)) {
        if (strncmp(e->d_name, "hidraw", 6) != 0) continue;
        const std::string sys = std::string("/sys/class/hidraw/") + e->d_name + "/device/uevent";
        const std::string uevent = readSysfs(sys);
        size_t p = uevent.find("HID_ID=");
        if (p == std::string::npos) continue;
        unsigned bus = 0, vid = 0, pid = 0;
        if (sscanf(uevent.c_str() + p, "HID_ID=%x:%x:%x", &bus, &vid, &pid) != 3 || vid != WINWING_VID) continue;
        if (mcdu::isMcduProduct(static_cast<uint16_t>(pid))) {  // the discovery frames below are not for this panel
            mcdu = {std::string("/dev/") + e->d_name, static_cast<uint16_t>(pid)};
            continue;
        }
        if (fcu::isFcuProduct(static_cast<uint16_t>(pid))) {  // the FCU too: fcu/FcuService.hpp drives it
            fcu = {std::string("/dev/") + e->d_name, static_cast<uint16_t>(pid)};
            continue;
        }
        std::string name = "Winwing device";
        if (size_t n = uevent.find("HID_NAME="); n != std::string::npos) {
            size_t end = uevent.find('\n', n);
            name = uevent.substr(n + 9, end == std::string::npos ? std::string::npos : end - n - 9);
        }
        char key[32];
        snprintf(key, sizeof key, "%04x:%04x", vid, pid);
        const std::string path = std::string("/dev/") + e->d_name;
        seen.push_back(path);
        bool exists = false;
        for (size_t i = 0; i < devs_.size(); ++i) {
            if (devs_[i].info.path != path) continue;
            if (devs_[i].fd >= 0) { exists = true; break; }
            devs_.erase(devs_.begin() + static_cast<long>(i));  // it could not be opened last time: try again
            break;
        }
        if (exists) continue;

        Dev d;
        d.info.key = key;
        d.info.path = path;
        d.info.name = name;
        d.info.pid = static_cast<uint16_t>(pid);
        d.info.identity = defaultIdentityForPid(d.info.pid);
        bool overridden = false;
        for (const auto& [k, v] : overrides_)
            if (k == d.info.key) { d.info.identity = v; d.info.identityIsDefault = false; overridden = true; }
        d.fd = ::open(path.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (d.fd < 0) {
            d.info.error = strerror(errno);
            std::string& reported = openErrorReported_[path];  // every scan tries again: say it when the reason changes, not every 3 s
            if (reported != d.info.error) LOG_WARN("Winwing %s (%s): cannot open %s: %s (udev rule needed, see README)", name.c_str(), key, path.c_str(), d.info.error.c_str());
            reported = d.info.error;
        } else {
            d.info.open = true;
            LOG_INFO("Winwing HID: %s (%s) at %s", name.c_str(), key, path.c_str());
            discoverLocked(d);
            if (!overridden) autoAssign(d);
            if (!d.info.identity.known()) LOG_WARN("Winwing %s: motor address unknown, set it in the Vibration tab", name.c_str());
        }
        devs_.push_back(std::move(d));
    }
    closedir(dir);
    mcdu_ = mcdu;
    fcu_ = fcu;
    for (size_t i = 0; i < devs_.size();) {
        if (std::find(seen.begin(), seen.end(), devs_[i].info.path) == seen.end()) {
            if (devs_[i].fd >= 0) ::close(devs_[i].fd);
            LOG_INFO("Winwing HID removed: %s", devs_[i].info.name.c_str());
            devs_.erase(devs_.begin() + static_cast<long>(i));
        } else {
            ++i;
        }
    }
    scans_++;
}

std::pair<std::string, uint16_t> WinwingHidManager::mcduDevice() const {
    std::lock_guard<std::mutex> lock(m_);
    return mcdu_;
}

std::pair<std::string, uint16_t> WinwingHidManager::fcuDevice() const {
    std::lock_guard<std::mutex> lock(m_);
    return fcu_;
}

bool WinwingHidManager::isOpen(const std::string& key) const {
    std::lock_guard<std::mutex> lock(m_);
    for (const auto& d : devs_)
        if (d.info.key == key && d.fd >= 0) return true;
    return false;
}

std::vector<WinwingDeviceInfo> WinwingHidManager::devices() const {
    std::lock_guard<std::mutex> lock(m_);
    std::vector<WinwingDeviceInfo> out;
    for (const auto& d : devs_) out.push_back(d.info);
    return out;
}

bool WinwingHidManager::writeFrame(Dev& d, const uint8_t* frame) {
    if (d.fd < 0) return false;
    if (!winwingFrameAllowed(frame)) {
        LOG_WARN("Winwing %s: frame with opcode 0x%02x to 0x%02x/0x%02x refused (not one this program may send)", d.info.name.c_str(), frame[6], frame[1], frame[2]);
        return false;
    }
    ssize_t n = ::write(d.fd, frame, FRAME_LEN);
    if (n != static_cast<ssize_t>(FRAME_LEN)) {
        if (d.info.error.empty()) LOG_WARN("Winwing %s: write failed: %s", d.info.name.c_str(), strerror(errno));
        d.info.error = strerror(errno);
        return false;
    }
    d.info.error.clear();
    d.info.framesWritten++;
    return true;
}

bool WinwingHidManager::setMotors(const std::string& key, uint8_t left, uint8_t right, bool force) {
    std::lock_guard<std::mutex> lock(m_);
    Dev* d = find(key);
    if (!d || d->fd < 0 || !d->info.identity.known()) return false;
    const WinwingIdentity& id = d->info.identity;
    bool ok = true;
    uint8_t f[FRAME_LEN];
    if (left || right) d->info.motorsDriven = true;
    if (id.singleMotor()) {
        const uint8_t v = std::max(left, right);
        if (force || v != d->info.lastLeft) {
            buildSetLedx(f, id.left.device, id.family, id.left.index, v);
            ok = writeFrame(*d, f);
            if (ok) d->info.lastLeft = d->info.lastRight = v;  // a lost write must be sent again, not remembered as done
        }
    } else {
        if (force || left != d->info.lastLeft) {
            buildSetLedx(f, id.left.device, id.family, id.left.index, left);
            const bool sent = writeFrame(*d, f);
            if (sent) d->info.lastLeft = left;
            ok &= sent;
        }
        if (force || right != d->info.lastRight) {
            buildSetLedx(f, id.right.device, id.family, id.right.index, right);
            const bool sent = writeFrame(*d, f);
            if (sent) d->info.lastRight = right;
            ok &= sent;
        }
    }
    collect(*d, -1, 0);  // drop echoes
    LOG_DEBUG("Winwing %s: motors L=%u R=%u (family 0x%02x, L dev 0x%02x idx %d, R dev 0x%02x idx %d) %s", d->info.name.c_str(), left, right,
              id.family, id.left.device, id.left.index, id.right.device, id.right.index, ok ? "sent" : "WRITE FAILED");
    return ok;
}

void WinwingHidManager::allOff() {
    std::vector<std::string> keys;
    {
        std::lock_guard<std::mutex> lock(m_);
        // Only devices we actually drove: never write a guessed index on a device that was never used,
        // index 0 is the backlight on some controllers.
        for (const auto& d : devs_)
            if (d.info.motorsDriven) keys.push_back(d.info.key);
    }
    for (const auto& k : keys) setMotors(k, 0, 0, true);
}

bool WinwingHidManager::readConfigBlock(const std::string& key, int device, int family, uint32_t offset, size_t length, std::vector<uint8_t>& out) {
    out.clear();
    if (length == 0 || length > 1024) return false;
    for (uint32_t off = offset; out.size() < length; off += 4) {
        uint8_t v[4];
        std::lock_guard<std::mutex> lock(m_);  // word by word: vibration and discovery go on between the words
        Dev* d = find(key);
        if (!d || d->fd < 0 || !readCfg(*d, device, family, off, v)) return false;
        out.insert(out.end(), v, v + 4);
    }
    out.resize(length);
    return true;
}

std::vector<std::string> WinwingHidManager::dumpConfig(const std::string& key, uint32_t first, uint32_t last) {
    std::vector<std::string> lines;
    std::lock_guard<std::mutex> lock(m_);
    Dev* d = find(key);
    if (!d || d->fd < 0) return lines;
    if (d->info.controllers.empty()) discoverLocked(*d);
    for (const auto& c : d->info.controllers) {
        char head[128];
        snprintf(head, sizeof head, "# controller device 0x%02x family 0x%02x \"%s\"", c.device, c.family, c.name.c_str());
        lines.emplace_back(head);
        for (uint32_t off = first; off <= last; off += 4) {
            uint8_t v[4];
            char line[64];
            if (readCfg(*d, c.device, c.family, off, v)) snprintf(line, sizeof line, "%02x:%02x %03x: %02x %02x %02x %02x", c.device, c.family, off, v[0], v[1], v[2], v[3]);
            else snprintf(line, sizeof line, "%02x:%02x %03x: (no reply)", c.device, c.family, off);
            lines.emplace_back(line);
        }
    }
    return lines;
}

bool WinwingHidManager::sendRaw(const std::string& key, const std::vector<uint8_t>& frame) {
    std::lock_guard<std::mutex> lock(m_);
    Dev* d = find(key);
    if (!d || frame.size() != FRAME_LEN) return false;
    return writeFrame(*d, frame.data());
}

bool WinwingHidManager::sendLevel(const std::string& key, int device, int family, int index, int value) {
    std::lock_guard<std::mutex> lock(m_);
    Dev* d = find(key);
    if (!d || d->fd < 0) return false;
    uint8_t f[FRAME_LEN];
    buildSetLedx(f, device, family, index, std::clamp(value, 0, 255));
    return writeFrame(*d, f);
}

bool WinwingHidManager::setLevel(const std::string& key, int device, int family, int index, int value) {
    std::lock_guard<std::mutex> lock(m_);
    Dev* d = find(key);
    if (!d || d->fd < 0) return false;
    uint8_t f[FRAME_LEN];
    buildSetLedx(f, device, family, index, value);
    const bool ok = writeFrame(*d, f);
    bool echoed = false;
    for (const auto& r : collect(*d, OP_SET_LEDX, 150)) echoed |= r[1] == static_cast<uint8_t>(device);
    LOG_INFO("Winwing %s: SET_LEDX device=0x%02x family=0x%02x index=%d value=%d -> %s", d->info.name.c_str(), device, family, index, value,
             echoed ? "accepted (echo)" : "no echo");
    return ok;
}

std::vector<ControllerInfo> WinwingHidManager::discover(const std::string& key) {
    std::lock_guard<std::mutex> lock(m_);
    Dev* d = find(key);
    if (!d) return {};
    auto r = discoverLocked(*d);
    if (d->info.identityIsDefault) autoAssign(*d);
    return r;
}

}  // namespace lr::haptics
