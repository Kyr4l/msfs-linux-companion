// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The hand-written catalogs of aircraft whose controls come from the sim (data/asobo_cj4_catalog.json): every event the
// sim reported is covered, behaviours turn into the actions that were checked on the real aircraft, and nothing claims
// more than was tried.
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <tuple>
#include <string>

#include <nlohmann/json.hpp>

#include "app/Catalog.hpp"

using namespace lr::app;

static int failures = 0;
#define CHECK(cond)                                                                         \
    do {                                                                                    \
        if (!(cond)) { std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; } \
    } while (0)

static const CatalogEntry* find(const Catalog& c, const std::string& name, const std::string& behavior) {
    for (const auto& e : c.entries)
        if (e.name == name && (behavior.empty() || e.behavior == behavior)) return &e;
    return nullptr;
}

int main(int argc, char** argv) {
    const std::string root = argc > 1 ? argv[1] : ".";
    Catalog cj4;
    std::string err;
    if (!cj4.load(root + "/data/asobo_cj4_catalog.json", err)) { std::printf("cannot load the CJ4 catalog: %s\n", err.c_str()); return 1; }
    CHECK(cj4.aircraft == "Asobo_CJ4");

    // every event the sim reported has at least one entry
    {
        std::ifstream in(root + "/tools/aircraft_rules/asobo_cj4_events.json");
        nlohmann::json j;
        in >> j;
        std::set<std::string> have;
        for (const auto& e : cj4.entries) have.insert(e.name);
        size_t missing = 0;
        for (const auto& n : j["input_events"]) if (!have.count(n.get<std::string>())) { std::printf("  no entry for %s\n", n.get<std::string>().c_str()); ++missing; }
        CHECK(missing == 0);
        CHECK(j["input_events"].size() == 431);  // 309 from MSFS 2020 + 122 that only MSFS 2024 reports
    }

    // MSFS 2024: the renamed switches have their own, checked entries, and the 2020 ones say what replaces them
    {
        const auto* av = find(cj4, "ELECTRICAL_SWITCH_AVIONICS_BUS", "latched");
        CHECK(av && av->verified && av->positions == 3 && av->note.find("MSFS 2024") != std::string::npos);
        const auto* ldg = find(cj4, "LIGHTING_LANDING_0", "latched");
        CHECK(ldg && ldg->verified);
        const auto* bat = find(cj4, "ELECTRICAL_SWITCH_BATTERY_MASTER", "latched");
        CHECK(bat && bat->verified && bat->positions == 3 && bat->note.find("EMER") != std::string::npos);  // told apart by the battery current (2026-11-26)
        for (const char* n : {"ELECTRICAL_Battery_1", "ELECTRICAL_Avionics_Bus_1", "LIGHTING_LANDING_1", "FUEL_Crossfeed_1"}) {
            const auto* e = find(cj4, n, "");
            CHECK(e && e->remark.rfind("MSFS 2020 only; in MSFS 2024 use ", 0) == 0);
        }
        const auto* std1 = find(cj4, "AUTOPILOT_Baro_1_STD", "press");
        CHECK(std1 && std1->verified && std1->note.find("XMLVAR_Baro1_ForcedToSTD") != std::string::npos);
        // the fire bottles and the engine fire lights must warn before anyone binds them
        for (const char* n : {"CJ4_AVIONICS_PUSH_PILOT_LFIREBOTTLEARMEDLIGHT", "CJ4_AVIONICS_PUSH_PILOT_LENGINEFIRELIGHT"}) {
            const auto* e = find(cj4, n, "press");
            CHECK(e && !e->verified && e->note.rfind("DANGER", 0) == 0);
        }
    }

    // rotary knobs: one click per event, +1 / -1
    {
        const auto* up = find(cj4, "AUTOPILOT_Heading", "knob_up");
        const auto* down = find(cj4, "AUTOPILOT_Heading", "knob_down");
        CHECK(up && down);
        if (up && down) {
            CHECK(up->toAction().kind == lr::app::ActionKind::InputEvent && up->toAction().value == 1);
            CHECK(down->toAction().value == -1);
            CHECK(up->isIncDec() && down->isIncDec());
            CHECK(up->verified && down->verified);
        }
    }
    // trims: the handler acts on >= 2 (up) and <= 0 (down); 1 does nothing, so the plain +1 / -1 would not work
    for (const char* n : {"HANDLING_ElevatorTrim_YOKE", "HANDLING_AileronsTrim_1", "HANDLING_RudderTrim_1"}) {
        const auto* up = find(cj4, n, "knob_up");
        const auto* down = find(cj4, n, "knob_down");
        CHECK(up && down);
        if (up && down) {
            CHECK(up->toAction().value >= 2);
            CHECK(down->toAction().value <= 0);
            CHECK(up->verified && down->verified);
        }
    }
    // push buttons that toggle on every event: ONE event on press, nothing on release (a release would toggle again)
    for (const char* n : {"AUTOPILOT_AP_1", "AUTOPILOT_YD_Button", "AUTOPILOT_FD_1_Mode", "AUTOPILOT_Heading_Mode", "AUTOPILOT_VS_Mode"}) {
        const auto* e = find(cj4, n, "press");
        CHECK(e != nullptr);
        if (e) {
            const Action a = e->toAction();
            CHECK(a.kind == lr::app::ActionKind::InputEvent && a.value == 1);
            CHECK(e->verified);
        }
    }
    // latched switches flip / cycle by reading the state
    {
        const auto* nav = find(cj4, "LIGHTING_NAV_1", "latched");
        CHECK(nav && nav->toAction().kind == lr::app::ActionKind::InputEventToggle && nav->toAction().value == 2 && nav->verified);
        const auto* av = find(cj4, "ELECTRICAL_Avionics_Bus_1", "latched");
        CHECK(av && av->positions == 3 && av->toAction().value == 3);
    }
    // brightness knobs are levels with a range for axes
    {
        const auto* pot = find(cj4, "LIGHTING_POTENTIOMETER_15", "level");
        CHECK(pot && pot->hasAxisRange && pot->axisMin == 0 && pot->axisMax == 100 && pot->verified);
    }

    // honesty: a verified entry says what was seen; a guess says it is a guess; unknown behaviours explain themselves
    std::map<std::string, int> perPanel;
    for (const auto& e : cj4.entries) {
        ++perPanel[e.panel];
        CHECK(!e.function.empty());
        CHECK(e.kind == "input_event");
        if (e.verified) CHECK(e.note.rfind("Verified on a CJ4", 0) == 0);
        else CHECK(!e.note.empty());
        if (e.behavior.empty()) CHECK(!e.note.empty());
    }
    CHECK(perPanel.size() >= 10);
    // controls that did not behave must not be offered as something they are not
    {
        const auto* thr = find(cj4, "ENGINE_Throttle_1", "");
        const auto* panel = find(cj4, "LIGHTING_PANEL_1", "");
        CHECK(thr && thr->behavior.empty() && !thr->verified && thr->note.find("THROTTLE1_SET") != std::string::npos);
        CHECK(panel && panel->behavior.empty() && !panel->verified);
    }
    // flaps and spoilers are 0..16384 axes: fixed positions are "set to this value", the axis entry carries the range
    {
        auto levels = [&](const char* name) {
            std::map<double, bool> v;
            bool axis = false;
            for (const auto& e : cj4.entries)
                if (e.name == name && e.behavior == "level") {
                    CHECK(e.verified);
                    if (e.hasAxisRange) { axis = e.axisMin == 0 && e.axisMax == 16384; }
                    else v[e.toAction().value] = true;
                }
            return std::make_pair(v, axis);
        };
        const auto flaps = levels("HANDLING_Flaps");
        CHECK(flaps.first.size() == 3 && flaps.first.count(0) && flaps.first.count(8192) && flaps.first.count(16384) && flaps.second);
        const auto spoilers = levels("HANDLING_Spoilers");
        CHECK(spoilers.first.size() == 2 && spoilers.first.count(0) && spoilers.first.count(16384) && spoilers.second);
        const auto brake = levels("LANDING_GEAR_ParkingBrake");
        CHECK(brake.first.size() == 2 && brake.first.count(0) && brake.first.count(100));
    }
    // the electrical switches: verified, set-value (0 = ON), cycled by reading the state
    for (const char* n : {"ELECTRICAL_Battery_1", "ELECTRICAL_Alternator_1", "ELECTRICAL_Alternator_2", "ENGINE_Starter_1", "FUEL_RunStop_2"}) {
        const auto* e = find(cj4, n, "latched");
        CHECK(e && e->verified && e->toAction().kind == lr::app::ActionKind::InputEventToggle);
    }
    {
        const auto* av = find(cj4, "ELECTRICAL_Avionics_Bus_1", "latched");
        CHECK(av && av->verified && av->positions == 3);
        const auto* alt = find(cj4, "ELECTRICAL_Alternator_1", "latched");
        CHECK(alt && alt->note.find("MASTER ALTERNATOR") != std::string::npos);  // the variable that really follows the control
    }

    // ---- the F/A-18E
    {
        Catalog fa;
        if (!fa.load(root + "/data/asobo_fa18e_catalog.json", err)) { std::printf("cannot load the F/A-18E catalog: %s\n", err.c_str()); return 1; }
        CHECK(fa.aircraft == "Asobo_FA18E");
        std::ifstream in(root + "/tools/aircraft_rules/asobo_fa18e_events.json");
        nlohmann::json j;
        in >> j;
        std::set<std::string> have;
        for (const auto& e : fa.entries) have.insert(e.name);
        size_t missing = 0;
        for (const auto& n : j["input_events"]) if (!have.count(n.get<std::string>())) { std::printf("  no entry for %s\n", n.get<std::string>().c_str()); ++missing; }
        CHECK(missing == 0 && j["input_events"].size() == 142);
        for (const auto& e : fa.entries) {
            CHECK(e.kind == "input_event" && !e.function.empty());
            if (e.verified) CHECK(e.note.rfind("Verified on an F/A-18E", 0) == 0);
            else CHECK(!e.note.empty());
        }
        // the crank switch: 0 = left, 1 = centre, 2 = right
        std::set<double> crank;
        for (const auto& e : fa.entries)
            if (e.name == "ENGINE_Starter_Ignition_1" && e.behavior == "level" && e.verified) crank.insert(e.toAction().value);
        CHECK(crank == std::set<double>({0, 1, 2}));
        // the throttle is a fraction, with the idle value that really lights the engine
        const CatalogEntry* idle = nullptr;
        for (const auto& e : fa.entries)
            if (e.name == "ENGINE_Throttle_2" && e.function == "Throttle 2: idle") idle = &e;
        CHECK(idle && idle->verified && idle->toAction().value > 0 && idle->toAction().value < 0.5);  // 0 would change nothing from lever 0
        // the polarity differs from the CJ4: strobes, engine anti-ice and windshield de-ice are inverted, the battery is not
        for (const char* n : {"LIGHTING_STROBE_1", "DEICE_Engine_1", "DEICE_Windshield_1"}) {
            const auto* e = find(fa, n, "latched");
            CHECK(e && e->verified && e->note.find("INVERTED") != std::string::npos);
        }
        const auto* batt = find(fa, "ELECTRICAL_Battery_1", "latched");
        CHECK(batt && batt->verified && batt->note.find("set 1 = ON") != std::string::npos);
        // what could not be understood must not be offered with a behaviour
        // the cut-off and the afterburner were worked out from the sim's throttle template and run on the aircraft: they say what they need
        for (const char* n : {"ENGINE_Throttle_1_STOP", "ENGINE_Throttle_2_STOP"}) {
            const auto* e = find(fa, n, "latched");
            CHECK(e && e->verified && e->note.find("exactly 0") != std::string::npos && e->note.find("FUELSYSTEM VALVE SWITCH") != std::string::npos);
        }
        for (const char* n : {"ENGINE_Throttle_1_Afterburner", "ENGINE_Throttle_2_Afterburner"}) {
            const auto* e = find(fa, n, "latched");
            CHECK(e && e->verified && e->note.find("XMLVAR_LastAB") != std::string::npos);
        }
        for (const char* n : {"LANDING_GEAR_Parking_Brake", "HANDLING_Spoilers", "LANDING_GEAR_Gear"}) {
            const auto* e = find(fa, n, "");
            CHECK(e && !e->verified);
        }
        const auto* brake = find(fa, "LANDING_GEAR_Parking_Brake", "");
        CHECK(brake && brake->behavior.empty());
        // 20 pushbuttons on each of the three display units
        size_t push = 0;
        for (const auto& e : fa.entries) push += e.name.rfind("AS04F_DDI_Push_", 0) == 0;
        CHECK(push == 60);
    }

    // ---- the Spirit of St. Louis: built from the cockpit model and the sim's own checklist, nothing claimed as tried
    {
        Catalog sp;
        if (!sp.load(root + "/data/microsoft_spirit_of_stlouis_catalog.json", err)) { std::printf("cannot load the Spirit catalog: %s\n", err.c_str()); return 1; }
        CHECK(sp.aircraft == "Microsoft_Spirit_of_StLouis" && sp.curated && sp.axisControls);
        std::ifstream in(root + "/tools/aircraft_rules/microsoft_spirit_of_stlouis_events.json");
        nlohmann::json j;
        in >> j;
        std::set<std::string> have;
        for (const auto& e : sp.entries) have.insert(e.name);
        size_t missing = 0;
        for (const auto& n : j["input_events"]) if (!have.count(n.get<std::string>())) { std::printf("  no entry for %s\n", n.get<std::string>().c_str()); ++missing; }
        CHECK(missing == 0 && j["input_events"].size() == 19);
        for (const auto& e : sp.entries) {
            CHECK(!e.function.empty() && !e.note.empty());
            CHECK(!e.verified);  // nothing was tried through the program yet; the notes say where each entry comes from
        }
        // the throttle and mixture the sim's own checklist drives: 0 .. 16383, as levels with a range and as fixed positions
        for (const char* n : {"THROTTLE1_SET", "MIXTURE1_SET"}) {
            bool axis = false, zero = false, full = false;
            for (const auto& e : sp.entries)
                if (e.kind == "sim_event" && e.name == n) {
                    if (e.hasAxisRange) axis = e.axisMin == 0 && e.axisMax == 16383;
                    else if (e.hasValue && e.value == 0) zero = true;
                    else if (e.hasValue && e.value == 16383) full = true;
                }
            CHECK(axis && zero && full);
        }
        // a fuel valve is opened by FUELSYSTEM_VALVE_OPEN with its number as the parameter, six valves, open and close
        for (const char* verb : {"FUELSYSTEM_VALVE_OPEN", "FUELSYSTEM_VALVE_CLOSE"}) {
            std::set<double> valves;
            for (const auto& e : sp.entries)
                if (e.kind == "sim_event" && e.name == verb && e.hasValue) {
                    CHECK(e.toAction().kind == lr::app::ActionKind::SimEvent && e.toAction().value == e.value);
                    valves.insert(e.value);
                }
            CHECK(valves == std::set<double>({1, 2, 3, 4, 5, 6}));
        }
        // the magneto switch cycles its four positions
        const auto* mag = find(sp, "ENGINE_Magneto_1", "latched");
        CHECK(mag && mag->positions == 4 && mag->toAction().value == 4);
        // the other controls of the cockpit exist too: hand prop, primer, periscope lever
        CHECK(find(sp, "TOGGLE_STARTER1", "press") && find(sp, "TOGGLE_PRIMER", "press") && find(sp, "NYP_Periscope_anim_handle_percent", ""));
        // a refresh adds the axis events every aircraft has (brakes, surfaces ...) without the standard events, and keeps the aircraft's own entries
        CatalogSet set;
        Catalog std_;
        std_.aircraft = kStandardCatalogId;
        set.addShipped(std_);
        set.addShipped(sp);
        const size_t before = set.find("Microsoft_Spirit_of_StLouis")->entries.size();
        set.refreshStandard();
        const Catalog* withAxes = set.find("Microsoft_Spirit_of_StLouis");
        CHECK(withAxes->entries.size() > before);
        bool brake = false, rudder = false, std_event = false;
        size_t throttle1 = 0;
        for (const auto& e : withAxes->entries) {
            brake |= e.kind == "sim_event" && e.name == "AXIS_LEFT_BRAKE_SET" && e.hasAxisRange;
            rudder |= e.kind == "sim_event" && e.name == "AXIS_RUDDER_SET" && e.hasAxisRange;
            std_event |= e.standard && !e.hasAxisRange && e.section.rfind("Common: ", 0) != 0;
            throttle1 += e.kind == "sim_event" && e.name == "THROTTLE1_SET";
        }
        CHECK(brake && rudder && !std_event);
        bool baroStd = false;
        for (const auto& e : withAxes->entries) baroStd |= e.name == "BAROMETRIC_STD_PRESSURE";
        CHECK(baroStd);  // the altimeter buttons come with the axis controls
        CHECK(throttle1 == 3);  // the aircraft's own three entries, not duplicated by the axis list
    }

    // ---- the Cessna 400 Corvalis TT: events from the companion's live cache of MSFS 2024, labels from the names, the aircraft's tooltips and
    // the public G1000 NXi sources; nothing claimed as tried
    {
        Catalog c4;
        if (!c4.load(root + "/data/microsoft_c400_corvalis_catalog.json", err)) { std::printf("cannot load the C400 catalog: %s\n", err.c_str()); return 1; }
        CHECK(c4.aircraft == "Microsoft_C400_Corvalis" && c4.curated && c4.axisControls);
        std::ifstream in(root + "/tools/aircraft_rules/microsoft_c400_corvalis_events.json");
        nlohmann::json j;
        in >> j;
        std::set<std::string> have;
        for (const auto& e : c4.entries) have.insert(e.name);
        size_t missing = 0;
        for (const auto& n : j["input_events"]) if (!have.count(n.get<std::string>())) { std::printf("  no entry for %s\n", n.get<std::string>().c_str()); ++missing; }
        CHECK(missing == 0 && j["input_events"].size() == 302);
        for (const auto& e : c4.entries) CHECK(!e.function.empty() && !e.note.empty() && !e.verified);
        const auto* key = find(c4, "ENGINE_MAGNETO", "latched");
        CHECK(key && key->positions == 5);  // OFF, R, L, BOTH, START
        const auto* fuel = find(c4, "FUEL_SELECTOR", "latched");
        CHECK(fuel && fuel->positions == 3);
        CHECK(find(c4, "AS1000_SOFTKEY_12_MFD", "press") && find(c4, "AS1000_FMS_UPPER_PFD", "knob_up") && find(c4, "BREAKER_PFD", "latched"));
    }

    // ---- the Cirrus Vision Jet G2: the event list is what the running MSFS 2024 reported; labels come from the aircraft's tooltips,
    // its own checklist and the public G3000 sources, nothing claimed as tried
    {
        Catalog sf;
        if (!sf.load(root + "/data/microsoft_sf50_catalog.json", err)) { std::printf("cannot load the SF50 catalog: %s\n", err.c_str()); return 1; }
        CHECK(sf.aircraft == "Microsoft_SF50" && sf.curated && sf.axisControls);
        std::ifstream in(root + "/tools/aircraft_rules/microsoft_sf50_events.json");
        nlohmann::json j;
        in >> j;
        std::set<std::string> have;
        for (const auto& e : sf.entries) have.insert(e.name);
        size_t missing = 0;
        for (const auto& n : j["input_events"]) if (!have.count(n.get<std::string>())) { std::printf("  no entry for %s\n", n.get<std::string>().c_str()); ++missing; }
        CHECK(missing == 0 && j["input_events"].size() == 141);
        size_t verified = 0;
        for (const auto& e : sf.entries) {
            CHECK(!e.function.empty() && !e.note.empty());
            if (e.verified) { ++verified; CHECK(e.note.rfind("Tried on MSFS 2024", 0) == 0); }  // the probe of 2026-11-23, on the ground
        }
        CHECK(verified >= 30);
        const auto* fd = find(sf, "AUTOPILOT_FD_1_MODE", "latched");
        CHECK(fd && fd->verified);  // holds 0 or 1: it toggles, a plain press would only ever set it
        // the switches the sim's checklist names flip between their positions
        for (const char* n : {"SF50_ELECTRICAL_BATTERY_1_SWITCH", "SF50_ELECTRICAL_GEN_2_SWITCH", "SF50_PRESSURIZATION_SWITCH_AIR_BLEED", "SF50_ENGINE_RUN_KNOB"}) {
            const auto* e = find(sf, n, "latched");
            CHECK(e && e->toAction().kind == lr::app::ActionKind::InputEventToggle && e->toAction().value == 2);
        }
        const auto* fuel = find(sf, "SF50_FUEL_CONTROL_KNOB", "latched");
        CHECK(fuel && fuel->positions == 3 && fuel->toAction().value == 3);  // LEFT / AUTO / RIGHT
        const auto* flaps = find(sf, "SF50_HANDLING_FLAP_SELECTOR", "latched");
        CHECK(flaps && flaps->positions == 3);  // UP / 50% / 100%
        // the touch controller knobs of the three GTCs: the sign of the value picks the direction (public G3000 behaviour file)
        for (int n = 1; n <= 3; ++n) {
            const std::string knob = "AS3000_TSC_" + std::to_string(n) + "_FREQUENCY_KNOB_KHZ";
            const auto* up = find(sf, knob, "knob_up");
            const auto* down = find(sf, knob, "knob_down");
            CHECK(up && down && up->toAction().value == 1 && down->toAction().value == -1 && up->isIncDec());
            for (const char* key : {"SOFTKEY_1", "SOFTKEY_2", "SOFTKEY_3", "FREQUENCY_SWAP", "MULTIFUNCTION_KNOB_BUTTON"})
                CHECK(find(sf, "AS3000_TSC_" + std::to_string(n) + "_" + key, "press"));
        }
        // controls that can hurt carry a warning in their note and are not offered as an ordinary press or toggle
        const auto* caps = find(sf, "SF50_CAPS_HANDLE", "");
        CHECK(caps && caps->behavior.empty() && caps->note.find("DANGER") == 0);
        const auto* safeReturn = find(sf, "SF50_SAFE_RETURN_ACTIVATE_BUTTON", "press");
        CHECK(safeReturn && safeReturn->note.find("WARNING") == 0);
        // what the management tablet sets: an L: variable per option, the K: event of the GPU button
        const auto* chocks = find(sf, "SF50_Chocks_Enabled", "");
        CHECK(chocks && chocks->kind == "lvar" && chocks->toAction().kind == lr::app::ActionKind::LVarToggle);
        size_t states = 0;
        for (const auto& e : sf.entries)
            if (e.kind == "lvar" && e.name == "SF50_Management_Status_Type" && e.hasValue) {
                CHECK(e.toAction().kind == lr::app::ActionKind::LVarSet && e.toAction().value == e.value);
                states += e.value >= 1 && e.value <= 3;
            }
        CHECK(states == 3);
        const auto* gpu = find(sf, "TOGGLE_EXTERNAL_POWER", "press");
        CHECK(gpu && gpu->kind == "sim_event" && gpu->toAction().kind == lr::app::ActionKind::SimEvent);
        // a refresh adds the ranged axis events (thrust lever, brakes, surfaces) next to the aircraft's own entries
        CatalogSet set;
        Catalog std_;
        std_.aircraft = kStandardCatalogId;
        set.addShipped(std_);
        set.addShipped(sf);
        const size_t before = set.find("Microsoft_SF50")->entries.size();
        set.refreshStandard();
        const Catalog* withAxes = set.find("Microsoft_SF50");
        CHECK(withAxes->entries.size() > before);
        bool thrustAxis = false;
        for (const auto& e : withAxes->entries) thrustAxis |= e.kind == "sim_event" && e.name == "THROTTLE1_AXIS_SET_EX1" && e.hasAxisRange;
        CHECK(thrustAxis);
    }

    // ---- the Guimbal Cabri G2 (a helicopter): the event list is what the running MSFS 2024 reported; labels come from the aircraft's tooltips and
    // checklist wording and from the Asobo behaviour files of the install; the engine, rotor, fuel and light controls were checked live on 2026-11-26
    {
        Catalog cab;
        if (!cab.load(root + "/data/asobo_cabri_g2_catalog.json", err)) { std::printf("cannot load the Cabri catalog: %s\n", err.c_str()); return 1; }
        CHECK(cab.aircraft == "Asobo_Cabri_G2" && cab.curated && cab.axisControls);
        std::ifstream in(root + "/tools/aircraft_rules/asobo_cabri_g2_events.json");
        nlohmann::json j;
        in >> j;
        std::set<std::string> have;
        for (const auto& e : cab.entries) have.insert(e.name);
        size_t missing = 0;
        for (const auto& n : j["input_events"]) if (!have.count(n.get<std::string>())) { std::printf("  no entry for %s\n", n.get<std::string>().c_str()); ++missing; }
        CHECK(missing == 0 && j["input_events"].size() == 97);
        size_t verified = 0;
        for (const auto& e : cab.entries) {
            CHECK(!e.function.empty() && !e.note.empty());
            verified += e.verified;
        }
        CHECK(verified >= 20);
        for (const char* n : {"ENGINE_MASTER", "FUEL_VALVE", "ROTOR_CLUTCH", "COMMON_ROTOR_CLUTCH_COVER", "ENGINE_STARTER"}) {
            const auto* e = find(cab, n, "latched");
            CHECK(e && e->verified);
        }
        CHECK(!find(cab, "AS_21_MODE", "latched")->verified);  // the radios were not tried
        // the switches the sim's checklist names flip between their positions
        for (const char* n : {"ENGINE_PLASMA", "ENGINE_MAGNETO", "ENGINE_GOVERNOR", "ROTOR_CLUTCH", "ELECTRICAL_ALTERNATOR", "FUEL_VALVE", "BREAKER_BREAKER_PFD"}) {
            const auto* e = find(cab, n, "latched");
            CHECK(e && e->toAction().kind == lr::app::ActionKind::InputEventToggle && e->toAction().value == 2);
        }
        const auto* carb = find(cab, "DEICE_CARB_HEAT", "latched");
        CHECK(carb && carb->positions == 3 && carb->toAction().value == 3);  // COLD / AUTO / HOT
        const auto* xpdr = find(cab, "AS_21_MODE", "latched");
        CHECK(xpdr && xpdr->positions == 5);  // OFF / STBY / GRND / ON / ALT (AS21.xml)
        // the radio knobs: the sign of the value picks the direction (AS650.xml)
        const auto* mhz = find(cab, "AS_650_FREQ_MHZ", "knob_up");
        CHECK(mhz && mhz->toAction().value == 1 && find(cab, "AS_650_FREQ_MHZ", "knob_down")->toAction().value == -1);
        // the levers take 0 to 1 (checked live)
        for (const char* n : {"ROTOR_COLLECTIVE", "ROTOR_BRAKE", "ENGINE_THROTTLE", "ENGINE_MIXTURE"}) {
            const auto* e = find(cab, n, "level");
            CHECK(e && e->verified && e->hasAxisRange && e->axisMin == 0 && e->axisMax == 1);
        }
        // the sim's own helicopter trim and autostart events
        for (const char* n : {"ROTOR_LATERAL_TRIM_INC", "ROTOR_TRIM_RESET", "ENGINE_AUTO_START"}) {
            const auto* e = find(cab, n, "press");
            CHECK(e && e->kind == "sim_event" && e->toAction().kind == lr::app::ActionKind::SimEvent);
        }
        const auto* cover = find(cab, "XMLVAR_ROTORCRAFT_Clutch_Cover_Opened", "");
        CHECK(cover && cover->kind == "lvar" && cover->toAction().kind == lr::app::ActionKind::LVarToggle);
        // a refresh adds the ranged axis events: the helicopter axes next to the aircraft's own entries
        CatalogSet set;
        Catalog std_;
        std_.aircraft = kStandardCatalogId;
        set.addShipped(std_);
        set.addShipped(cab);
        set.refreshStandard();
        const Catalog* withAxes = set.find("Asobo_Cabri_G2");
        size_t heli = 0;
        for (const auto& e : withAxes->entries)
            if (e.kind == "sim_event" && e.hasAxisRange && e.axisMin == -16383 && e.axisMax == 16383 &&
                (e.name == "AXIS_COLLECTIVE_SET" || e.name == "AXIS_CYCLIC_LONGITUDINAL_SET" || e.name == "AXIS_CYCLIC_LATERAL_SET" || e.name == "AXIS_TAIL_ROTOR_SET"))
                ++heli;
        CHECK(heli == 4);
    }

    // ---- the H125, the UH-1H and the S-64F Air-Crane (MSFS 2024 helicopters): every event of the sim's list has an entry; the engine, rotor and power controls
    // checked live on 2026-11-26 are verified, the rest is labelled from the names and says so
    for (const auto& [file, events, id, count] : std::vector<std::tuple<std::string, std::string, std::string, size_t>>{
             {"asobo_h125_catalog.json", "asobo_h125_events.json", "Asobo_H125", 207}, {"microsoft_uh1h_catalog.json", "microsoft_uh1h_events.json", "Microsoft_UH1H", 83},
             {"blackbirdsims_s64f_catalog.json", "blackbirdsims_s64f_events.json", "blackbirdsims_s64f", 472}}) {
        Catalog c;
        if (!c.load(root + "/data/" + file, err)) { std::printf("cannot load %s: %s\n", file.c_str(), err.c_str()); return 1; }
        CHECK(c.aircraft == id && c.curated && c.axisControls);
        std::ifstream in(root + "/tools/aircraft_rules/" + events);
        nlohmann::json j;
        in >> j;
        std::set<std::string> have;
        size_t verified = 0;
        for (const auto& e : c.entries) {
            have.insert(e.name);
            CHECK(!e.function.empty() && !e.note.empty());
            verified += e.verified;
        }
        size_t missing = 0;
        for (const auto& n : j["input_events"]) missing += !have.count(n.get<std::string>());
        CHECK(missing == 0 && j["input_events"].size() == count);
        CHECK(verified >= 6);
    }
    {
        Catalog h;
        CHECK(h.load(root + "/data/asobo_h125_catalog.json", err));
        const auto* twist = find(h, "ENGINE_THROTTLE_TWIST", "latched");
        CHECK(twist && twist->verified);  // IDLE / FLIGHT
        const auto* bat = find(h, "ELECTRICAL_BATTERY", "latched");
        CHECK(bat && bat->verified && bat->positions == 3);  // 1 OFF / 2 ON
        Catalog u;
        CHECK(u.load(root + "/data/microsoft_uh1h_catalog.json", err));
        const auto* thr = find(u, "HELICOPTER_ENGINE_THROTTLE_1", "level");
        CHECK(thr && thr->verified && thr->hasAxisRange && thr->axisMax == 1);
    }

    // ---- the iniBuilds A320neo V2 of MSFS 2024: its cockpit is driven by INI_* L: variables, calculator code and standard events;
    // what was checked on the aircraft says so, the HubHop presets do not claim anything
    {
        Catalog a;
        if (!a.load(root + "/data/microsoft_a320neo_catalog.json", err)) { std::printf("cannot load the A320neo catalog: %s\n", err.c_str()); return 1; }
        CHECK(a.aircraft == "microsoft-a320neo" && a.curated && a.axisControls && a.standardEvents);
        auto byFunction = [&](const std::string& section, const std::string& function) -> const CatalogEntry* {
            for (const auto& e : a.entries)
                if (e.section == section && e.function == function) return &e;
            return nullptr;
        };
        for (const auto& e : a.entries) {
            CHECK(!e.function.empty() && !e.note.empty());
            if (e.note.rfind("From the MobiFlight HubHop presets for", 0) == 0) CHECK(!e.verified);
        }
        const auto* arm = byFunction("Speed brake", "Ground spoilers ARM: toggle");
        CHECK(arm && arm->verified && arm->toAction().kind == lr::app::ActionKind::CalcCode);
        const auto* disarm = byFunction("Speed brake", "Ground spoilers ARM: off");
        CHECK(disarm && disarm->toAction().kind == lr::app::ActionKind::SimEvent && disarm->toAction().name == "SPOILERS_ARM_SET" && disarm->toAction().value == 0);
        const auto* alt = byFunction("FCU", "ALT 100/1000: toggle");
        CHECK(alt && alt->verified && alt->toAction().name == "1 (>L:INI_FCU_ALTITUDE_MODE_COMMAND)");
        // the engine masters are the cockpit switches (L:INI_MIXTURE_RATIOn_HANDLE), not the sim's mixture: lean stops the engine
        // without moving the switch (checked in flight, 2026-11-06)
        const auto* off1 = byFunction("Engines", "ENG 1 MASTER: off");
        const auto* off2 = byFunction("Engines", "ENG 2 MASTER: off");
        const auto* tog1 = byFunction("Engines", "ENG 1 MASTER: toggle");
        CHECK(off1 && off1->toAction().kind == lr::app::ActionKind::LVarSet && off1->toAction().name == "INI_MIXTURE_RATIO1_HANDLE" &&
              off1->toAction().value == 0 && off1->verified);
        CHECK(off2 && off2->toAction().name == "INI_MIXTURE_RATIO2_HANDLE" && off2->toAction().value == 0);
        CHECK(tog1 && tog1->toAction().kind == lr::app::ActionKind::LVarToggle);
        const auto* lean1 = byFunction("Sim mixture (hidden)", "Mixture 1: lean");
        CHECK(lean1 && lean1->toAction().name == "MIXTURE1_LEAN" && !lean1->verified);
        // autobrake: a value per button, not a toggle
        const auto* lo = byFunction("Autobrake", "AUTO BRK: LO");
        CHECK(lo && lo->toAction().kind == lr::app::ActionKind::LVarSet && lo->toAction().value == 1);
        const auto* off = byFunction("Autobrake", "AUTO BRK: off");
        CHECK(off && off->toAction().kind == lr::app::ActionKind::LVarSet && off->toAction().value == 0);
        // landing lights: the switch position is the input event value (0 ON, 1 OFF, 2 RETRACT)
        const auto* retract = byFunction("Exterior lights", "LAND L: RETRACT");
        CHECK(retract && retract->toAction().kind == lr::app::ActionKind::InputEvent && retract->toAction().value == 2);
        const auto* on = byFunction("Exterior lights", "LAND R: ON");
        CHECK(on && on->toAction().name == "AIRLINER_LT_LDG_R" && on->toAction().value == 0);
        // both baro knobs in one entry: one action per side
        const auto* both = byFunction("EFIS both sides", "Baro: up (both)");
        CHECK(both && both->toActions().size() == 2);
        const auto* bleed = byFunction("APU", "APU BLEED: toggle");
        CHECK(bleed && bleed->toAction().kind == lr::app::ActionKind::LVarToggle && bleed->verified);
        // a curated catalog with "standard_events" also gets the standard events (gear, parking brake ...)
        CatalogSet set;
        Catalog std_;
        std_.aircraft = kStandardCatalogId;
        CatalogEntry gear;
        gear.kind = "sim_event";
        gear.api = gear.name = "GEAR_UP";
        gear.function = "Gear up";
        gear.standard = true;
        std_.entries.push_back(gear);
        set.addShipped(std_);
        set.addShipped(a);
        set.refreshStandard();
        bool hasGear = false;
        for (const auto& e : set.find("microsoft-a320neo")->entries) hasGear |= e.name == "GEAR_UP" && e.standard;
        CHECK(hasGear);
    }

    // ---- the iniBuilds A400M of MSFS 2024: 751 cockpit input events labelled from its tooltips, plus the L: variables it shares with the
    // A320neo V2; only what was tried on the aircraft may claim to be verified
    {
        Catalog a;
        if (!a.load(root + "/data/a400m_catalog.json", err)) { std::printf("cannot load the A400M catalog: %s\n", err.c_str()); return 1; }
        CHECK(a.aircraft == "a400m" && a.curated && a.axisControls && a.standardEvents);
        std::set<std::string> labels, events;
        for (const auto& e : a.entries) {
            CHECK(!e.function.empty() && !e.note.empty());
            // only what was checked on the aircraft: the landing lights and the ground spoiler arm
            if (e.verified) CHECK(e.name == "INSTRUMENT_OVH_LDG_LIGHT_IE_ID" || e.name == "A400M_GND_SPOILER");
            CHECK(labels.insert(e.panel + "/" + e.section + "/" + e.function).second);  // every label names one entry
            if (e.kind == "input_event") events.insert(e.name);
        }
        CHECK(events.size() == 751);
        auto byFunction = [&](const std::string& section, const std::string& function) -> const CatalogEntry* {
            for (const auto& e : a.entries)
                if (e.section == section && e.function == function) return &e;
            return nullptr;
        };
        // a named switch position is the value of the input event (.1 RUN .2 FTHR .3 OFF = 0 / 1 / 2)
        const auto* fthr = byFunction("Engine masters", "ENG 3 MASTER: FTHR (start)");
        CHECK(fthr && fthr->toAction().kind == lr::app::ActionKind::InputEvent && fthr->toAction().name == "AIRLINER_ENG3_CUTOFF" && fthr->toAction().value == 1);
        const auto* ign = byFunction("Engines", "ENG START: IGN START");
        CHECK(ign && ign->toAction().name == "AIRLINER_ENG_START" && ign->toAction().value == 2);
        const auto* ldg = byFunction("Exterior lights", "LANDING LIGHTS: ON");
        CHECK(ldg && ldg->toAction().name == "INSTRUMENT_OVH_LDG_LIGHT_IE_ID" && ldg->toAction().value == 1);
        // a switch without named positions is a toggle, a push button sends one event
        const auto* apu = byFunction("APU", "APU MASTER");
        CHECK(apu && apu->toAction().kind == lr::app::ActionKind::InputEventToggle);
        const auto* athr = byFunction("FCU", "AP ATHR");
        CHECK(athr && athr->toAction().kind == lr::app::ActionKind::InputEvent && athr->toAction().value == 1);
        const auto* spd = byFunction("FCU", "SPEED SELECTOR KNOB: down");
        CHECK(spd && spd->toAction().value == -1);
        // the shared iniBuilds variables
        const auto* hi = byFunction("Autobrake", "AUTO BRK: HI/RTO (L:)");
        CHECK(hi && hi->toAction().kind == lr::app::ActionKind::LVarSet && hi->toAction().value == 3);
        const auto* bleed = byFunction("Air", "APU BLEED: toggle (L:)");
        CHECK(bleed && bleed->toAction().kind == lr::app::ActionKind::LVarToggle);
        // the ground spoiler arm is the L: variable the cockpit button writes, not the cockpit event (which resets itself)
        const auto* gs = byFunction("Flight controls", "GND SPOILERS ARM: toggle");
        CHECK(gs && gs->verified && gs->toAction().kind == lr::app::ActionKind::LVarToggle && gs->toAction().name == "A400M_GND_SPOILER");
        // the dangerous controls say so
        const auto* fire = byFunction("Fire", "ENG 2 FIRE handle");
        CHECK(fire && fire->note.rfind("DANGER", 0) == 0);
    }

    std::printf(failures ? "\n%d check(s) FAILED\n" : "all curated catalog checks passed\n", failures);
    return failures ? 1 : 0;
}
