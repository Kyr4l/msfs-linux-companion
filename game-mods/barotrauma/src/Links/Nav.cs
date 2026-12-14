// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// NAV: the waypoints of the level (START, END, beacon, caves, wrecks, ruins, missions), the F-PLN built from them with a
// DISCONTINUITY after each objective, and the leg being flown: a path from the planner, near top speed, slowing for where the crew
// works, docking where there is a port that fits.
using System.Globalization;
using Barotrauma;
using Barotrauma.Items.Components;
using Microsoft.Xna.Framework;

namespace McduCompanion.Links;

public enum WptKind { Start, End, Beacon, Cave, Wreck, Ruin, Mission }

public sealed class Wpt
{
    public string Ident;
    public WptKind Kind;
    public Vector2 Pos;
    public Submarine Target;  // outpost, beacon, wreck, ruin
    public string Note = "";  // LAT REV: "R-29 WRECK  TOP HATCH"
    // A mission's waypoint: its sonar marker, which can move (a monster mission's follows its monsters). Moving: it has moved;
    // Done: the mission shows no marker any more (the monsters are dead, the item found).
    public Mission Source;
    public Vector2? Origin;  // where its marker was first seen
    public bool Moving, Done;

    public string KindName => Kind switch
    {
        WptKind.Start => "START", WptKind.End => "END", WptKind.Beacon => "BEACON", WptKind.Cave => "CAVE",
        WptKind.Wreck => "WRECK", WptKind.Ruin => "RUINS", _ => "MISSION",
    };
}

public sealed class Leg
{
    public Wpt Wpt;
    public bool Disc;      // F-PLN DISCONTINUITY after it: the sub holds there
    public bool? Dock;     // LAT REV on a wreck: DOCK or STANDOFF for this one (null: the SURV setting)
}

public static class Waypoints
{
    public static List<Wpt> Scan()
    {
        var list = new List<Wpt>();
        Level level = Level.Loaded;
        if (level == null) return list;
        list.Add(new Wpt { Ident = "START", Kind = WptKind.Start, Pos = level.StartOutpost?.WorldPosition ?? level.StartPosition, Target = level.StartOutpost });
        list.Add(new Wpt { Ident = "END", Kind = WptKind.End, Pos = level.EndOutpost?.WorldPosition ?? level.EndPosition, Target = level.EndOutpost });
        if (level.BeaconStation != null)
            list.Add(new Wpt { Ident = "BCN1", Kind = WptKind.Beacon, Pos = level.BeaconStation.WorldPosition, Target = level.BeaconStation });
        int n = 0;
        foreach (var cave in level.Caves.OrderBy(c => c.StartPos.X))
            list.Add(new Wpt { Ident = "CAVE" + ++n, Kind = WptKind.Cave, Pos = cave.StartPos.ToVector2() });
        n = 0;
        foreach (Submarine w in (level.Wrecks ?? new List<Submarine>()).Where(w => w != null).OrderBy(w => w.WorldPosition.X))
        {
            var wp = new Wpt { Ident = "WRK" + ++n, Kind = WptKind.Wreck, Pos = w.WorldPosition, Target = w };
            var port = Docking.Ports(w).FirstOrDefault();
            wp.Note = Text.Fit(Text.Upper(w.Info?.Name ?? "WRECK"), 11) + " " + (port == null ? "NO PORT" : Docking.SideName(port, w) + " PORT");
            list.Add(wp);
        }
        n = 0;
        foreach (var ruin in (level.Ruins ?? new()).OrderBy(r => r.Area.Center.X))
            list.Add(new Wpt { Ident = "RUIN" + ++n, Kind = WptKind.Ruin, Pos = ruin.Area.Center.ToVector2(), Target = ruin.Submarine });
        n = 0;
        foreach (Mission m in GameMain.GameSession?.Missions ?? Enumerable.Empty<Mission>())
            foreach (var (label, pos) in m.SonarLabels)
                if (n < 9) list.Add(new Wpt { Ident = "MSN" + ++n, Kind = WptKind.Mission, Pos = pos, Source = m, Note = Text.Fit(Text.Upper(label.Value ?? ""), 24) });
        return list;
    }
}

// Docking ports: which of ours fits which of theirs (a top port takes a bottom one, a left port a right one).
public static class Docking
{
    public static IEnumerable<DockingPort> Ports(Submarine s) =>
        s == null ? Enumerable.Empty<DockingPort>() :
        DockingPort.List.Where(p => p != null && p.Item.Submarine == s && !p.Item.Removed);

    public enum Side { Top, Bottom, Left, Right }

    // The side a port faces: the game's own direction (away from the hull its hatch opens into, or as forced in the editor); the
    // place against the sub's centre only when the game has none (on a large station a port can sit on the far side of the centre).
    public static Side SideOf(DockingPort p, Submarine s)
    {
        int dir = 0;
        try { dir = p.GetDir(); } catch (Exception) { }
        if (dir == 0)
        {
            Vector2 d = p.Item.WorldPosition - s.WorldPosition;
            dir = p.IsHorizontal ? (d.X >= 0 ? 1 : -1) : (d.Y >= 0 ? 1 : -1);
        }
        return p.IsHorizontal ? (dir > 0 ? Side.Right : Side.Left) : (dir > 0 ? Side.Top : Side.Bottom);
    }

    public static string SideName(DockingPort p, Submarine s) => SideOf(p, s).ToString().ToUpperInvariant();

    private static Side Opposite(Side s) => s switch { Side.Top => Side.Bottom, Side.Bottom => Side.Top, Side.Left => Side.Right, _ => Side.Left };

    // A pair of free ports, ours then theirs; "AUTO" or a side picks ours.
    public static (DockingPort ours, DockingPort theirs)? Pair(Submarine us, Submarine them, string want)
    {
        var mine = Ports(us).Where(p => !p.Docked).ToList();
        if (want != "AUTO") mine = mine.Where(p => SideName(p, us) == want).ToList();
        foreach (DockingPort t in Ports(them).Where(p => !p.Docked).OrderBy(p => p.IsHorizontal ? 1 : 0))
        {
            Side need = Opposite(SideOf(t, them));
            var o = mine.FirstOrDefault(p => p.IsHorizontal == t.IsHorizontal && SideOf(p, us) == need);
            if (o != null) return (o, t);
        }
        return null;
    }

    // Our sub's centre when our port touches theirs, and a point straight out from there to start the final approach.
    public static (Vector2 docked, Vector2 approach) Spots(Submarine us, DockingPort ours, DockingPort theirs, float out_)
    {
        Vector2 offset = ours.Item.WorldPosition - us.WorldPosition;
        Vector2 docked = theirs.Item.WorldPosition - offset;
        // straight out from their port
        Side ts = SideOf(theirs, theirs.Item.Submarine);
        Vector2 dir = ts switch { Side.Top => Vector2.UnitY, Side.Bottom => -Vector2.UnitY, Side.Left => -Vector2.UnitX, _ => Vector2.UnitX };
        float gap = theirs.IsHorizontal ? Math.Abs(theirs.DistanceTolerance.X) : Math.Abs(theirs.DistanceTolerance.Y);
        docked += dir * Math.Min(gap * 0.5f, 50f);
        return (docked, docked + dir * out_);
    }
}

public sealed class FlightPlan : IDisposable
{
    private readonly Brain b;
    public FlightPlan(Brain brain) => b = brain;

    public readonly List<Leg> Legs = new();
    public List<Wpt> Known { get; private set; } = new();
    public int Active;  // the TO leg
    public Leg To => Active >= 0 && Active < Legs.Count ? Legs[Active] : null;

    // DIR TO's temporary plan (yellow): the waypoint to fly to, before INSERT*
    public Wpt DirTemp;

    private enum Phase { Idle, Planning, Flying, Final, Holding }
    private Phase phase = Phase.Idle;
    private readonly Planner planner = new();
    private List<Vector2> path = new();
    private int pathIdx;
    private Vector2 stopPoint, holdPoint;
    private double dockSentAt = -100, finalLogAt = -100;
    private Vector2? finalSpot;
    private (DockingPort ours, DockingPort theirs)? dockPair;
    private Vector2 wreckPosAtPlan, targetAtPlan;
    private float stuckFor, scanTimer = 99, waitStart, missionTimer;
    private double plannedAt = -100;
    private bool built, quietPlan, restartLeg;
    private string planKey = "";
    // A moving mission waypoint: the path is planned again once it has moved this far (at most every 4 s), and the sub stops
    // this far from it, on its own side (a monster's marker: in gun range, not in its jaws).
    private const float FollowM = 15f, MovingStandoffM = 20f, ReplanEvery = 4f;

    public bool Planning => phase == Phase.Planning;
    public bool Holding => phase == Phase.Holding;
    public bool Final => phase == Phase.Final;
    // the TO leg ends at a port: APPR is armed until the final approach
    public bool DockLeg => phase == Phase.Flying && dockPair != null;
    // Stopped: holding, planning or idle. The terminal's own autopilot holds this point then.
    public bool WantsHold => phase is Phase.Holding or Phase.Planning or Phase.Idle;

    // NAV flies the F-PLN now (else the nav terminal shows the dashed path NAV would fly from here).
    public bool NavFlies => b.Ap && b.Lat == Lateral.Nav;

    // The path for the nav terminal's display (world positions), at most max points: what is left of the path NAV flies (flown), or
    // the dashed one from the sub to the TO waypoint while NAV does not fly.
    public List<Vector2> Route(int max, out bool flown)
    {
        var pts = new List<Vector2>();
        flown = NavFlies;
        if (flown)
        {
            if (phase is Phase.Flying or Phase.Final && path.Count > 0) pts.Add(b.Pos);
            if (phase is Phase.Flying or Phase.Final)
                for (int i = Math.Min(pathIdx, path.Count); i < path.Count; i++) pts.Add(path[i]);
        }
        else if (preview.Count > 1)
        {
            pts.Add(b.Pos);
            for (int i = 1; i < preview.Count; i++) pts.Add(preview[i]);
        }
        while (pts.Count > max)  // every other point, the last kept
        {
            var fewer = new List<Vector2>();
            for (int i = 0; i < pts.Count; i += 2) fewer.Add(pts[i]);
            if (fewer[^1] != pts[^1]) fewer.Add(pts[^1]);
            pts = fewer;
        }
        return pts;
    }
    public Vector2 HoldPoint => holdPoint == Vector2.Zero ? b.Pos : holdPoint;

    public void Update(float dt)
    {
        if ((scanTimer += dt) >= 10f)
        {
            scanTimer = 0;
            Known = Waypoints.Scan();
            if (!built && Known.Count > 0) { built = true; BuildDefault(); }
        }
        if ((missionTimer += dt) >= 1f) { missionTimer = 0; FollowMissions(); }
        if (planner.TryTake(out var result))
        {
            bool quiet = quietPlan;
            quietPlan = false;
            if (restartLeg) { restartLeg = false; StartLeg(); }
            else if (quiet && (!result.Reached || result.Path.Count == 0 || phase != Phase.Flying)) { /* keep the path flown */ }
            else if (result.Path.Count == 0) { b.Say(result.Problem == "" ? "WPT NOT REACHABLE" : result.Problem); phase = Phase.Holding; holdPoint = b.Pos; }
            else
            {
                path = result.Path;
                pathIdx = Math.Min(1, path.Count - 1);
                phase = Phase.Flying;
                if (!result.Reached) b.Say("WPT NOT REACHABLE");
                else if (b.Message == "PLEASE WAIT") b.Say("");
            }
        }
        UpdatePreview();
        if (!NavFlies) return;
        // a wreck being driven away: plan again
        if (To?.Wpt.Kind == WptKind.Wreck && To.Wpt.Target != null && phase is Phase.Flying or Phase.Final &&
            Vector2.Distance(To.Wpt.Target.WorldPosition, wreckPosAtPlan) > 5f * Brain.U)
            StartLeg();
        // a moving mission waypoint (a monster's marker): plan again while flying, without stopping; set off again once reached
        if (To is { Wpt.Source: not null } to && Timing.TotalTime - plannedAt > ReplanEvery)
        {
            if (to.Wpt.Done && phase == Phase.Flying) { b.Say(to.Wpt.Ident + " DONE"); phase = Phase.Holding; holdPoint = b.Pos; }
            else if (!to.Wpt.Done && Vector2.Distance(to.Wpt.Pos, targetAtPlan) > FollowM * Brain.U)
            {
                if (phase == Phase.Flying) Replan(to);
                else if (phase == Phase.Holding && to.Wpt.Moving) StartLeg();
            }
        }
        // stuck against something: plan again
        if (phase == Phase.Flying && b.Vel.Length() < 0.3f) { if ((stuckFor += dt) > 10f) { stuckFor = 0; StartLeg(); } }
        else stuckFor = 0;
    }

    // The default F-PLN: the missions' places, then END, each objective with a DISCONTINUITY after it.
    private void BuildDefault()
    {
        Legs.Clear();
        foreach (Wpt w in Known.Where(w => w.Kind == WptKind.Mission).OrderBy(w => w.Pos.X)) Legs.Add(new Leg { Wpt = w, Disc = true });
        if (Known.FirstOrDefault(w => w.Kind == WptKind.End) is { } end) Legs.Add(new Leg { Wpt = end, Disc = true });
        Active = 0;
    }

    public Wpt Find(string ident) => Known.FirstOrDefault(w => string.Equals(w.Ident, ident, StringComparison.OrdinalIgnoreCase));

    // NAV engaged (HDG push, DIR TO): fly the TO leg.
    public void Activate()
    {
        if (To == null) { b.Say("NO F-PLN"); phase = Phase.Holding; holdPoint = b.Pos; return; }
        StartLeg();
    }

    public void StartLeg()
    {
        Leg leg = To;
        if (leg == null) { phase = Phase.Holding; holdPoint = b.Pos; return; }
        // a moving waypoint's plan still runs: this one starts when it ends (two searches can't share the planner)
        if (planner.Busy && quietPlan) { restartLeg = true; phase = Phase.Planning; waitStart = (float)Timing.TotalTime; holdPoint = b.Pos; b.Say("PLEASE WAIT"); return; }
        finalSpot = null;
        dockPair = null;
        dockSentAt = -100;
        stopPoint = StopFor(leg);
        if (leg.Wpt.Target != null) wreckPosAtPlan = leg.Wpt.Target.WorldPosition;
        targetAtPlan = leg.Wpt.Pos;
        plannedAt = Timing.TotalTime;
        quietPlan = false;
        var ignore = leg.Wpt.Target != null && finalSpot.HasValue ? new[] { leg.Wpt.Target } : null;
        planKey = ignore == null ? SubsKey() : "";
        if (planner.Start(b.Sub, stopPoint, ignore)) { phase = Phase.Planning; waitStart = (float)Timing.TotalTime; holdPoint = b.Pos; b.Say("PLEASE WAIT"); }
    }

    // The mission markers move: each mission waypoint in the F-PLN (and DIR TO's) follows the nearest of its mission's markers,
    // once a second. None left: Done, it stays where it was.
    private void FollowMissions()
    {
        foreach (Wpt w in Legs.Select(l => l.Wpt).Append(DirTemp).Where(w => w?.Source != null).Distinct())
        {
            Vector2? best = null;
            float bestD = float.MaxValue;
            try
            {
                foreach (var (_, pos) in w.Source.SonarLabels)
                {
                    float d = Vector2.DistanceSquared(pos, w.Pos);
                    if (d < bestD) { bestD = d; best = pos; }
                }
            }
            catch (Exception) { continue; }
            w.Done = best == null;
            if (best == null) continue;
            w.Origin ??= w.Pos;
            if (Vector2.Distance(best.Value, w.Origin.Value) > 5f * Brain.U) w.Moving = true;
            w.Pos = best.Value;
        }
    }

    // Planned again toward the TO waypoint's new place while the sub flies the old path (taken when the new one is found).
    // The rock is the last plan's, unless something docked or undocked since.
    private void Replan(Leg leg)
    {
        if (planner.Busy) return;
        Vector2 stop = Spot(leg, out _, out _, quiet: true);
        string key = SubsKey();
        bool started = key == planKey && planner.LastGrid != null ? planner.StartOnLastGrid(b.Pos, stop) : planner.Start(b.Sub, stop);
        if (!started) return;
        planKey = key;
        quietPlan = true;
        stopPoint = stop;
        targetAtPlan = leg.Wpt.Pos;
        plannedAt = Timing.TotalTime;
    }

    private string SubsKey() => b.Sub == null ? "" : (Level.Loaded?.Seed ?? "") + "|" +
        string.Join(",", b.Sub.GetConnectedSubs().Append(b.Sub).Select(s => s.ID).Distinct().OrderBy(i => i));

    // Where the sub stops for a waypoint (and, when it docks there, the final spot). The planner then moves the stop to open water
    // nearby (a cave's mouth, a ruin: room for divers around the hull).
    private Vector2 StopFor(Leg leg)
    {
        Vector2 stop = Spot(leg, out var pair, out var final, quiet: false);
        dockPair = pair;
        finalSpot = final;
        return stop;
    }

    private Vector2 Spot(Leg leg, out (DockingPort ours, DockingPort theirs)? dockAt, out Vector2? final, bool quiet)
    {
        dockAt = null;
        final = null;
        Wpt w = leg.Wpt;
        Submarine t = w.Target;
        bool dockable = t != null && w.Kind is WptKind.Start or WptKind.End or WptKind.Beacon || (w.Kind == WptKind.Wreck && (leg.Dock ?? b.WrecksDock));
        if (dockable && t != null)
        {
            var pair = Docking.Pair(b.Sub, t, b.DockPort);
            if (pair != null)
            {
                var (docked, approach) = Docking.Spots(b.Sub, pair.Value.ours, pair.Value.theirs, 20f * Brain.U);
                dockAt = pair;
                final = docked;
                return approach;
            }
            if (w.Kind == WptKind.Wreck && !quiet) b.Say("WRECK NO DOCK PORT");
        }
        float off = w.Kind switch { WptKind.Beacon => 30f, WptKind.Cave => 0f, WptKind.Wreck or WptKind.Ruin => 25f, _ => 0f };
        if (t == null && w.Moving)
        {
            Vector2 d0 = b.Pos - w.Pos;
            if (d0.LengthSquared() < 1) return w.Pos;
            d0.Normalize();
            return w.Pos + d0 * (HalfExtent(b.Sub, -d0) + MovingStandoffM * Brain.U);
        }
        if (t == null || off <= 0) return w.Pos;
        // off the target's hull, on our side
        Vector2 c = t.WorldPosition, d = b.Pos - c;
        if (d.LengthSquared() < 1) d = Vector2.UnitY;
        d.Normalize();
        float r = HalfExtent(t, d) + HalfExtent(b.Sub, -d) + off * Brain.U;
        return c + d * r;
    }

    private static float HalfExtent(Submarine s, Vector2 dir)
    {
        Rectangle br = s.Borders;
        float hw = br.Width / 2f, hh = br.Height / 2f;
        float tx = Math.Abs(dir.X) < 1e-3f ? float.MaxValue : hw / Math.Abs(dir.X);
        float ty = Math.Abs(dir.Y) < 1e-3f ? float.MaxValue : hh / Math.Abs(dir.Y);
        return Math.Min(tx, ty);
    }

    // The velocity NAV wants now, m/s.
    public Vector2 Desired(float dt)
    {
        switch (phase)
        {
            case Phase.Planning:
            case Phase.Holding:
            case Phase.Idle:
                return Hold(holdPoint);
        }
        if (phase == Phase.Final) return FinalApproach();
        // follow the path: stay on the line (the point 6 m ahead of where the sub is along it), and slow down before each turn so
        // the sub's weight does not carry it wide into the rock
        while (pathIdx < path.Count - 1 && Along(pathIdx) >= 1f) pathIdx++;
        Vector2 end = path[^1];
        float distEnd = Remaining();
        if (distEnd < 2f * Brain.U && b.Vel.Length() < 0.5f) { Arrived(); return Hold(holdPoint); }
        Vector2 target = Ahead(6f * Brain.U);
        Vector2 dir = target - b.Pos;
        if (dir.LengthSquared() < 1) return Hold(end);
        dir.Normalize();
        float top = b.TopSpeed * (b.Exped ? 1f : 0.92f);
        const float Brake = 0.25f;  // m/s²
        float v = Math.Min(top, Math.Max(MathF.Sqrt(2f * Brake * distEnd / Brain.U), 0.4f));
        // the turns ahead (within 80 m): 1.5 m/s at 45°, 0.6 m/s at 90° and more
        float upTo = Vector2.Distance(b.Pos, path[pathIdx]) / Brain.U;
        for (int i = pathIdx; i < path.Count - 1 && upTo < 80f; i++)
        {
            Vector2 inDir = path[i] - (i == pathIdx ? b.Pos : path[i - 1]), outDir = path[i + 1] - path[i];
            if (inDir.LengthSquared() > 1 && outDir.LengthSquared() > 1)
            {
                float cos = Vector2.Dot(Vector2.Normalize(inDir), Vector2.Normalize(outDir));
                float turn = MathHelper.ToDegrees(MathF.Acos(MathHelper.Clamp(cos, -1f, 1f)));
                if (turn > 10f)
                {
                    float corner = MathHelper.Lerp(top, 0.6f, MathHelper.Clamp((turn - 10f) / 80f, 0f, 1f));
                    v = Math.Min(v, MathF.Sqrt(corner * corner + 2f * Brake * upTo));
                }
            }
            upTo += Vector2.Distance(path[i], path[i + 1]) / Brain.U;
        }
        // close to the rock: slower (the planner's clearance; 1 m/s at 3 m, full speed from 12 m)
        if (planner.ClearanceAt(b.Pos) is { } clr && clr < 12f) v = Math.Min(v, MathHelper.Lerp(1f, top, MathHelper.Clamp((clr - 3f) / 9f, 0f, 1f)));
        v = Math.Max(v, 0.3f);
        if (finalSpot != null && distEnd < 20f * Brain.U) v = Math.Min(v, 1.5f);
        Vector2 want = dir * v;
        want = b.Sensors.Avoid(want, v);
        return want;
    }

    // How far along segment i-1 -> i the sub is (0 at its start, 1 at its end).
    private float Along(int i)
    {
        if (i <= 0) return 1f;
        Vector2 a = path[i - 1], ab = path[i] - a;
        float len2 = ab.LengthSquared();
        return len2 < 1 ? 1f : Vector2.Dot(b.Pos - a, ab) / len2;
    }

    // The point on the path a given distance ahead of the sub's place along it.
    private Vector2 Ahead(float dist)
    {
        int i = pathIdx;
        if (i <= 0) return path[Math.Min(i, path.Count - 1)];
        Vector2 a = path[i - 1], ab = path[i] - a;
        Vector2 at = a + ab * MathHelper.Clamp(Along(i), 0f, 1f);
        while (i < path.Count)
        {
            float left = Vector2.Distance(at, path[i]);
            if (left >= dist) return at + Vector2.Normalize(path[i] - at) * dist;
            dist -= left;
            at = path[i];
            i++;
        }
        return path[^1];
    }

    public float? Clearance(Vector2 centre) => planner.ClearanceAt(centre);

    private float Remaining()
    {
        float d = Vector2.Distance(b.Pos, path[Math.Min(pathIdx, path.Count - 1)]);
        for (int i = pathIdx; i < path.Count - 1; i++) d += Vector2.Distance(path[i], path[i + 1]);
        return d;
    }

    private Vector2 Hold(Vector2 at)
    {
        Vector2 d = (at - b.Pos) / Brain.U;  // m
        Vector2 v = d * 0.15f - b.Vel * 0.3f;
        return v.Length() > 1.5f ? Vector2.Normalize(v) * 1.5f : v;
    }

    private void Arrived()
    {
        Leg leg = To;
        if (finalSpot != null && dockPair != null)
        {
            // the last straight line: does the hull fit there, against the rock?
            bool? fits = planner.Fits(finalSpot.Value);
            if (fits == false) { Diag.Log("dock path blocked"); b.Say("DOCK PATH BLOCKED"); phase = Phase.Holding; holdPoint = b.Pos; return; }
            Diag.Log($"final approach to {To?.Wpt.Ident}: port {dockPair.Value.ours.Item.ID} to {dockPair.Value.theirs.Item.Submarine?.Info?.Name} port {dockPair.Value.theirs.Item.ID}");
            phase = Phase.Final;
            return;
        }
        holdPoint = path.Count > 0 ? path[^1] : stopPoint;  // where the path ends: the planner may have moved the stop to open water
        if (leg != null && NearHostile(stopPoint)) b.Say("HOSTILE NEAR WPT");
        Next(leg);
    }

    private Vector2 FinalApproach()
    {
        Vector2 spot = finalSpot ?? b.Pos;
        var pair = dockPair;
        if (pair != null && (pair.Value.ours.Docked || b.Sub.DockedTo.Contains(pair.Value.theirs.Item.Submarine)))
        {
            b.Say("DOCKED");
            holdPoint = b.Pos;
            Next(To);
            return Vector2.Zero;
        }
        bool inRange = pair?.ours.AnotherPortInProximity ?? false;
        if (Timing.TotalTime - finalLogAt > 10)
        {
            finalLogAt = Timing.TotalTime;
            Vector2 gap = pair == null ? Vector2.Zero : (pair.Value.theirs.Item.WorldPosition - pair.Value.ours.Item.WorldPosition) / Brain.U;
            Diag.Log(FormattableString.Invariant($"final approach: {Vector2.Distance(spot, b.Pos) / Brain.U:0.0} m from the spot, ports {gap.X:0.00} / {gap.Y:0.00} m apart ") +
                     FormattableString.Invariant($"(reach {(pair?.ours.DistanceTolerance.X ?? 0) / Brain.U:0.00} / {(pair?.ours.DistanceTolerance.Y ?? 0) / Brain.U:0.00}), in reach {inRange}"));
        }
        if (inRange)
        {
            // docked at once (wreck, outpost, beacon): one toggle, then again only if nothing happened (a second toggle while the
            // ports pull together would undock)
            if (Timing.TotalTime - dockSentAt > 6)
            {
                dockSentAt = Timing.TotalTime;
                string why = Fms.Dock(b, prefer: pair?.ours);
                b.Say(why ?? "DOCKING");
            }
            return Hold(spot);
        }
        Vector2 d = (spot - b.Pos) / Brain.U;
        float dist = d.Length();
        if (dist < 0.05f) return Vector2.Zero;
        float v = Math.Min(1.0f, Math.Max(0.2f, dist * 0.2f));
        return Vector2.Normalize(d) * v - b.Vel * 0.2f;
    }

    // The leg is done: at a DISCONTINUITY the sub holds until it is cleared; otherwise the next leg.
    private void Next(Leg leg)
    {
        if (leg == null) { phase = Phase.Holding; return; }
        if (leg.Disc || Active >= Legs.Count - 1)
        {
            phase = Phase.Holding;
            if (holdPoint == Vector2.Zero) holdPoint = b.Pos;
            return;
        }
        Active++;
        StartLeg();
    }

    // CLR on the DISCONTINUITY the sub holds at: on to the next leg.
    public void ClearDisc(int legIndex)
    {
        if (legIndex < 0 || legIndex >= Legs.Count) return;
        Legs[legIndex].Disc = false;
        if (legIndex == Active && phase == Phase.Holding && Active < Legs.Count - 1)
        {
            Active++;
            if (b.Ap && b.Lat == Lateral.Nav) StartLeg();
        }
    }

    public void Insert(int index, Wpt w)
    {
        index = Math.Clamp(index, 0, Legs.Count);
        Legs.Insert(index, new Leg { Wpt = w, Disc = IsObjective(w) });
        if (index < Active) Active++;
        if (index == Active && b.Ap && b.Lat == Lateral.Nav) StartLeg();
    }

    public void Delete(int index)
    {
        if (index < 0 || index >= Legs.Count) return;
        Legs.RemoveAt(index);
        if (index < Active) Active--;
        else if (index == Active && b.Ap && b.Lat == Lateral.Nav) StartLeg();
        Active = Math.Clamp(Active, 0, Math.Max(0, Legs.Count - 1));
    }

    public void NewDest(Wpt w)
    {
        if (Legs.Count > 0 && Legs[^1].Wpt.Kind == WptKind.End) Legs.RemoveAt(Legs.Count - 1);
        Legs.Add(new Leg { Wpt = w, Disc = true });
    }

    // DIR TO INSERT*: straight to that waypoint (dropping the legs before it), NAV on.
    public void DirTo(Wpt w)
    {
        int i = Legs.FindIndex(l => l.Wpt == w);
        if (i < 0) { Legs.Insert(Active, new Leg { Wpt = w, Disc = IsObjective(w) }); i = Active; }
        Legs.RemoveRange(0, i);
        Active = 0;
        DirTemp = null;
    }

    private static bool IsObjective(Wpt w) => w.Kind != WptKind.Start;

    private bool NearHostile(Vector2 p) => b.Sensors.Hostile.Any(c => Vector2.Distance(c.Pos, p) < 150f * Brain.U);

    // ---- what the pages show

    public float DistKm(Vector2 a, Vector2 c) => Vector2.Distance(a, c) / Brain.U / 1000f;
    public float DistToKm => To == null ? 0 : (phase is Phase.Flying && path.Count > 0 ? Remaining() : Vector2.Distance(b.Pos, To.Wpt.Pos)) / Brain.U / 1000f;
    public int CourseTo => To == null ? 0 : Course(b.Pos, To.Wpt.Pos);
    public static int Course(Vector2 from, Vector2 to)
    {
        Vector2 d = to - from;
        int c = (int)Math.Round((MathHelper.ToDegrees(MathF.Atan2(d.X, d.Y)) + 360f) % 360f);
        return c == 0 ? 360 : c;
    }
    public float SpeedMs => Math.Max(b.TopSpeed * 0.9f, 0.5f);
    public string EtaText => Fmt.Time(DistToKm * 1000f / SpeedMs);
    public string EtaFor(int legIndex)
    {
        float d = 0;
        Vector2 at = b.Pos;
        for (int i = Active; i <= legIndex && i < Legs.Count; i++) { d += Vector2.Distance(at, Legs[i].Wpt.Pos); at = Legs[i].Wpt.Pos; }
        return Fmt.Time(d / Brain.U / SpeedMs);
    }

    public bool? Fits(Vector2 centre) => planner.Fits(centre);

    // ---- the dashed path: what NAV would fly from where the sub is, while it does not fly (AP off, HDG, TCAS). Planned again when
    // the sub has moved 10 m, at most every 4 s, on the grid of the first plan (only the search runs); none while docked to a station
    // (the station would count as part of our hull).
    private const float PreviewMoveM = 10f, PreviewEvery = 4f;
    private readonly Planner previewPlanner = new() { KeepBuffers = true };
    private List<Vector2> preview = new();
    private Leg previewLeg, previewPending;
    private Vector2 previewFrom, previewTo;
    private Vector2? previewPendingFinal;
    private double previewAt = -100;
    private string previewKey = "";

    private void UpdatePreview()
    {
        Leg leg = To;
        if (previewPlanner.TryTake(out var r))
        {
            if (previewPending != null && previewPending == leg)
            {
                preview = r.Path;
                if (previewPendingFinal is { } f && preview.Count > 0) preview.Add(f);
                previewLeg = leg;
            }
            previewPending = null;
        }
        if (NavFlies || leg == null || !b.Link.Working || b.Sub == null ||
            b.Sub.DockedTo.Any(s => s.Info?.Type is not SubmarineType.Player))
        {
            preview.Clear();
            previewLeg = null;
            return;
        }
        if (previewPlanner.Busy || Timing.TotalTime - previewAt < PreviewEvery) return;
        if (leg == previewLeg && Vector2.Distance(b.Pos, previewFrom) < PreviewMoveM * Brain.U
            && Vector2.Distance(leg.Wpt.Pos, previewTo) < PreviewMoveM * Brain.U) return;
        if (leg != previewLeg) preview.Clear();  // another waypoint: the old line goes at once
        Vector2 stop = Spot(leg, out _, out var final, quiet: true);
        string key = (Level.Loaded?.Seed ?? "") + "|" + string.Join(",", b.Sub.GetConnectedSubs().Append(b.Sub).Select(s => s.ID).Distinct().OrderBy(i => i));
        bool started = key == previewKey && previewPlanner.LastGrid != null
            ? previewPlanner.StartOnLastGrid(b.Pos, stop)
            : previewPlanner.Start(b.Sub, stop);
        if (!started) return;
        previewKey = key;
        previewPending = leg;
        previewPendingFinal = final;
        previewFrom = b.Pos;
        previewTo = leg.Wpt.Pos;
        previewAt = Timing.TotalTime;
    }

    public void Dispose()
    {
        planner.Dispose();
        previewPlanner.Dispose();
    }

    public string PhaseText => phase switch
    {
        Phase.Planning => "PLEASE WAIT", Phase.Holding => "HOLD", Phase.Final => "APPR", Phase.Flying => "NAV", _ => "",
    };

    public static string Alt(Vector2 worldPos)
    {
        float depth = Level.Loaded == null ? 0 : Level.Loaded.GetRealWorldDepth(worldPos.Y);
        return Fmt.Alt(-depth);
    }
}
