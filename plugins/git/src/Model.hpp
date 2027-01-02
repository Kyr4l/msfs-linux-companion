// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// What the service knows, handed to the pages and the settings as a copy.
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace gitp {

struct Settings {
    std::vector<std::string> folders;  // folders of repositories, or a repository itself; "~/..." as typed
    std::vector<std::string> hidden;   // repositories (full path) not shown on the MCDU
    int fetchMinutes = 30;             // 0: never on its own
    bool operator==(const Settings&) const = default;
};

struct FileChange {
    std::string path, from;  // from: the old name of a rename
    int added = -1, removed = -1;  // -1: not text, or a new file git does not follow yet
    bool staged = false, unstaged = false, conflict = false, isNew = false;
    bool operator==(const FileChange&) const = default;
};

struct Commit {
    std::string hash, subject;
    int64_t time = 0;
};

struct Run {  // a GitHub Actions run
    int64_t id = 0, time = 0;
    std::string name, url;
    enum class State { Running, Ok, Failed, Cancelled } state = State::Running;
};

struct Repo {
    std::string path, name;
    bool read = false;
    std::string error;  // git could not read it
    std::string branch, upstream;
    bool detached = false, hasRemote = false;
    int toPush = 0, toPull = 0, changes = 0, staged = 0, conflicts = 0, stashes = 0;
    Commit last;
    std::string slug;  // owner/name on GitHub, or nothing
    int pullRequests = -1, issues = -1;
    std::vector<Run> runs;  // the newest of each workflow
    int64_t githubAt = 0;   // when GitHub was last asked
    bool runFailed() const {
        for (const Run& r : runs)
            if (r.state == Run::State::Failed) return true;
        return false;
    }
    bool pending() const { return changes || toPush || toPull || runFailed(); }
};

struct Detail {  // the repository on screen
    std::string path;
    std::vector<FileChange> files;
    std::vector<Commit> log;
    std::vector<std::string> incoming;  // the commits to pull
};

struct CommitInfo {
    std::string hash, subject;
    int files = 0, added = 0, removed = 0;
};

struct Step {
    std::string name;
    int percent = -1;  // -1: not started
    enum class State { Waiting, Running, Ok, Failed, Skipped } state = State::Waiting;
};

enum class JobKind { Push, Pull, Fetch };

struct Job {
    JobKind kind = JobKind::Fetch;
    std::vector<std::string> repos;  // paths
    bool all = false;                // one line per repository
    std::vector<Step> steps;
    size_t at = 0;
    std::string size, speed, count;  // what git says about the step under way
    bool done = false, ok = false, cancelled = false;
    std::string error, result;
    std::vector<FileChange> files;  // what a pull changed
    int commits = 0;                // and how many it brought
};

struct Snapshot {
    bool scanned = false;
    std::vector<Repo> repos;  // those shown
    std::shared_ptr<const Detail> detail;
    CommitInfo commit;
    std::shared_ptr<const Job> job;
    std::string githubError;
    std::map<std::string, std::vector<std::string>> scans;  // folder as typed -> the repositories found in it
    uint64_t messageId = 0, alertId = 0;
    std::string message;    // what became of the last action
    bool messageBad = false;
    std::string alertRepo, alertText;  // a run that failed
};

}  // namespace gitp
