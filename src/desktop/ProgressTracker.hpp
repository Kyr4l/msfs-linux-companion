// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The tasks with a progress bar that programs report to the desktop. Plain bookkeeping; ProgressWatcher feeds it. Names and percentages only: the text of a notification never gets here.
#include <chrono>
#include <map>
#include <string>
#include <vector>

namespace lr::desktop {

struct ProgressTask {
    std::string key, name;
    int percent = 0;  // -1: running, no percentage yet
};

class ProgressTracker {
public:
    using Clock = std::chrono::steady_clock;

    // A KDE job starts: listed at once, as Plasma does. Its path is only in the answer, so its first update takes this entry over.
    void jobRequested(const std::string& sender, const std::string& application, const std::string& title, int percent, Clock::time_point now);
    void jobUpdate(const std::string& sender, const std::string& path, const std::string& title, int percent, Clock::time_point now);  // percent < 0: not in this update
    void jobEnded(const std::string& sender, const std::string& path);
    void notification(const std::string& sender, const std::string& application, int percent, Clock::time_point now);
    void launcher(const std::string& sender, const std::string& applicationUri, double progress, bool visible, Clock::time_point now);  // progress < 0: not in this update

    // The jobs Plasma has now, by path. Just connected: what was missed meanwhile is put right, and jobs that were already there are
    // listed without a name (Plasma gives none). Later: those that are gone are removed.
    void jobsListed(const std::vector<std::string>& paths, bool connected, Clock::time_point now);
    bool hasFoundJobs() const;
    void jobServerGone();  // Plasma restarts: the programs report their jobs again
    void senderGone(const std::string& sender);  // a program left the bus: its jobs end with it
    void connectionLost();                       // the end of a job can be missed from here on: silent ones are forgotten after a while

    void dismiss(const std::string& key);  // hidden until the task ends
    std::vector<ProgressTask> tasks(Clock::time_point now);

private:
    // One program often reports the same work in several ways at once. The most detailed report is the one that is listed.
    enum class Source { Job, Notification, Launcher };
    struct Entry {
        Source source = Source::Job;
        std::string sender, application;
        std::string path;  // a job's, once known
        std::string name;
        int percent = -1;
        uint64_t order = 0;
        bool hidden = false, finished = false;
        bool waiting = false;  // a job whose path is not known yet
        bool found = false;    // a job that was there before: its program is not known
        bool lasting = false;  // a job: it ends when its program says so or leaves, however long it is silent
        Clock::time_point updated{}, finishedAt{};
    };
    std::map<std::string, Entry>::iterator waitingJob(const std::string& sender);  // the oldest one
    Entry& update(const std::string& key, Source source, const std::string& sender, const std::string& application, const std::string& name, int percent, Clock::time_point now);

    std::map<std::string, Entry> entries_;
    std::map<std::string, std::string> applications_;  // bus name -> the application behind it
    uint64_t nextOrder_ = 0;
};

// The job views in the introspection data of Plasma's jobs, as full paths, oldest first.
std::vector<std::string> jobPaths(const std::string& introspection);

// "application://org.kde.dolphin.desktop" -> "DOLPHIN"
std::string applicationName(const std::string& raw);

}  // namespace lr::desktop
