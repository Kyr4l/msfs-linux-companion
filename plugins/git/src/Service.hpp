// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// Runs git and gh for the pages. Two threads, both asleep when nothing is asked:
//   work: finds the repositories, reads them while the pages are on screen, and does what is over at once (stage, commit, stash ...)
//   transfers: push, pull and fetch one at a time, the fetch on a timer, and the GitHub runs
// Never: force push, a reset of files, discard, a merge or a rebase.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <thread>

#include "Model.hpp"
#include "Process.hpp"

namespace gitp {

struct Task {
    enum class Kind { Scan, Probe, Read, CommitInfo, Stage, Unstage, StageAll, UnstageAll, Commit, Stash, Rerun, Open, GitHub } kind = Kind::Read;
    std::string repo;
    std::vector<std::string> paths;
    std::string text;      // the commit's message, its hash, an address, a folder
    bool thenPush = false;
    int64_t id = 0;
};

class Service {
public:
    explicit Service(std::function<void(const std::string& url)> openUrl) : openUrl_(std::move(openUrl)) {}
    ~Service() { stop(); }

    void start(const Settings& s);
    void stop();
    void setOnChange(std::function<void()> f) { onChange_ = std::move(f); }  // before start()
    void setOnAlert(std::function<void()> f) { onAlert_ = std::move(f); }

    // any thread
    Snapshot snapshot() const;
    void configure(const Settings& s);
    void setShown(bool on);
    void select(const std::string& repo);  // its files and log are read, again every few seconds while shown
    void ask(Task t);
    bool transfer(JobKind kind, std::vector<std::string> repos, bool all, const std::string& before = {});  // false: one is running
    void cancel();
    bool transferring() const { return transferring_; }
    void pickFolder(std::function<void(const std::string&)> done);  // the desktop's folder window; done("") when closed

private:
    using Clock = std::chrono::steady_clock;
    void work();
    void transfers();
    void doTask(const Task& t);
    std::vector<std::string> scan(const std::string& folder);
    void rebuild();                      // the repositories of the folders, without the hidden ones
    void readRepo(const std::string& path, bool withRemote);
    void readDetail(const std::string& path);
    void runJob(Job job, const std::string& before);
    bool runOne(Job& job, const std::string& repo);
    bool autoFetch(const std::string& repo);  // false: no network, leave the others for later
    void readRuns(const std::string& repo);
    void readCounts(const std::string& repo);
    void publish(const Job& job);
    void say(const std::string& text, bool bad = false);
    void fail(const Result& r);
    Repo* find(const std::string& path);  // m_ held
    const Repo* find(const std::string& path) const { return const_cast<Service*>(this)->find(path); }
    void changed() { if (onChange_) onChange_(); }
    Result git(const std::string& repo, std::vector<std::string> args, RunOptions o = {}, bool nice = false) const;
    Result gh(std::vector<std::string> args) const;

    std::function<void(const std::string&)> openUrl_;
    std::function<void()> onChange_, onAlert_;
    std::thread work_, transfers_, pick_;
    std::atomic<bool> stop_{false}, shown_{false}, transferring_{false}, cancel_{false}, picking_{false};

    mutable std::mutex m_;
    std::condition_variable cv_;
    Snapshot s_;
    Settings settings_;
    std::deque<Task> tasks_;
    std::deque<std::string> sweep_, auto_;
    std::string selected_;
    Clock::time_point nextSweep_{}, nextDetail_{}, nextScan_{}, nextAuto_{};
    std::optional<std::pair<Job, std::string>> job_;  // asked, not started
    struct Watch { Clock::time_point next, until; };
    std::map<std::string, Watch> watch_;              // repositories whose runs are asked for every minute (after a push, or while one runs)
    std::map<std::string, int64_t> newestRun_;
    std::map<std::string, std::set<int64_t>> running_;
};

std::string homeExpanded(const std::string& folder);

}  // namespace gitp
