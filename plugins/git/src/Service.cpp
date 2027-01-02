// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "Service.hpp"

#include <algorithm>
#include <cstdlib>
#include <ctime>

#include <nlohmann/json.hpp>

#include "Parse.hpp"

namespace gitp {
namespace {

using namespace std::chrono_literals;
constexpr size_t kMaxRepos = 200, kMaxTasks = 50, kMaxScans = 40;
constexpr std::chrono::seconds kSweepEvery = 30s, kDetailEvery = 5s, kScanEvery = 5min, kTransferLimit = 1h;

std::string baseName(const std::string& path) {
    const size_t at = path.find_last_of('/');
    return at == std::string::npos ? path : path.substr(at + 1);
}

std::vector<std::string> lines(const std::string& s) {
    std::vector<std::string> v;
    size_t i = 0;
    while (i < s.size()) {
        size_t e = s.find('\n', i);
        if (e == std::string::npos) e = s.size();
        if (e > i) v.push_back(s.substr(i, e - i));
        i = e + 1;
    }
    return v;
}

int64_t now() { return static_cast<int64_t>(std::time(nullptr)); }

const char* kindName(JobKind k) { return k == JobKind::Push ? "PUSH" : k == JobKind::Pull ? "PULL" : "FETCH"; }

Task scanTask() {
    Task t;
    t.kind = Task::Kind::Scan;
    return t;
}

}  // namespace

std::string homeExpanded(const std::string& folder) {
    std::string f = folder;
    if (f == "~" || f.starts_with("~/")) {
        const char* home = std::getenv("HOME");
        f = (home ? home : "") + f.substr(1);
    }
    while (f.size() > 1 && f.back() == '/') f.pop_back();
    return f;
}

// ---------------------------------------------------------------- what others call

void Service::start(const Settings& s) {
    stop_ = false;
    configure(s);
    {
        std::lock_guard<std::mutex> lock(m_);
        nextAuto_ = Clock::now() + 1min;
    }
    work_ = std::thread([this] { work(); });
    transfers_ = std::thread([this] { transfers(); });
}

void Service::stop() {
    {
        std::lock_guard<std::mutex> lock(m_);
        stop_ = true;
    }
    cv_.notify_all();
    for (std::thread* t : {&work_, &transfers_, &pick_})
        if (t->joinable()) t->join();
}

Snapshot Service::snapshot() const {
    std::lock_guard<std::mutex> lock(m_);
    return s_;
}

void Service::configure(const Settings& s) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (s.fetchMinutes != settings_.fetchMinutes) nextAuto_ = Clock::now() + 1min;
        settings_ = s;
    }
    ask(scanTask());
}

void Service::setShown(bool on) {
    shown_ = on;
    cv_.notify_all();
}

void Service::select(const std::string& repo) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (selected_ == repo) return;
        selected_ = repo;
        nextDetail_ = {};
    }
    cv_.notify_all();
}

void Service::ask(Task t) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (tasks_.size() >= kMaxTasks) return;
        tasks_.push_back(std::move(t));
    }
    cv_.notify_all();
}

bool Service::transfer(JobKind kind, std::vector<std::string> repos, bool all, const std::string& before) {
    {
        std::lock_guard<std::mutex> lock(m_);
        if (job_ || transferring_ || repos.empty()) return false;
        Job j;
        j.kind = kind;
        j.all = all;
        if (all) for (const std::string& r : repos) j.steps.push_back(Step{baseName(r), -1, Step::State::Waiting});
        else j.steps = stepsOf(kind);
        j.repos = std::move(repos);
        cancel_ = false;
        transferring_ = true;
        s_.job = std::make_shared<const Job>(j);
        job_.emplace(std::move(j), before);
    }
    cv_.notify_all();
    changed();
    return true;
}

void Service::cancel() { cancel_ = true; }

void Service::pickFolder(std::function<void(const std::string&)> done) {
    if (picking_.exchange(true)) return;
    if (pick_.joinable()) pick_.join();
    pick_ = std::thread([this, done = std::move(done)] {
        RunOptions o;
        o.timeout = 600s;
        o.cancel = [this] { return stop_.load(); };
        const Result r = run({"sh", "-c", "if command -v kdialog >/dev/null; then exec kdialog --getexistingdirectory \"$HOME\"; fi; exec zenity --file-selection --directory"}, o);
        const std::vector<std::string> l = lines(r.out);
        if (!stop_) done(r.ok() && !l.empty() ? l[0] : "");
        picking_ = false;
    });
}

// ---------------------------------------------------------------- small helpers

Repo* Service::find(const std::string& path) {
    for (Repo& r : s_.repos)
        if (r.path == path) return &r;
    return nullptr;
}

void Service::say(const std::string& text, bool bad) {
    {
        std::lock_guard<std::mutex> lock(m_);
        s_.message = text;
        s_.messageBad = bad;
        ++s_.messageId;
    }
    changed();
}

void Service::fail(const Result& r) { say(r.timedOut ? "NO ANSWER" : r.exit == 127 ? "GIT NOT INSTALLED" : reason(r.err + r.out), true); }

Result Service::git(const std::string& repo, std::vector<std::string> args, RunOptions o, bool nice) const {
    std::vector<std::string> v;
    if (nice) v = {"nice", "-n", "19"};
    v.insert(v.end(), {"git", "-c", "core.quotePath=false", "-c", "color.ui=false", "-C", repo});
    v.insert(v.end(), args.begin(), args.end());
    if (!o.cancel) o.cancel = [this] { return stop_.load(); };
    return run(v, o);
}

Result Service::gh(std::vector<std::string> args) const {
    args.insert(args.begin(), "gh");
    RunOptions o;
    o.cancel = [this] { return stop_.load(); };
    return run(args, o);
}

// ---------------------------------------------------------------- finding and reading the repositories

std::vector<std::string> Service::scan(const std::string& folder) {
    const std::string top = homeExpanded(folder);
    if (top.empty() || top[0] != '/') return {};
    RunOptions o;
    o.timeout = 30s;
    o.cancel = [this] { return stop_.load(); };
    // up to 3 folders down; hidden folders and the big ones of build tools are not entered
    const Result r = run({"nice", "-n", "19", "find", top == "/" ? top : top + "/", "-mindepth", "1", "-maxdepth", "4", "-name", ".git", "-print", "-prune", "-o", "(", "-name", ".*", "-o", "-name",
                          "node_modules", "-o", "-name", "build", "-o", "-name", "target", ")", "-prune"}, o);
    std::vector<std::string> found;
    for (std::string line : lines(r.out)) {
        if (!line.ends_with("/.git")) continue;
        line.resize(line.size() - 5);
        while (line.size() > 1 && line.back() == '/') line.pop_back();
        found.push_back(line);
    }
    std::sort(found.begin(), found.end());
    std::vector<std::string> out;  // a repository inside another one is its submodule
    for (const std::string& f : found)
        if (std::none_of(out.begin(), out.end(), [&](const std::string& p) { return f.starts_with(p + "/"); }) && out.size() < kMaxRepos) out.push_back(f);
    return out;
}

void Service::rebuild() {
    std::lock_guard<std::mutex> lock(m_);
    std::set<std::string> paths;
    for (const std::string& f : settings_.folders)
        if (auto it = s_.scans.find(f); it != s_.scans.end()) paths.insert(it->second.begin(), it->second.end());
    for (const std::string& h : settings_.hidden) paths.erase(h);
    std::vector<Repo> next;
    for (const std::string& p : paths) {
        if (next.size() >= kMaxRepos) break;
        if (const Repo* old = find(p)) next.push_back(*old);
        else {
            Repo r;
            r.path = p;
            r.name = baseName(p);
            next.push_back(std::move(r));
        }
    }
    s_.repos = std::move(next);
    s_.scanned = true;
    std::erase_if(watch_, [&](const auto& w) { return !paths.count(w.first); });
    nextSweep_ = {};
    sweep_.clear();
}

void Service::readRepo(const std::string& path, bool withRemote) {
    Repo r;
    {
        std::lock_guard<std::mutex> lock(m_);
        const Repo* known = find(path);
        if (!known) return;
        r = *known;
    }
    const Result st = git(path, {"status", "--porcelain=v2", "--branch", "--show-stash", "-z"});
    if (st.cancelled) return;
    r.error = st.ok() ? "" : reason(st.err);
    if (st.ok()) {
        parseStatus(st.out, r, nullptr);
        const Result log = git(path, {"log", "-1", "-z", "--no-show-signature", kLogFormat});
        const std::vector<Commit> c = parseLog(log.out);
        r.last = c.empty() ? Commit{} : c[0];
        if (withRemote || !r.read) {
            const Result cfg = git(path, {"config", "--get-regexp", "^remote\\..*\\.url$"});
            std::string url;
            for (const std::string& l : lines(cfg.out)) {
                const size_t sp = l.find(' ');
                if (sp == std::string::npos) continue;
                const std::string name = l.substr(7, sp - 11);
                if (url.empty() || name == "origin") url = l.substr(sp + 1);
                if (r.upstream.starts_with(name + "/")) {
                    url = l.substr(sp + 1);
                    break;
                }
            }
            r.hasRemote = !url.empty();
            r.slug = githubSlug(url);
        }
    }
    r.read = true;
    {
        std::lock_guard<std::mutex> lock(m_);
        Repo* to = find(path);
        if (!to) return;
        // what GitHub said may have come meanwhile on the other thread
        r.runs = to->runs;
        r.pullRequests = to->pullRequests;
        r.issues = to->issues;
        r.githubAt = to->githubAt;
        *to = std::move(r);
    }
    changed();
}

void Service::readDetail(const std::string& path) {
    Repo r;
    {
        std::lock_guard<std::mutex> lock(m_);
        const Repo* known = find(path);
        if (!known) return;
        r = *known;
    }
    auto d = std::make_shared<Detail>();
    d->path = path;
    const Result st = git(path, {"status", "--porcelain=v2", "--branch", "--show-stash", "-z"});
    if (!st.ok()) return;
    parseStatus(st.out, r, &d->files);
    const std::vector<FileChange> numbers = parseNumstat(git(path, {"diff", "--numstat", "-z", "HEAD"}).out);
    std::map<std::string, const FileChange*> by;
    for (const FileChange& f : numbers) by[f.path] = &f;
    for (FileChange& f : d->files)
        if (auto it = by.find(f.path); it != by.end()) f.added = it->second->added, f.removed = it->second->removed;
    d->log = parseLog(git(path, {"log", "-n", "100", "-z", "--no-show-signature", kLogFormat}).out);
    if (r.toPull)
        for (Commit& c : parseLog(git(path, {"log", "-n", "50", "-z", "--no-show-signature", kLogFormat, "HEAD..@{upstream}"}).out)) d->incoming.push_back(std::move(c.subject));
    {
        std::lock_guard<std::mutex> lock(m_);
        Repo* to = find(path);
        if (!to || selected_ != path) return;
        to->branch = r.branch, to->upstream = r.upstream, to->detached = r.detached;
        to->toPush = r.toPush, to->toPull = r.toPull, to->changes = r.changes, to->staged = r.staged, to->conflicts = r.conflicts, to->stashes = r.stashes;
        if (!d->log.empty()) to->last = d->log[0];
        s_.detail = std::move(d);
    }
    changed();
}

// ---------------------------------------------------------------- the work thread

void Service::work() {
    std::unique_lock<std::mutex> lock(m_);
    while (!stop_) {
        const auto t = Clock::now();
        if (!tasks_.empty()) {
            const Task task = std::move(tasks_.front());
            tasks_.pop_front();
            lock.unlock();
            doTask(task);
            lock.lock();
            continue;
        }
        if (!shown_) {
            sweep_.clear();
            cv_.wait(lock);
            continue;
        }
        if (!selected_.empty() && t >= nextDetail_) {
            const std::string path = selected_;
            nextDetail_ = t + kDetailEvery;
            lock.unlock();
            readDetail(path);
            lock.lock();
            continue;
        }
        if (!sweep_.empty()) {
            const std::string path = sweep_.front();
            sweep_.pop_front();
            lock.unlock();
            readRepo(path, false);
            lock.lock();
            continue;
        }
        if (t >= nextScan_) {
            tasks_.push_back(scanTask());
            continue;
        }
        if (t >= nextSweep_) {
            nextSweep_ = t + kSweepEvery;
            for (const Repo& r : s_.repos) sweep_.push_back(r.path);
            if (!sweep_.empty()) continue;
        }
        auto until = std::min(nextSweep_, nextScan_);
        if (!selected_.empty()) until = std::min(until, nextDetail_);
        cv_.wait_until(lock, until);
    }
}

void Service::doTask(const Task& t) {
    using K = Task::Kind;
    auto again = [&] {  // the page shows what became of it
        readDetail(t.repo);
        readRepo(t.repo, false);
    };
    bool busy = false;
    std::string slug;
    int conflicts = 0;
    {
        std::lock_guard<std::mutex> lock(m_);
        busy = transferring_ && s_.job && std::find(s_.job->repos.begin(), s_.job->repos.end(), t.repo) != s_.job->repos.end();
        if (const Repo* r = find(t.repo)) slug = r->slug, conflicts = r->conflicts;
    }
    const bool writes = t.kind == K::Stage || t.kind == K::Unstage || t.kind == K::StageAll || t.kind == K::UnstageAll || t.kind == K::Commit || t.kind == K::Stash;
    if (writes && busy) return say("TRANSFER RUNNING", true);
    if (writes && conflicts) return say("CONFLICT: USE A PC", true);
    switch (t.kind) {
        case K::Scan: {
            std::vector<std::string> folders;
            {
                std::lock_guard<std::mutex> lock(m_);
                folders = settings_.folders;
                nextScan_ = Clock::now() + kScanEvery;
            }
            for (const std::string& f : folders) {
                std::vector<std::string> found = scan(f);
                std::lock_guard<std::mutex> lock(m_);
                s_.scans[f] = std::move(found);
            }
            rebuild();
            changed();
            break;
        }
        case K::Probe: {  // a folder typed in the settings, not saved yet
            std::vector<std::string> found = scan(t.text);
            std::lock_guard<std::mutex> lock(m_);
            if (s_.scans.size() >= kMaxScans)
                std::erase_if(s_.scans, [&](const auto& e) { return std::find(settings_.folders.begin(), settings_.folders.end(), e.first) == settings_.folders.end(); });
            s_.scans[t.text] = std::move(found);
            break;
        }
        case K::Read: again(); break;
        case K::CommitInfo: {
            CommitInfo c;
            c.hash = t.text;
            const Result r = git(t.repo, {"show", "--no-show-signature", "--first-parent", "-m", "--format=", "--numstat", "-z", t.text});
            for (const FileChange& f : parseNumstat(r.out)) ++c.files, c.added += std::max(f.added, 0), c.removed += std::max(f.removed, 0);
            {
                std::lock_guard<std::mutex> lock(m_);
                s_.commit = std::move(c);
            }
            changed();
            break;
        }
        case K::Stage:
        case K::Unstage: {
            std::vector<std::string> args = t.kind == K::Stage ? std::vector<std::string>{"add", "-A", "--"} : std::vector<std::string>{"reset", "-q", "--"};
            args.insert(args.begin(), "--literal-pathspecs");  // names, not patterns (not for stash: its own clean-up needs them)
            args.insert(args.end(), t.paths.begin(), t.paths.end());
            const Result r = git(t.repo, args);
            if (!r.ok()) fail(r);
            again();
            break;
        }
        case K::StageAll:
        case K::UnstageAll: {
            const Result r = t.kind == K::StageAll ? git(t.repo, {"add", "-A"}) : git(t.repo, {"reset", "-q", "--", "."});
            if (!r.ok()) fail(r);
            again();
            break;
        }
        case K::Commit: {
            RunOptions o;
            o.input = t.text + "\n";
            o.timeout = 180s;  // the repository's own hooks run
            const Result r = git(t.repo, {"commit", "-q", "-F", "-"}, o);
            again();
            if (!r.ok()) fail(r);
            else if (!t.thenPush) say("COMMITTED");
            else if (!transfer(JobKind::Push, {t.repo}, false, "COMMITTED, ")) say("COMMITTED, NOT PUSHED", true);
            break;
        }
        case K::Stash: {
            RunOptions o;
            o.timeout = 120s;
            const Result r = git(t.repo, {"stash", "push", "-q", "--include-untracked", "-m", "From the MCDU"}, o);
            again();
            if (r.ok()) say("STASHED");
            else fail(r);
            break;
        }
        case K::Rerun: {
            const Result r = gh({"run", "rerun", std::to_string(t.id), "--failed", "-R", slug});
            if (!r.ok()) {
                say(r.exit == 127 ? "GH NOT INSTALLED" : reason(r.err), true);
                break;
            }
            {
                std::lock_guard<std::mutex> lock(m_);
                running_[t.repo].insert(t.id);
                watch_[t.repo] = Watch{Clock::now() + 5s, Clock::now() + 10min};
                if (Repo* to = find(t.repo))
                    for (Run& run : to->runs)
                        if (run.id == t.id) run.state = Run::State::Running, run.time = now();
            }
            cv_.notify_all();
            say("RERUN STARTED");
            break;
        }
        case K::Open:
            if (openUrl_) openUrl_(t.text);
            break;
        case K::GitHub:
            readCounts(t.repo);
            readRuns(t.repo);
            break;
    }
}

// ---------------------------------------------------------------- GitHub

void Service::readCounts(const std::string& path) {
    std::string slug;
    {
        std::lock_guard<std::mutex> lock(m_);
        const Repo* r = find(path);
        if (!r || r->slug.empty()) return;
        slug = r->slug;
    }
    const size_t slash = slug.find('/');
    const Result r = gh({"api", "graphql", "-f", "o=" + slug.substr(0, slash), "-f", "n=" + slug.substr(slash + 1), "-f",
                         "query=query($o:String!,$n:String!){repository(owner:$o,name:$n){pullRequests(states:OPEN){totalCount} issues(states:OPEN){totalCount}}}"});
    if (r.cancelled) return;
    const nlohmann::json j = nlohmann::json::parse(r.out, nullptr, false);
    {
        std::lock_guard<std::mutex> lock(m_);
        s_.githubError = r.ok() ? "" : r.exit == 127 ? "GH NOT INSTALLED" : r.timedOut ? "NO ANSWER" : reason(r.err);
        if (Repo* to = find(path)) {
            to->githubAt = now();
            if (r.ok() && j.is_object()) {
                try {
                    const nlohmann::json& repo = j.at("data").at("repository");
                    to->pullRequests = repo.at("pullRequests").at("totalCount").get<int>();
                    to->issues = repo.at("issues").at("totalCount").get<int>();
                } catch (const nlohmann::json::exception&) {}
            }
        }
    }
    changed();
}

void Service::readRuns(const std::string& path) {
    std::string slug;
    {
        std::lock_guard<std::mutex> lock(m_);
        const Repo* r = find(path);
        if (!r || r->slug.empty()) return;
        slug = r->slug;
    }
    const Result r = gh({"api", "repos/" + slug + "/actions/runs?per_page=20"});
    if (!r.ok()) return;  // readCounts says why
    const std::vector<Run> runs = parseRuns(r.out);
    bool alert = false;
    {
        std::lock_guard<std::mutex> lock(m_);
        Repo* to = find(path);
        if (!to) return;
        const auto known = newestRun_.find(path);
        std::set<int64_t>& running = running_[path];
        std::set<int64_t> still;
        int64_t newest = known == newestRun_.end() ? 0 : known->second;
        for (const Run& run : runs) {
            if (run.state == Run::State::Running) still.insert(run.id);
            // new since the last look, or seen running: those already failed at the first look are only listed
            const bool fresh = running.count(run.id) || (known != newestRun_.end() && run.id > known->second);
            if (fresh && run.state == Run::State::Failed && !alert) {
                alert = true;
                s_.alertRepo = path;
                s_.alertText = run.name;
                ++s_.alertId;
            }
            newest = std::max(newest, run.id);
        }
        newestRun_[path] = newest;
        running = still;
        to->runs = newestOfEach(runs);
        if (!still.empty()) {
            auto [w, added] = watch_.try_emplace(path, Watch{Clock::now() + 1min, Clock::now() + 3h});
            if (!added) w->second.until = std::max(w->second.until, Clock::now() + 2min);
        }
    }
    cv_.notify_all();
    changed();
    if (alert && onAlert_) onAlert_();
}

// ---------------------------------------------------------------- transfers

void Service::transfers() {
    std::unique_lock<std::mutex> lock(m_);
    while (!stop_) {
        const auto t = Clock::now();
        if (job_) {
            auto [job, before] = std::move(*job_);
            job_.reset();
            lock.unlock();
            runJob(std::move(job), before);
            lock.lock();
            continue;
        }
        std::erase_if(watch_, [&](const auto& w) { return t > w.second.until; });
        auto due = std::find_if(watch_.begin(), watch_.end(), [&](const auto& w) { return t >= w.second.next; });
        if (due != watch_.end()) {
            const std::string path = due->first;
            due->second.next = t + 1min;
            lock.unlock();
            readRuns(path);
            lock.lock();
            continue;
        }
        if (!auto_.empty()) {
            const std::string path = auto_.front();
            auto_.pop_front();
            lock.unlock();
            const bool on = autoFetch(path);
            lock.lock();
            if (!on) auto_.clear();
            continue;
        }
        const bool timer = settings_.fetchMinutes > 0;
        if (timer && t >= nextAuto_) {
            nextAuto_ = t + std::chrono::minutes(settings_.fetchMinutes);
            for (const Repo& r : s_.repos) auto_.push_back(r.path);
            if (!auto_.empty()) continue;
        }
        auto until = timer ? nextAuto_ : t + 24h;
        for (const auto& w : watch_) until = std::min(until, w.second.next);
        cv_.wait_until(lock, until);
    }
}

bool Service::autoFetch(const std::string& path) {
    readRepo(path, true);
    bool remote = false, github = false;
    {
        std::lock_guard<std::mutex> lock(m_);
        if (const Repo* r = find(path)) remote = r->hasRemote, github = !r->slug.empty();
    }
    if (!remote) return true;
    RunOptions o;
    o.timeout = 120s;
    o.cancel = [this] { return stop_ || transferring_; };  // the user's own transfer goes first
    const Result r = git(path, {"fetch", "-q"}, o, true);
    if (r.cancelled) {
        std::lock_guard<std::mutex> lock(m_);
        if (!stop_) auto_.push_back(path);
        return true;
    }
    if (!r.ok() && reason(r.err) == "NO NETWORK") return false;
    readRepo(path, false);
    if (github) {
        readCounts(path);
        readRuns(path);
    }
    return true;
}

void Service::publish(const Job& job) {
    {
        std::lock_guard<std::mutex> lock(m_);
        s_.job = std::make_shared<const Job>(job);
    }
    changed();
}

// One push, pull or fetch. What git reports goes into the job's steps; with one line per repository, into that line's percentage.
bool Service::runOne(Job& job, const std::string& path) {
    Job own = job;  // the steps of this repository
    if (job.all) own.steps = stepsOf(job.kind), own.at = 0;
    const size_t row = job.at;
    auto show = [&] {
        if (!job.all) {
            job.steps = own.steps, job.at = own.at, job.size = own.size, job.speed = own.speed, job.count = own.count;
        } else {
            int sum = 0;
            for (const Step& s : own.steps) sum += s.state == Step::State::Ok ? 100 : std::max(s.percent, 0);
            job.steps[row].state = Step::State::Running;
            job.steps[row].percent = std::min(99, sum / static_cast<int>(own.steps.size()));
        }
        publish(job);
    };
    startStep(own, 0);
    show();
    std::string branch;
    {
        std::lock_guard<std::mutex> lock(m_);
        if (const Repo* r = find(path)) branch = r->branch;
    }
    const std::string before = job.kind == JobKind::Pull ? git(path, {"rev-parse", "HEAD"}).out.substr(0, 40) : std::string();

    std::vector<std::string> args;
    switch (job.kind) {
        case JobKind::Push: args = {"-c", "push.default=upstream", "push", "--progress"}; break;
        case JobKind::Pull: args = {"-c", "pull.rebase=false", "pull", "--ff-only", "--progress"}; break;
        case JobKind::Fetch: args = {"fetch", "--progress"}; break;
    }
    RunOptions o;
    o.timeout = kTransferLimit;
    o.cancel = [this] { return stop_ || cancel_; };
    auto last = Clock::time_point{};
    size_t lastAt = 0;
    o.onErr = [&](const std::string& line) {
        if (!readProgress(line, own)) return;
        const auto t = Clock::now();
        if (own.at == lastAt && t - last < 150ms) return;
        last = t;
        lastAt = own.at;
        show();
    };
    const Result r = git(path, args, o);
    bool ok = r.ok();
    if (ok) {
        for (Step& s : own.steps) s.state = Step::State::Ok;
    } else {
        job.cancelled = r.cancelled;
        job.error = r.cancelled ? "CANCELLED" : r.timedOut ? "NO ANSWER" : r.exit == 127 ? "GIT NOT INSTALLED" : reason(r.err);
        own.steps[own.at].state = Step::State::Failed;
    }
    if (job.all) {
        job.steps[row].state = ok ? Step::State::Ok : Step::State::Failed;
    } else {
        job.steps = own.steps, job.at = own.at, job.size = own.size, job.speed = own.speed, job.count = own.count;
        if (ok && job.kind == JobKind::Pull && before.size() == 40) {
            job.files = parseNumstat(git(path, {"diff", "--numstat", "-z", before, "HEAD"}).out);
            job.commits = std::atoi(git(path, {"rev-list", "--count", before + "..HEAD"}).out.c_str());
        }
    }
    return ok;
}

void Service::runJob(Job job, const std::string& before) {
    int push = 0, failed = 0, fetched = 0;
    if (!job.all) {
        readRepo(job.repos[0], true);
        std::lock_guard<std::mutex> lock(m_);
        if (const Repo* r = find(job.repos[0])) push = r->toPush;
    }
    for (size_t i = 0; i < job.repos.size() && !job.cancelled && !stop_; ++i) {
        const std::string& path = job.repos[i];
        if (job.all) {
            job.at = i;
            readRepo(path, true);
            bool remote = false;
            {
                std::lock_guard<std::mutex> lock(m_);
                if (const Repo* r = find(path)) remote = r->hasRemote;
            }
            if (!remote) {
                job.steps[i].state = Step::State::Skipped;
                continue;
            }
        }
        if (runOne(job, path)) ++fetched;
        else ++failed;
        readRepo(path, false);
        if (job.all) publish(job);
    }
    job.done = true;
    job.ok = !failed && !job.cancelled;
    const std::string n = std::to_string(push);
    int pull = 0;
    bool github = false;
    {
        std::lock_guard<std::mutex> lock(m_);
        if (const Repo* r = find(job.repos[0])) pull = r->toPull, github = !r->slug.empty();
        nextDetail_ = {};
        if (job.ok && job.kind == JobKind::Push && github) watch_[job.repos[0]] = Watch{Clock::now() + 15s, Clock::now() + 10min};
    }
    if (job.cancelled) job.result = std::string(kindName(job.kind)) + " CANCELLED";
    else if (job.all) job.result = failed ? std::to_string(failed) + " FAILED" : "FETCHED " + std::to_string(fetched) + (fetched == 1 ? " REPO" : " REPOS");
    else if (!job.ok) job.result = std::string(kindName(job.kind)) + " FAILED";
    else if (job.kind == JobKind::Push) job.result = before + "PUSHED " + n;
    else if (job.kind == JobKind::Pull) job.result = job.commits ? "PULLED " + std::to_string(job.commits) : "UP TO DATE";
    else job.result = pull ? std::to_string(pull) + " TO PULL" : "UP TO DATE";
    transferring_ = false;
    publish(job);
    cv_.notify_all();
    say(job.result, !job.ok && !job.cancelled);
    if (job.kind == JobKind::Fetch && job.ok && !job.cancelled)
        for (const std::string& path : job.repos) {  // and what GitHub says of them
            if (stop_ || transferring_) break;
            readCounts(path);
            readRuns(path);
        }
}

}  // namespace gitp
