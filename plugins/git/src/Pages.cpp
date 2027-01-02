// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "Pages.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>

namespace gitp {

using lr::mcdu::Color;
using lr::mcdu::Key;
using lr::mcdu::kCols;
using lr::mcdu::Screen;

namespace {

constexpr const char* kUp = "\xe2\x86\x91";    // ↑
constexpr const char* kDown = "\xe2\x86\x93";  // ↓
constexpr size_t kWidth = static_cast<size_t>(kCols);
constexpr size_t kScratchMax = 120;

std::string clip(const std::string& s, size_t n) { return s.size() <= n ? s : n == 0 ? "" : s.substr(0, n - 1) + "."; }
std::string caps(const std::string& s, size_t n) { return clip(mcduText(s), n); }

std::string fileName(const std::string& path) {
    std::string p = path;
    if (!p.empty() && p.back() == '/') p.pop_back();  // a new folder
    const size_t at = p.find_last_of('/');
    return path.substr(at == std::string::npos ? 0 : at + 1);
}

std::string folderName(const std::string& path) { return path.substr(0, path.size() - fileName(path).size()); }

std::string numbers(const FileChange& f) {
    if (f.added < 0) return f.isNew ? "NEW" : "BINARY";
    return "+" + std::to_string(f.added) + " -" + std::to_string(f.removed);
}

// a small label above each side of line n (1..6)
void label(Screen& s, int n, const std::string& l, const std::string& r, Color color = Color::White) {
    if (!l.empty()) s.put(2 * n - 1, 1, l, color, true);
    if (!r.empty()) s.putRight(2 * n - 1, r + " ", color, true);
}

std::vector<std::string> wrap(const std::string& text, size_t width, size_t maxLines) {
    std::vector<std::string> v;
    std::string line, word;
    auto flush = [&] {
        while (word.size() > width) {  // a word longer than the screen
            if (!line.empty()) v.push_back(line), line.clear();
            v.push_back(word.substr(0, width));
            word.erase(0, width);
        }
        if (word.empty()) return;
        if (!line.empty() && line.size() + 1 + word.size() > width) v.push_back(line), line.clear();
        line += (line.empty() ? "" : " ") + word;
        word.clear();
    };
    for (char c : text) {
        if (c == ' ') flush();
        else word += c;
    }
    flush();
    if (!line.empty()) v.push_back(line);
    if (v.size() > maxLines) {
        v.resize(maxLines);
        v.back() = clip(v.back() + "...", width);
    }
    return v;
}

const char* kindName(JobKind k) { return k == JobKind::Push ? "PUSH" : k == JobKind::Pull ? "PULL" : "FETCH"; }

std::string stepText(const Step& s) {
    switch (s.state) {
        case Step::State::Waiting: return "---";
        case Step::State::Running: return std::to_string(std::max(s.percent, 0)) + "%";
        case Step::State::Ok: return "OK";
        case Step::State::Failed: return "FAILED";
        case Step::State::Skipped: return "NO REMOTE";
    }
    return "";
}

Color stepColor(const Step& s) {
    switch (s.state) {
        case Step::State::Running: return Color::Cyan;
        case Step::State::Ok: return Color::Green;
        case Step::State::Failed: return Color::Red;
        default: return Color::White;
    }
}

}  // namespace

std::string mcduText(const std::string& utf8) {
    std::string out;
    for (char32_t c : lr::mcdu::decodeUtf8(utf8)) {
        c = lr::mcdu::foldToAscii(c);
        if (c >= U'a' && c <= U'z') c -= 32;
        out += c < 0x20 ? ' ' : c < 0x7f ? static_cast<char>(c) : '?';
    }
    return out;
}

std::string age(int64_t time, int64_t now) {
    if (time <= 0) return "";
    const int64_t s = std::max<int64_t>(now - time, 0), day = 86400;
    if (s < 60) return "NOW";
    if (s < 3600) return std::to_string(s / 60) + "M";
    if (s < 2 * day) return std::to_string(s / 3600) + "H";
    if (s < 14 * day) return std::to_string(s / day) + "D";
    if (s < 365 * day) return std::to_string(s / (7 * day)) + "W";
    return std::to_string(s / (365 * day)) + "Y";
}

// ---------------------------------------------------------------- state

const Repo* Pages::current() const {
    for (const Repo& r : snap_.repos)
        if (r.path == repo_) return &r;
    return nullptr;
}

const Detail* Pages::detail() const { return snap_.detail && snap_.detail->path == repo_ ? snap_.detail.get() : nullptr; }

// those with something to do first, then the newest commit first
std::vector<const Repo*> Pages::listed() const {
    std::vector<const Repo*> v;
    for (const Repo& r : snap_.repos)
        if (!pendingOnly_ || r.pending()) v.push_back(&r);
    std::stable_sort(v.begin(), v.end(), [](const Repo* a, const Repo* b) { return a->pending() != b->pending() ? a->pending() : a->last.time > b->last.time; });
    return v;
}

void Pages::go(Page p) {
    page_ = p;
    at_ = 0;
    tmpy_ = Tmpy::None;
    toast_.clear();
    if (p == Page::GitHub) {
        const Repo* r = current();
        if (r && !r->slug.empty() && std::time(nullptr) - r->githubAt > 30) askFor(Task::Kind::GitHub);
    }
}

void Pages::open(const std::string& repo, Page p) {
    if (repo != repo_) text_.clear();
    repo_ = repo;
    svc_.select(repo);
    go(p);
}

void Pages::step(int by) {
    const std::vector<const Repo*> v = listed();
    if (v.empty()) return;
    const int n = static_cast<int>(v.size());
    int i = by > 0 ? -1 : n;
    for (int k = 0; k < n; ++k)
        if (v[static_cast<size_t>(k)]->path == repo_) i = k;
    open(v[static_cast<size_t>((i + by + n) % n)]->path, Page::Repo);
}

void Pages::say(const std::string& text, bool bad) {
    toast_ = text;
    toastBad_ = bad;
    toastUntil_ = std::chrono::steady_clock::now() + std::chrono::seconds(bad ? 5 : 3);
}

void Pages::askFor(Task::Kind kind, const std::string& text, std::vector<std::string> paths) {
    Task t;
    t.kind = kind;
    t.repo = repo_;
    t.text = text;
    t.paths = std::move(paths);
    svc_.ask(std::move(t));
}

void Pages::transfer(JobKind kind, std::vector<std::string> repos, bool all) {
    if (repos.empty()) return;
    if (!svc_.transfer(kind, std::move(repos), all)) return say("TRANSFER RUNNING", true);
    go(Page::Transfer);
}

std::string Pages::message() const {
    std::string m = text_;
    if (sentence_)
        for (size_t i = 1; i < m.size(); ++i) m[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(m[i])));
    return m;
}

int Pages::pages(Screen& s, size_t items, size_t perPage) {
    pageCount_ = std::max(1, static_cast<int>((items + perPage - 1) / perPage));
    at_ = std::min(at_, pageCount_ - 1);
    if (pageCount_ > 1) s.putRight(0, std::to_string(at_ + 1) + "/" + std::to_string(pageCount_) + kUp + kDown, Color::White, true);
    return at_ * static_cast<int>(perPage);
}

void Pages::confirm(Screen& s, const std::string& action, Action run) {
    s.put(12, 0, "<CANCEL", Color::Amber);
    left(6) = [this] { tmpy_ = Tmpy::None; };
    s.putRight(12, action + "*", Color::Amber);
    right(6) = std::move(run);
}

// ---------------------------------------------------------------- the MCDU

void Pages::render(Screen& s) {
    snap_ = svc_.snapshot();
    if (snap_.alertId != alertSeen_) {
        alertSeen_ = snap_.alertId;
        open(snap_.alertRepo, Page::GitHub);
        messageSeen_ = snap_.messageId;
        say(clip(mcduText(snap_.alertText), 17) + " FAILED", true);
    }
    if (followPush_ && snap_.job != jobBefore_) {  // COMMIT with THEN PUSH: the push has begun, or is over already
        followPush_ = false;
        committing_.clear();
        if (page_ == Page::Repo) go(Page::Transfer);
    }
    if (snap_.messageId != messageSeen_) {
        messageSeen_ = snap_.messageId;
        if (!committing_.empty() && snap_.messageBad) {
            if (text_.empty()) text_ = committing_;
            followPush_ = false;
            if (page_ == Page::Repo) go(Page::Commit);
        }
        committing_.clear();
        say(snap_.message, snap_.messageBad);
    }
    if (!toast_.empty() && std::chrono::steady_clock::now() > toastUntil_) toast_.clear();
    build(s);
}

void Pages::build(Screen& s) {
    s.clear();
    for (Action& k : keys_) k = nullptr;
    pageCount_ = 1;
    const Repo* r = current();
    if (page_ == Page::Transfer) {
        drawTransfer(s);
    } else if (page_ == Page::Repos) {
        drawRepos(s);
    } else if (!r) {  // none picked yet, or it is gone
        s.putCentered(0, "GIT");
        s.putCentered(6, "NO REPO SELECTED");
        s.put(12, 0, "<RETURN");
        left(6) = [this] { go(Page::Repos); };
    } else {
        switch (page_) {
            case Page::Repo: tmpy_ == Tmpy::None ? drawRepo(s, *r) : drawTmpy(s, *r); break;
            case Page::Changes: drawChanges(s, *r); break;
            case Page::Commit: drawCommit(s, *r); break;
            case Page::Log: drawLog(s, *r); break;
            case Page::Detail: drawDetail(s, *r); break;
            case Page::GitHub: drawGitHub(s, *r); break;
            default: break;
        }
    }
    if (!toast_.empty()) s.put(13, 0, clip(toast_, kWidth), toastBad_ ? Color::Amber : Color::White);
    else if (clr_) s.put(13, 0, "CLR");
    else s.put(13, 0, scratch_.size() > kWidth ? scratch_.substr(scratch_.size() - kWidth) : scratch_);
}

void Pages::type(char c) {
    clr_ = false;
    if (c == '-' && !scratch_.empty() && (scratch_.back() == '-' || scratch_.back() == '+')) {  // the +/- key again: the other sign
        scratch_.back() = scratch_.back() == '-' ? '+' : '-';
        return;
    }
    if (scratch_.size() < kScratchMax) scratch_ += c;
}

void Pages::onKey(Key key) {
    if (key >= Key::L1 && key <= Key::R6) {
        if (const Action act = keys_[static_cast<size_t>(key)]) {  // what the key did on the screen as drawn
            for (Action& k : keys_) k = nullptr;                   // and nothing more until it is drawn again
            toast_.clear();
            act();
        }
        return;
    }
    if (key == Key::Clr) {
        if (!toast_.empty()) toast_.clear();
        else if (clr_) clr_ = false;
        else if (!scratch_.empty()) scratch_.pop_back();
        else clr_ = true;
        return;
    }
    switch (key) {
        case Key::Data: return go(Page::Repos);
        case Key::Perf: return go(Page::Repo);
        case Key::Init: return go(Page::Changes);
        case Key::Sec: return go(Page::Commit);
        case Key::Fpln: return go(Page::Log);
        case Key::Atc: return go(Page::GitHub);
        case Key::Prog: return go(Page::Transfer);
        case Key::UpArrow: at_ = (at_ + pageCount_ - 1) % pageCount_; return;
        case Key::DownArrow: at_ = (at_ + 1) % pageCount_; return;
        case Key::LeftArrow:
        case Key::RightArrow:
            if (page_ == Page::Repo && tmpy_ == Tmpy::None) step(key == Key::LeftArrow ? -1 : 1);
            return;
        default: break;
    }
    toast_.clear();
    if (key >= Key::A && key <= Key::Z) type(static_cast<char>('A' + (static_cast<int>(key) - static_cast<int>(Key::A))));
    else if (key >= Key::D1 && key <= Key::D9) type(static_cast<char>('1' + (static_cast<int>(key) - static_cast<int>(Key::D1))));
    else if (key == Key::D0) type('0');
    else if (key == Key::Dot) type('.');
    else if (key == Key::Slash) type('/');
    else if (key == Key::Space) type(' ');
    else if (key == Key::PlusMinus) type('-');
    else if (key == Key::Ovfy) type(':');  // the unit has no colon, and commit titles want one
}

// ---------------------------------------------------------------- pages

void Pages::drawRepos(Screen& s) {
    s.putCentered(0, "GIT");
    const std::vector<const Repo*> v = listed();
    const int first = pages(s, v.size(), 5);
    const int64_t now = std::time(nullptr);
    const Job* job = svc_.transferring() ? snap_.job.get() : nullptr;
    for (int i = 0; i < 5 && first + i < static_cast<int>(v.size()); ++i) {
        const Repo& r = *v[static_cast<size_t>(first + i)];
        label(s, i + 1, caps(r.branch, 16), age(r.last.time, now));
        std::string state;
        Color color = Color::Green;
        int inJob = -1;
        if (job)
            for (size_t k = 0; k < job->repos.size(); ++k)
                if (job->repos[k] == r.path) inJob = static_cast<int>(job->all ? k : job->at);
        if (inJob >= 0 && static_cast<size_t>(inJob) < job->steps.size()) {
            const Step& st = job->steps[static_cast<size_t>(inJob)];
            state = stepText(st);
            color = stepColor(st);
        } else if (!r.read) {
            state = "---", color = Color::White;
        } else if (!r.error.empty()) {
            state = "ERROR", color = Color::Red;
        } else if (r.runFailed()) {
            state = "FAILED", color = Color::Red;
        } else if (r.pending()) {
            if (r.toPush) state += kUp + std::to_string(r.toPush);
            if (r.toPull) state += (state.empty() ? "" : " ") + std::string(kDown) + std::to_string(r.toPull);
            if (r.changes) state += (state.empty() ? "" : " ") + std::to_string(r.changes) + "CHG";
            color = Color::Amber;
        } else {
            state = "CLEAN";
        }
        const size_t width = lr::mcdu::utf8Length(state);
        s.put(2 + 2 * i, 0, "<" + caps(r.name, width + 2 < kWidth ? kWidth - 2 - width : 1));
        s.putRight(2 + 2 * i, state, color);
        left(i + 1) = [this, path = r.path] { open(path, Page::Repo); };
    }
    if (v.empty()) {
        if (!snap_.scanned) s.putCentered(6, "SEARCHING");
        else if (snap_.repos.empty()) s.putCentered(6, "NO REPO", Color::Amber), s.putCentered(7, "SETTINGS: ADD A FOLDER", Color::White, true);
        else s.putCentered(6, "NOTHING PENDING", Color::Green);
    }
    s.put(11, 1, "SHOW", Color::White, true);
    s.put(12, 0, pendingOnly_ ? "<PENDING" : "<ALL", Color::Cyan);
    left(6) = [this] { pendingOnly_ = !pendingOnly_, at_ = 0; };
    if (!snap_.repos.empty()) {
        s.putRight(12, "FETCH ALL*", Color::Cyan);
        right(6) = [this] {
            std::vector<std::string> paths;
            for (const Repo& r : snap_.repos) paths.push_back(r.path);
            transfer(JobKind::Fetch, std::move(paths), true);
        };
    }
}

void Pages::drawRepo(Screen& s, const Repo& r) {
    const std::string name = caps(r.name, 21);
    s.put(0, std::min(static_cast<int>(21 - name.size()), static_cast<int>(kWidth - name.size()) / 2), name);
    s.putRight(0, "\xe2\x86\x90\xe2\x86\x92", Color::White, true);
    if (!r.error.empty()) {
        s.putCentered(6, r.error, Color::Red);
        s.put(12, 0, "<RETURN");
        left(6) = [this] { go(Page::Repos); };
        return;
    }
    label(s, 1, "BRANCH", "CHANGES");
    s.put(2, 0, r.detached ? "NO BRANCH" : caps(r.branch, 14), r.detached ? Color::Amber : Color::Green);
    if (r.changes) {
        s.putRight(2, std::to_string(r.changes) + (r.changes == 1 ? " FILE>" : " FILES>"), r.conflicts ? Color::Red : Color::Amber);
        right(1) = [this] { go(Page::Changes); };
    } else {
        s.putRight(2, r.read ? "NONE" : "---", r.read ? Color::Green : Color::White);
    }
    label(s, 2, "TO PUSH", "TO PULL");
    if (r.upstream.empty()) {
        s.put(4, 0, "---");
        s.putRight(4, r.hasRemote ? "NOT TRACKED" : "NO REMOTE");
    } else {
        s.put(4, 0, r.toPush ? kUp + std::to_string(r.toPush) : "0", r.toPush ? Color::Amber : Color::Green);
        s.putRight(4, r.toPull ? kDown + std::to_string(r.toPull) : "0", r.toPull ? Color::Amber : Color::Green);
    }
    label(s, 3, "LAST COMMIT", age(r.last.time, std::time(nullptr)));
    if (!r.last.hash.empty()) {
        s.put(6, 0, "<" + caps(r.last.subject, 23));
        left(3) = [this] { go(Page::Log); };
    } else {
        s.put(6, 0, "NONE");
    }
    label(s, 4, r.stashes ? std::to_string(r.stashes) + " STASHED" : "", r.slug.empty() ? "" : "GITHUB");
    s.put(8, 0, "<STASH", Color::Cyan);
    left(4) = [this, n = r.changes] { n ? void(tmpy_ = Tmpy::Stash) : say("NO CHANGES"); };
    if (!r.slug.empty()) {
        s.putRight(8, r.pullRequests < 0 ? "OPEN>" : "PR " + std::to_string(r.pullRequests) + " ISSUES " + std::to_string(r.issues) + ">", r.runFailed() ? Color::Red : Color::White);
        right(4) = [this] { go(Page::GitHub); };
    }
    if (r.hasRemote) {
        s.put(10, 0, "<FETCH", Color::Cyan);
        left(5) = [this] { transfer(JobKind::Fetch, {repo_}); };
    }
    if (r.toPull) {
        s.putRight(10, "PULL>", Color::Cyan);
        right(5) = [this, both = r.toPush > 0] { both ? say("DIVERGED: USE A PC", true) : void(tmpy_ = Tmpy::Pull); };
    } else if (r.toPush) {
        s.putRight(10, "PUSH>", Color::Cyan);
        right(5) = [this] { tmpy_ = Tmpy::Push; };
    }
    s.put(12, 0, "<RETURN");
    left(6) = [this] { go(Page::Repos); };
}

// The repository as it would be: what changes is yellow
void Pages::drawTmpy(Screen& s, const Repo& r) {
    const bool push = tmpy_ == Tmpy::Push, pull = tmpy_ == Tmpy::Pull, stash = tmpy_ == Tmpy::Stash;
    if ((push && (!r.toPush || r.toPull)) || (pull && (!r.toPull || r.toPush)) || (stash && !r.changes)) {  // no longer so
        tmpy_ = Tmpy::None;
        return drawRepo(s, r);
    }
    auto color = [](bool changes) { return changes ? Color::Yellow : Color::Green; };
    s.put(0, 0, caps(r.name, 18));
    s.putRight(0, "TMPY", Color::Yellow, true);
    label(s, 1, "BRANCH", "CHANGES");
    s.put(2, 0, caps(r.branch, 14), Color::Green);
    s.putRight(2, stash || !r.changes ? "NONE" : std::to_string(r.changes) + (r.changes == 1 ? " FILE" : " FILES"), color(stash));
    label(s, 2, "TO PUSH", "TO PULL");
    s.put(4, 0, push || !r.toPush ? "0" : kUp + std::to_string(r.toPush), color(push));
    s.putRight(4, pull || !r.toPull ? "0" : kDown + std::to_string(r.toPull), color(pull));

    std::vector<std::string> lines;
    const Detail* d = detail();
    size_t total = 0;
    if (push) {
        total = static_cast<size_t>(r.toPush);
        for (size_t i = 0; d && i < d->log.size() && i < total; ++i) lines.push_back(d->log[i].subject);
    } else if (pull) {
        total = static_cast<size_t>(r.toPull);
        if (d) lines = d->incoming;
    } else {
        total = static_cast<size_t>(r.changes);
        for (size_t i = 0; d && i < d->files.size(); ++i) lines.push_back(fileName(d->files[i].path));
    }
    s.put(5, 1, push ? "COMMITS TO PUSH" : pull ? "COMMITS TO PULL" : "FILES TO STASH", Color::White, true);
    const size_t room = total > 6 ? 5 : 6;
    for (size_t i = 0; i < lines.size() && i < room; ++i) s.put(6 + static_cast<int>(i), 0, caps(lines[i], kWidth), Color::Yellow, true);
    if (total > 6) s.put(11, 0, "+" + std::to_string(total - 5) + " MORE", Color::Yellow, true);

    if (push) confirm(s, "PUSH", [this] { transfer(JobKind::Push, {repo_}); });
    else if (pull) confirm(s, "PULL", [this] { transfer(JobKind::Pull, {repo_}); });
    else confirm(s, "STASH", [this] { tmpy_ = Tmpy::None, askFor(Task::Kind::Stash); });
}

void Pages::drawChanges(Screen& s, const Repo& r) {
    s.putCentered(0, "CHANGES");
    const Detail* d = detail();
    const size_t n = d ? d->files.size() : 0;
    const int first = pages(s, n, 4);
    for (int i = 0; i < 4 && first + i < static_cast<int>(n); ++i) {
        const FileChange& f = d->files[static_cast<size_t>(first + i)];
        const std::string folder = folderName(f.path), num = numbers(f);
        label(s, i + 1, caps(folder.empty() ? "./" : folder, 21 - num.size()), num);
        const char* state = f.conflict ? "CONFLICT" : f.staged && f.unstaged ? "PARTLY" : f.staged ? "STAGED" : "";
        s.put(2 + 2 * i, 0, "<" + caps(fileName(f.path), kWidth - 2 - std::string(state).size()), f.conflict ? Color::Red : f.staged ? Color::Green : Color::White);
        s.putRight(2 + 2 * i, state, f.conflict ? Color::Red : f.unstaged ? Color::Amber : Color::Green, true);
        std::vector<std::string> paths{f.path};
        if (!f.from.empty()) paths.push_back(f.from);
        const bool off = f.staged && !f.unstaged;
        if (!off) paths.resize(1);
        left(i + 1) = [this, off, paths] { askFor(off ? Task::Kind::Unstage : Task::Kind::Stage, {}, paths); };
    }
    if (!d) s.putCentered(6, "READING");
    else if (!n) s.putCentered(6, "NO CHANGES", Color::Green);
    if (n) {
        const bool all = std::all_of(d->files.begin(), d->files.end(), [](const FileChange& f) { return f.staged && !f.unstaged; });
        s.put(10, 0, all ? "<UNSTAGE ALL" : "<STAGE ALL", Color::Cyan);
        left(5) = [this, all] { askFor(all ? Task::Kind::UnstageAll : Task::Kind::StageAll); };
        label(s, 6, "", std::to_string(r.staged) + "/" + std::to_string(r.changes) + " STAGED");
        s.putRight(12, "COMMIT>");
        right(6) = [this] { go(Page::Commit); };
    }
    s.put(12, 0, "<RETURN");
    left(6) = [this] { go(Page::Repo); };
}

void Pages::drawCommit(Screen& s, const Repo& r) {
    s.putCentered(0, "COMMIT");
    s.putRight(0, std::to_string(r.staged) + (r.staged == 1 ? " FILE" : " FILES"), r.staged ? Color::Green : Color::Amber, true);
    s.put(1, 1, "MESSAGE", Color::White, true);
    if (text_.empty()) {
        std::string boxes;
        for (int i = 0; i < 20; ++i) boxes += "\xe2\x98\x90";  // ☐
        s.put(2, 0, boxes, Color::Amber);
    } else {
        const std::vector<std::string> v = wrap(text_, kWidth, 3);
        for (size_t i = 0; i < v.size(); ++i) s.put(2 + static_cast<int>(i), 0, v[i], Color::Cyan);
        s.put(7, 1, "IN GIT", Color::White, true);
        const std::vector<std::string> g = wrap(message(), kWidth, 4);
        for (size_t i = 0; i < g.size(); ++i) s.put(8 + static_cast<int>(i), 0, g[i], Color::Green, true);
    }
    left(1) = [this] {
        if (clr_) text_.clear(), clr_ = false;
        else if (!scratch_.empty()) text_ = std::move(scratch_), scratch_.clear();
        else if (!text_.empty()) scratch_ = text_;  // back down, to correct it
        else say("TYPE THE MESSAGE FIRST");
        while (!text_.empty() && text_.back() == ' ') text_.pop_back();
        while (!text_.empty() && text_.front() == ' ') text_.erase(0, 1);
    };
    label(s, 3, "LETTERS", "THEN PUSH");
    s.put(6, 0, sentence_ ? "<SENTENCE" : "<CAPITALS", Color::Cyan);
    left(3) = [this] { sentence_ = !sentence_; };
    s.putRight(6, thenPush_ ? "YES>" : "NO>", Color::Cyan);
    right(3) = [this] { thenPush_ = !thenPush_; };
    s.put(12, 0, "<RETURN");
    left(6) = [this] { go(Page::Changes); };
    s.putRight(12, "COMMIT*", Color::Amber);
    right(6) = [this, staged = r.staged, pull = r.toPull, tracked = !r.upstream.empty()] {
        if (!staged) return say("NOTHING STAGED", true);
        if (text_.empty()) return say("NO MESSAGE", true);
        if (thenPush_ && !tracked) return say("NOTHING TO PUSH TO", true);
        if (thenPush_ && pull) return say("PULL FIRST", true);
        if (thenPush_ && svc_.transferring()) return say("TRANSFER RUNNING", true);
        Task t;
        t.kind = Task::Kind::Commit;
        t.repo = repo_;
        t.text = message();
        t.thenPush = thenPush_;
        svc_.ask(std::move(t));
        committing_ = text_;
        text_.clear();
        followPush_ = thenPush_;
        jobBefore_ = snap_.job;
        go(Page::Repo);
    };
}

void Pages::drawLog(Screen& s, const Repo& r) {
    s.putCentered(0, "LOG");
    const Detail* d = detail();
    const size_t n = d ? d->log.size() : 0;
    const int first = pages(s, n, 5);
    const int64_t now = std::time(nullptr);
    for (int i = 0; i < 5 && first + i < static_cast<int>(n); ++i) {
        const gitp::Commit& c = d->log[static_cast<size_t>(first + i)];
        const bool local = first + i < r.toPush;
        label(s, i + 1, "", age(c.time, now));
        s.put(1 + 2 * i, 1, caps(c.hash, 12) + (local ? std::string(" ") + kUp : ""), local ? Color::Amber : Color::White, true);
        s.put(2 + 2 * i, 0, "<" + caps(c.subject, 23));
        left(i + 1) = [this, c, local] {
            commit_ = c;
            commitPushed_ = !local;
            askFor(Task::Kind::CommitInfo, c.hash);
            const int at = at_;
            go(Page::Detail);
            logAt_ = at;
        };
    }
    if (!d) s.putCentered(6, "READING");
    else if (!n) s.putCentered(6, "NO COMMITS");
    s.put(12, 0, "<RETURN");
    left(6) = [this] { go(Page::Repo); };
}

void Pages::drawDetail(Screen& s, const Repo& r) {
    s.putCentered(0, caps(commit_.hash, 12));
    s.putRight(0, age(commit_.time, std::time(nullptr)), Color::White, true);
    const std::vector<std::string> v = wrap(mcduText(commit_.subject), kWidth, 5);
    for (size_t i = 0; i < v.size(); ++i) s.put(2 + static_cast<int>(i), 0, v[i], Color::Green);
    label(s, 4, "FILES", "LINES");
    if (snap_.commit.hash == commit_.hash) {
        s.put(8, 0, std::to_string(snap_.commit.files), Color::Green);
        s.putRight(8, "+" + std::to_string(snap_.commit.added) + " -" + std::to_string(snap_.commit.removed), Color::Green);
    }
    s.put(12, 0, "<RETURN");
    left(6) = [this] {
        const int at = logAt_;
        go(Page::Log);
        at_ = at;
    };
    if (commitPushed_ && !r.slug.empty() && !r.upstream.empty()) {
        s.putRight(12, "BROWSER>");
        right(6) = [this, url = "https://github.com/" + r.slug + "/commit/" + commit_.hash] { askFor(Task::Kind::Open, url), say("OPENED ON THE PC"); };
    }
}

void Pages::drawGitHub(Screen& s, const Repo& r) {
    s.putCentered(0, "GITHUB");
    s.put(12, 0, "<RETURN");
    left(6) = [this] { go(Page::Repo); };
    if (r.slug.empty()) return s.putCentered(6, "NOT ON GITHUB");
    if (r.pullRequests < 0 && !snap_.githubError.empty()) return s.putCentered(6, snap_.githubError, Color::Amber);
    auto browser = [this](const std::string& url) { return [this, url] { askFor(Task::Kind::Open, url), say("OPENED ON THE PC"); }; };
    const std::string web = "https://github.com/" + r.slug;
    auto count = [](int n) { return n < 0 ? std::string("--") : std::to_string(n); };
    label(s, 1, "PULL REQUESTS", "ISSUES");
    s.put(2, 0, "<" + count(r.pullRequests), r.pullRequests > 0 ? Color::Amber : Color::Green);
    s.putRight(2, count(r.issues) + ">", r.issues > 0 ? Color::Amber : Color::Green);
    left(1) = browser(web + "/pulls");
    right(1) = browser(web + "/issues");
    s.put(3, 1, "ACTIONS", Color::White, true);
    if (r.runs.empty()) s.put(4, 0, r.githubAt ? "NO RUNS" : "READING");
    std::vector<Run> runs = r.runs;  // a failed one is never out of sight
    std::stable_sort(runs.begin(), runs.end(), [](const Run& a, const Run& b) { return (a.state == Run::State::Failed) > (b.state == Run::State::Failed); });
    const int64_t now = std::time(nullptr);
    const Run* failed = nullptr;
    for (size_t i = 0; i < runs.size() && i < 3; ++i) {
        const Run& run = runs[i];
        const int row = 4 + 2 * static_cast<int>(i);
        const bool again = tmpy_ == Tmpy::Rerun && run.id == rerun_;
        if (run.state == Run::State::Failed && !failed) failed = &run;
        s.put(row, 0, "<" + caps(run.name, 10));
        s.put(row, 12, age(run.time, now), Color::White, true);
        switch (run.state) {
            case Run::State::Running: s.putRight(row, "RUNNING", Color::Cyan); break;
            case Run::State::Ok: s.putRight(row, "OK", Color::Green); break;
            case Run::State::Cancelled: s.putRight(row, "STOPPED"); break;
            case Run::State::Failed: s.putRight(row, again ? "RESTART" : "FAILED", again ? Color::Yellow : Color::Red); break;
        }
        if (run.url.starts_with("https://")) left(static_cast<int>(i) + 2) = browser(run.url);
    }
    if (tmpy_ == Tmpy::Rerun) {
        if (!failed || failed->id != rerun_) {
            tmpy_ = Tmpy::None;
        } else {
            for (Action& k : keys_) k = nullptr;
            s.putRight(0, "TMPY", Color::Yellow, true);
            return confirm(s, "RERUN", [this] {
                Task t;
                t.kind = Task::Kind::Rerun;
                t.repo = repo_;
                t.id = rerun_;
                svc_.ask(std::move(t));
                tmpy_ = Tmpy::None;
            });
        }
    }
    if (failed) {
        s.putRight(10, "RERUN>", Color::Cyan);
        right(5) = [this, id = failed->id] { rerun_ = id, tmpy_ = Tmpy::Rerun; };
    }
}

// Like the SELF TEST of an ECAM: a line per step git reports, or per repository
void Pages::drawTransfer(Screen& s) {
    const Job* j = snap_.job.get();
    if (!j) {
        s.putCentered(0, "PROGRESS");
        s.putCentered(6, "NO TRANSFER");
        s.put(12, 0, "<RETURN");
        left(6) = [this] { go(Page::Repos); };
        return;
    }
    s.putCentered(0, j->all ? "FETCH ALL" : kindName(j->kind));
    const int per = j->all ? 9 : 5, first = pages(s, j->steps.size(), static_cast<size_t>(per));
    if (j->all) {
        const auto over = std::count_if(j->steps.begin(), j->steps.end(), [](const Step& t) { return t.state != Step::State::Waiting && t.state != Step::State::Running; });
        s.put(1, 1, std::to_string(over) + "/" + std::to_string(j->steps.size()) + " REPOS", Color::White, true);
    } else {
        const std::string& p = j->repos[0];
        s.put(1, 1, caps(p.substr(p.find_last_of('/') + 1), 22), Color::White, true);
    }
    for (int i = 0; i < per && first + i < static_cast<int>(j->steps.size()); ++i) {
        const Step& t = j->steps[static_cast<size_t>(first + i)];
        const std::string state = stepText(t), name = caps(t.name, kWidth - 2 - state.size());
        s.put(2 + i, 0, name);
        s.put(2 + i, static_cast<int>(name.size()), std::string(kWidth - name.size() - state.size(), '.'), Color::White, true);
        s.putRight(2 + i, state, stepColor(t));
    }
    if (!j->all && !j->done) {
        const Step& t = j->steps[j->at];
        const int filled = std::clamp(static_cast<int>(std::lround(std::max(t.percent, 0) * kCols / 100.0)), 0, kCols);
        s.put(8, 0, std::string(static_cast<size_t>(filled), '|') + std::string(static_cast<size_t>(kCols - filled), '.'), Color::Cyan);
        s.put(9, 0, mcduText(j->size), Color::Green, true);
        s.putRight(9, mcduText(j->speed), Color::Green, true);
        if (!j->count.empty()) s.put(10, 0, j->count, Color::Green, true);
    } else if (!j->all && !j->ok) {
        s.put(8, 0, clip(mcduText(j->error), kWidth), Color::Amber);
    } else if (!j->all && !j->files.empty()) {
        s.put(7, 1, j->files.size() == 1 ? "FILE UPDATED" : std::to_string(j->files.size()) + " FILES UPDATED", Color::White, true);
        const size_t room = j->files.size() > 4 ? 3 : 4;
        for (size_t i = 0; i < j->files.size() && i < room; ++i) {
            const std::string num = numbers(j->files[i]);
            s.put(8 + static_cast<int>(i), 0, caps(fileName(j->files[i].path), kWidth - 1 - num.size()), Color::Green, true);
            s.putRight(8 + static_cast<int>(i), num, Color::Green, true);
        }
        if (j->files.size() > 4) s.put(11, 0, "+" + std::to_string(j->files.size() - 3) + " MORE", Color::Green, true);
    }
    if (!j->done) {
        s.put(12, 0, "<CANCEL", Color::Amber);
        left(6) = [this] { svc_.cancel(); };
        return;
    }
    s.put(12, 0, "<RETURN");
    if (j->all) left(6) = [this] { go(Page::Repos); };
    else left(6) = [this, repo = j->repos[0]] { open(repo, Page::Repo); };
    if (!j->ok) {
        std::vector<std::string> again;
        for (size_t i = 0; i < j->repos.size(); ++i)
            if (!j->all || (i < j->steps.size() && j->steps[i].state != Step::State::Ok && j->steps[i].state != Step::State::Skipped)) again.push_back(j->repos[i]);
        s.putRight(12, "RETRY*", Color::Amber);
        right(6) = [this, kind = j->kind, all = j->all, again] { transfer(kind, again, all); };
    }
}

}  // namespace gitp
