// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "Parse.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <set>

#include <nlohmann/json.hpp>

namespace gitp {
namespace {

std::vector<std::string_view> split(std::string_view s, char by) {
    std::vector<std::string_view> out;
    while (!s.empty()) {
        const size_t at = s.find(by);
        out.push_back(s.substr(0, at));
        if (at == std::string_view::npos) break;
        s.remove_prefix(at + 1);
    }
    return out;
}

int number(std::string_view s) { return std::atoi(std::string(s).c_str()); }

// what follows the n-th space
std::string_view after(std::string_view s, int spaces) {
    while (spaces-- > 0) {
        const size_t at = s.find(' ');
        if (at == std::string_view::npos) return {};
        s.remove_prefix(at + 1);
    }
    return s;
}

bool has(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

int64_t parseTime(const std::string& iso) {  // 2027-01-02T12:13:14Z
    std::tm t{};
    return strptime(iso.c_str(), "%Y-%m-%dT%H:%M:%SZ", &t) ? static_cast<int64_t>(timegm(&t)) : 0;
}

std::string text(const nlohmann::json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

}  // namespace

void parseStatus(std::string_view out, Repo& r, std::vector<FileChange>* files) {
    r.branch.clear();
    r.upstream.clear();
    r.detached = false;
    r.toPush = r.toPull = r.changes = r.staged = r.conflicts = r.stashes = 0;
    const std::vector<std::string_view> items = split(out, '\0');
    for (size_t i = 0; i < items.size(); ++i) {
        const std::string_view e = items[i];
        if (e.size() < 3) continue;
        if (e[0] == '#') {
            if (e.starts_with("# branch.head ")) {
                r.branch = e.substr(14);
                r.detached = r.branch == "(detached)";
            } else if (e.starts_with("# branch.upstream ")) {
                r.upstream = e.substr(18);
            } else if (e.starts_with("# branch.ab ")) {
                r.toPush = std::abs(number(after(e, 2)));
                r.toPull = std::abs(number(after(e, 3)));
            } else if (e.starts_with("# stash ")) {
                r.stashes = number(e.substr(8));
            }
            continue;
        }
        FileChange f;
        switch (e[0]) {
            case '1':
            case '2':
                f.staged = e[2] != '.';
                f.unstaged = e[3] != '.';
                f.path = after(e, e[0] == '1' ? 8 : 9);
                if (e[0] == '2' && i + 1 < items.size()) f.from = items[++i];
                break;
            case 'u':
                f.conflict = f.unstaged = true;
                f.path = after(e, 10);
                break;
            case '?':
                f.isNew = f.unstaged = true;
                f.path = e.substr(2);
                break;
            default: continue;
        }
        ++r.changes;
        r.staged += f.staged;
        r.conflicts += f.conflict;
        if (files && files->size() < 2000) files->push_back(std::move(f));
    }
}

std::vector<FileChange> parseNumstat(std::string_view out) {
    std::vector<FileChange> v;
    const std::vector<std::string_view> items = split(out, '\0');
    for (size_t i = 0; i < items.size() && v.size() < 5000; ++i) {
        const std::vector<std::string_view> c = split(items[i], '\t');
        if (c.size() < 2) continue;
        FileChange f;
        if (c[0] != "-") f.added = number(c[0]), f.removed = number(c[1]);
        if (c.size() >= 3 && !c[2].empty()) {
            f.path = items[i].substr(c[0].size() + c[1].size() + 2);
        } else if (i + 2 < items.size()) {  // a rename: the two names follow
            f.from = items[i + 1];
            f.path = items[i + 2];
            i += 2;
        }
        v.push_back(std::move(f));
    }
    return v;
}

std::vector<Commit> parseLog(std::string_view out) {
    std::vector<Commit> v;
    for (std::string_view item : split(out, '\0')) {
        const size_t a = item.find('\x1f');
        const size_t b = a == std::string_view::npos ? a : item.find('\x1f', a + 1);
        if (b == std::string_view::npos) continue;
        v.push_back(Commit{std::string(item.substr(0, a)), std::string(item.substr(b + 1)), std::atoll(std::string(item.substr(a + 1, b - a - 1)).c_str())});
    }
    return v;
}

std::string githubSlug(const std::string& url) {
    const size_t at = url.find("github.com");
    if (at == std::string::npos || (at > 0 && url[at - 1] != '/' && url[at - 1] != '@' && url[at - 1] != '.')) return {};
    size_t i = at + 10;
    if (i < url.size() && url[i] == ':') {
        ++i;
        size_t j = i;
        while (j < url.size() && std::isdigit(static_cast<unsigned char>(url[j]))) ++j;
        if (j > i && j < url.size() && url[j] == '/') i = j;  // a port
    }
    while (i < url.size() && url[i] == '/') ++i;
    std::string s = url.substr(i);
    while (!s.empty() && s.back() == '/') s.pop_back();
    if (s.ends_with(".git")) s.resize(s.size() - 4);
    const size_t slash = s.find('/');
    if (slash == 0 || slash == std::string::npos || slash + 1 == s.size() || s.find('/', slash + 1) != std::string::npos) return {};
    for (char c : s)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '/' && c != '-' && c != '_' && c != '.') return {};
    return s;
}

std::vector<Run> parseRuns(const std::string& json) {
    std::vector<Run> v;
    const nlohmann::json j = nlohmann::json::parse(json, nullptr, false);
    if (!j.is_object() || !j.contains("workflow_runs") || !j["workflow_runs"].is_array()) return v;
    for (const nlohmann::json& e : j["workflow_runs"]) {
        if (!e.is_object() || !e.contains("id") || !e["id"].is_number_integer()) continue;
        Run r;
        r.id = e["id"].get<int64_t>();
        r.name = text(e, "name");
        r.url = text(e, "html_url");
        r.time = parseTime(text(e, "updated_at"));
        const std::string c = text(e, "conclusion");
        if (text(e, "status") != "completed") r.state = Run::State::Running;
        else if (c == "success" || c == "neutral" || c == "skipped") r.state = Run::State::Ok;
        else if (c == "cancelled" || c == "stale") r.state = Run::State::Cancelled;
        else r.state = Run::State::Failed;
        v.push_back(std::move(r));
    }
    return v;
}

std::vector<Run> newestOfEach(const std::vector<Run>& runs) {
    std::vector<Run> v;
    std::set<std::string> seen;
    for (const Run& r : runs)
        if (seen.insert(r.name).second) v.push_back(r);
    return v;
}

std::vector<Step> stepsOf(JobKind kind) {
    std::vector<Step> v;
    auto add = [&](std::initializer_list<const char*> names) {
        for (const char* n : names) v.push_back(Step{n, -1, Step::State::Waiting});
    };
    switch (kind) {
        case JobKind::Push: add({"CONNECT", "COUNT", "COMPRESS", "SEND", "REMOTE CHECK"}); break;
        case JobKind::Pull: add({"CONNECT", "COUNT", "RECEIVE", "RESOLVE", "UPDATE FILES"}); break;
        case JobKind::Fetch: add({"CONNECT", "COUNT", "RECEIVE", "RESOLVE"}); break;
    }
    return v;
}

void startStep(Job& job, size_t step) {
    for (size_t i = 0; i < job.steps.size() && i < step; ++i) job.steps[i].state = Step::State::Ok;
    if (step >= job.steps.size()) return;
    if (step != job.at) job.size.clear(), job.speed.clear(), job.count.clear();
    job.at = step;
    Step& s = job.steps[step];
    s.state = Step::State::Running;
    s.percent = std::max(s.percent, 0);
}

bool readProgress(const std::string& raw, Job& job) {
    std::string line = raw;
    const bool remote = line.starts_with("remote: ");
    if (remote) line = line.substr(8);
    const size_t colon = line.find(':');
    if (colon == std::string::npos) return false;
    const std::string what = line.substr(0, colon);
    const bool push = job.kind == JobKind::Push;
    int step = -1, from = 0, to = 100;
    if (what == "Enumerating objects") {
        startStep(job, 1);
        return true;
    }
    if (what == "Counting objects") step = 1, to = push ? 100 : 50;  // the other side also compresses before it sends
    else if (what == "Compressing objects") step = push ? 2 : 1, from = push ? 0 : 50;
    else if (what == "Writing objects" && push) step = 3;
    else if ((what == "Receiving objects" || what == "Unpacking objects") && !push) step = 2;
    else if (what == "Resolving deltas") step = push ? 4 : 3;
    else if (what == "Updating files" && job.kind == JobKind::Pull) step = 4;
    const size_t pct = line.find('%');
    if (step < 0 || pct == std::string::npos || static_cast<size_t>(step) < job.at) return false;
    startStep(job, static_cast<size_t>(step));
    Step& s = job.steps[static_cast<size_t>(step)];
    s.percent = std::clamp(from + number(std::string_view(line).substr(colon + 1)) * (to - from) / 100, 0, 100);
    const size_t open = line.find('(', pct), close = line.find(')', pct);
    if (open != std::string::npos && close != std::string::npos && close > open) job.count = line.substr(open + 1, close - open - 1);
    if (const size_t comma = line.find(", ", pct), bar = line.find(" | ", pct); comma != std::string::npos && bar != std::string::npos && bar > comma) {
        job.size = line.substr(comma + 2, bar - comma - 2);
        job.speed = line.substr(bar + 3, line.find(',', bar) - bar - 3);
    }
    return true;
}

std::string reason(const std::string& err) {
    static constexpr struct {
        const char *what, *says;
    } kReasons[] = {
        {"Could not resolve host", "NO NETWORK"},
        {"Temporary failure in name resolution", "NO NETWORK"},
        {"Network is unreachable", "NO NETWORK"},
        {"error connecting to", "NO NETWORK"},
        {"Connection timed out", "NO ANSWER"},
        {"Failed to connect", "NO ANSWER"},
        {"Connection refused", "NO ANSWER"},
        {"terminal prompts disabled", "LOGIN NEEDED"},
        {"could not read Username", "LOGIN NEEDED"},
        {"could not read Password", "LOGIN NEEDED"},
        {"Authentication failed", "LOGIN NEEDED"},
        {"Permission denied (publickey", "LOGIN NEEDED"},
        {"gh auth login", "LOGIN NEEDED"},
        {"Host key verification failed", "UNKNOWN SSH HOST"},
        {"Repository not found", "NOT FOUND ON REMOTE"},
        {"protected branch", "BRANCH IS PROTECTED"},
        {"pre-receive hook declined", "REFUSED BY THE REMOTE"},
        {"non-fast-forward", "PULL FIRST"},
        {"fetch first", "PULL FIRST"},
        {"[rejected]", "REFUSED BY THE REMOTE"},
        {"Not possible to fast-forward", "DIVERGED: USE A PC"},
        {"Need to specify how to reconcile", "DIVERGED: USE A PC"},
        {"would be overwritten", "LOCAL CHANGES IN WAY"},
        {"index.lock", "REPO IS LOCKED"},
        {"dubious ownership", "NOT YOUR FOLDER"},
        {"Please tell me who you are", "NO NAME SET IN GIT"},
        {"Author identity unknown", "NO NAME SET IN GIT"},
        {"nothing to commit", "NOTHING STAGED"},
        {"no changes added to commit", "NOTHING STAGED"},
        {"failed to sign", "SIGNING FAILED"},
        {"gpg failed", "SIGNING FAILED"},
    };
    for (const auto& r : kReasons)
        if (has(err, r.what)) return r.says;
    for (const char* mark : {"fatal: ", "error: "}) {
        const size_t at = err.find(mark);
        if (at == std::string::npos) continue;
        std::string s = err.substr(at + 7, err.find('\n', at) - at - 7);
        for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return s.substr(0, 24);
    }
    return "FAILED";
}

}  // namespace gitp
