// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
using System.Globalization;
using System.Text.Json.Nodes;
using Barotrauma;
using Barotrauma.Items.Components;
using Microsoft.Xna.Framework;

namespace McduCompanion;

// The MCDU pages. Each one is a template sent once after connecting (text at places, some of it fields); then only the fields that
// changed are sent, four times a second, and only while the companion shows them. The sonar's map and contact list change as a
// whole: their page is sent again twice a second.
internal sealed class Pages
{
    private const float FieldEvery = 0.25f, SonarEvery = 0.5f;
    private const int W = 24;

    // the function keys: the page each opens (docs/GAME_API.md has the key names)
    private static readonly Dictionary<string, string> FunctionKeys = new()
    {
        ["DIR"] = "nav", ["PROG"] = "ship", ["PERF"] = "reactor", ["INIT"] = "missions", ["DATA"] = "index", ["FPLN"] = "route",
        ["RAD"] = "sonar", ["FUEL"] = "supplies", ["SEC"] = "security", ["ATC"] = "comms", ["AIRPORT"] = "outpost", ["BLANK2"] = "crew",
    };

    private static readonly (string key, string label, string order)[] Orders =
    {
        ("L2", "<FIX LEAKS", "fixleaks"), ("L3", "<FIGHT FIRES", "extinguishfires"), ("L4", "<REACTOR", "operatereactor"),
        ("L5", "<REPAIR", "repairsystems"), ("R2", "FOLLOW ME>", "follow"), ("R3", "WAIT>", "wait"), ("R4", "INTRUDERS>", "fightintruders"),
    };

    private readonly Link link;
    private readonly Dictionary<string, string> sent = new();  // "page/field" -> the value sent last
    private bool ready, shown;
    private string page = "crew";
    private float fieldTimer = FieldEvery, sonarTimer = SonarEvery, toastLeft;
    private string toast = "", typed = "";
    private int crewPage, person, orderTarget, zoom = 1, contactPage;
    private bool powerArmed, warned;
    private bool fcuAllowed;  // the user gave it the companion's "fcu" scope
    private string fcuSent = "";

    public Pages(Link link) => this.link = link;

    // ---------------------------------------------------------------- the loop (the game's thread)

    public void Update(float deltaTime)
    {
        while (link.TryTake(out JsonObject m)) OnMessage(m);
        if (toastLeft > 0 && (toastLeft -= deltaTime) <= 0) fieldTimer = FieldEvery;  // the scratchpad clears at once
        if (!ready && !warned && Game.InRound && link.Problem != "")  // once a game: said where it can be seen, not in the menus
        {
            warned = true;
            Plugin.Notice(link.Problem + " (port: game settings)", Color.Orange);
        }
        if (!ready || !shown) return;
        Game.Refresh();
        if (page is "sonar" or "contacts" && (sonarTimer += deltaTime) >= SonarEvery)
        {
            sonarTimer = 0;
            SonarScan.Update(ViewRadius);
            link.Send(new JsonObject { ["t"] = "page", ["id"] = page, ["rows"] = page == "sonar" ? SonarRows() : ContactRows() });
        }
        if ((fieldTimer += deltaTime) < FieldEvery) return;
        fieldTimer = 0;
        SendFields(page);
        if (fcuAllowed)
        {
            JsonObject fcu = Fcu.View();
            string text = fcu.ToJsonString();
            if (text != fcuSent && link.Send(fcu)) fcuSent = text;
        }
    }

    private void OnMessage(JsonObject m)
    {
        switch ((string)m["t"])
        {
            case "waiting":
                Plugin.Notice($"code {link.Code}: allow it on the MCDU or in the companion", Color.Yellow);
                break;
            case "paired":
                Plugin.Notice("paired", Color.LightGreen);
                Scopes(m);
                Start();
                break;
            case "ok":
                Scopes(m);
                Start();
                break;
            case "scopes":
                Scopes(m);
                break;
            case "fcu_key":
                string k = (string)m["k"] ?? "";
                if (k == "EXPED") Show("security");  // the alarm lamp: what and where
                else if (Fcu.Press(k) is { } why) Say(why);
                fieldTimer = 1f;
                break;
            case "denied":
                Plugin.Notice("access refused", Color.Orange);
                break;
            case "revoked":
                Plugin.Notice("removed in the companion", Color.Orange);
                break;
            case "_disconnected":
                ready = shown = false;
                break;
            case "shown":
                shown = true;
                sent.Clear();
                fcuSent = "";
                fieldTimer = sonarTimer = 1f;  // everything at once
                break;
            case "hidden":
                shown = false;
                break;
            case "key":
                OnKey((string)m["k"] ?? "");
                fieldTimer = sonarTimer = 1f;  // the answer to a key goes out on this update
                break;
            case "error":
                Plugin.Log("companion: " + (string)m["msg"]);
                break;
        }
    }

    private void Scopes(JsonObject m)
    {
        bool allowed = m["scopes"] is JsonArray a && a.Any(s => (string)s == "fcu");
        if (allowed != fcuAllowed) fcuSent = "";
        fcuAllowed = allowed;
    }

    private void Start()
    {
        ready = true;
        warned = false;
        sent.Clear();
        foreach (var (id, rows) in Templates()) link.Send(new JsonObject { ["t"] = "page", ["id"] = id, ["rows"] = rows });
        Show(page);
    }

    private void Show(string id)
    {
        page = id;
        powerArmed = false;
        link.Send(new JsonObject { ["t"] = "show", ["page"] = id });
        foreach (string k in sent.Keys.Where(k => k.StartsWith(id + "/", StringComparison.Ordinal)).ToList()) sent.Remove(k);
        fieldTimer = sonarTimer = 1f;
    }

    private void Say(string text)
    {
        toast = Text.Fit(text, W);
        toastLeft = 2.5f;
    }

    private void SendFields(string id)
    {
        var fields = Fields(id);
        fields["sp"] = toastLeft > 0 ? toast : id == "comms" ? Tail(typed) : fields.GetValueOrDefault("sp") ?? "";
        var changed = new JsonObject();
        foreach (var (name, value) in fields)
        {
            string text = value?.ToJsonString() ?? "\"\"";
            string key = id + "/" + name;
            if (sent.TryGetValue(key, out string old) && old == text) continue;
            sent[key] = text;
            changed[name] = value?.DeepClone() ?? "";
        }
        if (changed.Count > 0) link.Send(new JsonObject { ["t"] = "set", ["page"] = id, ["f"] = changed });
    }

    private static string Tail(string s) => s.Length <= W ? s : s.Substring(s.Length - W);

    // ---------------------------------------------------------------- keys

    private void OnKey(string k)
    {
        if (FunctionKeys.TryGetValue(k, out string target))
        {
            if (target == "sonar" && page == "sonar") target = "contacts";  // RAD NAV again: the map, then the list
            Show(target);
            return;
        }
        switch (page)
        {
            case "crew":
                var crew = Game.Crew();
                if (k is "L1" or "L2" or "L3" or "L4" or "L5")
                {
                    int i = crewPage * 5 + (k[1] - '1');
                    if (i < crew.Count) { person = i; Show("person"); }
                }
                else if (k == "L6") Show("ship");
                else if (k == "R6") Show("sonar");
                else if (k == "DOWN" && (crewPage + 1) * 5 < crew.Count) crewPage++;
                else if (k == "UP" && crewPage > 0) crewPage--;
                break;
            case "person":
                int count = Game.Crew().Count;
                if (k == "L6") Show("crew");
                else if (count > 0 && k == "RIGHT") person = (person + 1) % count;
                else if (count > 0 && k == "LEFT") person = (person + count - 1) % count;
                break;
            case "ship":
                if (k == "L6") Show("crew");
                else if (k == "R6") Show("sonar");
                break;
            case "index":
                string[] left = { "crew", "ship", "reactor", "supplies", "security" }, right = { "sonar", "nav", "route", "missions", "comms", "outpost" };
                if (k.Length == 2 && k[0] == 'L' && k[1] - '1' < left.Length) Show(left[k[1] - '1']);
                if (k.Length == 2 && k[0] == 'R' && k[1] - '1' < right.Length) Show(right[k[1] - '1']);
                break;
            case "nav": NavKey(k); break;
            case "reactor": ReactorKey(k); break;
            case "sonar":
            case "contacts":
                if (k == "L6") { if (Game.ToggleSonarMode() is { } why) Say(why); }
                else if (k == "R6") zoom = zoom >= 4 ? 1 : zoom * 2;
                else if (k == "DOWN" && page == "contacts") contactPage++;  // limited when drawn
                else if (k == "UP" && contactPage > 0) contactPage--;
                break;
            case "comms": CommsKey(k); break;
        }
    }

    private void NavKey(string k)
    {
        if (k is not ("L1" or "L2" or "L3" or "L4")) return;
        Steering s = Game.Steering;
        if (s == null) { Say("NO NAV TERMINAL"); return; }
        if (!Game.CanUse(s.Item)) { Say("USE THE NAV TERMINAL"); return; }
        switch (k)
        {
            case "L1": s.AutoPilot = !s.AutoPilot; break;
            case "L2": s.SetDestinationLevelEnd(); break;
            case "L3": s.SetDestinationLevelStart(); break;
            case "L4": s.AutoPilot = true; s.SetMaintainPosition(); break;
        }
    }

    private void ReactorKey(string k)
    {
        if (k is not ("L4" or "R6")) return;
        Reactor r = Game.Reactor;
        if (r == null) { Say("NO REACTOR"); return; }
        if (!Game.CanUse(r.Item)) { Say("USE THE REACTOR"); return; }
        if (k == "L4") r.AutoTemp = !r.AutoTemp;
        else if (r.PowerOn && !powerArmed) { powerArmed = true; Say("PRESS AGAIN TO CONFIRM"); return; }
        else { r.PowerOn = !r.PowerOn; powerArmed = false; }
        if (GameMain.Client != null) r.Item.CreateClientEvent(r);
    }

    private void CommsKey(string k)
    {
        var crew = Game.Crew().Where(c => c != Character.Controlled && !c.IsDead).ToList();
        foreach (var (key, _, order) in Orders)
        {
            if (k != key) continue;
            if (crew.Count == 0) { Say("NO CREW"); return; }
            Character who = crew[Math.Clamp(orderTarget, 0, crew.Count - 1)];
            Say(GiveOrder(order, who) ? Text.Fit(Text.LastWord(Text.Upper(who.Name)) + " " + Text.Upper(order), W) : "ORDER NOT GIVEN");
            return;
        }
        if (k == "R5") { if (crew.Count > 0) orderTarget = (orderTarget + 1) % crew.Count; return; }
        if (k == "R6")
        {
            if (typed.Trim().Length == 0) return;
            SendChat(typed.Trim());
            typed = "";
            return;
        }
        if (k == "CLR") { if (typed.Length > 0) typed = typed.Substring(0, typed.Length - 1); return; }
        string c = k == "SP" ? " " : k == "+/-" ? "-" : k;
        if (c.Length == 1 && typed.Length < 120) typed += c;
    }

    private static bool GiveOrder(string id, Character who)
    {
        CrewManager crewManager = GameMain.GameSession?.CrewManager;
        if (crewManager == null || !OrderPrefab.Prefabs.TryGet(id.ToIdentifier(), out OrderPrefab prefab)) return false;
        Character giver = Character.Controlled;
        Order order;
        if (id == "operatereactor")
        {
            Reactor r = Game.Reactor;
            if (r == null) return false;
            order = new Order(prefab, "powerup".ToIdentifier(), r.Item, r, giver);
        }
        else
        {
            Identifier option = prefab.Options.Length > 0 ? prefab.Options[0] : Identifier.Empty;
            order = new Order(prefab, option, null, null, giver);
        }
        crewManager.SetCharacterOrder(who, order);
        return true;
    }

    private static void SendChat(string text)
    {
        if (GameMain.Client != null) GameMain.Client.SendChatMessage(text);
        else GameMain.GameSession?.CrewManager?.AddSinglePlayerChatMessage(Character.Controlled?.Name ?? "", text, Barotrauma.Networking.ChatMessageType.Default, Character.Controlled);
    }

    // ---------------------------------------------------------------- templates

    private static JsonObject Seg(int r, string t = null, string f = null, int x = -1, string a = null, bool small = false, string c = null)
    {
        var s = new JsonObject { ["r"] = r };
        if (x >= 0) s["x"] = x;
        if (a != null) s["a"] = a;
        if (small) s["s"] = true;
        if (c != null) s["c"] = c;
        if (t != null) s["t"] = t;
        if (f != null) s["f"] = f;
        return s;
    }

    private static JsonObject Label(int r, string left, string right = null)  // small labels above a data row
    {
        var rows = new JsonArray();
        if (left != null) rows.Add(Seg(r, left, x: 1, small: true));
        if (right != null) rows.Add(Seg(r, right, x: 22, a: "r", small: true));
        return new JsonObject { ["rows"] = rows };
    }

    private sealed class Tpl
    {
        public readonly JsonArray Rows = new();
        public Tpl Add(JsonObject s) { Rows.Add(s); return this; }
        public Tpl Labels(int r, string left, string right = null)
        {
            foreach (JsonNode n in Label(r, left, right)["rows"]!.AsArray().ToList()) Rows.Add(n!.DeepClone());
            return this;
        }
        public Tpl Title(string text) => Add(Seg(0, text, a: "c"));
        public Tpl LeftRight(int r, string lf, string rf, string lc = null, string rc = null) =>
            Add(Seg(r, f: lf, c: lc)).Add(Seg(r, f: rf, a: "r", c: rc));
        public JsonArray Done() { Rows.Add(Seg(13, f: "sp")); return Rows; }
    }

    private IEnumerable<(string, JsonArray)> Templates()
    {
        var crew = new Tpl().Add(Seg(0, f: "title", a: "c"));
        for (int i = 0; i < 5; i++)
        {
            crew.Add(Seg(2 * i + 1, f: $"n{i}", x: 1, small: true)).Add(Seg(2 * i + 1, f: $"j{i}", x: 22, a: "r", small: true))
                .Add(Seg(2 * i + 2, f: $"l{i}")).Add(Seg(2 * i + 2, f: $"h{i}", x: 1)).Add(Seg(2 * i + 2, f: $"a{i}", a: "r"));
        }
        yield return ("crew", crew.Add(Seg(12, "<SHIP")).Add(Seg(12, "SONAR>", a: "r")).Done());

        yield return ("person", new Tpl().Add(Seg(0, f: "title", a: "c"))
            .Labels(1, "VITALITY", "OXYGEN").LeftRight(2, "hp", "o2")
            .Labels(3, "HEAD", "TORSO").LeftRight(4, "head", "torso")
            .Labels(5, "L ARM", "R ARM").LeftRight(6, "larm", "rarm")
            .Labels(7, "L LEG", "R LEG").LeftRight(8, "lleg", "rleg")
            .Labels(9, "OTHER").Add(Seg(10, f: "other"))
            .Add(Seg(11, f: "job", x: 1, small: true, c: "c"))
            .Add(Seg(12, "<RETURN")).Done());

        yield return ("ship", new Tpl().Add(Seg(0, f: "title", a: "c"))
            .Labels(1, "DEPTH", "SPEED").LeftRight(2, "depth", "speed", "g", "g")
            .Labels(3, "BREACHES", "OXYGEN").LeftRight(4, "breach", "o2")
            .Labels(5, "REACTOR", "BATTERY").LeftRight(6, "reactor", "batt")
            .Labels(7, "FLOODING").Add(Seg(8, f: "flood"))
            .Labels(9, "FIRES").Add(Seg(10, f: "fire"))
            .Add(Seg(12, "<CREW")).Add(Seg(12, "SONAR>", a: "r")).Done());

        yield return ("nav", new Tpl().Title("DIR TO")
            .Labels(1, "STEERING", "DEPTH").LeftRight(2, "mode", "depth", "c", "g")
            .Labels(3, "LEVEL END", "VELOCITY").LeftRight(4, "end", "speed", null, "g")
            .Labels(5, "LEVEL START", "TO END").LeftRight(6, "start", "dist", null, "g")
            .Labels(7, "HOLD").Add(Seg(8, f: "hold")).Done());

        yield return ("reactor", new Tpl().Title("REACTOR").Add(Seg(0, f: "state", a: "r", c: "a"))
            .Labels(1, "POWER", "TEMP").LeftRight(2, "power", "temp")
            .Labels(3, "FISSION", "TURBINE").LeftRight(4, "fission", "turbine", "c", "c")
            .Labels(5, "FUEL RODS").Add(Seg(6, f: "rods"))
            .Labels(7, "CONTROL").Add(Seg(8, f: "auto", c: "c"))
            .Add(Seg(12, f: "button", a: "r", c: "a")).Done());

        var missions = new Tpl().Title("MISSIONS").Labels(1, "BALANCE", "REWARD").LeftRight(2, "bal", "rew", "g", "g");
        for (int k = 0; k < 3; k++)
            missions.Add(Seg(2 * k + 3, f: $"mn{k}", x: 1, small: true)).LeftRight(2 * k + 4, $"ms{k}", $"mr{k}");
        yield return ("missions", missions.Add(Seg(9, f: "fa0", x: 1, small: true)).Add(Seg(9, f: "fa1", x: 22, a: "r", small: true))
            .LeftRight(10, "fv0", "fv1").Done());

        yield return ("route", new Tpl().Add(Seg(0, "FROM", x: 1, small: true)).Add(Seg(0, f: "sub", a: "r"))
            .Add(Seg(2, f: "from")).Add(Seg(2, "DEP", a: "r"))
            .Add(Seg(3, f: "biome", x: 1, small: true, c: "g"))
            .Add(Seg(4, "(SUB)", c: "g")).Add(Seg(4, f: "prog", a: "r", c: "g"))
            .Add(Seg(6, f: "to")).Add(Seg(6, f: "dist", a: "r"))
            .Labels(11, "DEST", "DIST").Add(Seg(12, f: "to")).Add(Seg(12, f: "dist", a: "r")).Done());

        yield return ("supplies", new Tpl().Title("SUPPLIES")
            .Labels(1, "FUEL RODS", "O2 TANKS").LeftRight(2, "rods", "o2", "g", "g")
            .Labels(3, "WELDING", "EXTINGUISHERS").LeftRight(4, "weld", "ext", "g", "g")
            .Labels(5, "COILGUN AMMO", "RAILGUN").LeftRight(6, "coil", "rail", "g", "g")
            .Labels(7, "CHARGES", "DIVING SUITS").LeftRight(8, "depth", "suits", "g", "g")
            .Labels(9, "BATTERY").Add(Seg(10, f: "batt")).Done());

        var security = new Tpl().Title("SECURITY")
            .Labels(1, "FIRES", "LEAKS").LeftRight(2, "fire", "leak")
            .Labels(3, "INTRUDERS", "HOSTILES").LeftRight(4, "intr", "host")
            .Labels(5, "FLOODING");
        for (int i = 0; i < 3; i++) security.LeftRight(6 + 2 * i, $"fn{i}", $"fp{i}");
        yield return ("security", security.Done());

        var comms = new Tpl().Title("COMMS");
        for (int i = 0; i < 3; i++) comms.Add(Seg(1 + i, f: $"c{i}", small: true));
        foreach (var (key, label, _) in Orders)
            comms.Add(Seg(2 * (key[1] - '0'), label, a: key[0] == 'R' ? "r" : null));
        yield return ("comms", comms.Labels(9, null, "TO").Add(Seg(10, f: "to", a: "r", c: "c")).Add(Seg(12, "SEND*", a: "r", c: "a")).Done());

        yield return ("outpost", new Tpl().Title("OUTPOST")
            .Labels(1, "NEXT", "DIST").LeftRight(2, "name", "dist", null, "g")
            .Labels(3, "FACTION", "REPUTATION").LeftRight(4, "fac", "rep")
            .Labels(5, "TYPE").Add(Seg(6, f: "type"))
            .Labels(7, "DOCKED").Add(Seg(8, f: "dock")).Done());

        var index = new Tpl().Title("DATA INDEX");
        (string key, string text)[] left = { ("28", "<CREW"), ("PROG", "<SHIP"), ("PERF", "<REACTOR"), ("FUEL PRED", "<SUPPLIES"), ("SEC F-PLN", "<SECURITY") };
        (string key, string text)[] right = { ("RAD NAV", "SONAR>"), ("DIR", "NAV>"), ("F-PLN", "ROUTE>"), ("INIT", "MISSIONS>"), ("ATC COMM", "COMMS>"), ("AIRPORT", "OUTPOST>") };
        for (int i = 0; i < left.Length; i++) index.Add(Seg(2 * i + 1, left[i].key, x: 1, small: true)).Add(Seg(2 * i + 2, left[i].text));
        for (int i = 0; i < right.Length; i++) index.Add(Seg(2 * i + 1, right[i].key, x: 22, a: "r", small: true)).Add(Seg(2 * i + 2, right[i].text, a: "r"));
        yield return ("index", index.Done());

        yield return ("sonar", SonarRows());
        yield return ("contacts", ContactRows());
    }

    // ---------------------------------------------------------------- values

    private static JsonNode V(string text, string colour = null) => colour == null ? JsonValue.Create(text) : new JsonArray(text, colour);
    private static string Hp(float v) => v >= 70 ? "g" : v >= 40 ? "a" : "r";
    private static string Pct(float v) => ((int)Math.Round(v)).ToString(CultureInfo.InvariantCulture) + "%";
    private static string Km(float km) => km < 0 ? "--" : km.ToString("0.0", CultureInfo.InvariantCulture) + "KM";

    // breaches (water coming in) in red, else walls that are only damaged in amber
    private static JsonNode HoleValue()
    {
        int breaches = Game.Breaches, damaged = Game.Damaged;
        if (breaches > 0) return V(breaches.ToString(CultureInfo.InvariantCulture), "r");
        return damaged > 0 ? V(damaged + " DAMAGED", "a") : V("NONE", "g");
    }

    private static JsonNode AfflictionValue(Affliction a, int width) =>
        a == null ? V("OK", "g") : V(Text.Fit(Game.AfflictionName(a), width - 3) + " " + (int)Math.Round(a.Strength), Game.Severity(a) >= 0.5f ? "r" : "a");

    private Dictionary<string, JsonNode> Fields(string id)
    {
        var f = new Dictionary<string, JsonNode>();
        bool round = Game.InRound;
        switch (id)
        {
            case "crew":
            {
                var crew = Game.Crew();
                int pages = Math.Max(1, (crew.Count + 4) / 5);
                crewPage = Math.Min(crewPage, pages - 1);
                f["title"] = pages > 1 ? $"CREW {crewPage + 1}/{pages}" : "CREW";
                for (int i = 0; i < 5; i++)
                {
                    int at = crewPage * 5 + i;
                    Character c = at < crew.Count ? crew[at] : null;
                    f[$"n{i}"] = c == null ? "" : Text.ShortName(c.Name, 13);
                    f[$"j{i}"] = c == null ? "" : Text.Fit(Game.Job(c), 9);
                    f[$"l{i}"] = c == null ? "" : "<";
                    if (c == null) { f[$"h{i}"] = ""; f[$"a{i}"] = ""; continue; }
                    if (c.IsDead) { f[$"h{i}"] = V("DEAD", "r"); f[$"a{i}"] = ""; continue; }
                    float hp = Game.VitalityPercent(c);
                    f[$"h{i}"] = V(Pct(hp).PadLeft(4), Hp(hp));
                    f[$"a{i}"] = AfflictionValue(Game.Worst(c), 16);
                }
                break;
            }
            case "person":
            {
                var crew = Game.Crew();
                Character c = crew.Count == 0 ? null : crew[Math.Clamp(person, 0, crew.Count - 1)];
                f["title"] = c == null ? "NO CREW" : Text.ShortName(c.Name, W);
                if (c == null) break;
                float hp = Game.VitalityPercent(c);
                f["hp"] = c.IsDead ? V("DEAD", "r") : V((int)hp + "/100", Hp(hp));
                float o2 = Math.Clamp(c.CharacterHealth.OxygenAmount, 0f, 100f);
                f["o2"] = V(Pct(o2), Hp(o2));
                var regions = Game.ByRegion(c);
                JsonNode R(Game.Region r) => AfflictionValue(regions.GetValueOrDefault(r), 12);
                f["head"] = R(Game.Region.Head);
                f["torso"] = R(Game.Region.Torso);
                f["larm"] = R(Game.Region.LeftArm);
                f["rarm"] = R(Game.Region.RightArm);
                f["lleg"] = R(Game.Region.LeftLeg);
                f["rleg"] = R(Game.Region.RightLeg);
                f["other"] = regions.ContainsKey(Game.Region.Other) ? AfflictionValue(regions[Game.Region.Other], W) : V("NONE", "g");
                f["job"] = Game.Job(c);
                break;
            }
            case "ship":
            {
                f["title"] = round ? Game.SubName : "NO ROUND";
                if (!round) break;
                f["depth"] = (int)Game.DepthMeters + "M";
                f["speed"] = (int)Math.Round(Game.SpeedKmh) + "KMH";
                f["breach"] = HoleValue();
                float o2 = Game.OxygenPercent;
                f["o2"] = V(Pct(o2), Hp(o2));
                Reactor r = Game.Reactor;
                f["reactor"] = r == null ? V("NONE", "grey") : !r.PowerOn ? V("OFF", "a") : V(Pct(r.FissionRate), "g");
                float batt = Game.BatteryPercent;
                f["batt"] = batt < 0 ? V("NONE", "grey") : V(Pct(batt), Hp(batt));
                var flood = Game.Flooded(1);
                f["flood"] = flood.Count == 0 ? V("NONE", "g") : V(Text.Fit(flood[0].room, 18) + " " + Pct(flood[0].percent), flood[0].percent >= 50 ? "r" : "a");
                var fires = Game.Fires;
                f["fire"] = fires.count == 0 ? V("NONE", "g") : V(Text.Fit(fires.count + " " + fires.room, W), "r");
                break;
            }
            case "nav":
            {
                Steering s = Game.Steering;
                f["mode"] = s == null ? "--" : "<" + (s.AutoPilot ? "AUTO" : "MANUAL");
                string Sel(bool on) => s != null && s.AutoPilot && on ? "g" : "w";
                f["end"] = V("<" + Text.Fit(Game.EndName == "" ? "LEVEL END" : Game.EndName, 13), Sel(s?.LevelEndSelected == true));
                f["start"] = V("<" + Text.Fit(Game.StartName == "" ? "LEVEL START" : Game.StartName, 13), Sel(s?.LevelStartSelected == true));
                f["hold"] = V("<MAINTAIN POS", Sel(s?.MaintainPos == true));
                f["depth"] = round ? (int)Game.DepthMeters + "M" : "--";
                f["speed"] = round ? (int)Math.Round(Game.SpeedKmh) + "KMH" : "--";
                f["dist"] = Km(Game.KmToEnd);
                break;
            }
            case "reactor":
            {
                Reactor r = Game.Reactor;
                if (r == null) { f["state"] = "NONE "; break; }
                bool on = r.PowerOn;
                f["state"] = on ? "" : "OFF ";
                f["power"] = V((int)Math.Abs(r.CurrPowerConsumption) + "KW", on ? "g" : "a");
                f["temp"] = V(Pct(r.Temperature), r.TemperatureCritical ? "r" : r.Temperature > 60 ? "a" : "g");
                f["fission"] = Pct(r.FissionRate);
                f["turbine"] = Pct(r.TurbineOutput);
                int rods = r.Item.OwnInventory?.AllItems.Count() ?? 0;
                f["rods"] = V(rods.ToString(CultureInfo.InvariantCulture), rods == 0 ? "r" : "g");
                f["auto"] = "<" + (r.AutoTemp ? "AUTO" : "MANUAL");
                f["button"] = on ? "POWER OFF*" : "POWER ON*";
                break;
            }
            case "missions":
            {
                CampaignMode campaign = GameMain.GameSession?.Campaign;
                int balance = campaign?.Bank?.Balance ?? campaign?.Wallet?.Balance ?? -1;
                f["bal"] = balance < 0 ? "--" : balance + " MK";
                var missions = GameMain.GameSession?.Missions?.ToList() ?? new List<Mission>();
                f["rew"] = missions.Where(m => !m.Failed).Sum(m => m.Reward) + " MK";
                for (int k = 0; k < 3; k++)
                {
                    Mission m = k < missions.Count ? missions[k] : null;
                    f[$"mn{k}"] = m == null ? "" : Text.Fit(Text.Upper(m.Name.Value), 22);
                    f[$"ms{k}"] = m == null ? "" : m.Completed ? V("DONE", "g") : m.Failed ? V("FAILED", "r") : V("IN PROGRESS", "a");
                    f[$"mr{k}"] = m == null ? "" : m.Reward + " MK";
                }
                // the factions of the place you are at (none at a place of your own, such as your outpost)
                Location here = campaign?.CurrentLocation ?? Level.Loaded?.StartLocation;
                var factions = new[] { here?.Faction, here?.SecondaryFaction }.Where(x => x != null).Distinct().ToList();
                for (int k = 0; k < 2; k++)
                {
                    Faction fa = k < factions.Count ? factions[k] : null;
                    f[$"fa{k}"] = fa == null ? "" : Text.Fit(Text.Upper(fa.Prefab.Name.Value), 11);
                    float v = fa?.Reputation?.Value ?? 0;
                    f[$"fv{k}"] = fa == null ? "" : V(Text.Signed(v), v >= 0 ? "g" : "a");
                }
                break;
            }
            case "route":
                f["sub"] = Game.SubName + " ";
                f["from"] = Text.Fit(Game.StartName, 18);
                f["biome"] = Game.Biome;
                f["prog"] = round ? Pct(Game.Progress * 100) : "--";
                f["to"] = Text.Fit(Game.EndName, 17);
                f["dist"] = Km(Game.KmToEnd);
                break;
            case "supplies":
            {
                if (!round) break;
                JsonNode N(int n, int low) => V(n.ToString(CultureInfo.InvariantCulture), n <= low ? "a" : "g");
                f["rods"] = N(Game.Count(i => Game.Is(i, "fuelrod")), 1);
                f["o2"] = N(Game.Count(i => Game.Is(i, "oxygentank") || Game.Is(i, "oxygenitetank")), 2);
                f["weld"] = N(Game.Count(i => Game.Is(i, "weldingfueltank")), 1);
                f["ext"] = N(Game.Count(i => Game.Is(i, "extinguisher")), 1);
                f["coil"] = N(Game.Count(i => Game.Tagged(i, "coilgunammo")), 1);
                f["rail"] = N(Game.Count(i => Game.Tagged(i, "railgunammo")), 1);
                f["depth"] = N(Game.Count(i => Game.Is(i, "depthcharge")), 0);
                f["suits"] = N(Game.Count(i => Game.Tagged(i, "deepdiving")), 1);
                float batt = Game.BatteryPercent;
                f["batt"] = batt < 0 ? V("NONE", "grey") : V(Pct(batt), Hp(batt));
                break;
            }
            case "sonar":
            case "contacts":
            {
                if (!round || !SonarScan.Scanned) break;
                bool closing = SonarScan.Contacts.Any(c => !c.Far && c.Size is SonarScan.Size.Large or SonarScan.Size.Huge && c.ClosingMs > 0.5f &&
                                                          c.At.Length() < SonarScan.Range / 2);
                f["sp"] = Game.SonarActive && !Game.SonarPowered ? V("SONAR: NO POWER", "a") : closing ? V("LARGE CONTACT CLOSING", "a") : "";
                break;
            }
            case "security":
            {
                if (!round) break;
                var fires = Game.Fires;
                f["fire"] = fires.count == 0 ? V("NONE", "g") : V(Text.Fit(fires.count + " " + fires.room, 12), "r");
                f["leak"] = HoleValue();
                int intr = Game.Intruders;
                f["intr"] = intr == 0 ? V("NONE", "g") : V(intr.ToString(CultureInfo.InvariantCulture), "r");
                SonarScan.Update(ViewRadius);
                int host = SonarScan.Contacts.Count(c => !c.Far && c.Size != SonarScan.Size.Diver);
                f["host"] = !SonarScan.Scanned ? V("NO SONAR", "grey") : host == 0 ? V("NONE", "g") : V(host + " NEAR", "a");
                var flooded = Game.Flooded(3);
                for (int i = 0; i < 3; i++)
                {
                    f[$"fn{i}"] = i < flooded.Count ? Text.Fit(flooded[i].room, 18) : i == 0 ? V("NONE", "g") : "";
                    f[$"fp{i}"] = i < flooded.Count ? V(Pct(flooded[i].percent), flooded[i].percent >= 50 ? "r" : "a") : "";
                }
                break;
            }
            case "comms":
            {
                var lines = ChatLog.Last(3);
                for (int i = 0; i < 3; i++) f[$"c{i}"] = i < lines.Count ? V(Text.Fit(lines[i], W), lines[i].StartsWith(Text.Upper(Text.LastWord(Character.Controlled?.Name ?? "-")) + ":", StringComparison.Ordinal) ? "c" : "w") : "";
                var crew = Game.Crew().Where(c => c != Character.Controlled && !c.IsDead).ToList();
                orderTarget = crew.Count == 0 ? 0 : Math.Min(orderTarget, crew.Count - 1);
                f["to"] = crew.Count == 0 ? "NOBODY" : Text.Fit(Text.LastWord(Text.Upper(crew[orderTarget].Name)), 12) + ">";
                break;
            }
            case "outpost":
            {
                Location next = Level.Loaded?.EndLocation;
                f["name"] = next == null ? "--" : Text.Fit(Text.Upper(next.DisplayName.Value), 16);
                f["dist"] = Km(Game.KmToEnd);
                f["fac"] = next?.Faction == null ? "--" : Text.Fit(Text.Upper(next.Faction.Prefab.Name.Value), 14);
                float rep = next?.Faction?.Reputation?.Value ?? 0;
                f["rep"] = next?.Faction == null ? "" : V(Text.Signed(rep), rep >= 0 ? "g" : "a");
                f["type"] = next?.Type == null ? "--" : Text.Upper(next.Type.Name.Value);
                bool docked = Game.Sub?.DockedTo?.Any() == true;
                f["dock"] = V(docked ? "YES" : "NO", docked ? "g" : "w");
                break;
            }
        }
        return f;
    }

    // ---------------------------------------------------------------- the sonar

    private const int MapTop = 1, MapRows = 9, MapMiddle = 5, MaxSegments = 240;
    private const float CellAspect = 1.8f;  // an MCDU character cell is about 1.8 times as tall as it is wide

    // what the map shows from the sub to its left and right edge: the game's sonar range, divided by R6's 1, 2 or 4
    private float ViewRadius => Math.Max(Game.SonarRange / Math.Max(Game.SonarZoom, 1f), 100f) / zoom;

    private static string Metres(float m) => m < 0 ? "--" : m < 1000 ? ((int)m).ToString(CultureInfo.InvariantCulture) + "M"
        : (m / 1000f).ToString("0.0", CultureInfo.InvariantCulture) + "KM";

    private static float ToMetres(float worldUnits) => worldUnits * Physics.DisplayToRealWorldRatio;

    // → ↗ ↑ ... as one or two arrows (the unit's font has only the four)
    private static string Direction(Vector2 d)
    {
        float a = MathHelper.ToDegrees(MathF.Atan2(d.Y, d.X));
        int sector = (int)MathF.Round((a + 360f) % 360f / 45f) % 8;
        return sector switch { 0 => "→", 1 => "→↑", 2 => "↑", 3 => "←↑", 4 => "←", 5 => "←↓", 6 => "↓", _ => "→↓" };
    }

    private static (string glyph, string colour) ContactMark(SonarScan.Contact c) => c.Size switch
    {
        SonarScan.Size.Diver => ("H", "m"),
        SonarScan.Size.Small => ("*", "r"),
        SonarScan.Size.Large => ("⬡", "r"),  // the unit's diamond
        _ => ("Δ", "r"),
    };

    private static string SizeName(SonarScan.Size s) => s switch
    {
        SonarScan.Size.Diver => "DIVER", SonarScan.Size.Small => "SMALL", SonarScan.Size.Large => "LARGE", _ => "HUGE",
    };

    // the rows below the map or the list: wall distances, then mode and range
    private void SonarFooter(JsonArray rows)
    {
        var (up, down, left, right) = SonarScan.Scanned ? SonarScan.Clearance() : (-1f, -1f, -1f, -1f);
        rows.Add(Seg(10, Text.Fit($"↑{Metres(up)} ↓{Metres(down)} ←{Metres(left)} →{Metres(right)}", W), a: "c", small: true, c: "g"));
        rows.Add(Seg(11, "MODE", x: 1, small: true));
        rows.Add(Seg(11, "RANGE", x: 22, a: "r", small: true));
        bool active = Game.SonarActive;
        rows.Add(Seg(12, active ? "<ACTIVE" : "<PASSIVE", c: active ? "g" : "a"));
        rows.Add(Seg(12, Metres(ToMetres(ViewRadius)) + ">", a: "r", c: "c"));
        rows.Add(Seg(13, f: "sp"));
    }

    private JsonArray SonarRows()
    {
        bool active = Game.SonarActive;
        var rows = new JsonArray
        {
            Seg(0, active ? "ACT" : "PAS", x: 1, small: true, c: active ? "g" : "a"),
            Seg(0, "SONAR", a: "c"),
        };
        var cells = new (string ch, string colour)[MapRows, W];
        float view = ViewRadius, cw = 2f * view / W, ch = cw * CellAspect;

        bool Cell(Vector2 d, out int r, out int c)
        {
            c = (int)MathF.Floor(W / 2f + d.X / cw);
            r = MapMiddle - (int)MathF.Round(d.Y / ch);
            return r >= MapTop && r < MapTop + MapRows && c >= 0 && c < W;
        }
        void Put(Vector2 d, string glyph, string colour, bool over)
        {
            if (Cell(d, out int r, out int c) && (over || cells[r - MapTop, c].ch == null)) cells[r - MapTop, c] = (glyph, colour);
        }

        if (SonarScan.Scanned)
        {
            foreach (var (at, along, ofSub) in SonarScan.Walls)
            {
                float gx = MathF.Abs(along.X / cw), gy = MathF.Abs(along.Y / ch);
                float slope = MathHelper.ToDegrees(MathF.Atan2(gy, gx));
                string glyph = slope < 22.5f ? "-" : slope > 67.5f ? "|" : along.X * along.Y > 0 ? "/" : "\\";
                Put(at, glyph, ofSub ? "c" : "grey", false);
            }
            foreach (var c in SonarScan.Contacts)
            {
                if (!c.Far)
                {
                    var (glyph, colour) = ContactMark(c);
                    Put(c.At, glyph, colour, true);
                    continue;
                }
                // further than the screen: an arrow on the map's edge, towards it
                float halfW = (W / 2f - 0.5f) * cw, halfH = (MapRows / 2f - 0.5f) * ch;
                float t = Math.Min(c.At.X == 0 ? float.MaxValue : halfW / MathF.Abs(c.At.X), c.At.Y == 0 ? float.MaxValue : halfH / MathF.Abs(c.At.Y));
                string arrow = MathF.Abs(c.At.X / cw) >= MathF.Abs(c.At.Y / ch) ? (c.At.X > 0 ? "→" : "←") : (c.At.Y > 0 ? "↑" : "↓");
                Put(c.At * t, arrow, "r", true);
            }
            cells[MapMiddle - MapTop, W / 2] = ((Game.Sub?.Velocity.X ?? 0) < -0.1f ? "◀" : "▶", "g");
        }
        else
        {
            rows.Add(Seg(MapMiddle, "NO SONAR", a: "c", c: "grey"));
        }

        // one segment per run of one colour (spaces join a run), within the companion's limit
        int segments = rows.Count;
        for (int r = 0; r < MapRows && segments < MaxSegments; r++)
        {
            int start = -1;
            string colour = null;
            var text = new System.Text.StringBuilder();
            void Flush()
            {
                if (start < 0 || segments >= MaxSegments) return;
                rows.Add(Seg(r + MapTop, text.ToString().TrimEnd(), x: start, c: colour));
                segments++;
                start = -1;
                text.Clear();
            }
            for (int c = 0; c < W; c++)
            {
                var (glyph, cellColour) = cells[r, c];
                if (glyph == null)
                {
                    if (start >= 0) text.Append(' ');
                    continue;
                }
                if (start >= 0 && cellColour != colour) Flush();
                if (start < 0) { start = c; colour = cellColour; }
                text.Append(glyph);
            }
            Flush();
        }
        SonarFooter(rows);
        return rows;
    }

    // Contacts nearest first, then those further than the screen, then the markers. Four a page (↑ ↓).
    private JsonArray ContactRows()
    {
        bool active = Game.SonarActive;
        var entries = new List<(string what, string colour, string label, string dist, string dir, string move)>();
        if (SonarScan.Scanned)
        {
            foreach (var c in SonarScan.Contacts.OrderBy(c => c.Far).ThenBy(c => c.At.LengthSquared()))
            {
                string move = c.Far ? "" : c.ClosingMs > 0.5f ? "CLOSE" : c.ClosingMs < -0.5f ? "AWAY" : "";
                entries.Add((SizeName(c.Size), ContactMark(c).colour, null, c.Far ? "FAR" : Metres(ToMetres(c.At.Length())), Direction(c.At), move));
            }
            foreach (var m in SonarScan.Markers.OrderBy(m => m.At.LengthSquared()))
            {
                string name = Text.Upper(m.Label);
                entries.Add((Text.Fit(name, 9), "c", name.Length > 9 ? Text.Fit(name, W - 1) : null, Metres(ToMetres(m.At.Length())), Direction(m.At), ""));
            }
        }
        int pages = Math.Max(1, (entries.Count + 3) / 4);
        contactPage = Math.Min(contactPage, pages - 1);
        var rows = new JsonArray
        {
            Seg(0, active ? "ACT" : "PAS", x: 1, small: true, c: active ? "g" : "a"),
            Seg(0, "CONTACTS", a: "c"),
        };
        if (pages > 1) rows.Add(Seg(0, $"{contactPage + 1}/{pages}", a: "r", small: true));
        if (!SonarScan.Scanned) rows.Add(Seg(2, "NO SONAR", c: "grey"));
        else if (entries.Count == 0) rows.Add(Seg(2, "NOTHING SEEN", c: "grey"));
        for (int i = 0; i < 4 && contactPage * 4 + i < entries.Count; i++)
        {
            var e = entries[contactPage * 4 + i];
            int r = 2 + 2 * i;
            if (e.label != null) rows.Add(Seg(r - 1, e.label, x: 1, small: true, c: "c"));
            rows.Add(Seg(r, e.what, c: e.colour));
            rows.Add(Seg(r, e.dist, x: Math.Max(10, 15 - e.dist.Length)));
            rows.Add(Seg(r, e.dir, x: 16, c: "g"));
            if (e.move != "") rows.Add(Seg(r, e.move, x: 19, c: e.move == "CLOSE" ? "a" : null));
        }
        SonarFooter(rows);
        return rows;
    }
}
