// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "desktop/ProgressTracker.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>

#include "mcdu/McduProtocol.hpp"
#include "util/Log.hpp"

namespace lr::desktop {

namespace {
constexpr size_t kMaxEntries = 32, kMaxApplications = 32, kNameLength = 23;  // the Airbus page: 24 columns, the first one empty
constexpr auto kKeepFinished = std::chrono::seconds(5);
constexpr auto kForgetSilent = std::chrono::seconds(90);  // a program that stopped reporting without saying so

std::string screenText(const std::string& raw) {
    std::string out;
    for (char32_t ch : mcdu::decodeUtf8(raw)) {
        if (out.size() >= kNameLength) break;
        // nothing to see: soft hyphen, combining accents, zero-width characters, text direction marks
        if (ch == 0xad || (ch >= 0x300 && ch <= 0x36f) || (ch >= 0x200b && ch <= 0x200f) || (ch >= 0x202a && ch <= 0x202e) || (ch >= 0x2060 && ch <= 0x2069) || ch == 0xfeff) continue;
        ch = mcdu::foldToAscii(ch);
        out.push_back(ch < 0x20 || ch >= 0x7f ? '?' : static_cast<char>(std::toupper(static_cast<int>(ch))));
    }
    return out;
}
}  // namespace

std::vector<std::string> jobPaths(const std::string& introspection) {
    constexpr size_t kMaxPaths = 256;
    const std::string start = "<node name=\"JobView_";
    std::vector<int> numbers;
    for (size_t at = introspection.find(start); at != std::string::npos && numbers.size() < kMaxPaths; at = introspection.find(start, at)) {
        at += start.size();
        int number = 0;
        const char* const begin = introspection.data() + at, *const end = introspection.data() + introspection.size();
        const auto [rest, error] = std::from_chars(begin, end, number);
        if (error == std::errc() && number >= 0 && rest != end && *rest == '"') numbers.push_back(number);
    }
    std::sort(numbers.begin(), numbers.end());
    std::vector<std::string> paths;
    for (const int n : numbers) paths.push_back("/org/kde/notificationmanager/jobs/JobView_" + std::to_string(n));
    return paths;
}

std::string applicationName(const std::string& raw) {
    std::string s = raw;
    if (const size_t slash = s.find_last_of('/'); slash != std::string::npos) s.erase(0, slash + 1);
    const std::string suffix = ".desktop";
    if (s.size() > suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0) s.resize(s.size() - suffix.size());
    if (const size_t dot = s.find_last_of('.'); dot != std::string::npos && dot + 1 < s.size()) s.erase(0, dot + 1);
    std::replace(s.begin(), s.end(), '-', ' ');
    std::replace(s.begin(), s.end(), '_', ' ');
    s = screenText(s);
    return s.empty() ? "TASK" : s;
}

ProgressTracker::Entry& ProgressTracker::update(const std::string& key, Source source, const std::string& sender, const std::string& application, const std::string& name, int percent, Clock::time_point now) {
    auto it = entries_.find(key);
    if (it == entries_.end()) {
        if (entries_.size() >= kMaxEntries) {
            auto oldest = std::min_element(entries_.begin(), entries_.end(), [](const auto& a, const auto& b) { return a.second.updated < b.second.updated; });
            entries_.erase(oldest);
        }
        it = entries_.emplace(key, Entry{}).first;
        it->second.order = nextOrder_++;
        it->second.source = source;
        it->second.sender = sender;
        it->second.application = application;
        static constexpr const char* kSources[] = {"job", "notification", "taskbar"};
        LOG_INFO("Progress: new task from %s: %s", kSources[static_cast<int>(source)], name.c_str());
    }
    Entry& e = it->second;
    if (!name.empty()) e.name = name;
    if (percent >= 0) e.percent = std::min(percent, 100);
    e.updated = now;
    e.lasting = source == Source::Job;
    if (e.percent >= 100 && !e.finished) {
        e.finished = true;
        e.finishedAt = now;
    } else if (e.percent < 100) {
        e.finished = false;
    }
    return e;
}

std::map<std::string, ProgressTracker::Entry>::iterator ProgressTracker::waitingJob(const std::string& sender) {
    auto found = entries_.end();
    for (auto it = entries_.begin(); it != entries_.end(); ++it)
        if (it->second.waiting && it->second.sender == sender && (found == entries_.end() || it->second.order < found->second.order)) found = it;
    return found;
}

void ProgressTracker::jobRequested(const std::string& sender, const std::string& application, const std::string& title, int percent, Clock::time_point now) {
    if (applications_.size() >= kMaxApplications && !applications_.count(sender)) applications_.clear();
    const std::string app = applicationName(application);
    applications_[sender] = app;
    const std::string name = screenText(title);
    update("job:" + sender + "#" + std::to_string(nextOrder_), Source::Job, sender, app, name.empty() ? app : name, percent, now).waiting = true;
}

void ProgressTracker::jobUpdate(const std::string& sender, const std::string& path, const std::string& title, int percent, Clock::time_point now) {
    const std::string key = "job:" + sender + path;
    const auto app = applications_.find(sender);
    const std::string application = app != applications_.end() ? app->second : "";
    std::string name = screenText(title);
    if (!entries_.count(key)) {
        auto it = std::find_if(entries_.begin(), entries_.end(), [&](const auto& entry) { return entry.second.found && entry.second.path == path; });
        if (it != entries_.end()) {  // now its program is known
            it->second.sender = sender;
            it->second.application = application;
            if (name.empty()) name = application;
        } else {
            it = waitingJob(sender);
        }
        if (it != entries_.end()) {
            auto node = entries_.extract(it);
            node.key() = key;
            node.mapped().waiting = node.mapped().found = false;
            entries_.insert(std::move(node));
        } else if (name.empty()) {
            name = application.empty() ? "TASK" : application;
        }
    }
    update(key, Source::Job, sender, application, name, percent, now).path = path;
}

void ProgressTracker::jobEnded(const std::string& sender, const std::string& path) {
    if (entries_.erase("job:" + sender + path)) return;
    if (std::erase_if(entries_, [&](const auto& entry) { return entry.second.found && entry.second.path == path; })) return;
    if (const auto it = waitingJob(sender); it != entries_.end()) entries_.erase(it);  // ended before its first update
}

void ProgressTracker::jobsListed(const std::vector<std::string>& paths, bool connected, Clock::time_point now) {
    const auto listed = [&](const std::string& path) { return std::find(paths.begin(), paths.end(), path) != paths.end(); };
    std::erase_if(entries_, [&](const auto& entry) {
        const Entry& e = entry.second;
        if (e.source != Source::Job || (!connected && !e.found)) return false;
        return e.waiting ? !e.lasting : !listed(e.path) && (e.found || !e.lasting);  // lasting: heard of since the connection
    });
    if (!connected) return;
    std::vector<std::string> unknown = paths;
    size_t waiting = 0;
    for (auto& [key, e] : entries_) {
        if (e.source != Source::Job) continue;
        if (e.waiting) {
            ++waiting;
        } else {
            if (listed(e.path) && !e.lasting) {
                e.lasting = true;
                e.updated = now;
            }
            std::erase(unknown, e.path);
        }
    }
    unknown.resize(unknown.size() - std::min(unknown.size(), waiting));  // the newest ones are those whose first update is still to come
    if (unknown.size() > kMaxEntries) unknown.erase(unknown.begin(), unknown.end() - static_cast<std::ptrdiff_t>(kMaxEntries));
    for (const std::string& path : unknown) {
        Entry& e = update("job:" + path, Source::Job, "", "", "TASK", -1, now);
        e.path = path;
        e.found = true;
    }
}

bool ProgressTracker::hasFoundJobs() const {
    return std::any_of(entries_.begin(), entries_.end(), [](const auto& entry) { return entry.second.found; });
}

void ProgressTracker::jobServerGone() {
    std::erase_if(entries_, [](const auto& entry) { return entry.second.source == Source::Job; });
}

void ProgressTracker::senderGone(const std::string& sender) {
    std::erase_if(entries_, [&](const auto& entry) { return entry.second.source == Source::Job && entry.second.sender == sender; });
    applications_.erase(sender);
}

void ProgressTracker::connectionLost() {
    for (auto& [key, e] : entries_) e.lasting = false;
}

void ProgressTracker::notification(const std::string& sender, const std::string& application, int percent, Clock::time_point now) {
    const std::string name = applicationName(application);
    update("note:" + sender + ":" + application, Source::Notification, sender, name, name, percent, now);
}

void ProgressTracker::launcher(const std::string& sender, const std::string& uri, double progress, bool visible, Clock::time_point now) {
    const std::string key = "app:" + uri;
    if (!visible) {
        entries_.erase(key);
        return;
    }
    const std::string name = applicationName(uri);
    update(key, Source::Launcher, sender, name, name, progress < 0 ? -1 : static_cast<int>(progress * 100.0 + 0.5), now);
}

void ProgressTracker::dismiss(const std::string& key) {
    if (const auto it = entries_.find(key); it != entries_.end()) it->second.hidden = true;
}

std::vector<ProgressTask> ProgressTracker::tasks(Clock::time_point now) {
    std::vector<std::pair<uint64_t, ProgressTask>> shown;
    const auto done = [now](const Entry& e) { return e.finished && now - e.finishedAt > kKeepFinished; };
    for (auto it = entries_.begin(); it != entries_.end();) {
        const Entry& e = it->second;
        if (!e.lasting && (done(e) || now - e.updated > kForgetSilent)) {  // a job at 100 % is kept, not shown: a late update must not list it again
            it = entries_.erase(it);
            continue;
        }
        ++it;
    }
    for (const auto& [key, e] : entries_) {
        // the same work reported a second way by the same program is not a second task
        const bool repeated = std::any_of(entries_.begin(), entries_.end(), [&e = e, &done](const auto& other) {
            const Entry& o = other.second;
            return !done(o) && o.source < e.source && ((!o.sender.empty() && o.sender == e.sender) || (!o.application.empty() && o.application == e.application));
        });
        // a job at 0 % has no progress to show yet
        const int percent = e.source == Source::Job && e.percent < 1 ? -1 : e.percent;
        if (!e.hidden && !repeated && !done(e)) shown.push_back({e.order, ProgressTask{key, e.name, percent}});
    }
    std::sort(shown.begin(), shown.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<ProgressTask> out;
    out.reserve(shown.size());
    for (auto& [order, task] : shown) out.push_back(std::move(task));
    return out;
}

}  // namespace lr::desktop
