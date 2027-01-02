# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Kyr4l
"""What the program shows of a rules module's notes: what a control does. How and when it was checked stays in the rules module."""
import re

_DATE = r"20\d\d-\d\d-\d\d"
_LEAD = re.compile(r"^(?:Verified|Checked|Tried|Seen|Read) (?:live )?(?:on|in) (?P<where>.*?): ")
_TESTED = r"(?:tried|verified|confirmed|checked|tested)"
_ON = r"(?: (?:on (?:the|a) (?:real )?(?:aircraft|helicopter|Cabri|A400M)|here|itself|through this program))?"
# whole phrases, replaced before the sentences are looked at
_FIRST = [
    (r"Behaviour taken from the control's name, not tried on a real aircraft\.", "From the control's name."),
    (r"Taken from the name; what it does and the values it takes are not known\.", "From the control's name; values unknown."),
    (r"range assumed (\S+\d)", r"range \1"),
    (r"(range \S+) assumed", r"\1"),
    (r"every 150 ms worked; the engine caught after about 2 s and idled at 565 RPM", "every 150 ms"),
    (r" assumed from the values read at rest", ""),
    (r" Both engines were started with it\.", ""),
    (r"0 and 1 seen", "0 or 1"),
    (r": the numbering checked on the iniBuilds A320neo V2, and the A400M's own panel states agree \(.*?ready for takeoff\)", ""),
    (r" ?Read on the aircraft \([^)]*\): ENG START read [^.]*?, as this numbering says; not set by this program yet\.", ""),
    (r"[;,] [Ww]hich value is (?:on|ON|down|which) is not confirmed", ""),
    (r"[Ww]hich value is (?:on|ON|down|which) is not confirmed[;.] ?", ""),
    (r", checked there\b", ""),
    (r", (?:also )?checked\)", ")"),
    (r" ?Never tried\.", ""),
    (r" \(the toggle was checked\)", ""),
    (r" ?Writing it was not tried\.", ""),
    (r"; whether the knob follows was not seen", ""),
    (r" ?Writing it held(?: \([^)]*\))?\.", ""),
    (r"Writing it held(?: \([^)]*\))?;? ?", ""),
    (r"\bset to 1 in the start that worked by hand \((.*?) 1\)\.", r"1 = ON. Start by hand: \1 1."),
    (r" \(no relight was seen at FL\d+\)", ""),
    (r"; nothing was lit to reset when tried", ""),
    (r"(?:Not tried itself: )?ENG (\d) MASTER on / off was checked on the aircraft \([^)]*\): writing", r"Writing"),
    (r"Clicked on a CJ4: (\(A:[^)]*\)) did not change, so what this knob moves is not known", r"Does not move \1; what it moves is not known"),
    (r"; the aircraft did not move during a one-second release at idle", ""),
    (r", so releasing it was not found", ""),
    (r"; releasing it was not found", ""),
    (r"; the variable to read back was not found", ""),
    (r" was not (?:seen|told apart)\.", " is not known."),
    (r"Same handler as the yoke switch is assumed", "Same handler as the yoke switch"),
    (r"Not verified on the real aircraft \(range assumed ([^)]*)\)", r"Range \1"),
    (r"Pressed with the flight director on and no navigation source: nothing engaged, so not confirmed\.", "Needs a navigation source."),
    (r"[^.]*seemed to follow \([^)]*\) but the reading lagged: not confirmed\.", ""),
    (r"; 0 lit (\(A:LIGHT NAV\)) in this test", r"; 0 lights \1"),
    (r"Checked on the (\S+) in MSFS 2024, 20[\d-]+ \([^)]*?the sequence that started and stopped (the engine|both engines)[^)]*\)", r"Start and shutdown sequence of the \1 in MSFS 2024"),
    (r"Checked on the \S+ in MSFS 2024, 20[\d-]+, and the sources named in each step", "The sources named in each step"),
    (r" \(the aircraft's own checklist is in its encrypted archive, not read\)", ""),
    (r", 20\d\d-\d\d-\d\d(?=$| \()", ""),
]
_DROP = [
    r"(?:^|[;,:] )[^.;,:]*\b(?:is|was|were|are) not (?:yet )?" + _TESTED + r"(?=[.;,:]|$)",            # ; this one was not tried
    r"\s*\((?:catalog, )?(?:verified|checked|tried|seen|read)\b[^()]*\)",                       # (verified on the real aircraft)
    r"\s*\((?:[^()]*, )?" + _DATE + r"(?:, [^()]*)?\)",                                         # (2026-11-06, engines running)
    r",? and (?:tried|run) on the aircraft",
    r"(?:^|[;,:.]? ?)\b(?:it is |deliberately |values )?[Nn]ot (?:yet )?" + _TESTED + _ON + r"(?: with the engines running)?(?: yet)?(?=[.;,:]|$)",
    r"[;,]? ?not set by this program yet",
    r"[;,]? ?(?:[Ww]hich value is (?:on|ON|down|which)) is not confirmed",
    r"[;,]? ?so (?:not confirmed|whether it needs a release is not known)",
    r"[;,]? ?(?:so )?(?:its|the) effect(?: on the fuel system)? was not read",
    r",? so what (?:it controls|this knob moves) (?:was not read|is not known)",
]


def _sentence(s):
    before = s
    m = _LEAD.match(s)
    if m:
        where, rest = m.group("where"), s[m.end():]
        cond = re.search(r"with (?:the flight director on|VS engaged|the APP running)", where)
        if "INVERTED" in where:
            rest = "INVERTED: " + rest
        elif cond:
            rest = cond.group(0)[:1].upper() + cond.group(0)[1:] + ": " + rest
        if "a CJ4 in MSFS 2024" in where:  # one catalog for both simulators
            rest = "MSFS 2024: " + rest[:1].lower() + rest[1:]
        s = rest
    for d in _DROP:
        s = re.sub(d, "", s)
    if s == before:
        return s
    s = re.sub(r"\s+([.;,:])(?=\s|$)", r"\1", s).strip()
    s = re.sub(r"^[;,:.]\s*", "", s)
    s = re.sub(r"[;,:]\.$", ".", s)
    return s[:1].upper() + s[1:] if s.strip(" .;,:") else ""


def tidy(text):
    for a, b in _FIRST:
        text = re.sub(a, b, text)
    text = text.strip()
    parts = re.split(r"(?<=[.!?])\s+(?=[A-Z(\"\d])", text)
    out = " ".join(p for p in (_sentence(p) for p in parts) if p)
    if out and text.rstrip().endswith(".") and out[-1] not in ".!?:)\"":
        out += "."
    return out[:1].upper() + out[1:] if out.startswith(("set ", "one ", "on, ")) else out


def tidy_catalog(catalog):
    """The same for a whole catalog: its notes, and its sources without the log of the checks."""
    catalog["sources"] = [tidy(s) for s in catalog.get("sources", []) if not s.startswith(("Checked on", "The aircraft's WASM log"))]
    for e in catalog["entries"]:
        for key in ("note", "remark"):
            if e.get(key):
                e[key] = tidy(e[key])
                if not e[key] and key == "note":
                    del e[key]
    return catalog
