// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The plugin's pages on the MCDU (LEAGUE in MCDU MENU). Drawn and pressed on the MCDU's thread; the data comes from the Service.
//   INIT home   DIR look up   DATA history   PERF champions   RAD NAV mastery   FUEL PRED LP   SEC F-PLN watch list
//   ATC COMM server status   AIRPORT free champions   F-PLN allies / enemies   PROG the live game
#include <atomic>
#include <chrono>
#include <string>

#include "Service.hpp"
#include "mcdu/McduApp.hpp"

namespace league {

class Pages final : public lr::mcdu::McduApp {
public:
    explicit Pages(Service& service) : svc_(service) {}

    void render(lr::mcdu::Screen& s) override;
    void onKey(lr::mcdu::Key key) override;
    int refreshMs() const override { return 1000; }  // the game clock
    bool keepAwake() const override { return inGame_; }

private:
    enum class Page { Home, Allies, Enemies, Player1, Player2, Game, History, Match, Champs, Mastery, Lp, Watch, Status, Free, Lookup };
    enum class Who { Game, Lookup };
    void events();  // what the service says happened: a game found or over, a look-up done
    void say(const std::string& text);
    void go(Page page);
    void startLookup(const std::string& riotId);
    const Player* selected() const;
    std::vector<const Player*> side(bool allies) const;
    void drawHome(lr::mcdu::Screen& s) const;
    void drawTeam(lr::mcdu::Screen& s, bool allies) const;
    void drawPlayer1(lr::mcdu::Screen& s, const Player& p) const;
    void drawPlayer2(lr::mcdu::Screen& s, const Player& p) const;
    void drawGame(lr::mcdu::Screen& s) const;
    void drawHistory(lr::mcdu::Screen& s) const;
    void drawMatch(lr::mcdu::Screen& s) const;
    void drawChamps(lr::mcdu::Screen& s) const;
    void drawMastery(lr::mcdu::Screen& s) const;
    void drawLp(lr::mcdu::Screen& s) const;
    void drawWatch(lr::mcdu::Screen& s) const;
    void drawStatus(lr::mcdu::Screen& s) const;
    void drawFree(lr::mcdu::Screen& s) const;
    void drawLookup(lr::mcdu::Screen& s) const;
    std::string statusText() const;

    Service& svc_;
    Snapshot snap_;
    Page page_ = Page::Home, back_ = Page::Home, lookupFrom_ = Page::Home;
    Who who_ = Who::Game;
    std::string selPuuid_;
    int sidePage_ = 0, histPage_ = 0, mastPage_ = 0, match_ = 0, matchPage_ = 0;
    bool clr_ = false;  // CLR on an empty scratchpad: the next key on the watch list removes
    std::string scratch_, toast_;
    std::chrono::steady_clock::time_point toastUntil_{};
    uint64_t found_ = 0, over_ = 0, looked_ = 0;
    std::atomic<bool> inGame_{false};
};

}  // namespace league
