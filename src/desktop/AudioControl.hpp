// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The sound server through pactl: mutes the microphone and the voice app's own audio streams (the FCU's Mute mic and Deafen), the
// media player's volume, the sound outputs. A keyboard shortcut only reaches the window in focus; this works whatever is in focus,
// and tells the real state.
#include <optional>
#include <string>
#include <vector>

namespace lr::desktop {

struct AudioState {
    bool known = false;      // the sound server was asked at least once
    bool available = false;  // and it answered
    bool micMuted = false;   // the default microphone, for every program
    int voiceStreams = 0, soundStreams = 0;  // the voice app's microphone and playback streams: none outside a call
    bool voiceMuted = false, soundMuted = false;
};

struct StreamSummary {
    std::vector<int> indexes;
    bool allMuted = false;
    int volume = -1;  // the loudest of its streams, in percent (-1: none)
};
// The streams of one application in the JSON of `pactl --format=json list sink-inputs` (or source-outputs).
StreamSummary summarizeStreams(const std::string& json, const std::string& app);
// The first percentage in pactl's text ("Volume: front-left: 45875 /  70% / -9.29 dB, ..." -> 70); -1 when there is none.
int parseVolumePercent(const std::string& text);

// A sound output (a sink; not a monitor)
struct AudioOutput {
    int index = -1;
    std::string name, description;
};
std::vector<AudioOutput> parseOutputs(const std::string& json);  // `pactl --format=json list sinks`
// The playback streams on one output, in the JSON of `pactl --format=json list sink-inputs`
std::vector<int> streamsOnOutput(const std::string& json, int outputIndex);

struct PcSound {  // the PC's output (the default sink)
    bool known = false;
    int volume = -1;
    bool muted = false;
};

class AudioControl {
public:
    AudioState read(const std::string& app);
    void toggleMic(const std::string& source = {});  // "" the default microphone
    void setVoiceMuted(const std::string& app, bool muted);
    void setSoundMuted(const std::string& app, bool muted);
    // The playback streams of one program, found by any of its names (desktop entry, name, binary). toggleAppMuted() mutes them
    // all, or unmutes them all, and says which it did; nullopt when it has none (not playing).
    std::optional<bool> toggleAppMuted(const std::vector<std::string>& names);
    StreamSummary appSound(const std::vector<std::string>& names);  // its streams, whether they are muted, their volume
    // The recording streams of one program (by name, binary or Flatpak id); nullopt when the sound server did not answer.
    std::optional<StreamSummary> appVoice(const std::string& app);
    // the program's volume by `delta` percent (kept within 0..100); the new volume, nullopt when it has no stream
    std::optional<int> stepAppVolume(const std::vector<std::string>& names, int delta);
    PcSound pcSound();
    std::optional<int> stepPcVolume(int delta);  // the PC's output by `delta` percent, within 0..100
    bool togglePcMute();                          // false when the sound server did not answer
    std::vector<AudioOutput> outputs();           // empty when the sound server did not answer
    std::vector<AudioOutput> inputs();            // the microphones (sources, not monitors); empty when it did not answer
    std::string defaultOutput();                  // its name; "" when the sound server did not answer
    // Makes `name` the default output and moves there what plays on the old one (streams sent elsewhere on purpose stay). False when
    // the sound server did not answer or has no such output.
    bool switchOutput(const std::string& name);
};

}  // namespace lr::desktop
