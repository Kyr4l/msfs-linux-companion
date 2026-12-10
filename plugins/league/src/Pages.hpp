// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The plugin's pages on the MCDU (LEAGUE in MCDU MENU). Drawn and pressed on the MCDU's thread; the data comes from the Service.
//   INIT home   DIR players   DATA history   PERF champions   RAD NAV mastery   FUEL PRED LP   SEC F-PLN watch list
//   ATC COMM server status   AIRPORT free champions   F-PLN allies / enemies   PROG the live game, then its matchups
// A champion (from CHAMPIONS or MASTERY) has 5 pages: mastery, stats, against, with, games. R6 switches the stats' mode:
// the newest 20 games, 30 days, the season, everything kept.
#include <atomic>
#include <chrono>
#include <set>
#include <string>

#include "Service.hpp"
#include "fcu/FcuApp.hpp"
#include "mcdu/McduApp.hpp"

namespace league {

class Pages final : public lr::mcdu::McduApp, public lr::fcu::FcuClient {
public:
    explicit Pages(Service& service) : svc_(service) {}

    void render(lr::mcdu::Screen& s) override;
    void onKey(lr::mcdu::Key key) override;
    int refreshMs() const override { return 1000; }  // the game clock
    bool keepAwake() const override { return inGame_; }
    void shown(bool on) override { svc_.setShown(on); }  // Riot is only asked on its own while these pages are on screen
    bool fcuView(lr::fcu::AppView& view) override;
    void onFcu(lr::fcu::Button button) override;
    void setTeamLine(TeamLine line) {  // any thread
        teamLine_ = line;
        refresh();
    }

private:
    std::atomic<TeamLine> teamLine_{TeamLine::SecondTag};
    enum class Page { Home, Allies, Enemies, Player1, Player2, Game, History, Match, Champs, Mastery, Lp, Watch, Status, Free, Players, Champ, Matchups };
    enum class Who { Game, Lookup };
    void events();  // what the service says happened: a game found or over, a look-up done
    void say(const std::string& text);
    void go(Page page);
    void startLookup(const std::string& riotId);
    struct Listed {  // a line of the PLAYERS page
        std::string riotId, puuid, right, together;
        int champion = 0;
    };
    std::vector<Listed> listed() const;
    void toggleWatch(const std::string& riotId);
    const Player* selected() const;
    std::vector<const Player*> side(bool allies) const;
    void drawHome(lr::mcdu::Screen& s) const;
    void drawTeam(lr::mcdu::Screen& s, bool allies) const;
    void drawTeamLine(lr::mcdu::Screen& s, int row, int col, const Player& p, const Game* g) const;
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
    void drawPlayers(lr::mcdu::Screen& s) const;
    void drawChamp(lr::mcdu::Screen& s) const;
    void drawMatchups(lr::mcdu::Screen& s) const;
    void openChamp(int champion, Page from, int page);
    const MatchView* shownMatch() const;  // DATA's game, or a scoreboard asked for from a champion's games
    std::string modeLabel() const;
    const std::vector<ChampGame>* keptGames() const;      // the whole match history, or nothing before it is open
    int historySize() const;                              // the games on HISTORY
    std::vector<const ChampGame*> champGames() const;     // the shown champion's kept games in the mode, newest first
    void openBoard(const std::string& matchId, Page from);  // a kept game's scoreboard, read from Riot
    bool modeReading() const;  // the mode's period is not all read yet
    std::string statusText() const;

    Service& svc_;
    Snapshot snap_;
    Page page_ = Page::Home, back_ = Page::Home, lookupFrom_ = Page::Home;
    Who who_ = Who::Game;
    std::string selPuuid_;
    int sidePage_ = 0, histPage_ = 0, mastPage_ = 0, match_ = 0, matchPage_ = 0, playersView_ = 0;
    int mode_ = Season, champsPage_ = 0;
    Page boardFrom_ = Page::History;  // where the scoreboard of a kept game returns to
    int champId_ = 0, champPage_ = 0, champSub_ = 0;  // the champion shown, its page (0..4), and the part of a long list
    Page champFrom_ = Page::Champs;
    bool boardMode_ = false;  // the Match page shows boardId_ (a game from a champion's list)
    std::string boardId_;
    bool clr_ = false;        // CLR on the watch list: the next player's key removes
    bool myLookup_ = false;   // the look-up under way was started here (not from Settings)
    std::string toast_;
    std::chrono::steady_clock::time_point toastUntil_{};
    // scratchpad messages: CLR clears the one shown (as on an Airbus MCDU); it comes back once its cause ends and starts again
    std::set<int> cleared_;
    int shownMessage_ = 0;  // 0 = none
    uint64_t found_ = 0, over_ = 0, looked_ = 0;
    std::atomic<bool> inGame_{false};
};

}  // namespace league
