// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The microphone's level, for the FCU's voice lamp (a radio's TX light): parec records the microphone, 8 kHz mono, only while a
// lamp shows it. Only the level of what it reads is kept, nothing is stored. A muted microphone reads silence. KDE shows its
// "microphone in use" icon meanwhile.
#include <sys/types.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>

namespace lr::desktop {

// The level of 16-bit samples (RMS), in dB below full scale; -120 for silence or none.
double levelDb(const int16_t* samples, size_t count);

class VoiceLevel {
public:
    using Clock = std::chrono::steady_clock;
    VoiceLevel() = default;
    ~VoiceLevel() { stop(); }
    VoiceLevel(const VoiceLevel&) = delete;
    VoiceLevel& operator=(const VoiceLevel&) = delete;

    // Reads what came since the last call from `source` ("" the default microphone; parec is started when needed, again 10 s after
    // it failed, and anew for another source). True while the voice is louder than `thresholdDb`, and for a moment after, so the gaps
    // between words do not flicker.
    bool update(Clock::time_point now, int thresholdDb, const std::string& source = {});
    double levelDb() const { return level_; }  // the loudest of the last update; -120 when not running
    void stop();

private:
    bool start();

    std::string source_;
    pid_t pid_ = -1;
    int fd_ = -1;
    Clock::time_point retryAt_{}, talkingUntil_{};
    double level_ = -120;
    uint8_t carry_[2048];
    size_t carried_ = 0;
};

}  // namespace lr::desktop
