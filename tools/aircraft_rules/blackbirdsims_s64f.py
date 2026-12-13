# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Kyr4l
"""Rules that label the controls of the Erickson S-64F Air-Crane (Blackbird Simulations / Microsoft, MSFS 2024; build_aircraft_catalog.py).

The helicopter has 472 cockpit input events (B:). The engine, APP (auxiliary power plant), electrical, fuel and rotor controls were checked on
the running helicopter on 2026-12-13 (MSFS 2024, parked: the sim's autostart recorded event by event, a shutdown and a restart by hand); those
entries are marked verified and say what was read back. Names and switch positions come from the aircraft's language file
(microsoft-aircraft-aircrane, minimal.fsarchive, en-us.locpak: COCKPIT.TOOLTIPS.SF64F.* and CHECKLIST.SF64F.*). The other controls are labelled
from those tooltips or from their names and say so.

The aircraft's own script (html_ui, blackbirdsims-s64f/bindings/s64f-binding.js) swallows every helicopter throttle event
(AXIS_HELICOPTER_THROTTLE_SET, HELICOPTER_THROTTLE*): the engines are run by their N1 levers and fuel shut-off levers only.
"""
from common import NOT_TRIED, guess, knob, latched, level, press, readable, unknown

AIRCRAFT = "blackbirdsims_s64f"
TITLE = "Erickson S-64F Air-Crane (Blackbird Simulations)"
EVENTS_FILE = "blackbirdsims_s64f_events.json"
AXIS_CONTROLS = True  # collective, cyclic, pedals: the ranged axis events every aircraft has
SOURCES = [
    "Cockpit input events enumerated from MSFS 2024 (msfs-linux-companion --dump-controls), aircraft blackbirdsims_s64f, 2026-12-13",
    "Checked on the running helicopter, MSFS 2024, 2026-12-13 (parked; read back with the simulation variables named in each note)",
    "MSFS2024 Packages/Official2024/Steam/microsoft-aircraft-aircrane/minimal.fsarchive, en-us.locpak: the aircraft's tooltips and checklist wording",
    "microsoft-aircraft-aircrane/html_ui/html_ui.fsarchive: pages/vcockpit/instruments/blackbirdsims-s64f (bindings, EMS and tank display scripts)",
]

P_ENG = "Engines and rotor"
P_APP = "APP (auxiliary power plant)"
P_ELEC = "Electrical"
P_FUEL = "Fuel"
P_HAND = "Flight controls"
P_MISSION = "Firefighting and hoist"
P_LIGHT = "Lights"
P_RADIO = "Radio and audio"
P_INSTR = "Instruments"
P_SAFE = "Warnings and tests"
P_CABIN = "Cabin"
P_BRK = "Circuit breakers"
P_EXT = "Walkaround"
P_OTHER = "Other"
PANEL_ORDER = [P_ENG, P_APP, P_ELEC, P_FUEL, P_HAND, P_MISSION, P_LIGHT, P_RADIO, P_INSTR, P_SAFE, P_CABIN, P_BRK, P_EXT, P_OTHER]

_V = "Verified on the S-64F in MSFS 2024 (2026-12-13): "
_START = "set to 1 in the start that worked by hand (APP, then each engine with its ignition, its boost pumps and K:STARTERn_SET 1). "
VERIFIED = {
    "BB_IE_BASE_FUEL_LEVER_CUTOFF_1": _V + "1 = SHUT (the running engine 1 stopped in about 6 s), 0 = OPEN (cold and dark is 0; "
                                      "(A:GENERAL ENG FUEL VALVE:1) did not follow).",
    "BB_IE_BASE_FUEL_LEVER_CUTOFF_2": _V + "1 = SHUT (the running engine 2 stopped), 0 = OPEN (cold and dark is 0).",
    "PROCEDURE_AUTOSTART": _V + "one event starts the helicopter by the sim's own procedure: battery, inverter, avionics, APP, generators, "
                           "rectifiers, then each engine with its ignition and boost pumps, pitot heat; the APP master goes off once both engines run. "
                           "The rotor reached 100 % about 2 minutes after the event.",
    "BB_IE_BASE_ELECTRICAL_SWITCH_APUMASTER": _V + "1 = ON; with the APP fuel switch at 1 and the start hold at 1, K:APU_STARTER started the APP "
                                              "(100 % in about 18 s). 0 stops the running APP.",
    "BB_IE_BASE_ELECTRICAL_SWITCH_APUSTARTHOLD": _V + "1 = ON; it goes back to 0 by itself once the APP has started (seen twice).",
    "BB_IE_BASE_ELECTRICAL_SWITCH_APUSTARTFUEL": _V + "the sim's autostart sets 1 before the APP starts and leaves it there; the start by hand "
                                                 "used 1 too. Which of 0 and 1 is START and which is MAIN was not told apart.",
    "BB_IE_BASE_ELECTRICAL_SWITCH_IGNITION_1": _V + _START + "0 = OFF.",
    "BB_IE_BASE_ELECTRICAL_SWITCH_IGNITION_2": _V + _START + "0 = OFF.",
    "BB_IE_BASE_FUEL_SWITCH_ENG1_PUMP1": _V + _START + "The autostart switches the two pumps of an engine on with its ignition.",
    "BB_IE_BASE_FUEL_SWITCH_ENG1_PUMP2": _V + _START,
    "BB_IE_BASE_FUEL_SWITCH_ENG2_PUMP1": _V + _START,
    "BB_IE_BASE_FUEL_SWITCH_ENG2_PUMP2": _V + _START,
    "BB_IE_BASE_ELECTRICAL_SWITCH_GENERATOR_1": _V + "1 = ON ((A:GENERAL ENG MASTER ALTERNATOR:1) = 1 and the bus at 28.5 V with the engines running).",
    "BB_IE_BASE_ELECTRICAL_SWITCH_GENERATOR_2": _V + "1 = ON ((A:GENERAL ENG MASTER ALTERNATOR:2) = 1).",
    "ELECTRICAL_BATTERY_1": _V + "1 = ON ((A:ELECTRICAL MASTER BATTERY) = 1), 0 = OFF; cold and dark is 0.",
    "ELECTRICAL_AVIONICS_MASTER": _V + "1 = ON ((A:AVIONICS MASTER SWITCH) = 1); the autostart sets 1.",
    "LIGHTING_LANDING_1": _V + "1 = ON, 0 = OFF, read back with (A:LIGHT LANDING).",
    "LIGHTING_NAV_1": _V + "1 = ON, 0 = OFF, read back with (A:LIGHT NAV).",
    "LIGHTING_STROBE_1": _V + "1 = ON: (A:LIGHT STROBE) = 1 ((A:LIGHT BEACON) stays 0). Each of the three strobe switches lights the same variable.",
    "LIGHTING_STROBE_2": _V + "1 = ON: (A:LIGHT STROBE) = 1, like LIGHTING_STROBE_1.",
    "LIGHTING_STROBE_3": _V + "1 = ON: (A:LIGHT STROBE) = 1, like LIGHTING_STROBE_1.",
    "BB_IE_BASE_MISSION_SWITCH_RETTANKDROP": _V + "1 = ARMED ((L:S64F_Mission_TankArm) = 1, the tank page shows GO with water in the tank), 0 = off.",
    "BB_IE_BASE_S64_RIGHT_HYD_SNORKEL_ARM_REL_SAFE_SWITCH": _V + "1 = ARMED ((L:S64F_Mission_PondSnorkel_Armed) = 1, cold and dark). "
                                                            "0 RELEASES the pond snorkel: (L:S64F_Mission_PondSnorkel_Released) went to 1 and stayed "
                                                            "there with the switch back at 1 (writing the L: variable back to 0 undid it).",
}

_BTN_START = ("Tried on 2026-12-13 with the APP running: a press did not start the engine ((A:GENERAL ENG STARTER) stayed 0). "
              "K:STARTER1_SET 1 / K:STARTER2_SET 1 do (below).")

_SIMPLE = {
    # engines
    "BB_IE_BASE_FUEL_LEVER_CUTOFF_1": latched(P_ENG, "Fuel shut-off", "Left engine fuel shut-off (0 OPEN / 1 SHUT)"),
    "BB_IE_BASE_FUEL_LEVER_CUTOFF_2": latched(P_ENG, "Fuel shut-off", "Right engine fuel shut-off (0 OPEN / 1 SHUT)"),
    "BB_ENGINE_BUTTON_STARTER_1": press(P_ENG, "Start", "Left engine starter button", note=_BTN_START),
    "BB_ENGINE_BUTTON_STARTER_2": press(P_ENG, "Start", "Right engine starter button", note=_BTN_START),
    "BB_IE_BASE_ENGINE_LEVER_CONDITION_1_KNOB": unknown(P_ENG, "N1 levers", "Left N1 lever (SHUT OFF / GRD IDLE / FULL OPEN)",
                                                        "Tooltip \"Left Engine N1 Lever\". Values 0, 0.5, 1, 2 and -1 sent to the running engine "
                                                        "changed nothing (2026-12-13), and neither the sim's autostart nor the start by hand "
                                                        "touched it: the engines start and run with the fuel shut-off levers alone."),
    "BB_IE_BASE_ENGINE_LEVER_CONDITION_2_KNOB": unknown(P_ENG, "N1 levers", "Right N1 lever (SHUT OFF / GRD IDLE / FULL OPEN)",
                                                        "Tooltip \"Right Engine N1 Lever\". Not understood yet (see the left lever)."),
    "BB_IE_BASE_ENGINE_LEVER_CONDITION_1_PUSH": unknown(P_ENG, "N1 levers", "Left N1 lever: pull",
                                                        "Tooltip \"Pull N1 Lever\" (the lever is pulled to pass a gate). Not understood yet."),
    "BB_IE_BASE_ENGINE_LEVER_CONDITION_2_PUSH": unknown(P_ENG, "N1 levers", "Right N1 lever: pull",
                                                        "Tooltip \"Pull N1 Lever\". Not understood yet."),
    "BB_IE_BASE_ELECTRICAL_SWITCH_IGNITION_1": latched(P_ENG, "Ignition", "No. 1 ignition (0 OFF / 1 NORM)"),
    "BB_IE_BASE_ELECTRICAL_SWITCH_IGNITION_2": latched(P_ENG, "Ignition", "No. 2 ignition (0 OFF / 1 NORM)"),
    "BB_IE_BASE_S64_IGNITION_KEY_1": latched(P_ENG, "Ignition", "Ignition key", note="Tooltip \"Toggle Ignition\"; cold and dark is 1. " + NOT_TRIED),
    "BB_HANDLING_PILOT_ENG1_TRIM_PILOT_SWITCHER": unknown(P_ENG, "Engine trim", "Engine 1 trim (pilot)", "Tooltip \"Adjust Engine 1 Gov\". " + NOT_TRIED),
    "BB_HANDLING_PILOT_ENG2_TRIM_PILOT_SWITCHER": unknown(P_ENG, "Engine trim", "Engine 2 trim (pilot)", "Tooltip \"Adjust Engine 2 Gov\". " + NOT_TRIED),
    "BB_HANDLING_COPILOT_ENG1_TRIM_COPILOT_BUTTON": unknown(P_ENG, "Engine trim", "Engine 1 trim (copilot)", "Tooltip \"Adjust Engine 1 Gov\". " + NOT_TRIED),
    "BB_HANDLING_COPILOT_ENG2_TRIM_COPILOT_BTN": unknown(P_ENG, "Engine trim", "Engine 2 trim (copilot)", "Tooltip \"Adjust Engine 2 Gov\". " + NOT_TRIED),
    "BB_ROTOR_BRAKE_HANDLE": unknown(P_ENG, "Rotor brake", "Rotor brake pump handle",
                                     "Tooltip \"Click to apply rotor brake pressure\"; the sim's checklist: apply only below 30 % NR. " + NOT_TRIED),
    "BB_IE_BASE_HANDLING_SWITCH_ROTOR_BRAKE_SWITCH": latched(P_ENG, "Rotor brake", "Rotor brake pressure hold",
                                                             note="Tooltip \"Toggle to operate rotor brake pressure hold\". Tried on 2026-12-13: setting it to 1 alone did not "
                                                                  "apply the brake; it follows the sim's ROTOR_BRAKE_TOGGLE (below)."),
    "PROCEDURE_AUTOSTART": press(P_ENG, "Start", "Autostart (sim procedure)"),
    "ENGINE_COLLECTIVE_LEVER": unknown(P_HAND, "Collective", "Collective lever (cockpit event)",
                                       "Reads the collective in percent (25 to 50 seen while the pilot moved it). For a lever use the axis "
                                       "AXIS_COLLECTIVE_SET (-16383 to 16383)."),
    # APP
    "BB_IE_BASE_ELECTRICAL_SWITCH_APUMASTER": latched(P_APP, "APP", "APP master (0 OFF / 1 ON)"),
    "BB_IE_BASE_ELECTRICAL_SWITCH_APUSTARTHOLD": latched(P_APP, "APP", "APP start hold (0 OFF / 1 ON)",
                                                         note="Tooltip: holds the APP start switch on until the APP reaches 20 %. " + NOT_TRIED),
    "BB_IE_BASE_ELECTRICAL_SWITCH_APUSTARTFUEL": latched(P_APP, "APP", "APP fuel (START / MAIN)",
                                                         note="The sim's checklist: START for the start, MAIN once the APP reaches 40 %. "
                                                              "Cold and dark is 0; the autostart leaves it at 1, so 1 is likely MAIN."),
    "BB_ELECTRICAL_BUTTON_APUSTART": press(P_APP, "APP", "APP start button",
                                           note="Tried on 2026-12-13: a press (and a held press) did not start the APP. Use K:APU_STARTER."),
    "BB_ELECTRICAL_BUTTON_APUSTOP": press(P_APP, "APP", "APP stop button", note=NOT_TRIED),
    "BB_IE_BASE_ELECTRICAL_BUTTON_APP_FIRE": press(P_SAFE, "Fire", "APP fire warning (push to silence)", note=NOT_TRIED),
    "BB_APP_PTT_HIGHTEMP_PUSH": press(P_APP, "Lamps", "APP high temperature lamp (press to test)", note=NOT_TRIED),
    "BB_APP_PTT_OILPRESS_PUSH": press(P_APP, "Lamps", "APP low oil pressure lamp (press to test)", note=NOT_TRIED),
    "BB_APP_PTT_OVERSPEED_PUSH": press(P_APP, "Lamps", "APP overspeed lamp (press to test)", note=NOT_TRIED),
    # electrical
    "ELECTRICAL_BATTERY_1": latched(P_ELEC, "Power", "Battery (0 OFF / 1 ON)"),
    "ELECTRICAL_AVIONICS_MASTER": latched(P_ELEC, "Power", "Avionics master (0 OFF / 1 ON)"),
    "ELECTRICAL_EXTERNALPOWER_1": latched(P_ELEC, "Power", "External power", note=NOT_TRIED),
    "BB_IE_BASE_ELECTRICAL_SWITCH_GENERATOR_1": latched(P_ELEC, "Generators", "No. 1 generator (0 OFF / 1 ON)"),
    "BB_IE_BASE_ELECTRICAL_SWITCH_GENERATOR_2": latched(P_ELEC, "Generators", "No. 2 generator (0 OFF / 1 ON)"),
    "BB_IE_BASE_ELECTRICAL_SWITCH_RECTIFIER_1": latched(P_ELEC, "Rectifiers", "No. 1 rectifier (0 OFF / 1 ON)"),
    "BB_IE_BASE_ELECTRICAL_SWITCH_RECTIFIER_2": latched(P_ELEC, "Rectifiers", "No. 2 rectifier (0 OFF / 1 ON)"),
    "BB_IE_BASE_ELECTRICAL_SWITCH_INVERTER": latched(P_ELEC, "Inverter", "Inverter (0 OFF / 1 ON)"),
    "BB_IE_BASE_ELECTRICAL_SWITCH_FDSMASTER_1": latched(P_ELEC, "Flight director", "Flight director No. 1 power", note="Cold and dark is 1. " + NOT_TRIED),
    "BB_IE_BASE_ELECTRICAL_SWITCH_FDSMASTER_2": latched(P_ELEC, "Flight director", "Flight director No. 2 power", note="Cold and dark is 1. " + NOT_TRIED),
    "BB_IE_BASE_ELECTRICAL_SWITCH_STBYATTONOFFTEST": latched(P_ELEC, "Instruments", "Standby attitude indicator power (OFF / ON / TEST)", positions=3,
                                                             note="Cold and dark is 1. " + NOT_TRIED),
    # fuel
    "BB_IE_BASE_FUEL_SWITCH_ENG1_PUMP1": latched(P_FUEL, "Boost pumps", "Fwd fuel pump 1 (0 OFF / 1 ON)"),
    "BB_IE_BASE_FUEL_SWITCH_ENG1_PUMP2": latched(P_FUEL, "Boost pumps", "Fwd fuel pump 2 (0 OFF / 1 ON)"),
    "BB_IE_BASE_FUEL_SWITCH_ENG2_PUMP1": latched(P_FUEL, "Boost pumps", "Aft fuel pump 1 (0 OFF / 1 ON)"),
    "BB_IE_BASE_FUEL_SWITCH_ENG2_PUMP2": latched(P_FUEL, "Boost pumps", "Aft fuel pump 2 (0 OFF / 1 ON)"),
    "BB_IE_BASE_FUEL_SWITCH_AUXPUMP_1": latched(P_FUEL, "Aux tank", "Aux pump No. 1 (aux to fwd)",
                                                note="The sim's checklist: on only if the aux tank holds fuel. " + NOT_TRIED),
    "BB_IE_BASE_FUEL_SWITCH_AUXPUMP_2": latched(P_FUEL, "Aux tank", "Aux pump No. 2 (aux to aft)",
                                                note="The sim's checklist: on only if the aux tank holds fuel. " + NOT_TRIED),
    "BB_IE_BASE_FUEL_SWITCH_CROSSFEED": latched(P_FUEL, "Crossfeed", "Fuel crossfeed (CLOSE / CROSSFEED)", note=NOT_TRIED),
    "BB_IE_BASE_FUEL_SWITCH_HEATER_ENG1": latched(P_FUEL, "Fuel heaters", "Fuel heater engine 1",
                                                  note="The sim's checklist: on with FUEL TEMP LOW and ENG FUEL BYPASS lights. " + NOT_TRIED),
    "BB_IE_BASE_FUEL_SWITCH_HEATER_ENG2": latched(P_FUEL, "Fuel heaters", "Fuel heater engine 2", note=NOT_TRIED),
    "BB_FUEL_PTT_FAILENG1PUMP1_PUSH": press(P_FUEL, "Lamps", "Fwd pump 1 failure lamp (press to test)", note=NOT_TRIED),
    "BB_FUEL_PTT_FAILENG1PUMP2_PUSH": press(P_FUEL, "Lamps", "Fwd pump 2 failure lamp (press to test)", note=NOT_TRIED),
    "BB_FUEL_PTT_FAILENG2PUMP1_PUSH": press(P_FUEL, "Lamps", "Aft pump 1 failure lamp (press to test)", note=NOT_TRIED),
    "BB_FUEL_PTT_FAILENG2PUMP2_PUSH": press(P_FUEL, "Lamps", "Aft pump 2 failure lamp (press to test)", note=NOT_TRIED),
    "DEICE_ENGINE_1": latched(P_FUEL, "Anti-ice", "Engine 1 anti-ice", note=NOT_TRIED),
    "DEICE_ENGINE_2": latched(P_FUEL, "Anti-ice", "Engine 2 anti-ice", note=NOT_TRIED),
    "DEICE_PITOT_1": latched(P_FUEL, "Anti-ice", "Pitot heat (0 OFF / 1 ON)"),
    # flight controls
    "BB_HANDLING_FLIGHT_CONTROL_SERVO_SWITCH_1": latched(P_HAND, "Servos", "Flight control servo (BOTH ON / 1ST STAGE OFF / 2ND STAGE OFF)",
                                                         positions=3, note="Tooltip \"Select hydraulic stage to turn off\". " + NOT_TRIED),
    "BB_HANDLING_PILOT_TRIM_SWITCHER002": unknown(P_HAND, "Trim", "Cyclic trim (pilot)", "Tooltip \"Cyclic Trim\". " + NOT_TRIED),
    "BB_HANDLING_PILOT_TRIM_REL_BUTTON_L001": press(P_HAND, "Trim", "Cyclic trim reset (pilot)", note="Tooltip \"Press to reset trim to neutral\". " + NOT_TRIED),
    "BB_HANDLING_COPILOT_TRIM_REL_BUTTON_L": press(P_HAND, "Trim", "Cyclic trim reset (copilot)", note=NOT_TRIED),
    "BB_HANDLING_PILOT_LAND_PILOT_KNOB": unknown(P_LIGHT, "Landing light", "Landing light movement", "Tooltip \"Adjust Landing Light Position\". " + NOT_TRIED),
    "BB_IE_BASE_HANDLING_PARKING_LOCK_HANDLE": latched(P_HAND, "Ground", "Nose wheel steering lock", note="Tooltip \"Toggle Nose Wheel Steering Lock\". " + NOT_TRIED),
    "HANDLING_LATERAL_LONGITUDINAL_TRIM": unknown(P_HAND, "Trim", "Trim (lateral and longitudinal)", "Cold and dark reads 4. " + NOT_TRIED),
    "HANDLING_LATERAL_TRIM": unknown(P_HAND, "Trim", "Lateral trim", "Cold and dark reads 1. " + NOT_TRIED),
    "HANDLING_LONGITUDINAL_TRIM": unknown(P_HAND, "Trim", "Longitudinal trim", "Cold and dark reads 1. " + NOT_TRIED),
    # firefighting and hoist
    "BB_IE_BASE_MISSION_SWITCH_RETTANKDROP": latched(P_MISSION, "Retardant tank", "Arm drop doors",
                                                     note="Tooltip \"Arm Drop Doors\" (charges the nitrogen accumulators). " + NOT_TRIED),
    "BB_IE_BASE_MISSION_SWITCH_SHOCKCHARGE": latched(P_MISSION, "Retardant tank", "Shock charge", note=NOT_TRIED),
    "BB_IE_BASE_MISSION_EMERG_TANK_HANDLE": press(P_MISSION, "Retardant tank", "Retardant door charge handle",
                                                  note="Tooltip \"Pull to manually charge drop door accumulators\". " + NOT_TRIED),
    "BB_BIG_EMERGENCY_BUTTON": press(P_MISSION, "Retardant tank", "Drop doors: emergency open",
                                     note="Tooltip \"Press For Emergency Drop\" (armed by the rear handle). Drops the whole load. " + NOT_TRIED),
    "BB_ELECTRICAL_S64_PDP_RIGHT_FOAM_PUMP": press(P_MISSION, "Foam", "Foam pump relay", note="Tooltip \"Pump Selected Foam Amount Into Tank\". " + NOT_TRIED),
    "BB_IE_BASE_S64_RIGHT_HYD_SNORKEL_ARM_REL_SAFE_SWITCH": latched(P_MISSION, "Snorkel", "Hydraulic snorkel (1 ARMED / 0 RELEASE): careful"),
    "BB_MISSION_SWITCH_LWRHOOKARM": latched(P_MISSION, "Hook", "Lower hook arming", note="Tooltip \"Toggle Hook Arming Mode\". " + NOT_TRIED),
    "BB_MISSION_PTT_HOISTTEST_PUSH": press(P_MISSION, "Hoist", "Hoist cable shear test lamp", note=NOT_TRIED),
    "BB_MISC_SWITCH_PTT_HOIST_OIL_PUSH": press(P_MISSION, "Hoist", "Hoist oil temperature lamp", note=NOT_TRIED),
    "BB_MISC_SWITCH_CABLE_SHEAR_SWITCH_COVER": latched(P_MISSION, "Hoist", "Cable shear guard (rear)", note=NOT_TRIED),
    "BB_INSTRUMENT_CABLE_SHEAR_SAFE_SWITCH_COVER": latched(P_MISSION, "Hoist", "Cable shear guard (pedestal)", note=NOT_TRIED),
    # lights
    "LIGHTING_LANDING_1": latched(P_LIGHT, "Exterior", "Landing light", note=NOT_TRIED),
    "LIGHTING_NAV_1": latched(P_LIGHT, "Exterior", "Position lights", note=NOT_TRIED),
    "LIGHTING_STROBE_1": latched(P_LIGHT, "Exterior", "Anti-collision light 1", note=NOT_TRIED),
    "LIGHTING_STROBE_2": latched(P_LIGHT, "Exterior", "Anti-collision light 2", note=NOT_TRIED),
    "LIGHTING_STROBE_3": latched(P_LIGHT, "Exterior", "Anti-collision light 3", note=NOT_TRIED),
    "BB_LIGHTING_SWITCH_LANDINGCONTROLLER": unknown(P_LIGHT, "Exterior", "Landing light control",
                                                    "Tried on 2026-12-13: a set to 1 read back 0 and the landing light stayed off. Use LIGHTING_LANDING_1."),
    "BB_LIGHTING_SWITCH_CABIN_1": latched(P_LIGHT, "Interior", "Dome lights (RED / OFF / WHITE)", positions=3, note=NOT_TRIED),
    "BB_IE_BASE_LIGHTING_KNOB_PANEL_1_KNOB": level(P_LIGHT, "Instrument lights", "Panel lights 1", (0, 100), note="Cold and dark reads 100. " + NOT_TRIED),
    "BB_IE_BASE_LIGHTING_KNOB_PANEL_2_KNOB": level(P_LIGHT, "Instrument lights", "Panel lights 2", (0, 100), note="Cold and dark reads 100. " + NOT_TRIED),
    "BB_IE_BASE_LIGHTING_KNOB_PANEL_3_KNOB": level(P_LIGHT, "Instrument lights", "Panel lights 3", (0, 100), note="Cold and dark reads 100. " + NOT_TRIED),
    "BB_IE_BASE_LIGHTING_KNOB_PANEL_4_KNOB": level(P_LIGHT, "Instrument lights", "Panel lights 4", (0, 100), note="Cold and dark reads 100. " + NOT_TRIED),
    "BB_IE_BASE_LIGHTING_KNOB_PANEL_5_KNOB": level(P_LIGHT, "Instrument lights", "Panel lights 5", (0, 100), note="Cold and dark reads 100. " + NOT_TRIED),
    "BB_IE_BASE_MISC_SWITCH_PNLSXL_LTG_KNOB_KNOB": level(P_LIGHT, "Instrument lights", "Rear operator panel lights", (0, 100),
                                                        note="Cold and dark reads 100. " + NOT_TRIED),
    "BB_IE_BASE_CAUTION_SWITCH_PANELBRTDIM": latched(P_LIGHT, "Caution panel", "Caution panel brightness (BRIGHT / DIM)", note=NOT_TRIED),
    # warnings
    "BB_CAUTION_MASTER_CAUTION_BASE_LEFT_PUSH": press(P_SAFE, "Master", "Master caution (left)", note=NOT_TRIED),
    "BB_CAUTION_MASTER_CAUTION_BASE_RIGHT_PUSH": press(P_SAFE, "Master", "Master caution (right)", note=NOT_TRIED),
    "BB_CAUTION_MASTER_WARN_BASE_LEFT_PUSH": press(P_SAFE, "Master", "Master warning (left)", note=NOT_TRIED),
    "BB_CAUTION_MASTER_WARN_BASE_RIGHT_PUSH": press(P_SAFE, "Master", "Master warning (right)", note=NOT_TRIED),
    "BB_CAUTION_SWITCH_PANELTEST": latched(P_SAFE, "Tests", "Caution panel test (ANNUNCIATORS / PANEL)", positions=3, note=NOT_TRIED),
    "BB_IE_BASE_LIGHTING_WARN_ENGFIRE_L": press(P_SAFE, "Fire", "Engine 1 fire warning (push to silence)", note=NOT_TRIED),
    "BB_IE_BASE_LIGHTING_WARN_ENGFIRE_R": press(P_SAFE, "Fire", "Engine 2 fire warning (push to silence)", note=NOT_TRIED),
    "BB_IE_BASE_SAFETY_SWITCH_FIREWARNCONTTEST": latched(P_SAFE, "Fire", "Fire warning circuit test", note="Cold and dark is 1. " + NOT_TRIED),
    "BB_SAFETY_KNOB_FIREWARNIRSURV": unknown(P_SAFE, "Fire", "Fire warning test mode", "Tooltip \"Fire Warning Test Mode\". " + NOT_TRIED),
    "BB_IE_BASE_SAFETY_BUTTON_AURALMUTE": press(P_SAFE, "Audio", "Aural warning mute", note=NOT_TRIED),
    "BB_IE_BASE_SAFETY_KNOB_AUDIBLETEST_KNOB": unknown(P_SAFE, "Tests", "Audible test: engine", "Tooltip \"Select engine for audible test\". " + NOT_TRIED),
    "BB_IE_BASE_SAFETY_KNOB_AUDIBLETEST_PUSH": press(P_SAFE, "Tests", "Audible test", note=NOT_TRIED),
    "BB_IE_BASE_ELECTRICAL_SWITCH_CHIPTEST": latched(P_SAFE, "Tests", "Engine chip test", note=NOT_TRIED),
    "BB_INSTRUMENT_PTT_PUMPHYDTEMP_PUSH": press(P_SAFE, "Lamps", "Pump / hydraulic temperature lamp (press to test)", note=NOT_TRIED),
    "BB_INSTRUMENT_PTT_T5MAIN_PUSH": press(P_SAFE, "Lamps", "T5 lamp (press to test)", note=NOT_TRIED),
    "SAFETY_ELT_1": latched(P_SAFE, "ELT", "ELT", note="Cold and dark is 1. " + NOT_TRIED),
    # cabin
    "BB_IE_BASE_PASSENGER_SWITCH_ECSONOFF": latched(P_CABIN, "ECS", "ECS master", note=NOT_TRIED),
    "BB_IE_BASE_PASSENGER_SWITCH_ECSHILOW": latched(P_CABIN, "ECS", "ECS fan speed (LOW / HIGH)", note=NOT_TRIED),
    "BB_IE_BASE_PASSENGER_KNOB_ECSTEMP_KNOB": unknown(P_CABIN, "ECS", "ECS temperature", "Tooltip \"Select Temperature Setting\". " + NOT_TRIED),
    "BB_IE_BASE_MISC_SWITCH_LEFTPILOTFAN": latched(P_CABIN, "Fans", "Left pilot fan", note=NOT_TRIED),
    "BB_IE_BASE_MISC_SWITCH_PILOT2_FAN_ON_SEL": latched(P_CABIN, "Fans", "Right pilot fan", note=NOT_TRIED),
    "BB_IE_BASE_PILOT_FAN_SWITCH": latched(P_CABIN, "Fans", "Hoist operator fan", note=NOT_TRIED),
    "BB_IE_BASE_ELECTRICAL_SWITCH_WIPERHIGH": latched(P_CABIN, "Wipers", "Wiper high speed", note=NOT_TRIED),
    "BB_ELECTRICAL_KNOB_WIPERSELECT": unknown(P_CABIN, "Wipers", "Wiper control (PARK / ... / WASH)", "Tooltip \"Select Windshield Wiper Operation\". " + NOT_TRIED),
    "BB_IE_BASE_MISC_SWITCH_AA22_18_POWER": latched(P_CABIN, "Siren", "Siren power", note=NOT_TRIED),
    "BB_MISC_SWITCH_AA22_18_SIRENS": latched(P_CABIN, "Siren", "Siren mode", note=NOT_TRIED),
    "BB_IE_BASE_DOOR_HANDLE_LEFT": press(P_EXT, "Doors", "Left door", note="Doors of MSFS 2024 can move the pilot out of the cockpit. Not tried."),
    "BB_IE_BASE_DOOR_HANDLE_RIGHT": press(P_EXT, "Doors", "Right door", note="Doors of MSFS 2024 can move the pilot out of the cockpit. Not tried."),
    "BB_IE_BASE_DOOR_HANDLE_REAR": press(P_EXT, "Doors", "Rear door", note="Doors of MSFS 2024 can move the pilot out of the cockpit. Not tried."),
    # radio
    "BB_MISC_SWITCH_COVER_S64_EMERG_ICS": latched(P_RADIO, "ICS", "Emergency ICS guard", note=NOT_TRIED),
    "BB_MISC_SWITCH_COVER_S64_EMERG_ICS2": latched(P_RADIO, "ICS", "Emergency ICS guard 2", note=NOT_TRIED),
    "BB_IE_BASE_ELECTRICAL_SWITCH_RADIO_ICS_L": latched(P_RADIO, "ICS", "Emergency ICS (left)", note=NOT_TRIED),
    "BB_IE_BASE_ELECTRICAL_SWITCH_RADIO_ICS_R": latched(P_RADIO, "ICS", "Emergency ICS (right)", note=NOT_TRIED),
}

_PREFIX = [  # (prefix, panel, section, prefixes dropped from the name)
    ("AS430_", P_RADIO, "GNS 430 (No. 2)", ("AS430_",)),
    ("AS530_", P_RADIO, "GNS 530 (No. 1)", ("AS530_",)),
    ("NAVCOM_TRANSPONDER_", P_RADIO, "Transponder", ("NAVCOM_",)),
    ("NAVCOM_ADF_", P_RADIO, "ADF", ("NAVCOM_",)),
    ("BB_AVIONICS_SWITCH_", P_RADIO, "Audio panel", ("BB_AVIONICS_SWITCH_",)),
    ("BB_RADIO_", P_RADIO, "Audio panel", ("BB_RADIO_",)),
    ("BB_IE_BASE_AVIONICS_KNOB_", P_RADIO, "Audio panel", ("BB_IE_BASE_AVIONICS_",)),
    ("BB_IE_BASE_RADIO_", P_RADIO, "Audio panel", ("BB_IE_BASE_RADIO_",)),
    ("BB_AVIONICS_BUTTON_ICDS_", P_INSTR, "EMS displays", ("BB_AVIONICS_BUTTON_",)),
    ("BB_SN4500_", P_INSTR, "SN-4500 (EHSI)", ("BB_",)),
    ("BB_IE_BASE_SN4500_", P_INSTR, "SN-4500 (EHSI)", ("BB_IE_BASE_",)),
    ("BB_SA4550_", P_INSTR, "SA-4550 (EADI)", ("BB_",)),
    ("BB_IE_BASE_SA4550_", P_INSTR, "SA-4550 (EADI)", ("BB_IE_BASE_",)),
    ("BB_INSTRUMENT_BUTTON_CLOCK_", P_INSTR, "Clocks", ("BB_INSTRUMENT_BUTTON_",)),
    ("INSTRUMENT_", P_INSTR, "Instruments", ("INSTRUMENT_",)),
    ("UNKNOWN_", P_EXT, "Walkaround", ("UNKNOWN_",)),
]


_GNS_KEYS = {"CDI": "CDI", "CLR": "CLR", "CRSR": "CRSR (push the small knob)", "C_V": "COM / VLOC (push the volume knob)",
             "DIRECTTO": "Direct-to", "ENT": "ENT", "FPL": "FPL", "MENU": "MENU", "MSG": "MSG", "OBS": "OBS", "PROC": "PROC",
             "VNAV": "VNAV", "COMSWAP": "COM swap", "NAVSWAP": "NAV swap", "COM1_TEST": "COM squelch test", "COM2_TEST": "COM squelch test",
             "NAV1_TEST": "NAV ident", "NAV2_TEST": "NAV ident"}
_GNS_KNOBS = {"COM_VLOC_KHZ": "COM / VLOC kHz knob", "COM_VLOC_MHZ": "COM / VLOC MHz knob", "GPS_INNER": "Small GPS knob", "GPS_OUTER": "Large GPS knob",
              "RANGE_ZOOM": "Range", "COM1_VOLUME": "COM volume", "COM2_VOLUME": "COM volume", "NAV1_VOLUME": "NAV volume", "NAV2_VOLUME": "NAV volume"}


def _gns(name, prefix, section):
    key = name[len(prefix):]
    if key in _GNS_KNOBS:
        return knob(P_RADIO, section, _GNS_KNOBS[key], note=NOT_TRIED)
    return press(P_RADIO, section, _GNS_KEYS.get(key, readable(key)), note=NOT_TRIED)


def _button(panel, section, name, drop):
    return press(panel, section, readable(name, drop), note="A push button (taken from the name). " + NOT_TRIED)


def _breaker(name, drop):
    fn = readable(name, (drop,)).replace(" amp", " A")
    fn = fn[4:].capitalize() if fn.startswith("Top ") else fn
    return latched(P_BRK, "Breakers", fn, note="A circuit breaker (tooltip \"Click To Pull Breaker\" / \"Click To Reset Breaker\"). " + NOT_TRIED)


def classify(name):
    """Rows (one per catalog entry) for a cockpit input event, or None when the event has no rule."""
    if name in _SIMPLE:
        return _SIMPLE[name]
    if name.startswith("AS530_"):
        return _gns(name, "AS530_", "GNS 530 (No. 1)")
    if name.startswith("AS430_"):
        return _gns(name, "AS430_", "GNS 430 (No. 2)")
    if name.startswith("NAVCOM_TRANSPONDER_"):
        return _button(P_RADIO, "Transponder", name, ("NAVCOM_TRANSPONDER_",))
    for prefix, section, drop in (("BB_SN4500_BUTTON_", "SN-4500 (EHSI)", "BB_SN4500_BUTTON_"), ("BB_SA4550_BUTTON_", "SA-4550 (EADI)", "BB_SA4550_BUTTON_"),
                                  ("BB_INSTRUMENT_BUTTON_CLOCK_", "Clocks", "BB_INSTRUMENT_BUTTON_CLOCK_"),
                                  ("BB_AVIONICS_BUTTON_ICDS_10A_", "EMS displays (ICDS)", "BB_AVIONICS_BUTTON_ICDS_10A_")):
        if name.startswith(prefix):
            return _button(P_INSTR, section, name, (drop,))
    if name.endswith("_PUSH") and name.startswith(("BB_IE_BASE_SN4500_", "BB_IE_BASE_SA4550_")):
        return _button(P_INSTR, "SN-4500 (EHSI)" if "SN4500" in name else "SA-4550 (EADI)", name, ("BB_IE_BASE_",))
    for drop in ("BB_ELECTRICAL_PDP_", "BB_ELECTRICAL_SWITCH_PDP_"):
        if name.startswith(drop):
            return _breaker(name, drop)
    for prefix, panel, section, drop in _PREFIX:
        if name.startswith(prefix):
            return guess(name, panel, section, drop, P_EXT)
    return None


def _sim(panel, section, function, api, behavior, note, **kw):
    e = {"panel": panel, "section": section, "function": function, "api": api, "name": api, "kind": "sim_event",
         "type": "K: event", "rw": "", "behavior": behavior, "note": note}
    e.update(kw)
    return e


def _lvar(panel, section, function, api, note, **kw):
    e = {"panel": panel, "section": section, "function": function, "api": api, "name": api, "kind": "lvar",
         "type": "LVAR", "rw": "R/W", "behavior": "", "note": note}
    e.update(kw)
    return e


def _calc(panel, section, function, code, note, **kw):
    e = {"panel": panel, "section": section, "function": function, "api": code, "name": code, "kind": "calc_code",
         "type": "CALCULATOR CODE", "rw": "", "behavior": "", "note": note}
    e.update(kw)
    return e


_TANK = "pages/vcockpit/instruments/blackbirdsims-s64f/ems/ems.js (the firefighting page reads it). "


def _extra():
    return [
        _sim(P_APP, "APP", "APP start (K: event)", "APU_STARTER", "press",
             _V + "with the APP master, the APP fuel switch and the start hold at 1, it started the APP (100 % in about 18 s).", verified=True),
        _sim(P_ENG, "Start", "Left engine start (K: event)", "STARTER1_SET", "press",
             _V + "value 1 with the APP at 100 %, ignition 1 and the forward pumps on, fuel shut-off open: engine 1 lit at about 15 % N1, "
             "the starter let go by itself at about 35 % N1, idle near 78 % N1.", value=1, verified=True),
        _sim(P_ENG, "Start", "Right engine start (K: event)", "STARTER2_SET", "press",
             _V + "value 1 with ignition 2 and the aft pumps on: engine 2 started the same way.", value=1, verified=True),
        _sim(P_ENG, "Rotor brake", "Rotor brake toggle (K: event)", "ROTOR_BRAKE_TOGGLE", "press",
             _V + "applies the brake when it is off ((A:ROTOR BRAKE ACTIVE) = 1, L:S64F_RotorBrakeForceOn and L:S64F_Switch_RotorBrakeHold = 1, "
             "the cockpit switch follows; the rotor stopped from 30 % in about 6 s) and releases it when it is on. The aircraft's script "
             "(s64f-binding.js) catches the event. The sim's checklist: apply only below 30 % NR.", verified=True),
        _calc(P_ENG, "Rotor brake", "Rotor brake: on", "(A:ROTOR BRAKE ACTIVE, Bool) ! if{ 0 (>K:ROTOR_BRAKE_TOGGLE) }",
              _V + "applies the brake, does nothing when it is already on (sent twice: stayed on).", verified=True),
        _calc(P_ENG, "Rotor brake", "Rotor brake: off", "(A:ROTOR BRAKE ACTIVE, Bool) if{ 0 (>K:ROTOR_BRAKE_TOGGLE) }",
              _V + "releases the brake, does nothing when it is already off (sent twice: stayed off).", verified=True),
        _lvar(P_MISSION, "Retardant tank", "Drop quantity (L:)", "S64F_Mission_TankQty",
              _TANK + "0 to 4 = 0, 25, 50, 75, 100 % of the tank. Writing it held (2 and 0 read back, 2026-12-13); whether the knob follows was not seen.",
              values="0..4"),
        _lvar(P_MISSION, "Retardant tank", "Coverage level (L:)", "S64F_Mission_Salvo",
              _TANK + "0 to 8 = 100 to 800 gallons per 100 square feet, 8 = FULL (salvo). Writing it held (3 and 0 read back).", values="0..8"),
        _lvar(P_MISSION, "Retardant tank", "Tank armed (L:)", "S64F_Mission_TankArm",
              _TANK + "1 while the drop doors are armed (the arm switch sets it). The page shows GO with more than 100 gallons.", values="0|1"),
        _lvar(P_MISSION, "Retardant tank", "Water in the tank, gallons (L:)", "S64F_Mission_WaterTank_Quantity_Gallons", _TANK + "Read only."),
        _lvar(P_MISSION, "Snorkel", "Pond snorkel pump (L:)", "S64F_Mission_PondSnorkel", _TANK + "1 = pump ON. Writing it was not tried.", values="0|1"),
        _lvar(P_MISSION, "Snorkel", "Sea snorkel extended (L:)", "S64F_Mission_SeaSnorkelExtended", _TANK + "1 = extended. Writing it was not tried.",
              values="0|1"),
        _lvar(P_MISSION, "Snorkel", "Pond snorkel released (L:)", "S64F_Mission_PondSnorkel_Released",
              _TANK + "1 after the hydraulic snorkel switch was set to RELEASE; writing 0 put it back (2026-12-13).", values="0|1"),
        _lvar(P_MISSION, "Foam", "Foam selected (L:)", "S64F_Mission_FoamSel", _TANK + "0 = OFF. Not tried.", values="0|1"),
    ]


EXTRA_ENTRIES = _extra()
