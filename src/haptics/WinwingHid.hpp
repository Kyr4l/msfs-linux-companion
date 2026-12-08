// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// Direct hidraw access to Winwing (vendor 0x4098) devices for the vibration motors.
// Frame format (14 bytes, report ID 0x02): [0x02, device, family, 0, 0, len, opcode, args...].
// One USB device carries several logical controllers (e.g. left grip, right grip, base), each
// addressed by a (device, family) pair. Motor/LED level: opcode 0x49 (SET_LEDX) with [index, value];
// index 0 is the motor on a grip and the backlight on a base. Accepted frames are echoed on the
// vendor input report with 0x10 added to the family byte; a request sent to the broadcast
// address (device 0x01, family 0x00) makes every controller answer with its own id.
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace lr::haptics {

constexpr uint16_t WINWING_VID = 0x4098;

struct MotorAddress {
    int device = -1;  // -1 = unknown
    int index = 0;    // SET_LEDX index
    bool known() const { return device >= 0 && index >= 0; }
    bool operator==(const MotorAddress&) const = default;
};

struct WinwingIdentity {
    int family = -1;
    MotorAddress left, right;  // right == left on single-motor sticks
    bool known() const { return family >= 0 && left.known() && right.known(); }
    bool singleMotor() const { return left.device == right.device && left.index == right.index; }
    bool operator==(const WinwingIdentity&) const = default;
};

struct ControllerInfo {
    int device = 0, family = 0;
    std::string name;      // product name read from flash (offset 0x5c), may be empty
    uint32_t typeId = 0;   // flash 0x08
};

struct WinwingDeviceInfo {
    std::string key;    // "4098:b970"
    std::string path;   // /dev/hidrawN
    std::string name;
    uint16_t pid = 0;
    bool open = false;
    std::string error;
    WinwingIdentity identity;
    bool identityIsDefault = true;  // from the built-in table / auto discovery, not set by the user
    std::vector<ControllerInfo> controllers;  // from the last discovery
    uint8_t lastLeft = 0, lastRight = 0;
    bool motorsDriven = false;  // a non-zero level was sent at least once
    uint64_t framesWritten = 0;
};

// Built-in defaults by product id (community reverse engineering + discovery on real hardware).
WinwingIdentity defaultIdentityForPid(uint16_t pid);

// The only frames this program sends to a Winwing device (SimAppPro2's WWTHID.dll names): REQUEST_DEVICE_HW 0x01, READ_CFG_DATA 0x05,
// WRITE_CFG_DATA 0x06, SET_LEDX 0x49, and DEVICE_RESTART 0x04 only as SimAppPro sends it (to the whole device: broadcast address, no
// data). Everything else is refused before it is written, above all the firmware update group (START_UPDATE 0x20 to
// READ_UPDATE_OFFSET 0x25, ENTER_UPDATA_MODE 0x40: boot mode), REQUEST_DEVICE_MODE 0x18, calibration and axis data (0x41 to 0x48),
// and the parameters, with one exception: READ_PARAM_DATA 0x55 and WRITE_PARAM_DATA 0x56 of the light mode (parameter 0x0A, values
// 0 to 3; never SAVE_PARAM_DATA 0x57, so it is not kept: a restart brings the stored mode back).
bool winwingFrameAllowed(const uint8_t* frame14);
// The live colour report (0xF0, 64 bytes: [F0 00 seq len] then one record [target u32][function u32][request id u32][respond u8]
// [data length u32][data]): only functions 258 (set live colours) and 259 (apply), to the controller named in the record.
bool winwingLiveReportAllowed(const uint8_t* frame64, int device, int family);
constexpr uint32_t kWinwingLightModeParam = 0x0A;  // SimAppPro's lightWorkModeOffset: 3 = live colours (realTimeSendLightTask)
constexpr uint8_t kWinwingLiveLightMode = 3;

struct LiveLed {                // one LED of the live table: its place in the light table (4 bytes an LED), colour and level
    uint32_t offset = 0;
    uint8_t r = 0, g = 0, b = 0, level = 0;
};
constexpr uint32_t kWinwingResetFlag = 0xB4;  // a word SimAppPro sets to 1 before a restart for a factory reset: never written here

// A stored word this program may write: the lights files name them (settings marked "save", stored colours of "save_colors").
struct WritableWord {
    std::string key;  // "4098:b970"
    int device = 0, family = 0;
    uint32_t offset = 0;
    bool operator==(const WritableWord&) const = default;
};

class WinwingHidManager {
public:
    WinwingHidManager();
    ~WinwingHidManager();

    void rescan();
    int scanCount() const { return scans_.load(); }  // 0 until the first rescan() finished
    std::vector<WinwingDeviceInfo> devices() const;
    bool isOpen(const std::string& key) const;  // without copying the device list (called many times a second)
    // The MCDU found by the last scan: its hidraw path and product id ("" when none). It is never opened here: it has its own protocol (mcdu/McduService.hpp).
    std::pair<std::string, uint16_t> mcduDevice() const;
    std::pair<std::string, uint16_t> fcuDevice() const;  // the same for the FCU (fcu/FcuService.hpp)
    void setIdentity(const std::string& key, const WinwingIdentity& id);

    // Writes motor levels (0..255). Only sends frames when a value changed unless force is set.
    bool setMotors(const std::string& key, uint8_t left, uint8_t right, bool force = false);
    void allOff();  // sends level 0 to the motors of devices that were actually driven
    // Read-only dump of flash config words [first, last] of every controller (for a baseline / diff).
    std::vector<std::string> dumpConfig(const std::string& key, uint32_t first = 0, uint32_t last = 0x110);
    // Reads `length` bytes of a controller's stored settings (opcode 0x05, read only), e.g. its lighting. False when a part did not answer.
    bool readConfigBlock(const std::string& key, int device, int family, uint32_t offset, size_t length, std::vector<uint8_t>& out);
    // Saves one byte of a controller's stored settings (opcode 0x06 WRITE_CFG_DATA, one 4-byte word, as SimAppPro does). The only
    // write to stored settings in this program, and protected: the words around it are read first and handed to `keepBackup`
    // (with the offset of the first one) before anything is written; the word is written with that byte changed, the device must
    // acknowledge it, and the same words are read again: only that byte may differ, otherwise the original word is written back and
    // false returned.
    bool saveConfigByte(const std::string& key, int device, int family, uint32_t offset, int byte, uint8_t value,
                        const std::function<void(const std::vector<uint8_t>& words, uint32_t from)>& keepBackup, std::string& error);
    // Saves whole words of one controller's stored settings (the stored colours: red, green, blue, level per LED), with the same
    // protection: the words checked are read and handed to `keepBackup` before anything is written; each word must be acknowledged;
    // the same words are read again and must show exactly the new words and nothing else changed (the words in `ignore` aside:
    // counters the device changes by itself), otherwise every word written is put back as it was, the words are read once more, and
    // false returned. The words checked: from 0 to `checkEnd` (the whole stored area) when it is given, else from 0x40 before the
    // first word to 0x40 after the last. At most 64 words, each at most once. `progress` hears (requests done, requests planned).
    struct ConfigWord {
        uint32_t offset = 0;
        uint8_t word[4] = {};
    };
    bool saveConfigWords(const std::string& key, int device, int family, const std::vector<ConfigWord>& words, uint32_t checkEnd,
                         const std::vector<uint32_t>& ignore, const std::function<void(const std::vector<uint8_t>& words, uint32_t from)>& keepBackup,
                         const std::function<void(int done, int total)>& progress, std::string& error);
    // The words writeCfg may write; any other is refused (and the reset flag always is).
    void setWritableWords(std::vector<WritableWord> words);
    // Restarts the whole device, as unplugging it and plugging it back in (DEVICE_RESTART to its broadcast address, as SimAppPro
    // does): it then shows its stored lights again, and forgets live levels. Refused unless every controller answers and its reset
    // flag (word 0xB4) reads ff ff ff ff, so a restart can never be a factory reset. The device disappears for a moment; the next
    // rescan opens it again.
    bool restartDevice(const std::string& key, std::string& error);
    // The light mode (parameter 0x0A): read it, or set it (3 for live colours, or back to the value read before). Never saved.
    bool readLightMode(const std::string& key, int device, int family, uint8_t& mode);
    bool writeLightMode(const std::string& key, int device, int family, uint8_t mode);
    // Shows colours live (the throttle must be in light mode 3): function 258 for each LED, then 259 to apply them, as SimAppPro's
    // realTimeSendLightTask. Nothing is stored. False when the device refused or did not answer.
    bool setLiveColors(const std::string& key, int device, int family, const std::vector<LiveLed>& leds);
    // Broadcast identity request; returns every controller behind the USB device with its name.
    std::vector<ControllerInfo> discover(const std::string& key);
    // SET_LEDX level on an explicit address (raw motor test / sweep).
    bool setLevel(const std::string& key, int device, int family, int index, int value);
    // The same light command without waiting for its echo (and without logging): for a light drawn many times a second.
    bool sendLevel(const std::string& key, int device, int family, int index, int value);
    bool sendRaw(const std::string& key, const std::vector<uint8_t>& frame);

private:
    struct Dev {
        int fd = -1;
        WinwingDeviceInfo info;
        uint8_t liveSeq = 0;  // the 0xF0 report's sequence byte: counts down from FF, as SimAppPro's
    };
    bool writeFrame(Dev& d, const uint8_t* frame14);
    // Collects vendor replies (report 0x02) with the given opcode for up to ms, or until `done`
    // returns true for a reply (early exit).
    std::vector<std::vector<uint8_t>> collect(Dev& d, int opcode, int ms,
                                              const std::function<bool(const std::vector<uint8_t>&)>& done = {});
    bool readCfg(Dev& d, int device, int family, uint32_t offset, uint8_t out[4]);
    bool writeCfg(Dev& d, int device, int family, uint32_t offset, const uint8_t word[4]);  // true when the device acknowledged it
    bool sendLive(Dev& d, int device, int family, uint32_t function, const std::vector<uint8_t>& data);  // one 0xF0 record, answered
    std::vector<ControllerInfo> discoverLocked(Dev& d);
    void autoAssign(Dev& d);
    Dev* find(const std::string& key);

    mutable std::mutex m_;
    std::vector<Dev> devs_;
    std::pair<std::string, uint16_t> mcdu_{"", 0}, fcu_{"", 0};
    std::vector<std::pair<std::string, WinwingIdentity>> overrides_;
    std::atomic<int> scans_{0};
    std::map<std::string, std::string> openErrorReported_;  // path -> the last open error that was logged (guarded by m_)
    std::vector<WritableWord> writable_;                    // guarded by m_
};

}  // namespace lr::haptics
