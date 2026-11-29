// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "mcdu/ScreenMirror.hpp"

#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <memory>
#include <utility>
#include <vector>

#include "mcdu/ScreenReader.hpp"
#include "mcdu/X11Capture.hpp"
#include "util/Log.hpp"

namespace lr::mcdu {

namespace {
constexpr auto kFrame = std::chrono::milliseconds(125);
constexpr auto kFastFrame = std::chrono::milliseconds(30);   // for a moment after a key: the new page shows sooner
constexpr auto kBoost = std::chrono::milliseconds(1500);
constexpr auto kRescan = std::chrono::seconds(2);
constexpr auto kRetry = std::chrono::seconds(10);
constexpr auto kStale = std::chrono::seconds(3);
constexpr float kMinScale = 0.7f;  // smaller than this, the characters are too small to read reliably
constexpr int kMinGlyphs = 12;  // a pop-out with fewer characters than this is not an MCDU (a PFD, an ND, ...)
}  // namespace

ScreenMirror::ScreenMirror(std::function<void()> changed) : notify_(std::move(changed)) {}

ScreenMirror::~ScreenMirror() { setWanted(nullptr); }

void ScreenMirror::setWanted(const ScreenLayout* layout) {
    if (layout == layout_ && thread_.joinable() == (layout != nullptr)) return;
    if (thread_.joinable()) {  // another aircraft family: start again with its layout
        {
            std::lock_guard<std::mutex> lock(m_);
            stop_ = true;
        }
        cv_.notify_all();
        thread_.join();
        std::lock_guard<std::mutex> lock(m_);
        have_ = false;
        hint_.clear();
        held_ = false;  // the kept picture went with the thread
        heldRows_.clear();
        holdWanted_ = releaseWanted_ = false;
        if (learnWanted_ || undoWanted_) {  // asked for and never done: say so rather than leave it waiting
            learnWanted_.reset();
            undoWanted_ = false;
            learnReport_ = LearnReport{};
            learnReport_->error = "The MCDU is no longer read";
        }
    }
    layout_ = layout;
    if (layout) {
        {
            std::lock_guard<std::mutex> lock(m_);
            stop_ = false;
            have_ = false;
            hint_.clear();
        }
        thread_ = std::thread([this] { run(); });
    }
}

bool ScreenMirror::screen(Screen& out) const {
    std::lock_guard<std::mutex> lock(m_);
    if (!have_ || Clock::now() - latestAt_ > kStale) return false;
    out = latest_;
    return true;
}

std::string ScreenMirror::hint() const {
    std::lock_guard<std::mutex> lock(m_);
    return hint_;
}

bool ScreenMirror::idle(std::chrono::milliseconds wait) {
    std::unique_lock<std::mutex> lock(m_);
    const auto start = Clock::now();
    // a key press (boost() wakes this) shortens a frame wait to the fast one (not the long retry waits); a stop ends it at once
    for (;;) {
        if (stop_) return false;
        auto deadline = start + wait;
        if (wait <= kFrame && Clock::now() < boostUntil_) deadline = std::min(deadline, start + std::chrono::duration_cast<Clock::duration>(kFastFrame));
        if (Clock::now() >= deadline) return true;
        cv_.wait_until(lock, deadline);
    }
}

void ScreenMirror::boost() {
    {
        std::lock_guard<std::mutex> lock(m_);
        boostUntil_ = Clock::now() + kBoost;
    }
    cv_.notify_all();
}

void ScreenMirror::publish(const Screen* screen, const char* hint) {
    bool changed;
    {
        std::lock_guard<std::mutex> lock(m_);
        changed = hint_ != hint || (screen && (!have_ || !(latest_ == *screen))) || (!screen && have_);
        hint_ = hint;
        if (screen) {
            latest_ = *screen;
            have_ = true;
            latestAt_ = Clock::now();
        } else {
            have_ = false;
        }
    }
    if (changed) {
        changed_ = true;
        if (notify_) notify_();
    }
}

void ScreenMirror::run() {
    setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), 19);  // the simulator always comes first
    GlyphBank bank;
    std::string err;
    const ScreenLayout& layout = *layout_;
    const std::string path = defaultGlyphBankPath(layout.bankFile);
    std::string logged;
    auto note = [&logged](const std::string& what) {  // each message once, not every retry
        if (what != logged) LOG_INFO("MCDU mirror: %s", what.c_str());
        logged = what;
    };
    // No sample file yet: the screen is read all the same (every character a '?') so that it can be learned (mcdu/GlyphLearn.hpp).
    auto loadBank = [&] {
        if (!bank.load(path, err)) {
            note(err + ": nothing learned yet");
            bank = GlyphBank{};
        }
        std::lock_guard<std::mutex> lock(m_);
        sampleFile_ = {true, bank.samples().size(), hasBankBackup(path)};
    };
    loadBank();
    X11Capture capture;
    auto prepared = std::make_unique<ScreenReader>(bank, layout);  // the samples made ready once; every reader below is a copy sharing them
    std::unique_ptr<ScreenReader> reader;
    std::vector<uint8_t> frame, previous, heldFrame;
    int previousW = 0, previousH = 0, heldW = 0, heldH = 0;
    ReadResult last;
    uint32_t window = 0;
    auto nextScan = Clock::time_point{};
    LOG_INFO("MCDU mirror: started for the %s (%zu character samples)", layout.name, bank.samples().size());

    auto readRows = [&](const std::vector<uint8_t>& img, int w, int h) {
        ScreenReader fresh = *prepared;
        const ReadResult r = fresh.read(img.data(), w, h, w * 4);
        return std::vector<std::u32string>(r.rows.begin(), r.rows.begin() + layout.rows);
    };
    // What the UI asked for: done here, where the pictures are. `current`: the picture shown now (empty when there is none).
    auto serveRequests = [&](const std::vector<uint8_t>& current, int w, int h) {
        bool hold, release, undo;
        std::optional<LearnRequest> request;
        {
            std::lock_guard<std::mutex> lock(m_);
            hold = std::exchange(holdWanted_, false);
            release = std::exchange(releaseWanted_, false);
            undo = std::exchange(undoWanted_, false);
            request.swap(learnWanted_);
        }
        if (!hold && !release && !undo && !request) return;
        bool changedBank = false;
        LearnReport report;
        if (release) std::vector<uint8_t>().swap(heldFrame);  // its memory goes too
        if (hold && !current.empty()) heldFrame = current, heldW = w, heldH = h;
        if (undo) {
            if (restoreBankBackup(path, report.error)) changedBank = true;
            request.reset();
        }
        if (request) {
            const std::vector<uint8_t>& img = request->fromHeld ? heldFrame : current;
            const int iw = request->fromHeld ? heldW : w, ih = request->fromHeld ? heldH : h;
            if (img.empty()) {
                report.error = request->fromHeld ? "The page is no longer kept" : "No MCDU pop-out";
            } else {
                std::vector<DumpedCell> cells;
                ScreenReader dumper = *prepared;
                dumper.setDump(&cells);
                dumper.read(img.data(), iw, ih, iw * 4);
                report = learnRows(bank, cells, request->rows, request->smallFromLarge);
                if (report.added + report.replaced + report.removed > 0) {
                    std::string saveErr;
                    if (saveBankWithBackup(bank, path, saveErr)) changedBank = true;
                    else report.error = saveErr, changedBank = true;  // read the file again: what was not saved is not used either
                }
                LOG_INFO("MCDU mirror: learned %d rows: %d new samples, %d replaced, %d removed, %d small made%s%s", report.rowsUsed, report.added,
                         report.replaced, report.removed, report.smaller, report.error.empty() ? "" : "; ", report.error.c_str());
            }
        }
        if (changedBank) {
            loadBank();
            prepared = std::make_unique<ScreenReader>(bank, layout);
            if (reader) reader = std::make_unique<ScreenReader>(*prepared);
            previous.clear();  // read again with the new samples
        }
        std::vector<std::u32string> held;
        if (!heldFrame.empty()) held = readRows(heldFrame, heldW, heldH);
        std::lock_guard<std::mutex> lock(m_);
        held_ = !heldFrame.empty();
        heldRows_ = std::move(held);
        if (request || undo) learnReport_ = std::move(report);
    };

    for (;;) {
        if (!capture.isOpen() && !capture.open(err)) {
            note(err);
            publish(nullptr, "NO X11 ACCESS");
            serveRequests({}, 0, 0);
            if (!idle(kRetry)) return;
            continue;
        }
        const auto now = Clock::now();
        if (!window || now >= nextScan) {
            // several pop-outs can be open: the MCDU is the one with the most characters on the grid (any character while nothing is learned)
            nextScan = now + kRescan;
            const auto windows = capture.popOuts(layout.window);
            uint32_t best = 0;
            int bestGlyphs = 0;
            bool tooSmall = false;
            for (uint32_t w : windows) {
                if (w == window && reader) { best = w, bestGlyphs = kMinGlyphs; break; }
                int width = 0, height = 0;
                if (!capture.grab(w, frame, width, height)) continue;
                ScreenReader probe = *prepared;
                const ReadResult r = probe.read(frame.data(), width, height, width * 4);
                if (r.scale < kMinScale) { tooSmall = true; continue; }
                const int sure = bank.empty() ? r.glyphs : r.glyphs - r.unsure;
                if (sure > bestGlyphs) best = w, bestGlyphs = sure;
            }
            if (bestGlyphs < kMinGlyphs) best = 0;
            if (best != window) {
                window = best;
                reader = best ? std::make_unique<ScreenReader>(*prepared) : nullptr;
                previous.clear();
                note(best ? "reading the MCDU pop-out" : "no MCDU pop-out");
            }
            if (!window) {
                publish(nullptr, tooSmall ? "POP-OUT TOO SMALL" : layout.popOutHint);
                serveRequests({}, 0, 0);
                if (!idle(kRescan)) return;
                continue;
            }
        }
        int width = 0, height = 0;
        if (!capture.grab(window, frame, width, height)) {
            window = 0;  // closed: look again
            reader.reset();
            if (!idle(kFrame)) return;
            continue;
        }
        // an unchanged picture (most of the time) is not looked at again
        const bool same = width == previousW && height == previousH && frame == previous;
        if (!same) {
            last = reader->read(frame.data(), width, height, width * 4);
            previous.swap(frame);
            previousW = width, previousH = height;
        }
        const ReadResult& r = last;
        if (r.scale < kMinScale) {
            window = 0;  // made too small while being read
            reader.reset();
            publish(nullptr, "POP-OUT TOO SMALL");
            serveRequests({}, 0, 0);
            if (!idle(kRescan)) return;
            continue;
        }
        {
            std::lock_guard<std::mutex> lock(m_);
            rows_.assign(r.rows.begin(), r.rows.begin() + layout.rows);
        }
        publish(&r.screen, "");
        serveRequests(previous, previousW, previousH);  // `previous` holds the picture just read
        if (previous.empty()) continue;                    // the samples changed: read it again at once
        bool fast;
        {
            std::lock_guard<std::mutex> lock(m_);
            fast = Clock::now() < boostUntil_;
        }
        if (!idle(fast ? kFastFrame : kFrame)) return;
    }
}

bool ScreenMirror::rows(std::vector<std::u32string>& out) const {
    std::lock_guard<std::mutex> lock(m_);
    if (!have_ || Clock::now() - latestAt_ > kStale) return false;
    out = rows_;
    return true;
}

void ScreenMirror::hold() {
    {
        std::lock_guard<std::mutex> lock(m_);
        holdWanted_ = true;
        releaseWanted_ = false;
    }
    cv_.notify_all();
}

void ScreenMirror::release() {
    {
        std::lock_guard<std::mutex> lock(m_);
        releaseWanted_ = true;
        holdWanted_ = false;
        held_ = false;
        heldRows_.clear();
    }
    cv_.notify_all();
}

bool ScreenMirror::heldRows(std::vector<std::u32string>& out) const {
    std::lock_guard<std::mutex> lock(m_);
    if (!held_) return false;
    out = heldRows_;
    return true;
}

void ScreenMirror::learn(LearnRequest request) {
    {
        std::lock_guard<std::mutex> lock(m_);
        learnWanted_ = std::move(request);
        learnReport_.reset();
    }
    cv_.notify_all();
}

void ScreenMirror::undoLearn() {
    {
        std::lock_guard<std::mutex> lock(m_);
        undoWanted_ = true;
        learnReport_.reset();
    }
    cv_.notify_all();
}

std::optional<LearnReport> ScreenMirror::takeLearnReport() {
    std::lock_guard<std::mutex> lock(m_);
    std::optional<LearnReport> out;
    out.swap(learnReport_);
    return out;
}

SampleFileInfo ScreenMirror::sampleFile() const {
    std::lock_guard<std::mutex> lock(m_);
    return sampleFile_;
}

}  // namespace lr::mcdu
