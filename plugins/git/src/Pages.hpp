// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The plugin's pages on the MCDU (GIT in MCDU MENU). Drawn and pressed on the MCDU's thread; git runs in the Service.
//   DATA repositories   PERF the repository   INIT its changes   SEC F-PLN commit   F-PLN log   ATC COMM GitHub   PROG the transfer
// What changes more than the staging is first shown like a temporary flight plan (TMPY): the result in yellow, CANCEL on L6 and the
// action with its star on R6.
#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <string>

#include "Service.hpp"
#include "mcdu/McduApp.hpp"

namespace gitp {

class Pages final : public lr::mcdu::McduApp {
public:
    explicit Pages(Service& service) : svc_(service) {}

    void render(lr::mcdu::Screen& s) override;
    void onKey(lr::mcdu::Key key) override;
    int refreshMs() const override { return toast_.empty() ? 20000 : 500; }  // ages; the service asks for the rest
    bool keepAwake() const override { return svc_.transferring(); }
    void shown(bool on) override { svc_.setShown(on); }

private:
    enum class Page { Repos, Repo, Changes, Commit, Log, Detail, GitHub, Transfer };
    enum class Tmpy { None, Push, Pull, Stash, Rerun };
    using Screen = lr::mcdu::Screen;
    using Action = std::function<void()>;

    void build(Screen& s);  // the page, and what its side keys do
    void drawRepos(Screen& s);
    void drawRepo(Screen& s, const Repo& r);
    void drawTmpy(Screen& s, const Repo& r);
    void drawChanges(Screen& s, const Repo& r);
    void drawCommit(Screen& s, const Repo& r);
    void drawLog(Screen& s, const Repo& r);
    void drawDetail(Screen& s, const Repo& r);
    void drawGitHub(Screen& s, const Repo& r);
    void drawTransfer(Screen& s);

    void go(Page p);
    void open(const std::string& repo, Page p);
    void say(const std::string& text, bool bad = false);
    void type(char c);
    void step(int by);  // the previous or next repository
    void confirm(Screen& s, const std::string& action, Action run);
    void transfer(JobKind kind, std::vector<std::string> repos, bool all = false);
    void askFor(Task::Kind kind, const std::string& text = {}, std::vector<std::string> paths = {});
    int pages(Screen& s, size_t items, size_t perPage);
    std::vector<const Repo*> listed() const;
    const Repo* current() const;
    const Detail* detail() const;  // of the current repository, once read
    std::string message() const;   // as git gets it
    Action& left(int n) { return keys_[static_cast<size_t>(n - 1)]; }
    Action& right(int n) { return keys_[static_cast<size_t>(n + 5)]; }

    Service& svc_;
    Snapshot snap_;
    std::array<Action, 12> keys_;
    Page page_ = Page::Repos;
    Tmpy tmpy_ = Tmpy::None;
    std::string repo_;
    int at_ = 0, pageCount_ = 1;
    bool pendingOnly_ = false;
    gitp::Commit commit_;  // the one on the Detail page
    bool commitPushed_ = false, followPush_ = false;
    std::shared_ptr<const Job> jobBefore_;  // the last transfer when COMMIT was pressed
    int logAt_ = 0;
    int64_t rerun_ = 0;
    std::string committing_;  // the message given to git, back on the page if git refuses
    std::string scratch_, text_;  // the scratchpad, and the commit's message
    bool sentence_ = true, thenPush_ = false, clr_ = false;
    std::string toast_;
    bool toastBad_ = false;
    std::chrono::steady_clock::time_point toastUntil_{};
    uint64_t messageSeen_ = 0, alertSeen_ = 0;
};

// Text the unit can draw: capitals, no accents, '?' for the rest
std::string mcduText(const std::string& utf8);
std::string age(int64_t time, int64_t now);

}  // namespace gitp
