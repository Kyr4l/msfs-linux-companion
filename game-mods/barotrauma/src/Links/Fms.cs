// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The MCDU Link's pages, the Airbus way, made on the server for each player who shows one: F-PLN, LAT REV, DIR TO, SURV, WAYPOINTS,
// REACTOR. Each player has their own page and scratchpad; changes to the plan or the sub are taken only from the pilot (the player
// whose Link remote is on and linked). The FCU's buttons and knobs land here too.
using System.Globalization;
using Barotrauma;
using Barotrauma.Items.Components;
using Microsoft.Xna.Framework;

namespace McduCompanion.Links;

public static class Fms
{
    private const float SendEvery = 0.5f;
    private const int W = Rows.W;

    private sealed class View
    {
        public Sender Who;
        public string Page = "";
        public string Scratch = "";
        public string Msg = "";          // this player's own message (FORMAT ERROR ...)
        public double SeenBrainMsg;      // the pilot's messages older than this were cleared
        public int Scroll;
        public int LatRev = -1;          // the leg LAT REV is about
        public string Sent = "";
        public bool PowerArmed;
    }

    private static readonly Dictionary<int, View> views = new();
    private static float timer;

    // A new round: the pages are asked for again.
    public static void Reset() => views.Clear();

    // ---------------------------------------------------------------- from the players

    public static void OnView(Sender s, string page)
    {
        if (string.IsNullOrEmpty(page)) { views.Remove(s.Id); return; }
        View v = ViewOf(s);
        if (v.Page != page) { v.Page = page; v.Scroll = 0; v.PowerArmed = false; }
        v.Sent = "";
        timer = SendEvery;
    }

    private static View ViewOf(Sender s)
    {
        if (!views.TryGetValue(s.Id, out View v)) views[s.Id] = v = new View();
        v.Who = s;
        return v;
    }

    // The brain this player's MCDU talks to: the Link whose device they are at, the sub their remote flies, or the one they are aboard.
    private static Brain BrainOf(Character c)
    {
        if (c == null) return null;
        foreach (McduLink m in McduLink.All) if (m.Brain is { } at && at.IsOperator(c)) return at;
        if (LinkRemote.Of(c) is { Linked: true } r && r.Mcdu?.Brain is { } b) return b;
        return McduLink.Of(c.Submarine)?.Brain;
    }

    private static bool IsPilot(Character c, Brain b) => c != null && b != null && (b.PilotCharacter == c || b.IsOperator(c));

    // Why this player can't change anything, or null.
    private static string NotPilot(Character c, Brain b)
    {
        if (b == null) return "MCDU NOT AVAIL";
        if (IsPilot(c, b)) return b.Link.Working ? null : "MCDU NO POWER";
        return b.PilotCharacter != null ? "NOT ALLOWED" : "NOT AT MCDU";
    }

    public static void OnKey(Sender s, string k)
    {
        View v = ViewOf(s);
        Character c = s.Character;
        Brain b = BrainOf(c);
        v.Sent = "";
        timer = SendEvery;
        if (Keypad(v, b, k)) return;
        if (k.Length != 2 || (k[0] != 'L' && k[0] != 'R') || !char.IsDigit(k[1]))
        {
            if (k is "UP") v.Scroll = Math.Max(0, v.Scroll - 1);
            else if (k is "DOWN") v.Scroll++;
            v.PowerArmed = false;  // a confirm press is for what was shown
            return;
        }
        int n = k[1] - '0';
        bool left = k[0] == 'L';
        switch (v.Page)
        {
            case "fpln": FplnKey(v, b, c, left, n); break;
            case "latrev": LatRevKey(v, b, c, left, n); break;
            case "dirto": DirToKey(v, b, c, left, n); break;
            case "surv": SurvKey(v, b, c, left, n); break;
            case "wpts": WptsKey(v, b, left, n); break;
            case "reactor": ReactorKey(v, b, c, left, n); break;
        }
    }

    // The scratchpad: letters, digits, CLR. True when the key was one of these.
    private static bool Keypad(View v, Brain b, string k)
    {
        if (k == "CLR")
        {
            if (v.Msg != "") v.Msg = "";
            else if (b != null && BrainMsgShown(v, b)) v.SeenBrainMsg = Timing.TotalTime;
            else if (v.Scratch == "") v.Scratch = "CLR";
            else if (v.Scratch == "CLR") v.Scratch = "";
            else v.Scratch = v.Scratch[..^1];
            return true;
        }
        string add = k switch { "SP" => " ", "+/-" => null, _ => k.Length == 1 && (char.IsLetterOrDigit(k[0]) || k[0] is '.' or '/') ? k : null };
        if (k == "+/-")
        {
            v.Scratch = v.Scratch.StartsWith("-") ? "+" + v.Scratch[1..] : v.Scratch.StartsWith("+") ? "-" + v.Scratch[1..] : "-" + v.Scratch;
            return true;
        }
        if (add == null) return false;
        if (v.Scratch == "CLR") v.Scratch = "";
        if (v.Scratch.Length < 22) v.Scratch += add;
        v.Msg = "";
        return true;
    }

    private static bool BrainMsgShown(View v, Brain b) =>
        b.Message != "" && b.MessageAt > v.SeenBrainMsg && Timing.TotalTime - b.MessageAt < 30 && IsPilot(v.Who.Character, b);

    private static string Take(View v) { string s = v.Scratch; v.Scratch = ""; return s; }

    private static bool Need(View v, Brain b, Character c)
    {
        string why = NotPilot(c, b);
        if (why == null) return true;
        v.Msg = why;
        return false;
    }

    // ---- F-PLN: legs, DISCONTINUITY, DEST

    private sealed record Entry(int Leg, bool Disc);

    private static List<Entry> Entries(Brain b)
    {
        var list = new List<Entry>();
        for (int i = b.Plan.Active; i < b.Plan.Legs.Count; i++)
        {
            list.Add(new Entry(i, false));
            if (b.Plan.Legs[i].Disc && i < b.Plan.Legs.Count - 1) list.Add(new Entry(i, true));
        }
        return list;
    }

    private static void FplnKey(View v, Brain b, Character c, bool left, int n)
    {
        if (b == null) { v.Msg = "MCDU NOT AVAIL"; return; }
        if (!left) return;
        if (n == 6) { if (b.Plan.Legs.Count > 0) { v.LatRev = b.Plan.Legs.Count - 1; v.Page = "latrev"; } return; }
        var entries = Entries(b);
        int idx = v.Scroll + n - 1;
        if (idx >= entries.Count) return;
        Entry e = entries[idx];
        if (e.Disc)
        {
            if (v.Scratch == "CLR" && Need(v, b, c)) { Take(v); b.Plan.ClearDisc(e.Leg); }
            return;
        }
        if (v.Scratch == "CLR") { if (Need(v, b, c)) { Take(v); b.Plan.Delete(e.Leg); } return; }
        if (v.Scratch != "")
        {
            if (!Need(v, b, c)) return;
            Wpt w = b.Plan.Find(v.Scratch.Trim());
            if (w == null) { v.Msg = "NOT IN DATA BASE"; return; }
            Take(v);
            b.Plan.Insert(e.Leg, w);
            return;
        }
        v.LatRev = e.Leg;
        v.Page = "latrev";
    }

    private static Rows.Screen FplnPage(View v, Brain b)
    {
        var s = new Rows.Screen();
        s.Put(0, 1, "FROM").Small(0).Right(0, Text.Fit(Text.Upper(b.Sub?.Info?.Name ?? ""), 12));
        var entries = Entries(b);
        v.Scroll = Math.Clamp(v.Scroll, 0, Math.Max(0, entries.Count - 1));
        Vector2 prev = b.Pos;
        for (int i = b.Plan.Active; i < b.Plan.Legs.Count && i < (v.Scroll > 0 ? entries[Math.Min(v.Scroll, entries.Count - 1)].Leg : b.Plan.Active); i++)
            prev = b.Plan.Legs[i].Wpt.Pos;
        for (int k = 1; k <= 5; k++)
        {
            int idx = v.Scroll + k - 1;
            if (idx >= entries.Count) { if (idx == entries.Count) s.Centre(2 * k, "-----END OF F-PLN------"); break; }
            Entry e = entries[idx];
            if (e.Disc) { s.Left(2 * k, "---F-PLN DISCONTINUITY--"); continue; }
            Leg leg = b.Plan.Legs[e.Leg];
            Wpt w = leg.Wpt;
            float km = b.Plan.DistKm(prev, w.Pos);
            s.Put(2 * k - 1, 1, $"C{FlightPlan.Course(prev, w.Pos):000}  {km:0.0}KM").Small(2 * k - 1);
            char col = e.Leg == b.Plan.Active ? 'm' : 'g';
            s.Left(2 * k, w.Ident, col).Put(2 * k, 8, b.Plan.EtaFor(e.Leg), col).Right(2 * k, $"{(int)(b.Plan.SpeedMs * 3.6f)}/{FlightPlan.Alt(w.Pos)}", col);
            prev = w.Pos;
        }
        s.Left(11, " DEST         TIME  DIST").Small(11);
        if (b.Plan.Legs.Count > 0)
        {
            Leg dest = b.Plan.Legs[^1];
            float km = 0;
            Vector2 at = b.Pos;
            for (int i = b.Plan.Active; i < b.Plan.Legs.Count; i++) { km += b.Plan.DistKm(at, b.Plan.Legs[i].Wpt.Pos); at = b.Plan.Legs[i].Wpt.Pos; }
            s.Left(12, dest.Wpt.Ident).Put(12, 14, b.Plan.EtaFor(b.Plan.Legs.Count - 1)).Right(12, km.ToString("0.0", CultureInfo.InvariantCulture));
        }
        return s;
    }

    // ---- LAT REV

    private static void LatRevKey(View v, Brain b, Character c, bool left, int n)
    {
        if (b == null || v.LatRev < 0 || v.LatRev >= b.Plan.Legs.Count) { v.Page = "fpln"; return; }
        Leg leg = b.Plan.Legs[v.LatRev];
        if (left && n == 6) { v.Page = "fpln"; return; }
        if (!Need(v, b, c)) return;
        if (left && n == 1) { leg.Disc = true; v.Page = "fpln"; return; }  // HOLD there
        if (!left && n is 1 or 2)
        {
            if (v.Scratch == "") { v.Msg = "FORMAT ERROR"; return; }
            Wpt w = b.Plan.Find(v.Scratch.Trim());
            if (w == null) { v.Msg = "NOT IN DATA BASE"; return; }
            Take(v);
            if (n == 1) b.Plan.Insert(v.LatRev + 1, w);
            else b.Plan.NewDest(w);
            v.Page = "fpln";
            return;
        }
        if (leg.Wpt.Kind == WptKind.Wreck && left && n is 2 or 3)
        {
            leg.Dock = n == 2;
            if (v.LatRev == b.Plan.Active && b.Ap && b.Lat == Lateral.Nav) b.Plan.StartLeg();
        }
    }

    private static Rows.Screen LatRevPage(View v, Brain b)
    {
        var s = new Rows.Screen();
        if (v.LatRev < 0 || v.LatRev >= b.Plan.Legs.Count) return FplnPage(v, b);
        Leg leg = b.Plan.Legs[v.LatRev];
        s.Centre(0, "LAT REV FROM " + leg.Wpt.Ident);
        // R1 NEXT WPT and R2 NEW DEST, their labels above rows 2 and 4
        s.Left(1, Text.Fit(leg.Wpt.Note != "" ? leg.Wpt.Note : leg.Wpt.KindName, 14), 'g').Right(1, "NEXT WPT ").Small(1);
        s.Left(2, "<HOLD").Right(2, "[    ]", 'c');
        s.Right(3, "NEW DEST ").Small(3).Right(4, "[    ]", 'c');
        if (leg.Wpt.Kind == WptKind.Wreck)
        {
            bool dock = leg.Dock ?? b.WrecksDock;
            s.Left(3, "WRECK").Small(3);
            s.Left(4, "<DOCK", dock ? 'g' : 'c');
            s.Left(6, "<STANDOFF", dock ? 'c' : 'g');
        }
        s.Left(12, "<RETURN");
        return s;
    }

    // ---- DIR TO

    private static void DirToKey(View v, Brain b, Character c, bool left, int n)
    {
        if (b == null) { v.Msg = "MCDU NOT AVAIL"; return; }
        if (left && n == 1)
        {
            if (v.Scratch == "") return;
            Wpt w = b.Plan.Find(v.Scratch.Trim());
            if (w == null) { v.Msg = "NOT IN DATA BASE"; return; }
            Take(v);
            b.Plan.DirTemp = w;
            return;
        }
        if (left && n is >= 2 and <= 5)
        {
            var legs = b.Plan.Legs.Skip(b.Plan.Active).ToList();
            int i = v.Scroll + n - 2;
            if (i < legs.Count) b.Plan.DirTemp = legs[i].Wpt;
            return;
        }
        if (left && n == 6) { b.Plan.DirTemp = null; return; }
        if (!left && n == 6 && b.Plan.DirTemp != null)
        {
            if (!Need(v, b, c)) return;
            b.Plan.DirTo(b.Plan.DirTemp);
            string why = b.Engage(Lateral.Nav);
            if (why != null) v.Msg = why;
        }
    }

    private static Rows.Screen DirToPage(View v, Brain b)
    {
        var s = new Rows.Screen();
        s.Centre(0, "DIR TO");
        s.Left(1, " WAYPOINT     TIME  DIST").Small(1);
        Wpt t = b.Plan.DirTemp;
        if (t == null) s.Left(2, "[     ]", 'c');
        else
        {
            float km = b.Plan.DistKm(b.Pos, t.Pos);
            s.Left(2, t.Ident, 'y').Put(2, 14, Fmt.Time(km * 1000f / b.Plan.SpeedMs), 'y').Right(2, km.ToString("0.0", CultureInfo.InvariantCulture), 'y');
        }
        s.Left(3, " F-PLN WPTS").Small(3);
        var legs = b.Plan.Legs.Skip(b.Plan.Active).ToList();
        v.Scroll = Math.Clamp(v.Scroll, 0, Math.Max(0, legs.Count - 1));
        for (int k = 2; k <= 5; k++)
        {
            int i = v.Scroll + k - 2;
            if (i < legs.Count) s.Left(2 * k, "<" + legs[i].Wpt.Ident);
        }
        if (t != null) s.Left(12, "<ERASE", 'a').Right(12, "INSERT*", 'a');
        return s;
    }

    // ---- SURV

    private static readonly string[] Ports = { "AUTO", "TOP", "BOTTOM", "LEFT", "RIGHT" };

    private static void SurvKey(View v, Brain b, Character c, bool left, int n)
    {
        if (b == null) { v.Msg = "MCDU NOT AVAIL"; return; }
        if (!Need(v, b, c)) return;
        switch ((left, n))
        {
            case (true, 1):
                if (b.Link.Tcas is { } t) { t.Mode = (TcasUnit.TcasMode)(((int)t.Mode + 2) % 3); t.Sync(); }  // TA/RA -> TA -> OFF -> TA/RA
                else v.Msg = "TCAS NOT AVAIL";
                break;
            case (false, 1): b.HostileMode = (Hostiles)(((int)b.HostileMode + 1) % 3); break;
            case (true, 2): b.WrecksDock = !b.WrecksDock; break;
            case (false, 2): b.DockPort = Ports[(Array.IndexOf(Ports, b.DockPort) + 1) % Ports.Length]; break;
            case (true, 3):
            case (true, 4):
                if (!int.TryParse(v.Scratch.Trim(), NumberStyles.Integer, CultureInfo.InvariantCulture, out int pct) || pct < 10 || pct > 100) { v.Msg = "ENTRY OUT OF RANGE"; return; }
                Take(v);
                if (n == 3) b.SpdClosing = pct; else b.SpdNotClosing = pct;
                break;
            case (false, 3): b.Reverse = !b.Reverse; if (!b.Reverse && b.SpdT < 0) b.SpdT = 0; break;
        }
    }

    private static Rows.Screen SurvPage(View v, Brain b)
    {
        var s = new Rows.Screen();
        s.Centre(0, "SURV");
        s.Left(1, " TCAS").Right(1, "HOSTILES ").Small(1);
        s.Left(2, b.Link.Tcas == null ? "<NOT AVAIL" : "<" + TcasUnit.ModeName(b.Link.Tcas.Mode), b.Link.Tcas == null ? 'a' : 'g');
        s.Right(2, (b.HostileMode switch { Hostiles.Avoid => "AVOID", Hostiles.WarnOnly => "WARN ONLY", _ => "OFF" }) + ">", 'g');
        s.Left(3, " WRECKS").Right(3, "DOCK PORT ").Small(3);
        s.Left(4, b.WrecksDock ? "<DOCK" : "<STANDOFF", 'g').Right(4, b.DockPort + ">", 'g');
        s.Left(5, " SPD CLOSING").Right(5, "REVERSE ").Small(5);
        s.Left(6, $"[{b.SpdClosing}]%", 'c').Right(6, b.Reverse ? "ON>" : "OFF>", 'g');
        s.Left(7, " SPD NOT CLOSING").Small(7);
        s.Left(8, $"[{b.SpdNotClosing}]%", 'c');
        if (b.Exped) s.Centre(10, "EXPED: WARN ONLY", 'a');
        return s;
    }

    // ---- WAYPOINTS (DATA)

    private static void WptsKey(View v, Brain b, bool left, int n)
    {
        if (b == null || !left || n > 6) return;
        int i = v.Scroll * 6 + n - 1;
        if (i < b.Plan.Known.Count) v.Scratch = b.Plan.Known[i].Ident;
    }

    private static Rows.Screen WptsPage(View v, Brain b)
    {
        var s = new Rows.Screen();
        var known = b.Plan.Known;
        int pages = Math.Max(1, (known.Count + 5) / 6);
        v.Scroll = Math.Clamp(v.Scroll, 0, pages - 1);
        s.Centre(0, "WAYPOINTS").Right(0, $"{v.Scroll + 1}/{pages}");
        for (int k = 1; k <= 6; k++)
        {
            int i = v.Scroll * 6 + k - 1;
            if (i >= known.Count) break;
            Wpt w = known[i];
            s.Put(2 * k - 1, 1, Text.Fit(w.Note != "" ? w.Note : w.KindName, 22)).Small(2 * k - 1);
            s.Left(2 * k, "<" + w.Ident, 'g').Right(2 * k, $"{b.Plan.DistKm(b.Pos, w.Pos):0.0}KM");
        }
        return s;
    }

    // ---- REACTOR

    private static void ReactorKey(View v, Brain b, Character c, bool left, int n)
    {
        if (b == null) { v.Msg = "MCDU NOT AVAIL"; return; }
        ReactorUnit u = ShownReactor(v, b);
        if (u == null) { v.Msg = "NO REACTOR"; return; }
        ReactorBase r = u.Device;
        if (!Need(v, b, c)) return;
        switch ((left, n))
        {
            case (true, 5):
                if (!u.Wired) { v.Msg = "CHECK REACTOR WIRE"; return; }
                u.Control = ReactorControl.Managed;
                Vanilla.ReactorAuto(r, false);
                break;
            case (true, 6):
                u.Control = ReactorControl.Auto;
                Vanilla.ReactorAuto(r, true);
                break;
            case (false, 6):
                if (!u.Wired) { v.Msg = "CHECK REACTOR WIRE"; return; }
                u.Control = ReactorControl.Manual;
                u.ManualRate = Reactors.Rate(r);
                u.ManualOutput = Reactors.Output(r);
                Vanilla.ReactorAuto(r, false);
                break;
            case (true, 2):
            case (false, 2):
                if (u.Control != ReactorControl.Manual) { v.Msg = "SELECT MANUAL"; return; }
                if (!float.TryParse(v.Scratch.Trim(), NumberStyles.Float, CultureInfo.InvariantCulture, out float pct) || pct < 0 || pct > 100) { v.Msg = "ENTRY OUT OF RANGE"; return; }
                Take(v);
                pct = MathF.Round(pct, 1);
                if (left) u.ManualRate = pct; else u.ManualOutput = pct;
                break;
            case (false, 5):
                if (r.PowerOn && !v.PowerArmed) { v.PowerArmed = true; v.Msg = "PRESS AGAIN TO CONFIRM"; return; }
                v.PowerArmed = false;
                Vanilla.ReactorPower(r, !r.PowerOn);
                break;
        }
        b.SaveModes();
    }

    // The reactor the page shows: UP / DOWN go through them (a sub can have a nuclear and a singularity reactor).
    private static ReactorUnit ShownReactor(View v, Brain b)
    {
        var units = b.ReactorUnits;
        if (units.Count == 0) return null;
        v.Scroll = Math.Clamp(v.Scroll, 0, units.Count - 1);
        return units[v.Scroll];
    }

    private static Rows.Screen ReactorPage(View v, Brain b)
    {
        var s = new Rows.Screen();
        ReactorUnit u = ShownReactor(v, b);
        int count = b.ReactorUnits.Count;
        // one reactor: REACTOR; more: which one, and 1/2 (UP / DOWN)
        s.Centre(0, count <= 1 ? "REACTOR" : u.Singularity ? "SINGULARITY" : "NUCLEAR");
        if (count > 1) s.Right(0, $"{v.Scroll + 1}/{count}");
        if (u == null) { s.Centre(6, "NO REACTOR", 'a'); return s; }
        ReactorBase rb = u.Device;
        string Kw(float x) => ((int)Math.Round(x)).ToString(CultureInfo.InvariantCulture) + "KW";
        string P(float x) => x.ToString("0.0", CultureInfo.InvariantCulture) + "%";
        if (u.Singularity) return SingularityPage(s, u, Kw, P);
        if (rb is not Reactor r) { s.Centre(6, "NO REACTOR", 'a'); return s; }
        s.Left(1, " LOAD").Right(1, "OUTPUT ").Small(1);
        s.Left(2, Kw(r.Load), 'g').Right(2, Kw(r.MaxPowerOutput * r.TurbineOutput / 100f), 'g');
        s.Left(3, " FISSION").Right(3, "TURBINE ").Small(3);
        char mc = u.Control == ReactorControl.Manual ? 'c' : 'g';
        s.Left(4, P(r.FissionRate), mc).Right(4, P(r.TurbineOutput), mc);
        s.Left(5, " TEMP").Right(5, "POWER ").Small(5);
        s.Left(6, ((int)Math.Round(r.Temperature * 100f)).ToString(CultureInfo.InvariantCulture), r.TemperatureCritical ? 'r' : 'g');
        s.Right(6, r.PowerOn ? "ON" : "OFF", r.PowerOn ? 'g' : 'a');
        s.Left(7, " CONTROL").Small(7);
        s.Left(8, u.Control switch { ReactorControl.Managed => "MANAGED", ReactorControl.Manual => "MANUAL", _ => "AUTO" }, 'g');
        s.Left(10, "<MANAGED", u.Wired ? 'w' : 'k').Right(10, r.PowerOn ? "OFF>" : "ON>");
        s.Left(12, "<AUTO").Right(12, "MANUAL>", u.Wired ? 'w' : 'k');
        return s;
    }

    // The DLC's singularity reactor: feeding and containment where fission and turbine are, the singularity's strength and
    // instability (amber a quarter under the escape limit, red over it), its warnings.
    private static Rows.Screen SingularityPage(Rows.Screen s, ReactorUnit u, Func<float, string> Kw, Func<float, string> P)
    {
        ReactorBase r = u.Device;
        s.Left(1, " LOAD").Right(1, "OUTPUT ").Small(1);
        s.Left(2, Kw(r.Load), 'g').Right(2, Kw(Reactors.PowerOut(r)), 'g');
        s.Left(3, " FEEDING").Right(3, "CONTAINMENT ").Small(3);
        char mc = u.Control == ReactorControl.Manual ? 'c' : 'g';
        s.Left(4, P(Reactors.Rate(r)), mc).Right(4, P(Reactors.Output(r)), mc);
        s.Left(5, " STRENGTH").Right(5, "INSTABILITY ").Small(5);
        float strength = Reactors.Strength(r), dmg = Reactors.DamageStrength(r);
        float inst = Reactors.Instability(r), limit = Reactors.EscapeLimit(r);
        string Whole(float x) => ((int)Math.Round(x)).ToString(CultureInfo.InvariantCulture);
        s.Left(6, Whole(strength), strength >= dmg ? 'r' : strength >= dmg - 10f ? 'a' : 'g');
        s.Right(6, Whole(inst) + "%", inst >= limit ? 'r' : inst >= limit * 0.75f ? 'a' : 'g');
        s.Left(7, " CONTROL").Right(7, "POWER ").Small(7);
        s.Left(8, u.Control switch { ReactorControl.Managed => "MANAGED", ReactorControl.Manual => "MANUAL", _ => "AUTO" }, 'g');
        s.Right(8, r.PowerOn ? "ON" : "OFF", r.PowerOn ? 'g' : 'a');
        float cMax = Reactors.MaxContainment(r);
        if (Reactors.Escaping(r)) s.Centre(9, "SINGULARITY ESCAPING", 'r');
        else if (Reactors.Critical(r)) s.Centre(9, "REACTOR CRITICAL", 'r');
        else if (cMax < 99.5f) s.Left(9, " STABILIZERS MAX " + Whole(cMax) + "%", 'a').Small(9);
        s.Left(10, "<MANAGED", u.Wired ? 'w' : 'k').Right(10, r.PowerOn ? "OFF>" : "ON>");
        s.Left(12, "<AUTO").Right(12, "MANUAL>", u.Wired ? 'w' : 'k');
        return s;
    }

    // ---------------------------------------------------------------- the FCU

    public static void OnFcuKey(Sender s, string k)
    {
        Character c = s.Character;
        Brain b = BrainOf(c);
        View v = ViewOf(s);
        timer = SendEvery;
        string why = NotPilot(c, b);
        if (why == null && !b.FcuAvail) why = "FCU NOT AVAIL";
        if (why != null) { v.Msg = why; return; }
        b.PublishSoon();  // the windows show the new value at once, not at the next second's tick
        switch (k)
        {
            case "AP1":
                if (b.Ap) b.Disengage("AP OFF", stop: true);
                else
                {
                    b.SyncTargets();  // no knob touched since AP OFF: from what the sub does now
                    Say(v, b.Engage(b.Lat == Lateral.Tcas ? Lateral.Hdg : b.Lat));
                }
                break;
            case "AP2":
                if (b.Steering is { } st)
                {
                    bool on = !(st.AutoPilot && st.MaintainPos);
                    if (on && b.Ap) b.Disengage("", stop: false);
                    Vanilla.Hold(st, on);
                }
                else v.Msg = "NO NAV TERMINAL";
                break;
            case "APPR": Say(v, Dock(b, v.Who.Character)); break;
            case "LOC": Say(v, Vanilla.ToggleSonar(b.Sub)); break;
            case "ATHR":
                if (b.ReactorUnits.Count > 0) b.ToggleAthr();
                else v.Msg = "NO REACTOR";
                break;
            case "EXPED": b.ToggleExped(); break;
            case "ALT_100": b.AltStep = 10; break;
            case "ALT_1000": b.AltStep = 100; break;
            // Airbus style: PULL flies the selected value, PUSH hands it to NAV (managed). A knob turned while its mode flies
            // changes the target live; otherwise the window shows the new value for 3 s, and a PULL then takes it. With the AP
            // off the knobs choose the modes AP1 engages in.
            case "SPD_INC": Knob(b, "spd"); b.SpdT = Math.Min(b.SpdT + 1, 99); break;
            case "SPD_DEC": Knob(b, "spd"); b.SpdT = Math.Max(b.SpdT - 1, b.Reverse ? -99 : 0); break;
            case "SPD_PUSH": b.Touched = true; b.SpdManaged = true; break;
            case "SPD_PULL":
                b.Touched = true;
                if (b.SpdManaged && !b.IsShown("spd")) b.SpdT = MathF.Round(Math.Abs(b.Vel.X) * 3.6f);
                b.SpdManaged = false;
                break;
            case "HDG_INC": Knob(b, "hdg"); b.HdgT = (b.HdgT + 5) % 360; break;
            case "HDG_DEC": Knob(b, "hdg"); b.HdgT = (b.HdgT + 355) % 360; break;
            case "HDG_PUSH": b.Touched = true; if (b.Lat != Lateral.Nav) b.SetLat(Lateral.Nav); break;
            case "HDG_PULL":
                b.Touched = true;
                if (b.Lat != Lateral.Hdg && !b.IsShown("hdg")) b.HdgT = MathF.Round(b.TrackDeg / 5f) * 5f % 360f;
                b.SetLat(Lateral.Hdg);
                break;
            case "ALT_INC": Knob(b, "alt"); b.AltT = Math.Min(b.AltT + b.AltStep, 0); break;
            case "ALT_DEC": Knob(b, "alt"); b.AltT = Math.Max(b.AltT - b.AltStep, -9999); break;
            case "ALT_PUSH": b.Touched = true; if (b.Lat != Lateral.Nav) b.SetVert(Vertical.Alt); break;  // in NAV: the path
            case "ALT_PULL": b.Touched = true; b.SetVert(Vertical.Alt); break;
            case "VS_INC": Knob(b, "vs"); b.VsT = Math.Min(b.VsT + 1, 99); break;
            case "VS_DEC": Knob(b, "vs"); b.VsT = Math.Max(b.VsT - 1, -99); break;
            case "VS_PULL":
                b.Touched = true;
                if (b.Vert != Vertical.Vs && !b.IsShown("vs")) b.VsT = MathF.Round(b.Vel.Y * 3.6f);
                b.SetVert(Vertical.Vs);
                break;
            case "VS_PUSH": b.Touched = true; b.VsT = 0; b.SetVert(Vertical.Vs); b.Shown("vs"); break;  // level off
        }
    }

    private static void Knob(Brain b, string window) { b.Touched = true; b.Shown(window); }

    private static void Say(View v, string msg) { if (!string.IsNullOrEmpty(msg)) v.Msg = msg; }

    // APPR: dock or undock. Docking toggles the port of ours that is in reach of another, as a wire to its toggle input would;
    // undocking toggles the port of ours that is docked (else the terminal's own docking output). No wire needed: players can't
    // rewire a sub's hatches outside the editor (the MCDU's dock_out until 0.2.13). In reach = the port's own test (the
    // terminal's DockingModeEnabled is worked out only on the screen of a player looking at it: never on a server). The signal
    // carries a character (the pilot, else who pressed APPR, else one of the crew), or docking to an outpost asks the players first.
    public static string Dock(Brain b, Character by = null, DockingPort prefer = null)
    {
        if (b.Sub == null) return null;
        Character sender = b.PilotCharacter ?? by ?? Character.CharacterList.FirstOrDefault(c =>
            c != null && !c.IsDead && !c.Removed && c.IsHuman && c.TeamID == b.Sub.TeamID && c.Submarine == b.Sub);
        Signal sig = Sig.Of("1", sender);
        // docked to a station, a wreck or another crew's sub (our own shuttle or drone doesn't count)
        bool docked = b.Sub.DockedTo.Any(s => s.Info?.Type is not SubmarineType.Player || s.TeamID != b.Sub.TeamID);
        if (!docked)
        {
            DockingPort port = prefer is { Docked: false, AnotherPortInProximity: true } ? prefer
                : Docking.Ports(b.Sub).FirstOrDefault(p => !p.Docked && p.AnotherPortInProximity);
            Connection toggle = port?.Item.Connections?.FirstOrDefault(x => x.Name == "toggle");
            Diag.Log($"dock: port {port?.Item.ID.ToString(CultureInfo.InvariantCulture) ?? "none"} in reach, sender {sender?.Name ?? "none"}");
            if (port == null || toggle == null) return "NO PORT IN REACH";
            port.ReceiveSignal(sig, toggle);
            return null;
        }
        DockingPort ours = Docking.Ports(b.Sub).FirstOrDefault(p => p.Docked && p.DockingTarget?.Item.Submarine is { } t
            && (t.Info?.Type is not SubmarineType.Player || t.TeamID != b.Sub.TeamID));
        Connection undock = ours?.Item.Connections?.FirstOrDefault(x => x.Name == "toggle");
        Diag.Log($"undock: port {ours?.Item.ID.ToString(CultureInfo.InvariantCulture) ?? "none"}, sender {sender?.Name ?? "none"}");
        if (ours != null && undock != null)
            ours.ReceiveSignal(sig, undock);
        else if (b.Steering != null)
            b.Steering.Item.SendSignal(sig, "toggle_docking");
        else return "NO NAV TERMINAL";
        return null;
    }

    // ---------------------------------------------------------------- sending the pages

    public static void Notify(Brain b) => timer = SendEvery;

    public static string PilotPageName(Brain b)
    {
        foreach (View v in views.Values)
            if (IsPilot(v.Who.Character, b))
                return v.Page switch { "fpln" or "latrev" => "F-PLN", "dirto" => "DIR TO", "surv" => "SURV", "wpts" => "WPTS", "reactor" => "REACT", _ => "" };
        return "";
    }

    public static void Update(float deltaTime)
    {
        if ((timer += deltaTime) < SendEvery) return;
        timer = 0;
        foreach (View v in views.Values.ToList())
        {
            Character c = v.Who.Character;
            if (c == null) continue;
            Brain b = BrainOf(c);
            string down = b == null ? "MCDU NOT AVAIL" : b.Link.State switch
            {
                PowerState.Off => "MCDU OFF", PowerState.NoPower => "MCDU NO POWER", PowerState.Test => "SELF TEST", _ => null,
            };
            Rows.Screen s = down != null ? new Rows.Screen().Centre(0, Title(v.Page)).Centre(6, down, 'a') : v.Page switch
            {
                "fpln" => FplnPage(v, b),
                "latrev" => LatRevPage(v, b),
                "dirto" => DirToPage(v, b),
                "surv" => SurvPage(v, b),
                "wpts" => WptsPage(v, b),
                "reactor" => ReactorPage(v, b),
                _ => new Rows.Screen(),
            };
            string sp = v.Msg != "" ? v.Msg : b != null && BrainMsgShown(v, b) ? b.Message : v.Scratch;
            char spc = v.Msg != "" || (b != null && BrainMsgShown(v, b)) ? 'a' : 'w';
            if (b != null && b.Plan.Planning && sp == "") { sp = "PLEASE WAIT"; spc = 'w'; }
            s.Left(13, Text.Fit(sp, W), spc);
            string rows = s.Encode();
            if (rows == v.Sent) continue;
            v.Sent = rows;
            Net.SendRows(v.Who, v.Page, rows);
        }
    }

    private static string Title(string page) => page switch
    {
        "fpln" or "latrev" => "F-PLN", "dirto" => "DIR TO", "surv" => "SURV", "wpts" => "WAYPOINTS", "reactor" => "REACTOR", _ => "",
    };
}
