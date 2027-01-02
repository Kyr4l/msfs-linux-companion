// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// What git and gh print, read. Nothing here runs anything.
#include <string>
#include <string_view>
#include <vector>

#include "Model.hpp"

namespace gitp {

// git status --porcelain=v2 --branch --show-stash -z: fills the repository's numbers, and the files when asked for
void parseStatus(std::string_view out, Repo& repo, std::vector<FileChange>* files);
// git diff --numstat -z
std::vector<FileChange> parseNumstat(std::string_view out);
// git log -z --format=%h%x1f%ct%x1f%s
inline constexpr const char* kLogFormat = "--format=%h%x1f%ct%x1f%s";
std::vector<Commit> parseLog(std::string_view out);
// "owner/name" of a GitHub address (https, ssh, git@), or nothing
std::string githubSlug(const std::string& url);
// gh api repos/<slug>/actions/runs: every run listed, newest first
std::vector<Run> parseRuns(const std::string& json);
std::vector<Run> newestOfEach(const std::vector<Run>& runs);

// The steps of a transfer, and a line of git's progress put into them. True when something changed.
std::vector<Step> stepsOf(JobKind kind);
bool readProgress(const std::string& line, Job& job);
void startStep(Job& job, size_t step);  // those before it are done

// Why a command failed, in 24 capitals at most
std::string reason(const std::string& err);

}  // namespace gitp
