// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// Pages of their own on the MCDU, from a plugin (Host::addMcduPages): listed in MCDU MENU and reached with the switch key, after MSFS
// and the Game API's programs, before the desktop pages. Pages that also want the WINCTRL FCU derive from fcu::FcuClient too.
#include <atomic>
#include <functional>
#include <mutex>

#include "mcdu/McduProtocol.hpp"

namespace lr::mcdu {

class McduApp {
public:
    virtual ~McduApp() = default;

    // ---- the MCDU's thread, while these pages have the screen
    virtual void render(Screen& screen) = 0;  // the whole screen, scratchpad row included
    virtual void onKey(Key key) = 0;          // every key but BRT, DIM, the switch key and MCDU MENU
    virtual int refreshMs() const { return 0; }    // drawn again this often while shown; 0: only after a key or refresh()
    virtual bool keepAwake() const { return false; }  // true: the screen does not go to sleep while these pages show
    virtual void shown(bool on) { (void)on; }      // these pages got or lost the screen of a plugged-in unit or the open panel

    // ---- any thread
    void refresh() {  // draw again soon (new data)
        dirty_ = true;
        wakeUp();
    }
    void askForScreen() {  // take the screen from the desktop pages (never from MSFS or a game): something the user waits for happened
        wantScreen_ = true;
        wakeUp();
    }

    // ---- the MCDU service
    void attach(std::function<void()> wake) {
        std::lock_guard<std::mutex> lock(wakeMutex_);
        wake_ = std::move(wake);
    }
    bool takeDirty() { return dirty_.exchange(false); }
    bool takeScreenRequest() { return wantScreen_.exchange(false); }

private:
    void wakeUp() {
        std::lock_guard<std::mutex> lock(wakeMutex_);
        if (wake_) wake_();
    }
    std::mutex wakeMutex_;
    std::function<void()> wake_;
    std::atomic<bool> dirty_{false}, wantScreen_{false};
};

}  // namespace lr::mcdu
