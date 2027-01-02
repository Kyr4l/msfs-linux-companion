// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// Git on the MCDU: the user's repositories, what is left to commit, push and pull, and their GitHub runs. Uses the computer's own git
// and gh, with the logins they already have.
#include <algorithm>
#include <memory>
#include <mutex>
#include <set>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "Pages.hpp"
#include "Service.hpp"
#include "desktop/DesktopLauncher.hpp"
#include "plugin/Plugin.hpp"
#include "ui/UiCommon.hpp"  // the program's own settings widgets, so the section looks like the rest

namespace {

using namespace lr::app::uidetail;

std::vector<std::string> strings(const nlohmann::json& j, const char* key) {
    std::vector<std::string> v;
    if (const auto it = j.find(key); it != j.end() && it->is_array())
        for (const nlohmann::json& e : *it)
            if (e.is_string() && v.size() < 200) v.push_back(e.get<std::string>());
    return v;
}

gitp::Settings readSettings(const lr::plugin::Host& host) {
    const nlohmann::json j = host.settings();
    gitp::Settings s;
    if (!j.is_object()) return s;
    s.folders = strings(j, "folders");
    s.hidden = strings(j, "hidden");
    if (const auto it = j.find("fetch_minutes"); it != j.end() && it->is_number_integer()) s.fetchMinutes = std::clamp(it->get<int>(), 0, 240);
    return s;
}

void writeSettings(lr::plugin::Host& host, const gitp::Settings& s) {
    nlohmann::json j = host.settings();
    if (!j.is_object()) j = nlohmann::json::object();
    j["folders"] = s.folders;
    j["hidden"] = s.hidden;
    j["fetch_minutes"] = s.fetchMinutes;
    host.setSettings(j);
}

std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

struct Editor {
    bool init = false;
    gitp::Settings base, draft;
    std::set<std::string> probed;  // folders typed here and looked into
    std::mutex m;
    int pickFor = -1;              // the line Browse was clicked on
    std::string picked;
};

int changes(const gitp::Settings& d, const gitp::Settings& b) {
    int n = d.fetchMinutes != b.fetchMinutes;
    for (size_t i = 0; i < std::max(d.folders.size(), b.folders.size()); ++i) n += i >= d.folders.size() || i >= b.folders.size() || d.folders[i] != b.folders[i];
    for (const std::string& h : d.hidden) n += std::find(b.hidden.begin(), b.hidden.end(), h) == b.hidden.end();
    for (const std::string& h : b.hidden) n += std::find(d.hidden.begin(), d.hidden.end(), h) == d.hidden.end();
    return n;
}

void drawSettings(lr::plugin::Host& host, gitp::Service& svc, const std::shared_ptr<Editor>& ed) {
    if (!ed->init) {
        ed->base = ed->draft = readSettings(host);
        ed->init = true;
    }
    gitp::Settings& d = ed->draft;
    const gitp::Settings& b = ed->base;
    const float fs = ImGui::GetFontSize();
    {
        std::lock_guard<std::mutex> lock(ed->m);
        if (!ed->picked.empty() && ed->pickFor >= 0 && ed->pickFor < static_cast<int>(d.folders.size())) d.folders[static_cast<size_t>(ed->pickFor)] = ed->picked;
        ed->picked.clear();
    }
    const gitp::Snapshot snap = svc.snapshot();

    ImGui::SeparatorText("Folders");
    int remove = -1;
    for (size_t i = 0; i < d.folders.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        ImGui::SetNextItemWidth(fs * 26);
        ImGui::InputTextWithHint("##folder", "~/projects", &d.folders[i]);
        const bool typing = ImGui::IsItemActive();
        markChanged(i >= b.folders.size() || d.folders[i] != b.folders[i]);
        ImGui::SameLine();
        if (ImGui::Button("Browse")) {
            ed->pickFor = static_cast<int>(i);
            svc.pickFolder([ed](const std::string& path) {
                std::lock_guard<std::mutex> lock(ed->m);
                ed->picked = path;
            });
        }
        ImGui::SameLine();
        if (ImGui::Button("Remove")) remove = static_cast<int>(i);
        const std::string folder = trim(d.folders[i]);
        if (!folder.empty() && !typing) {
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            if (const auto it = snap.scans.find(folder); it == snap.scans.end()) {
                ImGui::TextDisabled("Searching");
                if (ed->probed.size() > 200) ed->probed.clear();
                if (ed->probed.insert(folder).second) {
                    gitp::Task look;
                    look.kind = gitp::Task::Kind::Probe;
                    look.text = folder;
                    svc.ask(std::move(look));
                }
            } else if (it->second.empty()) {
                ImGui::TextColored(kYellow, "No repo");
            } else {
                ImGui::TextDisabled("%zu %s", it->second.size(), it->second.size() == 1 ? "repo" : "repos");
                ed->probed.erase(folder);
            }
        }
        ImGui::PopID();
    }
    if (remove >= 0) d.folders.erase(d.folders.begin() + remove);
    ImGui::BeginDisabled(d.folders.size() >= 20);
    if (ImGui::Button("Add folder")) d.folders.emplace_back();
    ImGui::EndDisabled();

    ImGui::SeparatorText("Repos on the MCDU");
    std::set<std::string> repos;
    for (const std::string& f : d.folders)
        if (const auto it = snap.scans.find(trim(f)); it != snap.scans.end()) repos.insert(it->second.begin(), it->second.end());
    if (repos.empty()) {
        emptyState("No repo");
    } else {
        const int columns = std::max(1, static_cast<int>(ImGui::GetContentRegionAvail().x / (fs * 17)));
        if (ImGui::BeginTable("##repos", columns)) {
            for (const std::string& path : repos) {
                ImGui::TableNextColumn();
                const auto at = std::find(d.hidden.begin(), d.hidden.end(), path);
                bool on = at == d.hidden.end();
                const bool was = std::find(b.hidden.begin(), b.hidden.end(), path) == b.hidden.end();
                ImGui::PushID(path.c_str());
                if (ImGui::Checkbox(baseName(path).c_str(), &on)) {
                    if (on) d.hidden.erase(at);
                    else d.hidden.push_back(path);
                }
                markChanged(on != was);
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }

    ImGui::SeparatorText("GitHub and remotes");
    fieldLabel("Fetch every");
    static constexpr int kMinutes[] = {0, 15, 30, 60};
    int pick = 0;
    for (int i = 0; i < 4; ++i)
        if (d.fetchMinutes >= kMinutes[i]) pick = i;
    if (segmented("git_fetch", {"Off", "15 min", "30 min", "60 min"}, pick)) d.fetchMinutes = kMinutes[pick];
    markChanged(d.fetchMinutes != b.fetchMinutes);
    if (!snap.githubError.empty()) {
        fieldLabel("GitHub");
        ImGui::TextColored(kYellow, "%s", snap.githubError == "GH NOT INSTALLED" ? "gh is not installed" : snap.githubError == "LOGIN NEEDED" ? "Run: gh auth login" : "No answer");
    }
}

void save(lr::plugin::Host& host, gitp::Service& svc, Editor& ed) {
    std::vector<std::string> folders;
    for (const std::string& f : ed.draft.folders)
        if (const std::string t = trim(f); !t.empty() && std::find(folders.begin(), folders.end(), t) == folders.end()) folders.push_back(t);
    ed.draft.folders = std::move(folders);
    writeSettings(host, ed.draft);
    ed.base = ed.draft;
    svc.configure(ed.draft);
}

}  // namespace

COMPANION_PLUGIN("git", "Git", "1.1", "Your repositories on the MCDU: what is left to commit, push and pull, and their GitHub runs") {
    auto svc = std::make_shared<gitp::Service>([](const std::string& url) { lr::desktop::openWebAddress(url); });
    auto pages = std::make_shared<gitp::Pages>(*svc);
    auto editor = std::make_shared<Editor>();
    svc->setOnChange([pages] { pages->refresh(); });
    svc->setOnAlert([pages] { pages->askForScreen(); });
    host.addMcduPages("Git", pages);
    host.addSettingsPage("Git", {[&host, svc, editor] { drawSettings(host, *svc, editor); }, [editor] { return changes(editor->draft, editor->base); }, {},
                                 [&host, svc, editor] { save(host, *svc, *editor); }, [editor] { editor->draft = editor->base; }});
    host.onStart([&host, svc] { svc->start(readSettings(host)); });
    host.onShutdown([svc] { svc->stop(); });
    return true;
}
