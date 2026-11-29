// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The lights of a device, described by a file of its own (data/*_lights.json) so a device is added, or corrected, by sharing one
// file: how its stored colours are read, its LEDs, its lighting states, and a drawing of where each LED shows; settings it stores
// (read only), and lights whose brightness can be set live (the light command only: it lasts until the device is unplugged and is
// never saved to the device).
#include <cstdint>
#include <string>
#include <vector>

namespace lr::app {

struct LightRgb {
    uint8_t r = 0, g = 0, b = 0, level = 0;  // level: the LED's brightness, 0..255
};
struct LightLed {
    int id = 0;
    std::string name;
    bool guess = false;  // which part it lights is not confirmed yet
};
struct LightPart {          // something drawn on the device picture
    std::string text;       // printed on it
    std::string shape;      // key, label, tag, knob, lever, toggle, rocker
    float x = 0, y = 0, w = 0, h = 0;  // 0..1 of the picture
    int textLed = 0, barLed = 0;       // the LED that colours its text, and the one of its bar (keys); 0: none
    bool vertical = false;             // a label written upwards
    bool small = false;                // a label in smaller letters
};
struct LightState {
    std::string name;
    uint32_t offset = 0;  // where its colours are stored
};
struct LightSetting {  // a value the device stores, read with the read command (Winwing opcode 0x05) only
    std::string name;
    std::string kind;     // "percent" (0..255), "on_off" (0 = off), "off_on" (0 = on), "key_axis" (1 key, 2 axis, 3 both)
    int device = 0, family = 0;
    uint32_t offset = 0;  // the 4-byte word that holds it
    int byte = 0;         // which byte of that word, 0..3
    bool save = false;    // the page may save it to the device (lights only: "percent", "on_off", "off_on"); checked on the device first
};
struct LightLevel {       // a light whose brightness is set live (Winwing SET_LEDX, opcode 0x49)
    std::string name;
    std::string setting;  // the stored setting it starts from ("" for none)
    int device = 0, family = 0, index = 0;
};
struct LightKey {     // a button whose light the device can colour: B1 = joystick button 1, its bar = LED 10
    std::string name;
    int button = 0;   // the button's number on the device, from 1 (the Bindings page's "Btn N")
    int led = 0;      // the LED id (leds[].id)
};
struct LightDevice {
    std::string file, name, driver;
    uint16_t vendor = 0, product = 0;
    int device = 0, family = 0;  // winwing: the controller that stores the colours
    float aspect = 1.5f;         // the picture's width / height
    bool saveColors = false;     // the stored colours may be saved to the device (opcode 0x06, checked on the device: see WinwingHid)
    uint32_t checkEnd = 0;       // a colour save reads the whole stored area 0..checkEnd before and after (0: only around the words)
    std::vector<uint32_t> counters;  // words in that area the device changes by itself (a plug-in counter), left out of the check
    bool liveColors = false;     // colours can be shown live (Winwing light mode 3 and report 0xF0): the editor previews on the device
    size_t normalState = 0;      // the state the device shows when nothing is edited
    std::vector<LightState> states;
    std::vector<LightLed> leds;
    std::vector<LightPart> parts;
    std::vector<LightSetting> settings;
    std::vector<LightLevel> levels;
    std::vector<LightKey> keys;  // buttons with a light of their own: dynamic lights follow their bindings
};

// Dynamic light presets: the states of a cockpit light, first checked first. A state with `bound` reads the variable the binding sets.
struct LightPresetState {
    const char* name;
    const char* colour;  // a palette name
    bool bound = false;
    bool invert = false;
};
struct LightPreset {
    const char* id;
    const char* label;
    std::vector<LightPresetState> states;
};
const std::vector<LightPreset>& lightPresets();
// Cockpit colours as an RGB LED shows them best (an LED has no amber of its own: amber is red with a little green).
struct LightSwatch {
    const char* group;  // "Airbus", "Boeing"
    const char* name;
    uint8_t r, g, b;
};
const std::vector<LightSwatch>& lightPalette();
const LightSwatch* lightSwatch(const char* name);

bool parseLightDevice(const std::string& text, LightDevice& out, std::string& err);
std::vector<LightDevice> loadLightDevices();  // every data/*_lights.json; a broken file is logged and left out
// The colours of one state from the bytes stored at its offset: red, green, blue, level for each LED in turn.
std::vector<LightRgb> decodeLightState(const LightDevice& d, const std::vector<uint8_t>& bytes);
// A stored value as the page shows it: "50%", "On", "Off", "Key", "Axis", "Both"; "?" for a value the kind does not know.
std::string describeLightSetting(const LightSetting& s, int value);
// The 4 bytes stored for one LED, and where: the state's offset plus 4 per LED, in the order of the file.
uint32_t lightLedOffset(const LightDevice& d, size_t state, size_t led);

// A light profile: the colours of every state of one device, kept on this PC (light-profiles.json in the config folder) to put
// back on the device later.
struct LightProfile {
    std::string name;
    std::string device;                         // "4098:b970"
    std::vector<std::vector<LightRgb>> states;  // per state, per LED, in the order of the device file
};
bool parseLightProfiles(const std::string& text, std::vector<LightProfile>& out, std::string& err);
std::string lightProfilesJson(const std::vector<LightProfile>& profiles);
std::vector<LightProfile> loadLightProfiles();
bool saveLightProfiles(const std::vector<LightProfile>& profiles, std::string& err);
constexpr size_t kMaxLightProfiles = 100;

}  // namespace lr::app
