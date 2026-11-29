// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// Keeps the text of the aircraft's MCDU from its pop-out window: a thread of its own, at the lowest priority, about 8 pictures a
// second, and only the cells that changed are read again. It runs only while it is wanted (an iniBuilds Airbus in the sim and
// a unit or the on-screen panel to show it on); otherwise there is no thread, no X connection and no memory held.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "mcdu/GlyphLearn.hpp"
#include "mcdu/McduProtocol.hpp"

namespace lr::mcdu {

struct ScreenLayout;

// Learning characters from what the pop-out shows (mcdu/GlyphLearn.hpp)
struct LearnRequest {
    std::map<int, std::u32string> rows;  // the reader's row -> what it really says
    bool smallFromLarge = false;         // the typed scratchpad: large letters, small ones made from them until real ones come
    bool fromHeld = false;               // the picture kept by hold() (a page being corrected), else the one shown now
};
struct SampleFileInfo {
    bool known = false;  // the thread has looked at the file
    size_t samples = 0;
    bool canUndo = false;
};

class ScreenMirror {
public:
    explicit ScreenMirror(std::function<void()> changed);
    ~ScreenMirror();
    ScreenMirror(const ScreenMirror&) = delete;
    ScreenMirror& operator=(const ScreenMirror&) = delete;

    void setWanted(const ScreenLayout* layout);  // the aircraft's screen to read; nullptr: none (the thread stops)
    bool screen(Screen& out) const;  // the latest text, while it is recent
    std::string hint() const;        // what to do when there is no text yet, for the screen of the unit ("" when there is text)
    bool takeChanged() { return changed_.exchange(false); }
    void boost();  // a key was pressed: look often for a moment, the page is about to change

    // The reader's own rows as read now (every row and column of its grid; '?' = not recognised), while recent.
    bool rows(std::vector<std::u32string>& out) const;
    // Learning. Each is done by the thread at its next picture; the result comes back through takeLearnReport().
    void hold();     // keep the picture shown now (one, until release()): a page to correct, read again after each learning
    void release();
    bool heldRows(std::vector<std::u32string>& out) const;  // the kept picture's rows as read (with the samples as they are now)
    void learn(LearnRequest request);
    void undoLearn();  // the sample file as it was before the last learning
    std::optional<LearnReport> takeLearnReport();
    SampleFileInfo sampleFile() const;

private:
    using Clock = std::chrono::steady_clock;
    void run();
    void publish(const Screen* screen, const char* hint);
    bool idle(std::chrono::milliseconds wait);  // false: asked to stop

    std::function<void()> notify_;
    const ScreenLayout* layout_ = nullptr;  // set only while the thread is stopped
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::thread thread_;
    bool stop_ = false;
    Screen latest_;
    bool have_ = false;
    Clock::time_point latestAt_{};
    std::string hint_;
    std::atomic<bool> changed_{false};
    Clock::time_point boostUntil_{};
    std::vector<std::u32string> rows_;  // guarded by m_, with latest_
    // learning, guarded by m_
    bool holdWanted_ = false, releaseWanted_ = false, undoWanted_ = false;
    std::optional<LearnRequest> learnWanted_;
    std::optional<LearnReport> learnReport_;
    bool held_ = false;
    std::vector<std::u32string> heldRows_;
    SampleFileInfo sampleFile_;
};

}  // namespace lr::mcdu
