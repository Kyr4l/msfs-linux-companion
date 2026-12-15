// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The ECAM's view of a sub: its values, its alerts (red warnings, amber cautions, each with what to do) and its memos, read from the
// game twice a second. The server part decides the master lights from it; each player's game reads the same for its own screens
// (the game sends every player the hulls, machines and characters anyway). Both share one reading per sub.
using Barotrauma;
using Barotrauma.Items.Components;
using Microsoft.Xna.Framework;

namespace McduCompanion.Links;

public enum AlertLevel : byte { Caution, Warning }

public enum EcamPage : byte { Eng, Rct, Elec, Ball, Hull, Door, Wpn, Sts, Apu, Stn }

public sealed class Alert
{
    public string Key, Sys, Title;
    public AlertLevel Level;
    public EcamPage Page;
    public (string what, string how)[] Actions;
}

public sealed class Room
{
    public Hull Hull;
    public string Name;
    public Rectangle Rect;  // in the sub, as the editor placed it (y up, Rect.Y the top)
    public bool Wet;
    public float Water, O2;
    public int Breaches, Fires, Intruders, Crew;
}

public sealed class Reading
{
    public string SubName = "";
    public float Depth, Crush, Vs, SpeedKmh;
    // engines (all of them, as one): thrust -100..100, condition %, voltage %, draw kW
    public bool HasEngine;
    public float Thrust, EngCondition = 100, EngVoltage = 100, EngKw;
    // the first reactor (nuclear, or the DLC's singularity reactor)
    public bool HasReactor, Singularity, ReactorOn, AutoTemp;
    public float Temp, Fission, Turbine, OutKw, LoadKw;
    public readonly List<float> Rods = new();
    public readonly List<(string name, float pct, bool broken)> Batteries = new(), Jbs = new();
    public readonly List<(string name, float fill, float flow, bool broken)> Tanks = new();
    public readonly List<(string name, bool broken)> Pumps = new();
    public readonly List<(string name, string state, char colour)> Doors = new(), Weapons = new();
    public int O2Gens, O2GensOk, CrewAboard, Crew;
    public bool PumpsMax;
    public readonly List<Room> Rooms = new();
    public Rectangle Bounds;  // of all rooms
    public readonly List<Alert> Alerts = new();
    public readonly List<(string text, char colour)> Memos = new();
    public readonly List<string> Inop = new();
    public bool Has(string key) => Alerts.Any(a => a.Key == key);
    // the APUs, the ethanol generators (fuel %), and a station's own values (an outpost: Home & Harbor's resources, when it has them)
    public readonly List<ApuRow> Apus = new();
    public float ApuKw => Apus.Sum(a => a.OutKw);
    public readonly List<(string name, float fuel, bool broken)> Gens = new();
    public bool Station;
    public StationRow Stn;
}

public sealed class ApuRow
{
    public string Name;
    public ApuPhase Phase;
    public ApuFault Fault;
    public bool Fire, Master, GenOn, Avail;
    public float N, Egt, OutKw, LoadKw, FuelPct, Minutes, Condition, Ramp;
    public int Bottles;
    public bool Diesel;
    public bool Running => Phase is ApuPhase.Starting or ApuPhase.Avail or ApuPhase.Cooling;

    public string State => Fire ? "FIRE" : Fault != ApuFault.None ? "FAULT" : Phase switch
    {
        ApuPhase.Flap => "FLAP", ApuPhase.Starting => "START", ApuPhase.Avail => "AVAIL", ApuPhase.Cooling => "COOLING",
        ApuPhase.SpoolDown => "SPOOL DN", _ => "OFF",
    };
    public char Colour => Fire ? 'r' : Fault != ApuFault.None ? 'a' : Phase == ApuPhase.Avail ? 'g' : Phase == ApuPhase.Off ? 'w' : 'c';
}

public sealed class StationRow
{
    public float Pop = -1, Bunks = -1, Food = -1, Ethanol = -1, Happiness = -1, Nests;
}

// Home & Harbor's station economy, read by reflection: the mod does not need the DLC.
internal static class StationData
{
    private static Type data;
    private static bool looked;

    public static StationRow Read()
    {
        try
        {
            if (!looked)
            {
                looked = true;
                data = AppDomain.CurrentDomain.GetAssemblies().Select(a => a.GetType("HomeAndHarbor.PersistentOutpostData", false)).FirstOrDefault(t => t != null);
            }
            if (data == null) return null;
            Location loc = GameMain.GameSession?.Campaign?.Map?.CurrentLocation ?? Level.Loaded?.StartLocation;
            if (loc == null) return null;
            object pod = data.GetMethod("GetPersistentOutpostData", new[] { typeof(Location) })?.Invoke(null, new object[] { loc });
            object rm = pod?.GetType().GetProperty("ResourceManager")?.GetValue(pod);
            if (rm == null) return null;
            var get = rm.GetType().GetMethod("TryGetResource");
            float R(string id)
            {
                var args = new object[] { id.ToIdentifier(), null };
                if (get == null || !(bool)get.Invoke(rm, args) || args[1] == null) return -1;
                return args[1].GetType().GetProperty("Amount")?.GetValue(args[1]) is float f ? f : -1;
            }
            var st = new StationRow { Bunks = R("bunks"), Food = R("food"), Ethanol = R("ethanol"), Happiness = R("happiness") };
            st.Pop = pod.GetType().GetProperty("CurrentPopulation")?.GetValue(pod) is int p ? p : R("currentpopulation");
            st.Nests = Math.Max(0, R("activecrawlernest")) + Math.Max(0, R("activemudraptornest")) + Math.Max(0, R("activethreshernest"));
            return st;
        }
        catch (Exception e) { Diag.Log("ecam: station: " + e.Message); return null; }
    }
}

public static class Ecam
{
    private const float Every = 0.5f, FlowingIn = 20f;

    public static readonly string[] PageNames = { "ENG", "RCT", "ELEC", "BALL", "HULL", "DOOR", "WPN", "STS", "APU", "STN" };
    public static readonly string[] PageTitles = { "ENGINE", "REACTOR", "ELEC", "BALLAST", "HULL", "DOOR / PORTS", "WEAPONS", "STATUS", "APU", "STATION" };

    // one reading per sub, made at most twice a second; a few subs at most (yours, a wreck, an outpost): dropped when there are more
    private sealed class Cached { public Reading R; public double At = -100, OutLoSince = -1; }
    private static readonly Dictionary<Submarine, Cached> cache = new();
    private static readonly Dictionary<Submarine, (double at, Parts parts)> partsCache = new();

    public static Reading Of(Submarine sub)
    {
        if (sub == null || sub.Removed) return null;
        if (!cache.TryGetValue(sub, out Cached c))
        {
            foreach (Submarine gone in cache.Keys.Where(k => k.Removed).ToList()) { cache.Remove(gone); partsCache.Remove(gone); }  // last round's
            if (cache.Count >= 8) { cache.Clear(); partsCache.Clear(); }
            cache[sub] = c = new Cached();
        }
        if (Timing.TotalTime - c.At < Every && c.R != null) return c.R;
        c.At = Timing.TotalTime;
        try { c.R = Read(sub, c); }
        catch (Exception e) { Diag.Log("ecam: " + e.Message); c.R ??= new Reading(); }
        return c.R;
    }

    // The sub's machines, looked for again every 10 s: finding them goes through every item of the game.
    private sealed class Parts
    {
        public readonly List<Engine> Engines = new();
        public readonly List<ReactorBase> Reactors = new();
        public readonly List<PowerContainer> Batteries = new();
        public readonly List<PowerTransfer> Jbs = new();
        public readonly List<Pump> Pumps = new();
        public readonly List<Powered> O2Gens = new();
        public readonly List<Door> Doors = new();
        public readonly List<DockingPort> Ports = new();
        public readonly List<Turret> Turrets = new();
        public readonly List<ItemComponent> Sonars = new();  // the game's Sonar class is not public: read by reflection
        public readonly List<Apu> Apus = new();
        public readonly List<PowerContainer> Gens = new();  // the ethanol generators (a battery to the game)
    }

    private static Parts PartsOf(Submarine sub)
    {
        if (partsCache.TryGetValue(sub, out var p) && Timing.TotalTime - p.at < 10) return p.parts;
        var parts = new Parts();
        foreach (Item it in Item.ItemList)
        {
            if (it == null || it.Removed || it.Submarine != sub || it.ParentInventory != null) continue;
            if (it.GetComponent<Engine>() is { } e) parts.Engines.Add(e);
            if (it.GetComponent<ReactorBase>() is { } r) parts.Reactors.Add(r);
            if (it.GetComponent<PowerContainer>() is { } b) (it.Prefab.Identifier == EthanolGen ? parts.Gens : parts.Batteries).Add(b);
            if (it.GetComponent<Apu>() is { } ap) parts.Apus.Add(ap);
            if (it.GetComponent<PowerTransfer>() is { } j && it.HasTag("junctionbox".ToIdentifier())) parts.Jbs.Add(j);
            if (it.GetComponent<Pump>() is { } pu) parts.Pumps.Add(pu);
            if (it.Components.FirstOrDefault(x => x.GetType().Name == "OxygenGenerator") is Powered o) parts.O2Gens.Add(o);
            if (it.GetComponent<Door>() is { } d && d.LinkedGap is { IsRoomToRoom: false }) parts.Doors.Add(d);
            if (it.GetComponent<DockingPort>() is { } dp) parts.Ports.Add(dp);
            if (it.GetComponent<Turret>() is { } t) parts.Turrets.Add(t);
            if (it.Components.FirstOrDefault(x => x.GetType().Name == "Sonar") is { } s) parts.Sonars.Add(s);
        }
        int X(ItemComponent c) => (int)c.Item.Position.X;
        parts.Jbs.Sort((a, b) => X(a).CompareTo(X(b)));
        parts.Batteries.Sort((a, b) => X(a).CompareTo(X(b)));
        parts.Pumps.Sort((a, b) => X(a).CompareTo(X(b)));
        parts.Turrets.Sort((a, b) => X(a).CompareTo(X(b)));
        parts.Apus.Sort((a, b) => X(a).CompareTo(X(b)));
        parts.Gens.Sort((a, b) => X(a).CompareTo(X(b)));
        partsCache[sub] = (Timing.TotalTime, parts);
        return parts;
    }

    private static System.Reflection.PropertyInfo sonarMode;
    private static string SonarMode(ItemComponent sonar)
    {
        sonarMode ??= sonar.GetType().GetProperty("CurrentMode");
        return sonarMode?.GetValue(sonar)?.ToString();
    }

    public static string RoomName(Hull h)
    {
        string n = h?.DisplayName?.Value;
        if (string.IsNullOrWhiteSpace(n)) n = h?.RoomName ?? "";
        return Text.Fit(Text.Upper(n), 14).TrimEnd();
    }

    private static readonly Identifier EthanolGen = "ethanolpowergenerator".ToIdentifier();
    private static bool Broken(Item it) => it.Condition <= 0f;
    private static bool Unpowered(Powered p) => p.Voltage < p.MinVoltage;

    private static Reading Read(Submarine sub, Cached cached)
    {
        var r = new Reading { SubName = Text.Upper(sub.Info?.Name ?? "") };
        Parts parts = PartsOf(sub);
        r.Depth = sub.RealWorldDepth;
        r.Crush = sub.RealWorldCrushDepth;
        r.Vs = sub.Velocity.Y;
        r.SpeedKmh = sub.Velocity.Length() * 3.6f;

        // ---- rooms
        var rooms = new Dictionary<Hull, Room>();
        foreach (Hull h in sub.GetHulls(false))
        {
            var room = new Room { Hull = h, Name = RoomName(h), Rect = h.Rect, Wet = h.IsWetRoom, Water = h.WaterPercentage, O2 = h.OxygenPercentage, Fires = h.FireCount };
            rooms[h] = room;
            r.Rooms.Add(room);
        }
        if (r.Rooms.Count > 0)
        {
            int x0 = r.Rooms.Min(m => m.Rect.X), x1 = r.Rooms.Max(m => m.Rect.Right), top = r.Rooms.Max(m => m.Rect.Y), bottom = r.Rooms.Min(m => m.Rect.Y - m.Rect.Height);
            r.Bounds = new Rectangle(x0, top, x1 - x0, top - bottom);
        }
        foreach (Gap g in Gap.GapList)
        {
            if (g.Submarine != sub || g.ConnectedWall == null || g.ConnectedDoor != null || g.IsRoomToRoom || g.Open <= 0f) continue;
            if (g.LerpedFlowForce.LengthSquared() <= FlowingIn * FlowingIn) continue;
            if (g.linkedTo.FirstOrDefault() is Hull h && rooms.TryGetValue(h, out Room room)) room.Breaches++;
        }
        CharacterTeamType team = sub.TeamID;
        foreach (Character c in Character.CharacterList)
        {
            if (c == null || c.Removed || c.IsDead) continue;
            bool ours = c.TeamID == team && c.IsHuman;
            if (ours) r.Crew++;
            if (c.Submarine != sub) continue;
            if (ours) { r.CrewAboard++; if (c.CurrentHull != null && rooms.TryGetValue(c.CurrentHull, out Room cr)) cr.Crew++; }
            else if (!c.IsPet && c.TeamID != CharacterTeamType.FriendlyNPC && c.CurrentHull != null && rooms.TryGetValue(c.CurrentHull, out Room ir)) ir.Intruders++;
        }
        int diversOut = Character.CharacterList.Count(c => c != null && !c.Removed && !c.IsDead && c.IsHuman && c.TeamID == team && c.Submarine == null);

        // ---- engine
        var engines = parts.Engines.Where(e => !e.Item.Removed).ToList();
        if (engines.Count > 0)
        {
            r.HasEngine = true;
            r.Thrust = engines.Average(e => e.Force);
            r.EngCondition = engines.Min(e => e.Item.ConditionPercentage);
            r.EngVoltage = engines.Min(e => Math.Min(e.Voltage, 1f)) * 100f;
            r.EngKw = engines.Sum(e => e.CurrPowerConsumption);
        }

        // ---- reactor
        ReactorBase rct = parts.Reactors.FirstOrDefault(x => !x.Item.Removed);
        if (rct != null)
        {
            r.HasReactor = true;
            r.Singularity = Reactors.IsSingularity(rct);
            r.ReactorOn = rct.PowerOn;
            r.AutoTemp = rct.AutoTemp;
            r.Fission = Reactors.Rate(rct);
            r.Turbine = Reactors.Output(rct);
            r.Temp = rct is Reactor nr ? nr.Temperature : Reactors.Instability(rct);
            r.OutKw = Reactors.PowerOut(rct);
            r.LoadKw = rct.Load;
            if (rct.Item.GetComponent<ItemContainer>() is { } box)
                foreach (Item rod in box.Inventory.AllItems)
                    if (rod != null && !rod.Removed) r.Rods.Add(rod.ConditionPercentage);
        }

        // ---- power
        int bat = 0, cap = 0;
        foreach (PowerContainer b in parts.Batteries)
        {
            if (b.Item.Removed) continue;
            bool sc = b.Item.Prefab.Identifier.Value.Contains("supercapacitor", StringComparison.OrdinalIgnoreCase);
            if (sc && parts.Turrets.Count == 0) continue;
            r.Batteries.Add((sc ? "SCAP " + ++cap : "BAT " + ++bat, b.ChargePercentage, Broken(b.Item)));
        }
        int jb = 0;
        foreach (PowerTransfer j in parts.Jbs) if (!j.Item.Removed) r.Jbs.Add(("JB " + ++jb, j.Item.ConditionPercentage, Broken(j.Item)));
        foreach (Powered o in parts.O2Gens)
        {
            if (o.Item.Removed) continue;
            r.O2Gens++;
            if (!Broken(o.Item) && !Unpowered(o)) r.O2GensOk++;
        }
        int gen = 0;
        foreach (PowerContainer g in parts.Gens)
            if (!g.Item.Removed) r.Gens.Add(("GEN " + ++gen, g.Item.GetContainedItemConditionPercentage() is var f && f >= 0 ? f * 100f : 0f, Broken(g.Item)));
        var apus = parts.Apus.Where(a => !a.Item.Removed && a.Item.ParentInventory == null).ToList();
        for (int i = 0; i < apus.Count; i++)
        {
            Apu a = apus[i];
            r.Apus.Add(new ApuRow
            {
                Name = apus.Count == 1 ? "APU" : "APU " + (i + 1), Phase = a.Phase, Fault = a.Fault, Fire = a.OnFire, Master = a.MasterSw, GenOn = a.GenOn,
                Avail = a.Avail, N = a.N, Egt = a.Egt, OutKw = a.OutKw, LoadKw = a.LoadKw, FuelPct = a.FuelPct, Minutes = a.MinutesLeft,
                Condition = a.Condition, Ramp = a.Ramp, Bottles = a.Bottles, Diesel = a.Diesel,
            });
        }
        r.Station = sub.Info?.Type == SubmarineType.Outpost;
        if (r.Station) r.Stn = StationData.Read();

        // ---- ballast and pumps
        int pn = 0, drains = 0, drainsMax = 0;
        foreach (Pump p in parts.Pumps)
        {
            if (p.Item.Removed) continue;
            string name = "PUMP " + ++pn;
            r.Pumps.Add((name, Broken(p.Item)));
            Hull h = p.Item.CurrentHull;
            if (h != null && h.IsWetRoom && rooms.ContainsKey(h))
                r.Tanks.Add((RoomName(h), h.WaterPercentage, p.IsActive ? p.FlowPercentage : 0f, Broken(p.Item)));
            else { drains++; if (p.IsActive && p.FlowPercentage <= -99f) drainsMax++; }
        }
        r.PumpsMax = drains > 0 && drainsMax == drains;

        // ---- doors and ports
        bool moving = r.SpeedKmh > 2f;
        var openOuter = new List<string>();
        foreach (Door d in parts.Doors)
        {
            if (d.Item.Removed) continue;
            string where = d.Item.CurrentHull != null ? RoomName(d.Item.CurrentHull) : "OUTER";
            string name = Text.Fit((d.IsHorizontal ? "HATCH " : "DOOR ") + where, 18).TrimEnd();
            bool docked = parts.Ports.Any(pt => pt.Docked && Vector2.Distance(pt.Item.WorldPosition, d.Item.WorldPosition) < 200f);
            bool open = d.IsOpen || d.IsBroken;
            r.Doors.Add((name, d.IsBroken ? "BROKEN" : open ? (docked ? "OPEN DOCK" : "OPEN") : "CLSD", open && !docked ? 'a' : 'g'));
            if (open && !docked) openOuter.Add(where);
        }
        int port = 0;
        foreach (DockingPort pt in parts.Ports)
            if (!pt.Item.Removed) r.Doors.Add(("DOCK PORT " + ++port, pt.Docked ? "DOCKED" : "----", 'g'));

        // ---- weapons
        var empty = new List<string>();
        var names = new Dictionary<string, int>();
        foreach (Turret t in parts.Turrets)
        {
            if (t.Item.Removed) continue;
            string kind = Text.Upper(t.Item.Name);
            names[kind] = names.GetValueOrDefault(kind) + 1;
            string name = Text.Fit(kind, 14).TrimEnd() + " " + names[kind];
            int boxes = 0;
            float ammo = 0;
            foreach (MapEntity m in t.Item.linkedTo)
                if (m is Item loader && loader.GetComponent<ItemContainer>() is { } c)
                    foreach (Item a in c.Inventory.AllItems) if (a != null && !a.Removed) { boxes++; ammo += a.ConditionPercentage; }
            bool noPower = !t.HasPowerToShoot();  // a turret takes each shot's power from the batteries / supercapacitors it is wired to: its voltage stays 0
            string state = boxes == 0 ? "NO AMMO" : $"AMMO {boxes} {(int)(ammo / boxes)}%";
            r.Weapons.Add((name, noPower ? state + " NO PWR" : state, boxes == 0 || noPower ? 'a' : 'g'));
            if (boxes == 0) empty.Add(name);
        }

        // ---- alerts, in the order of their importance: warnings, then cautions
        var A = r.Alerts;
        void Add(string key, AlertLevel level, string sys, string title, EcamPage page, params (string, string)[] actions) =>
            A.Add(new Alert { Key = key, Level = level, Sys = sys, Title = title, Page = page, Actions = actions });
        const AlertLevel W = AlertLevel.Warning, C = AlertLevel.Caution;

        foreach (Room m in r.Rooms.Where(m => m.Breaches > 0 && !m.Wet))
            Add("breach:" + m.Hull.ID, W, "HULL", "BREACH " + m.Name, EcamPage.Hull,
                ("DOOR " + m.Name, "CLOSE"), ("PUMPS", "MAX"), ("REPAIR CREW", "SEND"), ("DIVING SUITS", "ON"));
        if (r.Crush > 0 && r.Depth > r.Crush - 200f)
            Add("depth", W, "HULL", "DEPTH LIMIT", EcamPage.Hull, ("FCU ALT", "ABOVE " + (int)(r.Crush - 300f)), ("V/S", "CLIMB"), ("BALLAST", "EMPTY"));
        foreach (Room m in r.Rooms.Where(m => m.Fires > 0))
            Add("fire:" + m.Hull.ID, W, "FIRE", m.Name, EcamPage.Hull, ("EXTINGUISHER", "USE"), ("DOOR " + m.Name, "CLOSE"));
        foreach (Room m in r.Rooms.Where(m => m.Intruders > 0))
            Add("intruder:" + m.Hull.ID, W, "SEC", "INTRUDER " + m.Name, EcamPage.Hull, ("SECURITY", "SEND"), ("DOOR " + m.Name, "CLOSE"));
        foreach (ApuRow a in r.Apus.Where(a => a.Fire))
            Add("apufire:" + a.Name, W, "APU", a.Name == "APU" ? "FIRE" : a.Name[4..] + " FIRE", EcamPage.Apu, ("MASTER SW", "OFF"), ("EXTINGUISHER", "USE"));
        if (r.Stn is { Nests: > 0 })
            Add("stnnest", W, "STN", "NEST ACTIVE", EcamPage.Stn, ("SECURITY", "SEND"), ("NEST", "DESTROY"));
        if (r.HasEngine && r.EngCondition <= 0f)
            Add("engfault", W, "ENG", "FAULT", EcamPage.Eng, ("ENGINE", "REPAIR"), ("AP2", "HOLD"), ("BALLAST", "TRIM"));
        if (rct is Reactor hot && hot.TemperatureCritical)
            Add("rctovht", W, "RCT", "OVHT", EcamPage.Rct, ("FISSION RATE", "REDUCE"), ("TURBINE", "INCREASE"), ("REACTOR", "MANAGED"), (".IF TEMP ABOVE 95 %:", ""), ("REACTOR", "SHUT DOWN"));
        if (rct != null && r.Singularity && (Reactors.Escaping(rct) || Reactors.Critical(rct)))
            Add("singularity", W, "RCT", "SINGULARITY ESCAPING", EcamPage.Rct, ("CONTAINMENT", "INCREASE"), ("FEEDING", "REDUCE"));

        if (r.HasEngine && r.EngCondition > 0f && r.EngCondition < 30f)
            Add("engdeg", C, "ENG", "DEGRADED", EcamPage.Eng, ("ENGINE", "REPAIR"), ("SPD", "REDUCE"));
        if (r.HasEngine && Math.Abs(r.Thrust) > 5f && engines.Any(e => Unpowered(e) && !Broken(e.Item)))
            Add("engpower", C, "ENG", "NO POWER", EcamPage.Eng, ("ENGINE JB", "CHECK"), ("LOAD", "REDUCE"));
        foreach (Room m in r.Rooms.Where(m => !m.Wet && m.Breaches == 0 && m.Water >= 30f))
            Add("flood:" + m.Hull.ID, C, "HULL", "FLOODING " + m.Name, EcamPage.Hull, ("PUMPS", "MAX"));
        foreach (Room m in r.Rooms.Where(m => !m.Wet && m.Crew > 0 && m.O2 < 70f))
            Add("o2:" + m.Hull.ID, C, "AIR", "O2 LO " + m.Name, EcamPage.Hull, ("DIVING MASKS", "ON"));
        if (r.O2GensOk < r.O2Gens)
            Add("o2gen", C, "AIR", "O2 GEN FAULT", EcamPage.Elec, ("O2 GEN", "REPAIR"));
        foreach (ApuRow a in r.Apus)
        {
            string k = ":" + a.Name;
            if (a.Fault is not (ApuFault.None or ApuFault.Fire))
                Add("apushut" + k, C, a.Name, "AUTO SHUT DOWN", EcamPage.Apu, a.Fault switch
                {
                    ApuFault.Fuel => new[] { ("FUEL", "ADD"), ("MASTER SW", "OFF THEN ON") },
                    ApuFault.Air => new[] { ("ROOM O2", "CHECK"), ("MASTER SW", "OFF THEN ON") },
                    ApuFault.Water => new[] { ("ROOM", "PUMP OUT"), ("MASTER SW", "OFF THEN ON") },
                    ApuFault.Egt => new[] { ("LOAD", "REDUCE"), ("APU", "REPAIR") },
                    _ => new[] { ("APU", "REPAIR"), ("MASTER SW", "OFF") },
                });
            if (a.Running && (a.Bottles <= 2 || a.Minutes >= 0 && a.Minutes < 10))
                Add("apufuel" + k, C, a.Name, "FUEL LO", EcamPage.Apu, ("FUEL", "ADD"));
            if (a.Running && a.Egt > Apu.EgtLimit)
                Add("apuegt" + k, C, a.Name, "EGT OVER LIMIT", EcamPage.Apu, ("LOAD", "REDUCE"));
            if (a.Avail && !a.GenOn)
                Add("apugen" + k, C, a.Name, "GEN OFF LINE", EcamPage.Apu, ("APU GEN", "ON"));
            if (a.Condition > 0 && a.Condition < 30)
                Add("apudmg" + k, C, a.Name, "DAMAGED", EcamPage.Apu, ("APU", "REPAIR"));
        }
        foreach (var g in r.Gens.Where(g => !g.broken && (g.fuel > 0f || r.Station) && g.fuel < 20f))  // an empty spare on a sub: no caution
            Add("genfuel:" + g.name, C, "ELEC", g.name + " FUEL LO", EcamPage.Elec, ("ETHANOL", "ADD"));
        if (r.Stn is { } st)
        {
            if (st.Food >= 0 && st.Pop > 0 && st.Food < st.Pop) Add("stnfood", C, "STN", "FOOD LO", EcamPage.Stn, ("FOOD", "STOCK"));
            if (st.Bunks >= 0 && st.Pop > st.Bunks) Add("stnbunks", C, "STN", "BUNKS FULL", EcamPage.Stn, ("BUNKS", "BUILD"));
            if (st.Ethanol >= 0 && st.Ethanol < 4) Add("stneth", C, "STN", "ETHANOL LO", EcamPage.Stn, ("ETHANOL", "STOCK"));
        }
        if (rct is Reactor && r.ReactorOn && r.Rods.Sum() < 15f)
            Add("fuel", C, "RCT", "FUEL LO", EcamPage.Rct, ("SPARE ROD", "INSERT"));
        bool outLo = rct != null && r.ReactorOn && r.LoadKw > 1f && r.OutKw < r.LoadKw * 0.95f;
        if (!outLo) cached.OutLoSince = -1;
        else if (cached.OutLoSince < 0) cached.OutLoSince = Timing.TotalTime;
        if (outLo && Timing.TotalTime - cached.OutLoSince >= 10)
            Add("outlo", C, "RCT", "OUTPUT LO", EcamPage.Rct, ("REACTOR", "MANAGED"), ("LOAD", "REDUCE"));
        foreach (var j in r.Jbs.Where(j => j.broken))
            Add("jb:" + j.name, C, "ELEC", j.name + " FAULT", EcamPage.Elec, (j.name, "REPAIR"));
        foreach (var b in r.Batteries.Where(b => b.pct < 20f))
            Add("bat:" + b.name, C, "ELEC", b.name + " LO", EcamPage.Elec, (b.name, "RECHARGE"));
        foreach (var p in r.Pumps.Where(p => p.broken))
            Add("pump:" + p.name, C, "BALL", p.name + " FAULT", EcamPage.Ball, (p.name, "REPAIR"));
        if (moving && openOuter.Count > 0)
            Add("airlock", C, "DOOR", "AIRLOCK OPEN", EcamPage.Door, ("AIRLOCK", "CLOSE"));
        foreach (string w in empty)
            Add("ammo:" + w, C, "WPN", "AMMO LO " + w, EcamPage.Wpn, (w, "RELOAD"));

        // ---- memos
        McduLink mcdu = McduLink.Of(sub);
        if (mcdu is { Working: true, Lamp: McduLink.LampState.Engaged }) r.Memos.Add(("AP ON", 'g'));
        if (r.HasReactor && r.ReactorOn)
            r.Memos.Add(r.AutoTemp ? ("REACTOR AUTO", 'g') : mcdu != null && (mcdu.Strip.Lamps & FcuLamp.Athr) != 0 ? ("REACTOR MANAGED", 'g') : ("REACTOR MAN", 'a'));
        else if (r.HasReactor) r.Memos.Add(("REACTOR OFF", 'a'));
        if (parts.Sonars.Any(s => !s.Item.Removed && SonarMode(s) == "Active")) r.Memos.Add(("SONAR ACTIVE", 'g'));
        if (diversOut > 0) r.Memos.Add(("DIVER OUT " + diversOut, 'g'));
        if (parts.Ports.Any(p => p.Docked)) r.Memos.Add(("DOCKED", 'g'));
        if (r.PumpsMax) r.Memos.Add(("PUMPS MAX", 'g'));
        if (r.Apus.Any(a => a.Avail)) r.Memos.Add(("APU AVAIL", 'g'));
        else if (r.Apus.Any(a => a.Phase is ApuPhase.Flap or ApuPhase.Starting)) r.Memos.Add(("APU START", 'g'));
        if (r.Apus.Any(a => a.Phase == ApuPhase.Cooling)) r.Memos.Add(("APU COOLING", 'g'));

        // ---- systems out (the STS page)
        if (r.HasEngine && r.EngCondition <= 0f) r.Inop.Add("ENGINE");
        r.Inop.AddRange(r.Jbs.Where(j => j.broken).Select(j => j.name));
        r.Inop.AddRange(r.Pumps.Where(p => p.broken).Select(p => p.name));
        if (r.O2GensOk < r.O2Gens) r.Inop.Add($"O2 GEN {r.O2Gens - r.O2GensOk}/{r.O2Gens}");
        r.Inop.AddRange(r.Apus.Where(a => a.Fault != ApuFault.None || a.Condition <= 0).Select(a => a.Name));
        r.Inop.AddRange(r.Rooms.Where(m => m.Breaches > 0 && !m.Wet).Select(m => m.Name));
        return r;
    }

    // ---------------------------------------------------------------- text, for the MCDU and the device's small screens

    // One line: a left part and a right part, each its colour (w white, g green, a amber, r red, c cyan, k grey), small letters or not.
    public readonly record struct Line(string Left, char LeftColour, string Right = "", char RightColour = 'w', bool Small = false)
    {
        public static readonly Line Blank = new("", 'w');
    }

    public static char Colour(AlertLevel l) => l == AlertLevel.Warning ? 'r' : 'a';

    public static string Act(string what, string how, int width)
    {
        if (how == "") return " " + Text.Fit(what, width - 1).TrimEnd();
        string left = " -" + what;
        int dots = Math.Max(1, width - left.Length - how.Length);
        return Text.Fit(left + new string('.', dots) + how, width);
    }

    public static List<Alert> Shown(Reading r, ICollection<string> cleared) =>
        r == null ? new List<Alert>() : r.Alerts.Where(a => !cleared.Contains(a.Key)).OrderByDescending(a => a.Level).ToList();

    // The alerts with the first one's actions, or the memos: at most `rows` lines of `width` characters.
    public static List<Line> Warnings(Reading r, ICollection<string> cleared, int width, int rows)
    {
        var lines = new List<Line>();
        if (r == null) return lines;
        var shown = Shown(r, cleared);
        for (int i = 0; i < shown.Count && lines.Count < rows; i++)
        {
            Alert a = shown[i];
            lines.Add(new Line(Text.Fit(a.Sys + " " + a.Title, width).TrimEnd(), Colour(a.Level)));
            if (i == 0)
                foreach (var (what, how) in a.Actions)
                    if (lines.Count < rows - (shown.Count > 1 ? 1 : 0)) lines.Add(new Line(Act(what, how, width), 'c'));
        }
        if (shown.Count == 0)
            foreach (var (text, colour) in r.Memos.Take(rows)) lines.Add(new Line(text, colour));
        return lines;
    }

    public static EcamPage AutoPage(Reading r, ICollection<string> cleared)
    {
        var shown = Shown(r, cleared);
        if (shown.Count > 0) return shown[0].Page;
        return cleared.Count > 0 ? EcamPage.Sts : EcamPage.Hull;
    }

    private static string P(float v) => ((int)Math.Round(v)) + "%";
    private static char Level(float v, float amberBelow) => v < amberBelow ? 'a' : 'g';

    // A system page as text: `rows` lines of `width` characters.
    public static List<Line> Page(Reading r, EcamPage page, int width, int rows)
    {
        var l = new List<Line>();
        if (r == null) return l;
        void Pair(string label, string value, char c) => l.Add(new Line(label, 'w', value, c));
        switch (page)
        {
            case EcamPage.Eng:
                if (!r.HasEngine) { l.Add(new Line("NO ENGINE", 'k')); break; }
                Pair("THRUST", r.Thrust < 0 ? "REV " + P(-r.Thrust) : "FWD " + P(r.Thrust), r.EngCondition < 30 ? 'a' : r.Thrust < 0 ? 'c' : 'g');
                Pair("CONDITION", P(r.EngCondition), Level(r.EngCondition, 30));
                Pair("POWER DRAW", (int)r.EngKw + " KW", 'g');
                Pair("VOLTAGE", P(r.EngVoltage), Level(r.EngVoltage, 90));
                Pair("SPEED", (int)r.SpeedKmh + " KM/H", 'g');
                break;
            case EcamPage.Rct:
                if (!r.HasReactor) { l.Add(new Line("NO REACTOR", 'k')); break; }
                Pair("MODE", !r.ReactorOn ? "OFF" : r.AutoTemp ? "AUTO" : "MAN", r.ReactorOn ? 'g' : 'a');
                Pair(r.Singularity ? "INSTABILITY" : "TEMP", P(r.Temp), r.Temp >= 90 ? 'r' : r.Temp >= 80 ? 'a' : 'g');
                Pair(r.Singularity ? "FEEDING" : "FISSION", P(r.Fission), 'g');
                Pair(r.Singularity ? "CONTAINMENT" : "TURBINE", P(r.Turbine), 'g');
                Pair("OUT / LOAD", $"{(int)r.OutKw}/{(int)r.LoadKw} KW", r.OutKw < r.LoadKw * 0.95f ? 'a' : 'g');
                for (int i = 0; i < r.Rods.Count; i++) Pair("ROD " + (i + 1), P(r.Rods[i]), Level(r.Rods[i], 20));
                if (!r.Singularity && r.Rods.Count == 0) Pair("FUEL", "NONE", 'a');
                break;
            case EcamPage.Elec:
                foreach (var j in r.Jbs) Pair(j.name, j.broken ? "FAULT" : P(j.pct), j.broken ? 'a' : 'g');
                foreach (var b in r.Batteries) Pair(b.name, P(b.pct), Level(b.pct, 20));
                foreach (var g in r.Gens) Pair(g.name + " FUEL", g.broken ? "FAULT" : P(g.fuel), g.broken ? 'a' : Level(g.fuel, 20));
                foreach (ApuRow a in r.Apus) Pair(a.Name + " GEN", a.Avail && a.GenOn ? (int)a.OutKw + " KW" : a.GenOn ? "--" : "OFF", a.Avail && a.GenOn ? 'g' : 'w');
                if (r.O2Gens > 0) Pair("O2 GEN", $"{r.O2GensOk}/{r.O2Gens}", r.O2GensOk < r.O2Gens ? 'a' : 'g');
                break;
            case EcamPage.Ball:
                foreach (var t in r.Tanks)
                    l.Add(new Line(Text.Fit(t.name, width - 12).TrimEnd() + " " + P(t.fill), 'w', t.broken ? "FAULT" : (t.flow >= 0 ? "+" : "") + P(t.flow), t.broken ? 'a' : 'g'));
                if (r.Tanks.Count == 0) l.Add(new Line("NO BALLAST", 'k'));
                foreach (var p in r.Pumps.Where(p => p.broken)) Pair(p.name, "FAULT", 'a');
                Pair("DRAIN PUMPS", r.PumpsMax ? "MAX" : "AUTO", 'g');
                break;
            case EcamPage.Hull:
            {
                Pair("ROOM", "O2  H2O", 'w');
                l[^1] = l[^1] with { Small = true };
                var rooms = r.Rooms.Where(m => !m.Wet).OrderByDescending(m => m.Breaches + m.Fires + m.Intruders).ThenByDescending(m => m.Water).ThenBy(m => m.O2);
                foreach (Room m in rooms)
                {
                    string flag = m.Breaches > 0 ? "BRCH" : m.Fires > 0 ? "FIRE" : m.Intruders > 0 ? "INTR" : "";
                    string vals = $"{P(m.O2),4} {P(m.Water),4}";
                    char c = flag != "" ? 'r' : m.Water >= 30 || m.O2 < 70 ? 'a' : 'g';
                    l.Add(new Line(Text.Fit(m.Name, width - vals.Length - 6).TrimEnd() + (flag != "" ? " " + flag : ""), flag != "" ? 'r' : 'w', vals, c));
                }
                break;
            }
            case EcamPage.Door:
                foreach (var d in r.Doors) Pair(d.name, d.state, d.colour);
                if (r.Doors.Count == 0) l.Add(new Line("NO OUTER DOOR", 'k'));
                break;
            case EcamPage.Wpn:
                foreach (var w in r.Weapons) { l.Add(new Line(w.name, 'w')); l.Add(new Line("", 'w', w.state, w.colour)); }
                if (r.Weapons.Count == 0) l.Add(new Line("NO WEAPON", 'k'));
                break;
            case EcamPage.Apu:
                if (r.Apus.Count == 0) { l.Add(new Line("NO APU", 'k')); break; }
                foreach (ApuRow a in r.Apus)
                {
                    l.Add(new Line(a.Name, 'w', a.State, a.Colour));
                    if (r.Apus.Count > 1) { Pair(" N / EGT", (int)a.N + "% " + (int)a.Egt + "C", a.Egt > Apu.EgtLimit ? 'a' : 'g'); }
                    else { Pair("N", P(a.N), 'g'); Pair("EGT", (int)a.Egt + " C", a.Egt > Apu.EgtLimit ? 'a' : 'g'); }
                    Pair(" GEN", !a.GenOn ? "OFF" : $"{(int)a.OutKw}/{(int)a.LoadKw} KW", !a.GenOn ? 'w' : a.Avail ? 'g' : 'k');
                    Pair(" FUEL", a.Bottles + (a.Diesel ? " DSL " : " ETH ") + P(a.FuelPct), a.Bottles <= 2 ? 'a' : 'g');
                    if (a.Minutes >= 0) Pair(" ENDUR", (int)a.Minutes + " MIN", a.Minutes < 10 ? 'a' : 'g');
                    if (a.Condition < 100) Pair(" COND", P(a.Condition), Level(a.Condition, 30));
                }
                if (r.Apus.Count > 1) Pair("TOTAL", (int)r.ApuKw + " KW", 'g');
                break;
            case EcamPage.Stn:
                if (r.Stn == null) { l.Add(new Line(r.Station ? "NO STATION DATA" : "NOT A STATION", 'k')); }
                else
                {
                    StationRow st = r.Stn;
                    if (st.Pop >= 0) Pair("POPULATION", st.Bunks >= 0 ? $"{(int)st.Pop}/{(int)st.Bunks}" : ((int)st.Pop).ToString(), st.Bunks >= 0 && st.Pop > st.Bunks ? 'a' : 'g');
                    if (st.Food >= 0) Pair("FOOD", ((int)st.Food).ToString(), st.Food < st.Pop ? 'a' : 'g');
                    if (st.Ethanol >= 0) Pair("ETHANOL", ((int)st.Ethanol).ToString(), st.Ethanol < 4 ? 'a' : 'g');
                    if (st.Happiness >= 0) Pair("HAPPINESS", ((int)st.Happiness).ToString(), 'g');
                    Pair("NESTS", ((int)st.Nests).ToString(), st.Nests > 0 ? 'r' : 'g');
                }
                foreach (var g in r.Gens) Pair(g.name + " FUEL", g.broken ? "FAULT" : P(g.fuel), g.broken ? 'a' : Level(g.fuel, 20));
                if (r.Apus.Count > 0) Pair("APU OUT", (int)r.ApuKw + " KW", 'g');
                if (r.HasReactor) Pair("RCT OUT", (int)r.OutKw + " KW", 'g');
                if (r.O2Gens > 0) Pair("O2 GEN", $"{r.O2GensOk}/{r.O2Gens}", r.O2GensOk < r.O2Gens ? 'a' : 'g');
                break;
            case EcamPage.Sts:
                if (r.Crush > 0) l.Add(new Line(Act("MAX DEPTH", (int)(r.Crush - 200f) + " M", width), 'c'));
                if (r.HasEngine && r.EngCondition < 30) l.Add(new Line(Act("SPD", "REDUCE", width), 'c'));
                if (r.Inop.Count > 0)
                {
                    l.Add(Line.Blank);
                    l.Add(new Line("INOP SYS", 'a'));
                    foreach (string s in r.Inop) l.Add(new Line(s, 'a'));
                }
                else l.Add(new Line("NORMAL", 'g'));
                break;
        }
        // fit the lines into the width
        for (int i = 0; i < l.Count; i++)
        {
            Line x = l[i];
            int room = Math.Max(0, width - x.Right.Length - (x.Right.Length > 0 ? 1 : 0));
            l[i] = x with { Left = Text.Fit(x.Left, room).TrimEnd() };
        }
        return l.Count > rows ? l.Take(rows).ToList() : l;
    }
}
