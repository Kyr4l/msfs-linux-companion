// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// Lights: the colours stored in a device, drawn on a picture of it (data/*_lights.json), the settings it stores, live brightness, and
// light profiles kept on this PC. Stored values are read with opcode 0x05. Edits are only on screen until Save, which writes them all
// at once: settings marked "save" through WinwingHidManager::saveConfigByte, colours (devices marked "save_colors") through
// saveConfigWords; both keep a backup of the words around them first, and the read-back must show exactly the change, otherwise the
// words are put back. A live level is the light command only (SET_LEDX, opcode 0x49), which the device forgets when unplugged.
#include "ui/Ui.hpp"
#include "ui/UiCommon.hpp"
#include "ui/Theme.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>

#include "app/Paths.hpp"
#include "desktop/DesktopService.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

namespace lr::app {
using namespace uidetail;

namespace {
std::string deviceKey(const LightDevice& d) {
    char k[16];
    snprintf(k, sizeof k, "%04x:%04x", d.vendor, d.product);
    return k;
}

ImU32 ledColor(const LightRgb& c, float alpha = 1.f) {
    const float f = 0.35f + 0.65f * c.level / 255.f;  // a dim LED is drawn darker, never black: its colour stays readable
    return ImGui::GetColorU32(ImVec4(c.r / 255.f * f, c.g / 255.f * f, c.b / 255.f * f, alpha));
}

bool sameColor(const LightRgb& a, const LightRgb& b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.level == b.level; }
int percentOf(int v) { return (v * 100 + 127) / 255; }
int valueOf(int pct) { return (pct * 255 + 50) / 100; }  // as SimAppPro: 0..100 % to 0..255

// Text centred on `c`; `vertical` turns it to read upwards (the vertices are turned after they are added).
void addText(ImDrawList* dl, float size, ImVec2 c, ImU32 col, const char* text, bool vertical = false, bool underline = false) {
    ImFont* font = ImGui::GetFont();
    const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.f, text);
    const int first = dl->VtxBuffer.Size;
    dl->AddText(font, size, ImVec2(c.x - ts.x / 2, c.y - ts.y / 2), col, text);
    if (underline) dl->AddLine(ImVec2(c.x - ts.x / 2, c.y + ts.y / 2), ImVec2(c.x + ts.x / 2, c.y + ts.y / 2), col, std::max(1.f, size / 10));
    if (!vertical) return;
    for (int i = first; i < dl->VtxBuffer.Size; ++i) {
        ImVec2& p = dl->VtxBuffer[i].pos;
        const float dx = p.x - c.x, dy = p.y - c.y;
        p = ImVec2(c.x + dy, c.y - dx);
    }
}

void writeBackup(const std::string& key, int device, int family, uint32_t from, const std::vector<uint8_t>& words) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::path(stateDir()) / "winwing-backups";
    std::error_code ec;
    fs::create_directories(dir, ec);
    char name[96];
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_r(&now, &tm);
    snprintf(name, sizeof name, "%s_%02x%02x_%03x_%04d%02d%02d-%02d%02d%02d.bin", key.substr(key.find(':') + 1).c_str(), device, family, from,
             tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    std::ofstream f(dir / name, std::ios::binary);
    f.write(reinterpret_cast<const char*>(words.data()), static_cast<std::streamsize>(words.size()));
    f.flush();
}

void trimBackups() {  // the newest 20 are kept
    namespace fs = std::filesystem;
    const fs::path dir = fs::path(stateDir()) / "winwing-backups";
    std::error_code ec;
    std::vector<fs::path> files;
    // only this program's backups, "<device>_<time stamp>.bin": any other file in the folder is left alone (and never throws below)
    for (const auto& e : fs::directory_iterator(dir, ec))
        if (e.path().extension() == ".bin" && e.path().filename().string().find('_') != std::string::npos) files.push_back(e.path());
    auto stamp = [](const fs::path& p) { const std::string name = p.filename().string(); return name.substr(name.rfind('_')); };
    std::sort(files.begin(), files.end(), [&](const fs::path& a, const fs::path& b) { return stamp(a) < stamp(b); });
    for (size_t i = 0; i + 20 < files.size(); ++i) fs::remove(files[i], ec);
}
}  // namespace

const std::vector<LightRgb>* Ui::lightStoredColors(const std::string& key, size_t state) const {
    if (!lightsRead_ || lightsRead_->key != key || state >= lightsRead_->states.size()) return nullptr;
    return &lightsRead_->states[state];
}

// The device drawn from its file, each part in the colour of its LED (colorOf: by LED id); a click picks the LED.
void Ui::drawLightPicture(const LightDevice& dev, const std::function<std::optional<LightRgb>(int)>& colorOf, float picW, float picH) {
    const float u = picW / 400.f;
    ImGui::BeginChild("lights_picture", ImVec2(picW, picH), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    auto col = [](int r, int g, int b) { return IM_COL32(r, g, b, 255); };
    const ImU32 grey = col(93, 100, 112), body = col(29, 33, 40), edge = col(44, 50, 59), metal = col(185, 189, 196), ring = ImGui::GetColorU32(kAccent);
    dl->AddRectFilled(o, ImVec2(o.x + picW, o.y + picH), col(21, 24, 29), 14 * u);
    for (size_t i = 0; i < dev.parts.size(); ++i) {
        const LightPart& p = dev.parts[i];
        const ImVec2 a(o.x + p.x * picW, o.y + p.y * picH), b(a.x + p.w * picW, a.y + p.h * picH);
        const ImVec2 c((a.x + b.x) / 2, (a.y + b.y) / 2);
        const float r = std::min(b.x - a.x, b.y - a.y) / 2;
        const auto tc = colorOf(p.textLed);
        const ImU32 textCol = tc ? ledColor(*tc) : grey;
        const int led = p.barLed ? p.barLed : p.textLed;
        const bool sel = led != 0 && led == lightSelected_;
        if (p.shape == "lever") {
            dl->AddRectFilled(a, b, col(16, 18, 22), 8 * u);
            const float slot = (b.x - a.x) * 0.305f, in = 12 * u;
            dl->AddRectFilled(ImVec2(a.x + in, a.y + in), ImVec2(a.x + in + slot, b.y - in), col(8, 9, 11), 6 * u);
            dl->AddRectFilled(ImVec2(b.x - in - slot, a.y + in), ImVec2(b.x - in, b.y - in), col(8, 9, 11), 6 * u);
        } else if (p.shape == "button") {
            dl->AddCircleFilled(c, r + 4 * u, col(42, 47, 55), 32);
            dl->AddCircleFilled(c, r, col(196, 48, 43), 32);
        } else if (p.shape == "toggle") {
            dl->AddCircleFilled(c, r, col(34, 39, 47), 32);
            dl->AddCircleFilled(c, r * 0.6f, col(58, 64, 74), 32);
            dl->AddCircleFilled(c, r * 0.25f, col(201, 204, 210), 16);
        } else if (p.shape == "wheel") {
            dl->AddRectFilled(a, b, col(141, 147, 156), 5 * u);
            for (float y = a.y + 4 * u; y + 3 * u < b.y - 2 * u; y += 6 * u) dl->AddRectFilled(ImVec2(a.x + u, y), ImVec2(b.x - u, y + 3 * u), col(201, 204, 210));
        } else if (p.shape == "rocker") {
            dl->AddRectFilled(a, b, metal, 4 * u);
        } else if (p.shape == "knob") {
            dl->AddCircleFilled(c, r, col(150, 155, 163), 48);
            dl->AddCircleFilled(ImVec2(c.x - r * 0.06f, c.y - r * 0.08f), r * 0.86f, col(176, 180, 187), 48);
            dl->AddCircleFilled(ImVec2(c.x - r * 0.14f, c.y - r * 0.18f), r * 0.55f, col(200, 203, 208), 48);
        } else if (p.shape == "key") {
            dl->AddRectFilled(a, b, body, 4 * u);
            dl->AddRect(a, b, sel ? ring : edge, 4 * u, 0, sel ? 2.5f : 1.f);
            const auto bc = colorOf(p.barLed);
            const ImU32 barCol = bc ? ledColor(*bc) : grey;
            for (int k = 0; k < 2; ++k)
                dl->AddRectFilled(ImVec2(c.x - 11 * u, c.y - 12 * u + k * 5 * u), ImVec2(c.x + 11 * u, c.y - 9.5f * u + k * 5 * u), barCol, u);
            addText(dl, 13 * u, ImVec2(c.x, c.y + 8 * u), textCol, p.text.c_str());
        } else if (p.shape == "diamond" || p.shape == "tag") {
            const float h = r * 0.98f;
            const ImVec2 q[4] = {ImVec2(c.x, c.y - h), ImVec2(c.x + h, c.y), ImVec2(c.x, c.y + h), ImVec2(c.x - h, c.y)};
            dl->AddQuadFilled(q[0], q[1], q[2], q[3], col(21, 24, 29));
            dl->AddQuad(q[0], q[1], q[2], q[3], sel ? ring : textCol, sel ? 2.5f : 1.5f);
            addText(dl, 8 * u, c, textCol, p.text.c_str());
        } else {  // a label printed on the device
            addText(dl, (p.small ? 9 : 11) * u, c, textCol, p.text.c_str(), p.vertical, sel);
        }
        if (led) {
            ImGui::SetCursorScreenPos(a);
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::InvisibleButton("part", ImVec2(std::max(1.f, b.x - a.x), std::max(1.f, b.y - a.y)))) lightSelected_ = led;
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
}

void Ui::drawLightsTab() {
    if (!lightsLoaded_) {
        lightDevices_ = loadLightDevices();
        lightsLoaded_ = true;
        // the whitelist of stored words: only what the light files name may ever be written
        std::vector<haptics::WritableWord> words;
        for (const auto& d : lightDevices_) {
            if (d.driver != "winwing") continue;
            const std::string k = deviceKey(d);
            for (const auto& s : d.settings)
                if (s.save) words.push_back({k, s.device, s.family, s.offset});
            for (size_t st = 0; d.saveColors && st < d.states.size(); ++st)
                for (size_t i = 0; i < d.leds.size(); ++i) words.push_back({k, d.device, d.family, lightLedOffset(d, st, i)});
        }
        ctx_.winwing.setWritableWords(std::move(words));
    }
    // the Saitek X52 has no light file: its dynamic lights are listed here while one is plugged in
    const bool x52There = ctx_.desktop && ctx_.desktop->x52().status().deviceOpen;
    if (lightDevices_.empty() && !x52There) {
        ImGui::TextDisabled("No light files");
        return;
    }
    lightsDrawnFrame_ = ImGui::GetFrameCount();
    pollLightLive();
    const auto now = std::chrono::steady_clock::now();
    if (lightsReading_.valid() && lightsReading_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        lightsRead_ = lightsReading_.get();
        if (!lightsRead_->error.empty() && now < lightWaitUntil_) {  // still starting up after a restart: try again shortly
            lightsRead_.reset();
            lightNextRead_ = now + std::chrono::milliseconds(1500);
        } else if (lightsRead_->error.empty()) {
            lightWaitUntil_ = {};
        }
    }
    // a save finished (for whichever device it was): its result, and that device read again; edits on screen belong to the device shown
    if (lightSaving_.valid() && lightSaving_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const std::string err = lightSaving_.get();
        if (lightSaveKey_ == lightLevelsKey_) {
            lightSaveResult_ = !err.empty() ? err : "Saved";
            // the device shows its stored colours only after a restart: what was saved stays live meanwhile
            if (err.empty() && lightSaveColors_ && lightLive_.key == lightSaveKey_) lightLive_.hold = true;
            if (err.empty() && lightSaveColors_) ctx_.lights->reloadSaved(lightSaveKey_);
            if (err.empty()) {
                std::fill(lightPending_.begin(), lightPending_.end(), -1);
                for (auto& st : lightColorEdits_) std::fill(st.begin(), st.end(), std::nullopt);
            }
        }
        if (lightsRead_ && lightsRead_->key == lightSaveKey_) lightsRead_.reset();
    }
    // a restart went out: the device comes back with its stored lights, live levels gone; read it again once it is back
    if (lightRestarting_.valid() && lightRestarting_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const std::string err = lightRestarting_.get();
        if (lightRestartKey_ == lightLevelsKey_) {
            lightSaveResult_ = err.empty() ? "Restarted" : err;
            if (err.empty())
                for (auto& lv : lightLevels_) lv = {};
        }
        if (err.empty()) {
            if (lightLive_.key == lightRestartKey_) lightLive_ = {};  // the restart left the live mode: the stored colours show
            lightLiveError_.clear();
            if (lightsRead_ && lightsRead_->key == lightRestartKey_) lightsRead_.reset();
            lightWaitUntil_ = now + std::chrono::seconds(20);
            lightNextRead_ = now + std::chrono::seconds(3);
        }
    }
    bool reading = lightsReading_.valid();

    // the devices that have a light file and are plugged in (one restarting stays in the list while it is away)
    const auto plugged = ctx_.winwing.devices();
    std::vector<size_t> shown;
    for (size_t i = 0; i < lightDevices_.size(); ++i) {
        const std::string k = deviceKey(lightDevices_[i]);
        const bool here = std::any_of(plugged.begin(), plugged.end(), [&](const auto& w) { return w.key == k && w.open; });
        const bool away = k == lightRestartKey_ && (lightRestarting_.valid() || now < lightWaitUntil_);
        if (here || away) shown.push_back(i);
    }
    if (shown.empty() && !x52There) {
        if (emptyState("No WINCTRL devices", "Rescan")) ctx_.winwing.rescan();
        return;
    }
    if (!x52There) lightX52_ = false;
    if (shown.empty()) lightX52_ = true;
    if (!shown.empty() && std::find(shown.begin(), shown.end(), lightDevice_) == shown.end()) {
        lightDevice_ = shown.front();
        lightSelected_ = 0;
    }
    const std::string x52Name = x52There ? std::string("Saitek ") + x52::productLabel(ctx_.desktop->x52().status().productId) : "";
    if (shown.size() + (x52There ? 1 : 0) > 1) {
        std::vector<const char*> names;
        int pick = 0;
        for (size_t n = 0; n < shown.size(); ++n) {
            names.push_back(lightDevices_[shown[n]].name.c_str());
            if (!lightX52_ && shown[n] == lightDevice_) pick = static_cast<int>(n);
        }
        if (x52There) {
            if (lightX52_) pick = static_cast<int>(names.size());
            names.push_back(x52Name.c_str());
        }
        if (segmented("light_device", names.data(), names.size(), pick)) {
            lightX52_ = x52There && static_cast<size_t>(pick) == shown.size();
            if (!lightX52_) lightDevice_ = shown[static_cast<size_t>(pick)];
            lightSelected_ = 0;
        }
    } else {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(lightX52_ ? x52Name.c_str() : lightDevices_[lightDevice_].name.c_str());
    }
    if (lightX52_) {  // the X52: its dynamic lights (brightness and colours are on EFIS, X52)
        ImGui::SeparatorText("Dynamic lights");
        ImGui::TextDisabled("Patterns play on the i and hat LEDs. LED settings: EFIS > X52.");
        drawLightsLevel(nullptr, kX52LightsKey);
        return;
    }
    const LightDevice& dev = lightDevices_[lightDevice_];
    const std::string key = deviceKey(dev);
    const bool present = std::any_of(plugged.begin(), plugged.end(), [&](const auto& w) { return w.key == key && w.open; });
    const bool supported = dev.driver == "winwing";
    const bool usable = present && supported;

    if (lightLevelsKey_ != key) {  // another device: its own edits
        lightLevelsKey_ = key;
        lightLevels_.assign(dev.levels.size(), {});
        lightPending_.assign(dev.settings.size(), -1);
        lightColorEdits_.assign(dev.states.size(), std::vector<std::optional<LightRgb>>(dev.leds.size()));
        lightSaveResult_.clear();
        lightProfileNote_.clear();
        lightLiveError_.clear();
    }
    lightLevels_.resize(dev.levels.size());
    lightPending_.resize(dev.settings.size(), -1);
    if (lightColorEdits_.size() != dev.states.size()) lightColorEdits_.assign(dev.states.size(), {});
    for (auto& st : lightColorEdits_) st.resize(dev.leds.size());
    if (lightLevelSending_.valid() && lightLevelSending_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) lightLevelSending_.get();
    for (size_t l = 0; l < dev.levels.size() && l < lightLevels_.size(); ++l)  // a value that could not go out yet (one was on its way)
        if (lightLevels_[l].percent >= 0 && lightLevels_[l].percent != lightLevels_[l].sent) sendLightLevel(dev, key, l, lightLevels_[l].percent, usable);

    auto startRead = [&] {
        if (lightsReading_.valid()) return;  // one read at a time: replacing a running one would wait for it here
        reading = true;
        lightsReading_ = std::async(std::launch::async, [&w = ctx_.winwing, d = dev, key] {
            LightsRead r;
            r.key = key;
            for (const auto& s : d.states) {
                std::vector<uint8_t> bytes;
                if (!w.readConfigBlock(key, d.device, d.family, s.offset, d.leds.size() * 4, bytes)) {
                    r.error = "No answer";
                    r.states.clear();
                    return r;
                }
                r.states.push_back(decodeLightState(d, bytes));
            }
            for (const auto& s : d.settings) {
                std::vector<uint8_t> bytes;
                const bool ok = w.readConfigBlock(key, s.device, s.family, s.offset, 4, bytes) && bytes.size() == 4;
                r.settings.push_back(ok ? bytes[static_cast<size_t>(s.byte)] : -1);
                if (!ok) r.error = "No answer";
            }
            return r;
        });
    };
    if (usable && !reading && !lightSaving_.valid() && !lightRestarting_.valid() && now >= lightNextRead_ && (!lightsRead_ || lightsRead_->key != key)) startRead();  // the first look reads it

    // "Read only" for a device nothing can be changed on; Refresh at the right edge
    const bool editable = dev.saveColors || !dev.levels.empty() || std::any_of(dev.settings.begin(), dev.settings.end(), [](const LightSetting& s) { return s.save; });
    const float noteW = editable ? 0.f : ImGui::CalcTextSize("Read only").x + ImGui::GetStyle().ItemSpacing.x;
    ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - ImGui::CalcTextSize("Refresh").x - ImGui::GetStyle().FramePadding.x * 2 - noteW);
    if (!editable) {
        ImGui::TextColored(kYellow, "Read only");
        ImGui::SameLine();
    }
    ImGui::BeginDisabled(!usable || reading || lightSaving_.valid() || lightRestarting_.valid());
    if (ImGui::Button("Refresh")) startRead();
    ImGui::EndDisabled();

    const bool waking = now < lightWaitUntil_ && !(lightsRead_ && lightsRead_->key == key && lightsRead_->error.empty());
    if (!supported) ImGui::TextColored(kYellow, "Driver %s not supported", dev.driver.c_str());
    else if (lightRestarting_.valid() || waking) ImGui::TextDisabled("Restarting");
    else if (!present) ImGui::TextDisabled("Not connected");
    else if (reading) ImGui::TextDisabled("Reading");
    else if (lightsRead_ && !lightsRead_->error.empty()) ImGui::TextColored(kYellow, "%s", lightsRead_->error.c_str());

    if (!usable && !waking) return;  // nothing to set on a device that is not there
    // Colours (stored and live) or Dynamic (lights that follow the bindings), for a device with lit keys
    if (!dev.keys.empty() && dev.liveColors) {
        tabRow("lights_tabs", {"Colours", "Dynamic"}, lightTab_);
        ImGui::Spacing();
        if (lightTab_ == 1) {
            drawLightsDynamic(dev, key, usable);
            syncLightEditing();
            return;
        }
    }
    if (dev.states.empty() || dev.leds.empty()) {  // a device with settings only (no stored colours)
        if (dev.driver == "winwing" && !dev.levels.empty()) {  // Settings, or Dynamic: the light follows the simulator
            tabRow("level_tabs", {"Settings", "Dynamic"}, lightTab_);
            ImGui::Spacing();
            if (lightTab_ == 1) {
                drawLightsLevel(&dev, key);
                return;
            }
        }
        drawLightSettings(dev, key, usable);
        drawLightSaveRow(dev, key, usable);
        drawLightLive(dev, key, usable);
        return;
    }

    // the lighting states
    lightState_ = std::min(lightState_, dev.states.size() - 1);
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("State");
    {
        std::vector<const char*> names;
        for (const auto& state : dev.states) names.push_back(state.name.c_str());
        int pick = static_cast<int>(lightState_);
        ImGui::SameLine();
        if (segmented("light_state", names.data(), names.size(), pick)) lightState_ = static_cast<size_t>(pick);
    }
    if (ctx_.lights->running(key)) {
        ImGui::SameLine();
        ImGui::TextDisabled("Preview off: dynamic lights on");
    } else if (!lightLiveError_.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(kYellow, "%s", lightLiveError_.c_str());
    } else if (lightLive_.key == key && !lightLive_.hold) {
        ImGui::SameLine();
        ImGui::TextDisabled("Live on device");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("The device shows the colours being edited; Discard or leaving the page puts its own back");
    }
    const std::vector<LightRgb>* stored = lightStoredColors(key, lightState_);
    auto& edits = lightColorEdits_[lightState_];
    auto indexOf = [&](int id) -> int {
        for (size_t i = 0; i < dev.leds.size(); ++i)
            if (dev.leds[i].id == id) return static_cast<int>(i);
        return -1;
    };
    auto shownAt = [&](size_t i) -> std::optional<LightRgb> {  // the edit, else what the device has
        if (i < edits.size() && edits[i]) return edits[i];
        if (stored && i < stored->size()) return (*stored)[i];
        return std::nullopt;
    };
    auto colorOf = [&](int id) -> std::optional<LightRgb> {
        const int i = indexOf(id);
        return i < 0 ? std::nullopt : shownAt(static_cast<size_t>(i));
    };

    // the picture, at the size of the device on a 400-wide grid
    const float fs = ImGui::GetFontSize(), sp = ImGui::GetStyle().ItemSpacing.x;
    const float avail = ImGui::GetContentRegionAvail().x;
    const float listW = std::clamp(avail * 0.3f, fs * 17, fs * 20);
    const float availH = ImGui::GetContentRegionAvail().y - ImGui::GetStyle().WindowPadding.y;  // the picture fits the window: no scrolling
    const float picW = std::max(fs * 12, std::min({avail - listW - sp, fs * 40 * dev.aspect, fs * 48, std::max(fs * 16, availH) * dev.aspect}));
    const float picH = picW / dev.aspect;
    drawLightPicture(dev, colorOf, picW, picH);

    // the LEDs, and the one picked: its colour and brightness
    ImGui::SameLine();
    ImGui::BeginChild("lights_list", ImVec2(listW, picH), true);
    ImGui::TextUnformatted("LEDs");
    ImGui::Separator();
    const float rowH = ImGui::GetFrameHeight();
    for (size_t i = 0; i < dev.leds.size(); ++i) {
        const LightLed& led = dev.leds[i];
        ImGui::PushID(led.id);
        const auto c = shownAt(i);
        if (i < edits.size() && edits[i]) dot(kYellow);
        else {
            ImGui::Dummy(ImVec2(ImGui::GetTextLineHeight(), ImGui::GetTextLineHeight()));
            ImGui::SameLine();
        }
        const ImVec4 swatch = c ? ImVec4(c->r / 255.f, c->g / 255.f, c->b / 255.f, 1.f) : ImVec4(0.3f, 0.3f, 0.3f, 1.f);
        ImGui::ColorButton("##c", swatch, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker, ImVec2(rowH * 0.8f, rowH * 0.8f));
        ImGui::SameLine();
        if (ImGui::Selectable(led.name.c_str(), lightSelected_ == led.id, 0, ImVec2(0, rowH * 0.8f))) lightSelected_ = led.id;
        if (led.guess && ImGui::IsItemHovered()) ImGui::SetTooltip("Not confirmed");
        if (c) {
            ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize("100%").x);
            ImGui::TextDisabled("%d%%", percentOf(c->level));
        }
        ImGui::PopID();
    }
    const int si = indexOf(lightSelected_);
    if (si >= 0) {
        if (const auto c = shownAt(static_cast<size_t>(si))) {
            const bool canEdit = dev.saveColors && stored && !lightSaving_.valid();
            LightRgb next = *c;
            ImGui::Separator();
            ImGui::BeginDisabled(!canEdit);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Colour");
            ImGui::SameLine(fs * 6);
            float rgb[3] = {c->r / 255.f, c->g / 255.f, c->b / 255.f};
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::ColorEdit3("##colour", rgb, ImGuiColorEditFlags_NoAlpha | ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_InputRGB)) {
                next.r = static_cast<uint8_t>(std::lround(std::clamp(rgb[0], 0.f, 1.f) * 255));
                next.g = static_cast<uint8_t>(std::lround(std::clamp(rgb[1], 0.f, 1.f) * 255));
                next.b = static_cast<uint8_t>(std::lround(std::clamp(rgb[2], 0.f, 1.f) * 255));
            }
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Brightness");
            ImGui::SameLine(fs * 6);
            int pct = percentOf(c->level);
            const float sliderW = std::max(fs * 4, ImGui::GetContentRegionAvail().x - fs * 6.5f - ImGui::CalcTextSize("%").x - sp * 2);
            if (percentField("brightness", &pct, sliderW)) next.level = static_cast<uint8_t>(valueOf(pct));
            ImGui::EndDisabled();
            if (!sameColor(next, *c)) {
                const bool same = stored && static_cast<size_t>(si) < stored->size() && sameColor(next, (*stored)[static_cast<size_t>(si)]);
                edits[static_cast<size_t>(si)] = same ? std::nullopt : std::optional<LightRgb>(next);  // set back to what the device has: no change
                lightSaveResult_.clear();
            }
        }
    } else {
        ImGui::Separator();
        ImGui::TextDisabled("No LED selected");
    }
    ImGui::EndChild();
    updateLightLive(dev, key, usable);
    syncLightEditing();

    // Save, live levels, profiles and settings: beside the picture when the window is wide enough, else below it
    const float sideW = avail - picW - listW - sp * 2;
    const bool beside = sideW >= fs * 24;
    if (beside) {
        ImGui::SameLine();
        ImGui::BeginChild("lights_side", ImVec2(sideW, picH), false);
    }
    drawLightSaveRow(dev, key, usable);
    drawLightLive(dev, key, usable);
    drawLightProfiles(dev, key);
    drawLightSettings(dev, key, usable);
    if (beside) ImGui::EndChild();
}

// A level sent live: one light command at a time, the latest value wins (drawLightsTab sends one that had to wait).
void Ui::sendLightLevel(const LightDevice& dev, const std::string& key, size_t l, int value, bool usable) {
    if (!usable || l >= dev.levels.size() || l >= lightLevels_.size()) return;
    if (ctx_.lights->levelNow(key) >= 0) return;  // the dynamic light has it (Dynamic tab)
    lightLevels_[l].percent = value;  // here: the 0..255 value to send
    if (!lightLevelSending_.valid() && lightLevels_[l].sent != value) {
        lightLevels_[l].sent = value;
        const LightLevel lv = dev.levels[l];
        lightLevelSending_ = std::async(std::launch::async, [&w = ctx_.winwing, key, lv, value] { w.setLevel(key, lv.device, lv.family, lv.index, value); });
    }
}

// Saves every change to the device, off the UI thread: the settings one after another, then the colours as one block. Before each,
// the words around it are kept as a backup file, and the read-back must show exactly the change (see WinwingHidManager). Stops at the
// first problem.
void Ui::startLightSave(const std::string& key, const std::vector<std::pair<LightSetting, int>>& changes, const LightDevice& dev,
                        const std::vector<haptics::WinwingHidManager::ConfigWord>& colorWords) {
    if (lightSaving_.valid() || (changes.empty() && colorWords.empty())) return;
    lightSaveResult_.clear();
    lightSaveKey_ = key;
    lightSaveColors_ = !colorWords.empty();
    lightSaveDone_ = std::make_shared<std::atomic<int>>(0);
    lightSaveTotal_ = std::make_shared<std::atomic<int>>(0);
    const int device = dev.device, family = dev.family;
    const uint32_t checkEnd = dev.checkEnd;
    const std::vector<uint32_t> counters = dev.counters;
    lightSaving_ = std::async(std::launch::async, [&w = ctx_.winwing, key, changes, device, family, checkEnd, counters, colorWords, done = lightSaveDone_,
                                                   total = lightSaveTotal_]() -> std::string {
        std::string result;
        for (const auto& [s, value] : changes) {
            if (!s.save) continue;
            std::string error;
            auto keep = [&](const std::vector<uint8_t>& words, uint32_t from) { writeBackup(key, s.device, s.family, from, words); };
            if (!w.saveConfigByte(key, s.device, s.family, s.offset, s.byte, static_cast<uint8_t>(value), keep, error)) {
                result = s.name + ": " + error;
                break;
            }
        }
        if (result.empty() && !colorWords.empty()) {
            std::string error;
            auto keep = [&](const std::vector<uint8_t>& words, uint32_t from) { writeBackup(key, device, family, from, words); };
            auto progress = [&](int d, int t) {
                total->store(t);
                done->store(d);
            };
            if (!w.saveConfigWords(key, device, family, colorWords, checkEnd, counters, keep, progress, error)) result = "Colours: " + error;
        }
        trimBackups();
        return result;
    });
}

// Save and Discard for every change on the page (stored settings and colours), with the count of changes.
void Ui::drawLightSaveRow(const LightDevice& dev, const std::string& key, bool usable) {
    const bool savable = dev.saveColors || std::any_of(dev.settings.begin(), dev.settings.end(), [](const LightSetting& c) { return c.save; });
    if (!savable) return;
    std::vector<std::pair<LightSetting, int>> changes;
    for (size_t i = 0; i < dev.settings.size() && i < lightPending_.size(); ++i)
        if (lightPending_[i] >= 0 && dev.settings[i].save) changes.push_back({dev.settings[i], lightPending_[i]});
    std::vector<haptics::WinwingHidManager::ConfigWord> words;
    for (size_t st = 0; dev.saveColors && st < lightColorEdits_.size() && st < dev.states.size(); ++st)
        for (size_t i = 0; i < lightColorEdits_[st].size() && i < dev.leds.size(); ++i)
            if (const auto& e = lightColorEdits_[st][i]) words.push_back({lightLedOffset(dev, st, i), {e->r, e->g, e->b, e->level}});
    const size_t count = changes.size() + words.size();
    const bool saving = lightSaving_.valid() || lightRestarting_.valid();
    const float fs = ImGui::GetFontSize();
    ImGui::BeginDisabled(count == 0 || saving || !usable);
    char label[32];
    snprintf(label, sizeof label, count ? "Save (%zu)###lights_save" : "Save###lights_save", count);
    if (ImGui::Button(label, ImVec2(fs * 9, 0))) startLightSave(key, changes, dev, words);
    ImGui::SameLine();
    if (ImGui::Button("Discard", ImVec2(fs * 9, 0))) {
        for (size_t i = 0; i < dev.settings.size() && i < lightPending_.size(); ++i) {
            if (lightPending_[i] < 0) continue;
            lightPending_[i] = -1;
            // the light back as the device has it
            const int stored = lightsRead_ && lightsRead_->key == key && i < lightsRead_->settings.size() ? lightsRead_->settings[i] : -1;
            for (size_t l = 0; l < dev.levels.size(); ++l)
                if (dev.levels[l].setting == dev.settings[i].name && stored >= 0) sendLightLevel(dev, key, l, stored, usable);
        }
        for (auto& st : lightColorEdits_) std::fill(st.begin(), st.end(), std::nullopt);
        lightSaveResult_.clear();
    }
    ImGui::EndDisabled();
    // Restart: the device shows what it has stored, as after a replug (Winwing only)
    if (dev.driver == "winwing") {
        ImGui::SameLine();
        ImGui::BeginDisabled(saving || !usable);
        if (ImGui::Button("Restart", ImVec2(fs * 7, 0))) ImGui::OpenPopup("Restart device");
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Restarts the device: it shows its saved lights and drops live changes");
        if (ImGui::BeginPopupModal("Restart device", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
            ImGui::Text("Restart %s?", dev.name.c_str());
            ImGui::TextDisabled("Disconnects for a few seconds");
            if (count) ImGui::TextColored(kYellow, "%zu unsaved change%s", count, count == 1 ? "" : "s");
            if (ImGui::Button("Restart", ImVec2(fs * 7, 0))) {
                startLightRestart(key);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(fs * 7, 0))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }
    ImGui::SameLine();
    if (lightRestarting_.valid()) {
        ImGui::TextDisabled("Restarting");
    } else if (saving) {  // the device is read whole before and after: a few seconds; the window keeps going
        const int total = lightSaveTotal_ ? lightSaveTotal_->load() : 0, done = lightSaveDone_ ? lightSaveDone_->load() : 0;
        char text[48];
        if (total > 0) snprintf(text, sizeof text, "Saving %d%%", done * 100 / total);
        else snprintf(text, sizeof text, "Saving");
        ImGui::ProgressBar(total > 0 ? static_cast<float>(done) / static_cast<float>(total) : 0.f, ImVec2(fs * 16, 0), text);
    }
    else if (!lightSaveResult_.empty()) {
        if (lightSaveResult_.rfind("Saved", 0) == 0 || lightSaveResult_ == "Restarted") ImGui::TextColored(kGreen, "%s", lightSaveResult_.c_str());
        else ImGui::TextColored(kYellow, "%s", lightSaveResult_.c_str());
    }
}

// The live preview. One request to the device at a time, off the UI thread; what it did is picked up by pollLightLive.
void Ui::pollLightLive() {
    if (!lightLiveTask_.valid() || lightLiveTask_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    LightLiveResult r = lightLiveTask_.get();
    if (r.ended) {
        lightLive_ = {};
        return;
    }
    if (r.originalMode >= 0) lightLive_.originalMode = r.originalMode;
    if (!r.ok) {  // refused or no answer: stop previewing, and put the device's own colours back if the mode was changed
        lightLiveError_ = "Preview unavailable";
        if (lightLive_.originalMode >= 0) endLightLive();
        else lightLive_ = {};
        return;
    }
    for (size_t i = 0; i < r.shown.size() && i < lightLive_.shown.size(); ++i)
        if (r.shown[i]) lightLive_.shown[i] = r.shown[i];
}

void Ui::endLightLive() {
    if (lightLive_.key.empty() || lightLiveTask_.valid()) return;
    const LightLive l = lightLive_;
    lightLiveTask_ = std::async(std::launch::async, [&w = ctx_.winwing, l]() {
        LightLiveResult r;
        r.ended = true;
        if (l.originalMode >= 0) w.writeLightMode(l.key, l.device, l.family, static_cast<uint8_t>(l.originalMode));
        return r;
    });
}

// The dynamic lights wait while this page previews colours on a device (one owner of its live lights at a time).
void Ui::syncLightEditing() {
    const std::string want = !lightLive_.key.empty() && !lightLive_.hold ? lightLive_.key : std::string();
    if (want == lightEditingKey_) return;
    if (!lightEditingKey_.empty()) ctx_.lights->setEditing(lightEditingKey_, false);
    if (!want.empty()) ctx_.lights->setEditing(want, true);
    lightEditingKey_ = want;
}

void Ui::lightsTick() {
    pollLightLive();
    syncLightEditing();
    if (lightLive_.key.empty() || lightLive_.hold || lightLiveTask_.valid()) return;
    if (lightsDrawnFrame_ >= ImGui::GetFrameCount() - 1) return;  // the Lights page was shown last frame
    endLightLive();
}

// What the device should show live: the state being edited while there are changes, or while another state than the one it
// normally shows is picked; after a save, the saved colours of that normal state. Nothing: the preview ends.
void Ui::updateLightLive(const LightDevice& dev, const std::string& key, bool usable) {
    if (!dev.liveColors || lightLiveTask_.valid()) return;
    if (ctx_.lights->running(key) && lightLive_.key != key) return;  // the dynamic lights have it: no preview
    if (!lightLive_.key.empty() && lightLive_.key != key) {  // another device was live
        if (lightLive_.hold) lightLive_ = {};
        else endLightLive();
        return;
    }
    bool allRead = usable;
    for (size_t st = 0; st < dev.states.size(); ++st) allRead = allRead && lightStoredColors(key, st) && lightStoredColors(key, st)->size() == dev.leds.size();
    const bool busy = lightSaving_.valid() || lightRestarting_.valid();
    if (!allRead || busy || !lightLiveError_.empty()) return;
    const auto& edits = lightColorEdits_[lightState_];
    const bool edited = std::any_of(edits.begin(), edits.end(), [](const auto& e) { return e.has_value(); });
    const bool chip = lightChip_.key == key && std::chrono::steady_clock::now() < lightChip_.until && lightChip_.index < dev.leds.size();
    std::vector<LightRgb> want;
    if (chip) {  // a state of a dynamic light, shown for a moment over the normal colours
        want = *lightStoredColors(key, dev.normalState);
        want[lightChip_.index] = lightChip_.colour;
    } else if (lightTab_ == 0 && (edited || lightState_ != dev.normalState)) {
        const auto& stored = *lightStoredColors(key, lightState_);
        for (size_t i = 0; i < dev.leds.size(); ++i) want.push_back(edits[i] ? *edits[i] : stored[i]);
    } else if (lightLive_.key == key && lightLive_.hold) {
        want = *lightStoredColors(key, dev.normalState);
    }
    if (want.empty()) {
        if (lightLive_.key == key) endLightLive();
        return;
    }
    auto toLive = [](size_t i, const LightRgb& c) { return haptics::LiveLed{static_cast<uint32_t>(i * 4), c.r, c.g, c.b, c.level}; };
    std::vector<std::optional<LightRgb>> after(want.begin(), want.end());
    if (lightLive_.key.empty()) {  // start: the mode read and kept, live mode, the whole table
        lightLive_ = {key, dev.device, dev.family, -1, std::vector<std::optional<LightRgb>>(dev.leds.size()), false};
        std::vector<haptics::LiveLed> leds;
        for (size_t i = 0; i < want.size(); ++i) leds.push_back(toLive(i, want[i]));
        const int normal = static_cast<int>(dev.normalState);
        lightLiveTask_ = std::async(std::launch::async, [&w = ctx_.winwing, key, d = dev.device, f = dev.family, leds, after, normal]() {
            LightLiveResult r;
            uint8_t mode = 0;
            if (!w.readLightMode(key, d, f, mode)) return r;
            r.originalMode = mode == haptics::kWinwingLiveLightMode ? normal : mode;  // already live (a run that ended badly): back to normal
            if (mode != haptics::kWinwingLiveLightMode && !w.writeLightMode(key, d, f, haptics::kWinwingLiveLightMode)) return r;
            r.ok = w.setLiveColors(key, d, f, leds);
            if (r.ok) r.shown = after;
            return r;
        });
        return;
    }
    // the LEDs that differ from what the device shows, a few times a second at most while a slider moves
    const auto now = std::chrono::steady_clock::now();
    std::vector<haptics::LiveLed> diffs;
    for (size_t i = 0; i < want.size() && i < lightLive_.shown.size(); ++i)
        if (!lightLive_.shown[i] || !sameColor(*lightLive_.shown[i], want[i])) diffs.push_back(toLive(i, want[i]));
    if (diffs.empty() || now < lightLiveNext_) return;
    lightLiveNext_ = now + std::chrono::milliseconds(80);
    lightLiveTask_ = std::async(std::launch::async, [&w = ctx_.winwing, key, d = dev.device, f = dev.family, diffs, after]() {
        LightLiveResult r;
        r.ok = w.setLiveColors(key, d, f, diffs);
        if (r.ok) r.shown = after;
        return r;
    });
}

// Leaving the program while colours are previewed: the device gets its own colours back.
Ui::~Ui() {
    if (lightLiveTask_.valid()) lightLiveTask_.wait();
    pollLightLive();
    if (lightLiveTask_.valid()) lightLiveTask_.wait();  // an end started just above
    if (!lightLive_.key.empty() && !lightLive_.hold && lightLive_.originalMode >= 0)
        ctx_.winwing.writeLightMode(lightLive_.key, lightLive_.device, lightLive_.family, static_cast<uint8_t>(lightLive_.originalMode));
}

void Ui::startLightRestart(const std::string& key) {
    if (lightRestarting_.valid()) return;
    lightSaveResult_.clear();
    lightRestartKey_ = key;
    lightRestarting_ = std::async(std::launch::async, [&w = ctx_.winwing, key]() -> std::string {
        std::string error;
        return w.restartDevice(key, error) ? std::string() : error;
    });
}

// Lights set live only (no stored setting behind them): the device forgets them when unplugged.
void Ui::drawLightLive(const LightDevice& dev, const std::string& key, bool usable) {
    bool any = false;
    for (const auto& lv : dev.levels) any = any || lv.setting.empty();
    if (!any) return;
    ImGui::SeparatorText("Live");
    const float fs = ImGui::GetFontSize();
    for (size_t l = 0; l < dev.levels.size() && l < lightLevels_.size(); ++l) {
        const LightLevel& lv = dev.levels[l];
        if (!lv.setting.empty()) continue;
        ImGui::PushID(static_cast<int>(1000 + l));
        fieldLabel(lv.name.c_str());
        // not readable from the device: a device starts at full brightness when plugged in
        int pct = lightLevels_[l].percent >= 0 ? percentOf(lightLevels_[l].percent) : 100;
        const float sliderW = std::clamp(ImGui::GetContentRegionAvail().x - fs * 7 - ImGui::CalcTextSize("%").x - ImGui::GetStyle().ItemSpacing.x * 2, fs * 6, fs * 14);
        ImGui::BeginDisabled(!usable);
        if (percentField("live", &pct, sliderW)) sendLightLevel(dev, key, l, valueOf(pct), usable);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Not saved: lasts until the device restarts");
        ImGui::PopID();
    }
}

// Light profiles: every state's colours under a name, kept on this PC. Apply puts a profile into the editor as changes (Save writes
// them); Save as profile keeps what the editor shows; the row menu renames or deletes one.
void Ui::drawLightProfiles(const LightDevice& dev, const std::string& key) {
    if (!dev.saveColors) return;
    if (!lightProfilesLoaded_) {
        lightProfiles_ = loadLightProfiles();
        lightProfilesLoaded_ = true;
    }
    ImGui::SeparatorText("Profiles");
    bool allRead = true;
    for (size_t st = 0; st < dev.states.size(); ++st) allRead = allRead && lightStoredColors(key, st) && lightStoredColors(key, st)->size() == dev.leds.size();
    auto shownAt = [&](size_t st, size_t i) {
        const auto& e = lightColorEdits_[st][i];
        return e ? *e : (*lightStoredColors(key, st))[i];
    };
    auto store = [&](std::vector<LightProfile> next, const std::string& done) {
        std::string err;
        if (saveLightProfiles(next, err)) {
            lightProfiles_ = std::move(next);
            lightProfileNote_ = done;
            ctx_.pushLights();  // an aircraft profile may show it
        } else {
            lightProfileNote_ = err;
        }
    };
    auto nameTaken = [&](const std::string& name, size_t except) {
        for (size_t p = 0; p < lightProfiles_.size(); ++p)
            if (p != except && lightProfiles_[p].device == key && lightProfiles_[p].name == name) return true;
        return false;
    };
    const float fs = ImGui::GetFontSize(), sw = fs * 0.8f;
    bool any = false, openRename = false, openDelete = false;
    for (size_t p = 0; p < lightProfiles_.size(); ++p) {
        const LightProfile& prof = lightProfiles_[p];
        if (prof.device != key) continue;
        any = true;
        ImGui::PushID(static_cast<int>(p));
        const bool fits = prof.states.size() == dev.states.size() &&
                          std::all_of(prof.states.begin(), prof.states.end(), [&](const auto& s) { return s.size() == dev.leds.size(); });
        // the colours of the state shown, as a strip
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float y = at.y + (ImGui::GetFrameHeight() - sw) / 2;
        const size_t n = fits ? prof.states[lightState_].size() : 0;
        for (size_t i = 0; i < n; ++i) {
            const LightRgb& c = prof.states[lightState_][i];
            dl->AddRectFilled(ImVec2(at.x + i * (sw + 2), y), ImVec2(at.x + i * (sw + 2) + sw, y + sw), IM_COL32(c.r, c.g, c.b, 255), 2.f);
        }
        ImGui::Dummy(ImVec2(std::max<float>(1.f, n * (sw + 2)), ImGui::GetFrameHeight()));
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(prof.name.c_str());
        if (!fits) {
            ImGui::SameLine();
            ImGui::TextColored(kYellow, "Wrong device");
        }
        ImGui::SameLine(ImGui::GetContentRegionMax().x - fs * 5.5f - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x);
        ImGui::BeginDisabled(!fits || !allRead || lightSaving_.valid() || lightRestarting_.valid());
        if (ImGui::Button("Apply", ImVec2(fs * 5.5f, 0))) {
            for (size_t st = 0; st < dev.states.size(); ++st)
                for (size_t i = 0; i < dev.leds.size(); ++i) {
                    const LightRgb& want = prof.states[st][i];
                    lightColorEdits_[st][i] = sameColor(want, (*lightStoredColors(key, st))[i]) ? std::nullopt : std::optional<LightRgb>(want);
                }
            lightSaveResult_.clear();
            lightProfileNote_ = "Applied";
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Loads the profile as changes; Save writes them");
        ImGui::SameLine();
        if (dotsButton("##profile_more")) ImGui::OpenPopup("profile_menu");
        if (ImGui::BeginPopup("profile_menu")) {
            if (ImGui::MenuItem("Rename")) {
                lightProfileDelete_ = p;
                snprintf(lightProfileRename_, sizeof lightProfileRename_, "%s", prof.name.c_str());
                openRename = true;
            }
            if (ImGui::MenuItem("Delete")) {
                lightProfileDelete_ = p;
                openDelete = true;
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    if (!any) ImGui::TextDisabled("No profiles");
    // the rename and delete windows, outside the row's menu
    if (openRename) ImGui::OpenPopup("Rename profile");
    if (openDelete) ImGui::OpenPopup("Delete profile");
    if (ImGui::BeginPopupModal("Rename profile", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(fs * 16);
        const bool enter = ImGui::InputText("##rename", lightProfileRename_, sizeof lightProfileRename_, ImGuiInputTextFlags_EnterReturnsTrue);
        const std::string name = lightProfileRename_;
        const bool taken = nameTaken(name, lightProfileDelete_);
        if (taken) ImGui::TextColored(kYellow, "Name in use");
        ImGui::BeginDisabled(name.empty() || taken || lightProfileDelete_ >= lightProfiles_.size());
        if ((ImGui::Button("OK", ImVec2(fs * 6, 0)) || enter) && !name.empty() && !taken && lightProfileDelete_ < lightProfiles_.size()) {
            auto next = lightProfiles_;
            const std::string old = next[lightProfileDelete_].name;
            next[lightProfileDelete_].name = name;
            store(std::move(next), "Renamed");
            for (auto& pr : ctx_.settings.profiles)  // the aircraft profiles that use it follow the new name
                if (pr.lightProfile == old) {
                    pr.lightProfile = name;
                    ctx_.markDirty();
                }
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(fs * 6, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopupModal("Delete profile", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::Text("Delete %s?", lightProfileDelete_ < lightProfiles_.size() ? lightProfiles_[lightProfileDelete_].name.c_str() : "");
        if (ImGui::Button("Delete", ImVec2(fs * 6, 0))) {
            if (lightProfileDelete_ < lightProfiles_.size()) {
                auto next = lightProfiles_;
                next.erase(next.begin() + static_cast<long>(lightProfileDelete_));
                store(std::move(next), "Deleted");
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(fs * 6, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // keep what the editor shows (the device's colours with the changes not saved yet) under a name
    ImGui::SetNextItemWidth(fs * 14);
    ImGui::InputTextWithHint("##profile_name", "Profile name", lightProfileName_, sizeof lightProfileName_);
    const std::string name = lightProfileName_;
    const bool exists = nameTaken(name, lightProfiles_.size());
    const bool full = !exists && lightProfiles_.size() >= kMaxLightProfiles;
    ImGui::SameLine();
    ImGui::BeginDisabled(name.empty() || !allRead || full);
    if (ImGui::Button(exists ? "Replace" : "Save as profile")) {
        LightProfile prof{name, key, {}};
        for (size_t st = 0; st < dev.states.size(); ++st) {
            prof.states.emplace_back();
            for (size_t i = 0; i < dev.leds.size(); ++i) prof.states.back().push_back(shownAt(st, i));
        }
        auto next = lightProfiles_;
        auto it = std::find_if(next.begin(), next.end(), [&](const LightProfile& p) { return p.device == key && p.name == name; });
        if (it != next.end()) *it = prof;
        else next.push_back(prof);
        store(std::move(next), "Saved");
        lightProfileName_[0] = 0;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Keeps every state's colours on this PC");
    if (full) {
        ImGui::SameLine();
        ImGui::TextColored(kYellow, "%zu profiles max", kMaxLightProfiles);
    } else if (!lightProfileNote_.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", lightProfileNote_.c_str());
    }
}

// The settings the device stores, each with its usual control: change them (a level is shown live on the device), the changed ones
// are marked; the Save row writes them.
void Ui::drawLightSettings(const LightDevice& dev, const std::string& key, bool usable) {
    if (dev.settings.empty()) return;
    lightPending_.resize(dev.settings.size(), -1);
    const bool readHere = lightsRead_ && lightsRead_->key == key;
    const bool saving = lightSaving_.valid() || lightRestarting_.valid();
    auto storedAt = [&](size_t i) { return readHere && i < lightsRead_->settings.size() ? lightsRead_->settings[i] : -1; };
    auto levelFor = [&](const std::string& name) -> int {
        for (size_t l = 0; l < dev.levels.size(); ++l)
            if (dev.levels[l].setting == name) return static_cast<int>(l);
        return -1;
    };
    ImGui::SeparatorText("Settings");
    for (size_t i = 0; i < dev.settings.size(); ++i) {
        const LightSetting& set = dev.settings[i];
        const int stored = storedAt(i);
        int& pending = lightPending_[i];
        if (pending >= 0 && pending == stored) pending = -1;  // set back to what the device has
        const bool changed = pending >= 0;
        const int shown = changed ? pending : stored;
        ImGui::PushID(static_cast<int>(i));
        if (changed) dot(kYellow);
        fieldLabel(set.name.c_str());
        const bool editable = set.save && usable && !saving && stored >= 0;
        if (set.kind == "percent" && set.save) {
            int pct = shown >= 0 ? percentOf(shown) : 0;
            ImGui::BeginDisabled(!editable);
            if (percentField("value", &pct, ImGui::GetFontSize() * 14, shown < 0)) {
                pending = valueOf(pct);
                lightSaveResult_.clear();
                if (const int l = levelFor(set.name); l >= 0) sendLightLevel(dev, key, static_cast<size_t>(l), pending, usable);
            }
            ImGui::EndDisabled();
        } else if ((set.kind == "on_off" || set.kind == "off_on") && set.save) {
            bool on = shown >= 0 && (set.kind == "on_off" ? shown != 0 : shown == 0);
            ImGui::BeginDisabled(!editable);
            if (toggleSwitch(shown < 0 ? "--" : on ? "On" : "Off", &on)) {
                pending = set.kind == "on_off" ? (on ? 1 : 0) : (on ? 0 : 1);
                lightSaveResult_.clear();
            }
            ImGui::EndDisabled();
        } else {
            ImGui::TextUnformatted(shown < 0 ? "--" : describeLightSetting(set, shown).c_str());
        }
        ImGui::PopID();
    }
}

}  // namespace lr::app

namespace lr::app {
namespace {
// The variable a binding sets (its light's bound states read it): the first L: variable it sets or toggles.
std::string boundLVar(const Binding& b) {
    for (const auto& a : b.onPress)
        if ((a.kind == ActionKind::LVarSet || a.kind == ActionKind::LVarToggle) && !a.name.empty()) return a.name;
    return {};
}
// The binding writes a command, not the light's state: "INI_MASTER_WARNING_COMMAND"
bool isCommand(const std::string& v) {
    auto ends = [&](const char* s) { const std::string t(s); return v.size() > t.size() && v.compare(v.size() - t.size(), t.size(), t) == 0; };
    return ends("_COMMAND") || ends("_CMD");
}
// "A32NX_OVHD_APU_START_PB_IS_ON" -> "A32NX_OVHD_APU_START_PB": the push button's other variables start the same way;
// "INI_MASTER_WARNING_COMMAND" -> "INI_MASTER_WARNING"
std::string variableStem(const std::string& v) {
    if (isCommand(v)) return v.substr(0, v.rfind('_'));
    const size_t pb = v.rfind("_PB");
    if (pb != std::string::npos) return v.substr(0, pb + 3);
    const size_t is = v.rfind("_IS_");
    return is == std::string::npos ? v : v.substr(0, is);
}
bool editColour(const char* id, uint8_t& r, uint8_t& g, uint8_t& b) {
    float c[3] = {r / 255.f, g / 255.f, b / 255.f};
    if (!ImGui::ColorEdit3(id, c, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_InputRGB)) return false;
    r = static_cast<uint8_t>(std::lround(std::clamp(c[0], 0.f, 1.f) * 255));
    g = static_cast<uint8_t>(std::lround(std::clamp(c[1], 0.f, 1.f) * 255));
    b = static_cast<uint8_t>(std::lround(std::clamp(c[2], 0.f, 1.f) * 255));
    return true;
}
}  // namespace

// Dynamic lights: the active profile's binding on each lit key, and the light it gets (a preset of states, each with a colour).
void Ui::drawLightsDynamic(const LightDevice& dev, const std::string& key, bool usable) {
    Profile& prof = ctx_.settings.ensureActive();
    const float fs = ImGui::GetFontSize(), sp = ImGui::GetStyle().ItemSpacing.x;
    const bool running = ctx_.lights->running(key);
    const auto st = ctx_.bridge.status();
    const bool simUp = st.state == sim::ConnState::Connected;

    // the binding on each key (the first one, as the lights use it)
    std::vector<int> bindingOf(dev.keys.size(), -1);
    for (size_t i = 0; i < prof.bindings.size(); ++i) {
        int k = -1;
        const LightDevice* d = ctx_.lightKeyFor(prof.bindings[i], k);
        if (d && d->vendor == dev.vendor && d->product == dev.product && k >= 0 && bindingOf[static_cast<size_t>(k)] < 0) bindingOf[static_cast<size_t>(k)] = static_cast<int>(i);
    }
    const bool anyLight = std::any_of(bindingOf.begin(), bindingOf.end(), [&](int b) { return b >= 0 && prof.bindings[static_cast<size_t>(b)].light; });

    // the profile, whether the lights run, the switch
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Profile");
    ImGui::SameLine();
    ImGui::TextUnformatted(prof.name.c_str());
    ImGui::SameLine(0, fs * 1.5f);
    if (running) ImGui::TextColored(kGreen, "Running");
    else if (!ctx_.settings.dynamicLights) ImGui::TextDisabled("Off");
    else if (!anyLight && prof.lightProfile.empty()) ImGui::TextDisabled("No lights set");
    else if (!simUp) ImGui::TextDisabled("Waiting for the sim");
    else if (st.mobiflight != sim::ModuleState::Detected) ImGui::TextColored(kYellow, "Needs MobiFlight");
    else ImGui::TextDisabled("Starting");
    ImGui::SameLine(0, fs * 1.5f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Dynamic lights");
    ImGui::SameLine();
    if (toggleSwitch("##dynamic_lights", &ctx_.settings.dynamicLights)) {
        ctx_.markDirty();
        ctx_.pushLights();
    }
    // the colours of every other LED while this profile flies: a light profile, else the device's saved colours
    if (!lightProfilesLoaded_) {
        lightProfiles_ = loadLightProfiles();
        lightProfilesLoaded_ = true;
    }
    fieldLabel("Colours");
    ImGui::SetNextItemWidth(fs * 16);
    if (ImGui::BeginCombo("##profile_colours", prof.lightProfile.empty() ? "Saved colours" : prof.lightProfile.c_str())) {
        if (ImGui::Selectable("Saved colours", prof.lightProfile.empty())) {
            prof.lightProfile.clear();
            ctx_.markDirty();
            ctx_.pushLights();
        }
        for (const auto& lp : lightProfiles_) {
            if (lp.device != key) continue;
            if (ImGui::Selectable(lp.name.c_str(), prof.lightProfile == lp.name)) {
                prof.lightProfile = lp.name;
                ctx_.markDirty();
                ctx_.pushLights();
            }
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Shown live while this profile flies; profiles are made on the Colours tab");

    // the picture: what the device shows now (the dynamic lights' colours, else its saved ones)
    const auto shown = ctx_.lights->shown(key);
    const std::vector<LightRgb>* saved = lightStoredColors(key, dev.normalState);
    auto colorOf = [&](int id) -> std::optional<LightRgb> {
        for (size_t i = 0; i < dev.leds.size(); ++i) {
            if (dev.leds[i].id != id) continue;
            if (i < shown.size() && shown[i]) return shown[i];
            if (saved && i < saved->size()) return (*saved)[i];
        }
        return std::nullopt;
    };
    const float avail = ImGui::GetContentRegionAvail().x;
    const float availH = ImGui::GetContentRegionAvail().y - ImGui::GetStyle().WindowPadding.y;
    const float picW = std::max(fs * 12, std::min({avail * 0.38f, fs * 40 * dev.aspect, std::max(fs * 16, availH) * dev.aspect}));
    const float picH = picW / dev.aspect;
    const int before = lightSelected_;
    drawLightPicture(dev, colorOf, picW, picH);
    if (lightSelected_ != before)  // a click on a key picks it
        for (size_t k = 0; k < dev.keys.size(); ++k)
            if (dev.keys[k].led == lightSelected_) lightDynKey_ = static_cast<int>(k);

    ImGui::SameLine();
    ImGui::BeginChild("lights_dynamic", ImVec2(0, picH), false);
    // the keys and their bindings
    lightDynKey_ = std::clamp(lightDynKey_, 0, static_cast<int>(dev.keys.size()) - 1);
    if (ImGui::BeginTable("dyn_keys", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("Key", ImGuiTableColumnFlags_WidthFixed, fs * 2.5f);
        ImGui::TableSetupColumn("Binding", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Light", ImGuiTableColumnFlags_WidthStretch);
        for (size_t k = 0; k < dev.keys.size(); ++k) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::PushID(static_cast<int>(k));
            const int bi = bindingOf[k];
            if (ImGui::Selectable(dev.keys[k].name.c_str(), lightDynKey_ == static_cast<int>(k), ImGuiSelectableFlags_SpanAllColumns)) {
                lightDynKey_ = static_cast<int>(k);
                lightSelected_ = dev.keys[k].led;
            }
            ImGui::TableNextColumn();
            if (bi < 0) {
                ImGui::TextDisabled("No binding");
            } else {
                const Binding& b = prof.bindings[static_cast<size_t>(bi)];
                const std::string label = !b.label.empty() ? b.label : !b.onPress.empty() ? b.onPress.front().describe() : std::string("(no action)");
                ImGui::TextUnformatted(label.c_str());
            }
            ImGui::TableNextColumn();
            if (bi >= 0) {
                const Binding& b = prof.bindings[static_cast<size_t>(bi)];
                const char* preset = "None";
                for (const auto& p : lightPresets())
                    if (b.light && b.light->preset == p.id) preset = p.label;
                if (b.light && std::string(preset) == "None") preset = "Custom";
                ImGui::TextDisabled("%s", preset);
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    // the light of the key picked
    ImGui::SeparatorText(dev.keys[static_cast<size_t>(lightDynKey_)].name.c_str());
    const int bi = bindingOf[static_cast<size_t>(lightDynKey_)];
    if (bi < 0) {
        ImGui::TextDisabled("Bind this key on the Bindings page to give it a light");
        ImGui::EndChild();
        return;
    }
    Binding& b = prof.bindings[static_cast<size_t>(bi)];
    if (lightDynBinding_ != bi || !lightDynDirty_) {
        lightDynEdit_ = b.light;
        lightDynBinding_ = bi;
        lightDynDirty_ = false;
    }
    const std::string bound = boundLVar(b);
    fieldLabel("Binding");
    if (bound.empty()) ImGui::TextColored(kYellow, "Sets no L: variable: give ON a variable");
    else codeText(("L:" + bound).c_str());

    // the variables the aircraft's catalog knows (and the sim reported), for suggestions
    const Catalog* cat = ctx_.catalogs.forAircraft(prof.aircraft);
    if (cat != lightKnownCatalog_ || (cat && cat->revision != lightKnownRev_)) {  // built once per catalog revision, not every frame
        lightKnownCatalog_ = cat;
        lightKnownRev_ = cat ? cat->revision : ~0u;
        lightKnown_.clear();
        std::set<std::string> seen;
        if (cat)
            for (const auto& e : cat->entries)
                if (e.kind == "lvar" && !e.name.empty() && seen.insert(e.name).second) lightKnown_.push_back(e.name);
    }
    const std::vector<std::string>& known = lightKnown_;
    const std::string stem = variableStem(bound);
    auto guess = [&](const std::string& state) -> std::string {  // AVAIL -> <stem>_IS_AVAILABLE when the aircraft has it
        if (stem.empty()) return {};
        for (const char* suffix : state == "AVAIL" ? std::vector<const char*>{"_IS_AVAILABLE", "_AVAIL"} : state == "FAULT" ? std::vector<const char*>{"_HAS_FAULT", "_FAULT"} : std::vector<const char*>{})
            if (std::find(known.begin(), known.end(), stem + suffix) != known.end()) return stem + suffix;
        return {};
    };

    // the preset
    fieldLabel("Light");
    const char* current = "None";
    for (const auto& p : lightPresets())
        if (lightDynEdit_ && lightDynEdit_->preset == p.id) current = p.label;
    ImGui::SetNextItemWidth(fs * 20);
    if (ImGui::BeginCombo("##preset", current)) {
        if (ImGui::Selectable("None", !lightDynEdit_)) {
            lightDynEdit_.reset();
            lightDynDirty_ = true;
        }
        for (const auto& p : lightPresets()) {
            if (!ImGui::Selectable(p.label, lightDynEdit_ && lightDynEdit_->preset == p.id)) continue;
            BindingLight l;
            l.preset = p.id;
            for (const auto& s : p.states) {
                BindingLightState ls;
                ls.name = s.name;
                ls.invert = s.invert;
                ls.variable = s.bound ? std::string() : guess(s.name);
                if (s.bound && isCommand(bound)) {  // the light's own variable, the captain's side first ("INI_MASTER_WARNING_CAPT_TOP")
                    for (const auto& v : known)
                        if (v != bound && v.rfind(stem, 0) == 0 && (ls.variable.empty() || (v.find("CAPT") != std::string::npos && ls.variable.find("CAPT") == std::string::npos)))
                            ls.variable = v;
                }
                if (const LightSwatch* sw = lightSwatch(s.colour)) ls.r = sw->r, ls.g = sw->g, ls.b = sw->b;
                l.states.push_back(ls);
            }
            lightDynEdit_ = l;
            lightDynDirty_ = true;
        }
        ImGui::EndCombo();
    }

    if (lightDynEdit_) {
        BindingLight& l = *lightDynEdit_;
        const bool canShow = usable && !running && saved;  // a state shown on the device for a moment
        if (ImGui::BeginTable("dyn_states", 5, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_BordersInnerH)) {
            ImGui::TableSetupColumn("State");
            ImGui::TableSetupColumn("Variable", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Colour");
            ImGui::TableSetupColumn("Brightness");
            ImGui::TableSetupColumn("Now");
            ImGui::TableHeadersRow();
            for (size_t i = 0; i < l.states.size(); ++i) {
                BindingLightState& s = l.states[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::BeginDisabled(!canShow);
                if (ImGui::ColorButton("##chip", ImVec4(s.r / 255.f, s.g / 255.f, s.b / 255.f, 1.f), ImGuiColorEditFlags_NoTooltip)) {
                    for (size_t li = 0; li < dev.leds.size(); ++li)
                        if (dev.leds[li].id == dev.keys[static_cast<size_t>(lightDynKey_)].led)
                            lightChip_ = {key, li, {s.r, s.g, s.b, s.level}, std::chrono::steady_clock::now() + std::chrono::milliseconds(1500)};
                }
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Show on the device for a moment (not while the lights run)");
                ImGui::SameLine();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(s.name.c_str());
                ImGui::TableNextColumn();
                const bool isBound = s.variable.empty() && i + 1 == l.states.size() && !bound.empty();
                ImGui::SetNextItemWidth(-ImGui::GetFrameHeight() - sp);
                if (ImGui::InputTextWithHint("##var", isBound ? "From the binding" : "L: variable, (A:...) code or B: event", &s.variable)) lightDynDirty_ = true;
                ImGui::SameLine(0, sp / 2);
                if (ImGui::ArrowButton("##sugg", ImGuiDir_Down)) ImGui::OpenPopup("suggestions");
                if (ImGui::BeginPopup("suggestions")) {
                    int n = 0;
                    if (!bound.empty() && ImGui::Selectable("From the binding")) {
                        s.variable.clear();
                        lightDynDirty_ = true;
                    }
                    for (const auto& v : known) {
                        if (!stem.empty() && v.rfind(stem, 0) != 0) continue;
                        if (++n > 20) break;
                        if (ImGui::Selectable(v.c_str())) {
                            s.variable = v;
                            lightDynDirty_ = true;
                        }
                    }
                    if (n == 0 && bound.empty()) ImGui::TextDisabled("Type the variable");
                    ImGui::EndPopup();
                }
                ImGui::TableNextColumn();
                const char* group = "";
                for (const auto& sw : lightPalette()) {
                    if (std::string(group) != sw.group) {
                        if (*group) ImGui::SameLine(0, sp * 1.5f);
                        group = sw.group;
                    } else {
                        ImGui::SameLine(0, 2);
                    }
                    const bool on = s.r == sw.r && s.g == sw.g && s.b == sw.b;
                    const std::string id = std::string("##") + sw.group + sw.name;
                    if (on) ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1, 1, 1, 1));
                    if (ImGui::ColorButton(id.c_str(), ImVec4(sw.r / 255.f, sw.g / 255.f, sw.b / 255.f, 1.f), on ? ImGuiColorEditFlags_None : ImGuiColorEditFlags_NoBorder,
                                           ImVec2(ImGui::GetFrameHeight() * 0.8f, ImGui::GetFrameHeight() * 0.8f))) {
                        s.r = sw.r, s.g = sw.g, s.b = sw.b;
                        lightDynDirty_ = true;
                    }
                    if (on) ImGui::PopStyleColor();
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s %s", sw.group, sw.name);
                }
                ImGui::SameLine(0, sp * 1.5f);
                if (editColour("##custom", s.r, s.g, s.b)) lightDynDirty_ = true;
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Custom");
                ImGui::TableNextColumn();
                int pct = percentOf(s.level);
                if (percentField("level", &pct, fs * 6)) {
                    s.level = static_cast<uint8_t>(valueOf(pct));
                    lightDynDirty_ = true;
                }
                ImGui::TableNextColumn();
                const std::string var = s.variable.empty() ? bound : s.variable;
                const auto v = running && !var.empty() ? (var.rfind("B:", 0) == 0 ? ctx_.bridge.inputEventValue(var) : ctx_.bridge.lvarValue(var)) : std::nullopt;
                if (v) ImGui::Text("%g", *v);
                else ImGui::TextDisabled("--");
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        fieldLabel("Otherwise");
        if (segmented("otherwise", {{"off", "Off"}, {"saved", "Saved colour"}, {"colour", "Colour"}}, l.otherwise)) lightDynDirty_ = true;
        if (l.otherwise == "colour") {
            ImGui::SameLine();
            if (editColour("##other", l.r, l.g, l.b)) lightDynDirty_ = true;
        }
    }

    // Save puts the light in the binding (and the profile file); Discard goes back to it
    const bool changed = lightDynDirty_ && lightDynEdit_ != b.light;
    ImGui::BeginDisabled(!changed);
    if (ImGui::Button("Save", ImVec2(fs * 9, 0))) {
        b.light = lightDynEdit_;
        lightDynDirty_ = false;
        ctx_.markDirty();
        ctx_.pushProfileToEngine();
    }
    ImGui::SameLine();
    if (ImGui::Button("Discard", ImVec2(fs * 9, 0))) {
        lightDynEdit_ = b.light;
        lightDynDirty_ = false;
    }
    ImGui::EndDisabled();
    ImGui::EndChild();
    updateLightLive(dev, key, usable);  // a state shown for a moment
}

}  // namespace lr::app

namespace lr::app {
namespace {
const char* const kPatternIds[] = {"steady", "breathing", "strobe_single", "strobe", "beacon", "fast_flash", "stall_airbus", "warning_airbus"};
const char* const kPatternNames[] = {"Steady", "Breathing", "Strobe (single)", "Strobe (double)", "Beacon", "Fast flash", "Stall (Airbus)", "Master warning (Airbus)"};
constexpr int kPatterns = 8;
// Conditions to add: the sim's standard ones, then some aircraft's own (their variables read 0 in other aircraft)
const LevelLightRule kLevelPresets[] = {
    {true, "Stall warning", kStallWarningCode, "stall_airbus", 100},
    {true, "Overspeed", "(A:OVERSPEED WARNING, Bool)", "warning_airbus", 100},
    {true, "Strobes", "(A:LIGHT STROBE, Bool)", "strobe_single", 100},
    {true, "Beacon", "(A:LIGHT BEACON, Bool)", "beacon", 100},
    {true, "Landing lights", "(A:LIGHT LANDING, Bool)", "steady", 100},
    {true, "Taxi lights", "(A:LIGHT TAXI, Bool)", "steady", 70},
    {true, "Nav lights", "(A:LIGHT NAV, Bool)", "steady", 40},
    {true, "Master warning (A32NX)", "A32NX_MASTER_WARNING", "warning_airbus", 100},
    {true, "Master caution (A32NX)", "A32NX_MASTER_CAUTION", "breathing", 100},
    {true, "Master warning (iniBuilds)", "INI_MASTER_WARNING_CAPT_TOP", "warning_airbus", 100},
    {true, "Master caution (iniBuilds)", "INI_MASTER_CAUTION_CAPT_TOP", "breathing", 100},
};
}  // namespace

// The stick's light: conditions checked from the top, each with a pattern and a level; for every profile, or one profile.
void Ui::drawLightsLevel(const LightDevice* dev, const std::string& key) {
    Profile& prof = ctx_.settings.ensureActive();
    const bool x52 = key == kX52LightsKey;
    // the X52's LEDs are on or off (06a3:0255); levels on the Pro (libx52)
    const bool onOff = x52 && !(ctx_.desktop && ctx_.desktop->x52().status().deviceOpen && x52::isPro(ctx_.desktop->x52().status().productId));
    const float fs = ImGui::GetFontSize();
    const std::string editKey = key + "|" + prof.name;
    if (lightLevelKey_ != editKey || !lightLevelDirty_) {  // load what is in use
        auto own = prof.levelLights.find(key);
        auto all = ctx_.settings.levelLights.find(key);
        lightLevelScope_ = own != prof.levelLights.end() ? 1 : 0;
        lightLevelEdit_ = own != prof.levelLights.end() ? own->second : all != ctx_.settings.levelLights.end() ? all->second : x52 ? defaultX52LevelLights() : defaultLevelLights();
        lightLevelKey_ = editKey;
        lightLevelDirty_ = false;
    }
    LevelLights& l = lightLevelEdit_;

    // the profile, whether it runs, what it shows now
    std::string why;
    const int now = ctx_.lights->levelNow(key, &why);
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Profile");
    ImGui::SameLine();
    ImGui::TextUnformatted(prof.name.c_str());
    ImGui::SameLine(0, fs * 1.5f);
    if (now >= 0) ImGui::TextColored(kGreen, "Running: %s, %d%%", why.c_str(), percentOf(now));
    else if (!ctx_.settings.dynamicLights) ImGui::TextDisabled("Off");
    else ImGui::TextDisabled("Waiting for the sim");
    ImGui::SameLine(0, fs * 1.5f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Dynamic lights");
    ImGui::SameLine();
    if (toggleSwitch("##dynamic_lights", &ctx_.settings.dynamicLights)) {
        ctx_.markDirty();
        ctx_.pushLights();
    }
    fieldLabel("Applies to");
    if (segmented("scope", {"All profiles", "This profile"}, lightLevelScope_)) lightLevelDirty_ = true;
    // the stick's own breathing light animates the same light: say so when it is on
    if (dev && lightsRead_ && lightsRead_->key == key)
        for (size_t i = 0; i < dev->settings.size() && i < lightsRead_->settings.size(); ++i)
            if (dev->settings[i].kind == "off_on" && dev->settings[i].name.find("reath") != std::string::npos && lightsRead_->settings[i] == 0) {
                ImGui::SameLine(0, fs * 1.5f);
                ImGui::TextColored(kYellow, "Breathing light is on: it can hide the patterns (Settings tab)");
            }

    // the conditions
    ImGui::SeparatorText("Conditions");
    int move = -1, dir = 0, remove = -1;
    if (ImGui::BeginTable("level_rules", 6, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.f);
        ImGui::TableSetupColumn("Variable", ImGuiTableColumnFlags_WidthStretch, 1.8f);
        ImGui::TableSetupColumn("Pattern", ImGuiTableColumnFlags_WidthFixed, fs * 11);
        ImGui::TableSetupColumn("Brightness", ImGuiTableColumnFlags_WidthFixed, fs * 15);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableHeadersRow();
        for (size_t i = 0; i < l.rules.size(); ++i) {
            LevelLightRule& r = l.rules[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            if (now >= 0 && why == r.name) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ImGui::GetColorU32(withAlpha(kAccent, 0.15f)));
            ImGui::TableNextColumn();
            if (ImGui::Checkbox("##on", &r.on)) lightLevelDirty_ = true;
            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::InputText("##name", &r.name)) lightLevelDirty_ = true;
            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::InputTextWithHint("##var", "(A:...) or an L: variable", &r.variable)) lightLevelDirty_ = true;
            if (ImGui::IsItemHovered() && !r.variable.empty() && r.variable.front() != '(') ImGui::SetTooltip("An aircraft's own variable: it reads 0 in other aircraft");
            ImGui::TableNextColumn();
            int pat = 0;
            for (int k = 0; k < kPatterns; ++k)
                if (r.pattern == kPatternIds[k]) pat = k;
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::Combo("##pattern", &pat, kPatternNames, kPatterns)) {
                r.pattern = kPatternIds[pat];
                lightLevelDirty_ = true;
            }
            if (x52 && ImGui::IsItemHovered()) ImGui::SetTooltip("Plays on the i and hat LEDs");
            ImGui::TableNextColumn();
            if (onOff) {
                bool lit = r.level > 0;
                if (ImGui::Checkbox("On##level", &lit)) {
                    r.level = lit ? 100 : 0;
                    lightLevelDirty_ = true;
                }
            } else if (percentField("level", &r.level, fs * 6)) {
                lightLevelDirty_ = true;
            }
            ImGui::TableNextColumn();
            if (ImGui::ArrowButton("##up", ImGuiDir_Up)) move = static_cast<int>(i), dir = -1;
            ImGui::SameLine(0, 2);
            if (ImGui::ArrowButton("##down", ImGuiDir_Down)) move = static_cast<int>(i), dir = 1;
            ImGui::SameLine(0, 2);
            if (ImGui::SmallButton("x")) remove = static_cast<int>(i);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (move >= 0 && move + dir >= 0 && move + dir < static_cast<int>(l.rules.size())) {
        std::swap(l.rules[static_cast<size_t>(move)], l.rules[static_cast<size_t>(move + dir)]);
        lightLevelDirty_ = true;
    }
    if (remove >= 0) {
        l.rules.erase(l.rules.begin() + remove);
        lightLevelDirty_ = true;
    }
    ImGui::BeginDisabled(l.rules.size() >= 16);
    if (ImGui::Button("Add condition")) {
        l.rules.push_back({true, "Condition", "", "steady", 100});
        lightLevelDirty_ = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("From preset")) ImGui::OpenPopup("level_presets");
    ImGui::EndDisabled();
    if (ImGui::BeginPopup("level_presets")) {
        for (const auto& pr : kLevelPresets)
            if (ImGui::Selectable(pr.name.c_str())) {
                l.rules.push_back(pr);
                lightLevelDirty_ = true;
            }
        if (x52 && ImGui::Selectable("Autopilot off (airborne)")) {
            l.rules.push_back({true, "Autopilot off (airborne)", kX52ApOffCode, "beacon", 100});
            lightLevelDirty_ = true;
        }
        ImGui::EndPopup();
    }

    // when no condition is true, and the panel lights
    ImGui::SeparatorText("Otherwise");
    fieldLabel("Light");
    if (segmented("otherwise", {{"off", "Off"}, {"steady", "Steady"}}, l.otherwise)) lightLevelDirty_ = true;
    if (l.otherwise == "steady" && !onOff) {
        ImGui::SameLine();
        if (percentField("other", &l.otherLevel, fs * 10)) lightLevelDirty_ = true;
    }
    if (!onOff) {
        fieldLabel("Follow panel lights");
        if (toggleSwitch("##follow_panel", &l.followPanel)) lightLevelDirty_ = true;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip(x52 ? "Dim the LEDs with the panel lights"
                                  : "While the panel lights are on, every level follows their brightness; alerts (fast flash, stall, master warning) stay at full brightness");
        if (l.followPanel) {
            ImGui::SameLine(0, fs * 1.5f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("Lowest");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(fs * 6.5f);
            if (ImGui::InputInt("##lowest", &l.lowest, 5, 10)) {
                l.lowest = std::clamp(l.lowest, 0, 100);
                lightLevelDirty_ = true;
            }
            ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
            ImGui::TextUnformatted("%");
        }
    }

    // strobes as real anticollision lights: 40 to 100 flashes a minute
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Strobe rate");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(fs * 6.5f);
        if (ImGui::InputInt("##strobe_rate", &l.strobeRate, 5, 10)) {
            l.strobeRate = std::clamp(l.strobeRate, 40, 100);
            lightLevelDirty_ = true;
        }
        ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
        ImGui::TextUnformatted("/min");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("40 to 100 flashes a minute, as anticollision lights (14 CFR 25.1401)");
    }

    // Save: into the settings (every profile) or this profile; Discard: back to what is in use
    ImGui::Spacing();
    ImGui::BeginDisabled(!lightLevelDirty_);
    if (ImGui::Button("Save", ImVec2(fs * 9, 0))) {
        if (lightLevelScope_ == 1) {
            prof.levelLights[key] = l;
        } else {
            prof.levelLights.erase(key);
            ctx_.settings.levelLights[key] = l;
        }
        lightLevelDirty_ = false;
        ctx_.markDirty();
        ctx_.pushProfileToEngine();
    }
    ImGui::SameLine();
    if (ImGui::Button("Discard", ImVec2(fs * 9, 0))) lightLevelDirty_ = false;
    ImGui::EndDisabled();
}

}  // namespace lr::app
