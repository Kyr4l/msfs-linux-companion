// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// What the Link autopilot knows: only what the sub could sense. Monsters and other subs once heard on passive sonar (their noise
// reaches the sub, as the game's passive sonar shows it) or seen (close, a clear line); active sonar reveals nothing more. Contacts
// are tracked 5 s to tell "closing" from "not closing"; dropped after 60 s unheard; at most 32, nearest first. The sub's turrets
// (place, arc, powered) choose the side to pass on. TCAS: other subs' hulls, TA at 40 m, RA at 20 m.
using Barotrauma;
using FarseerPhysics;
using Barotrauma.Items.Components;
using Microsoft.Xna.Framework;

namespace McduCompanion.Links;

public sealed class Contact
{
    public Entity Entity;
    public bool IsSub;
    public Vector2 Pos;
    public double LastSensed;
    public readonly Queue<(double t, float range)> Ranges = new();  // the last 5 s
    public bool Closing;
    public double ClosingUntil;
    public float RangeM;
}

public sealed class Sensors
{
    public const int MaxContacts = 32;
    private const float SightM = 30f, DropAfter = 60f, TrackFor = 5f, CloseRate = 1f, NearM = 150f;
    public const float TaM = 40f, RaM = 20f;

    private readonly Brain b;
    public Sensors(Brain brain) => b = brain;

    private readonly Dictionary<Entity, Contact> contacts = new();
    public IEnumerable<Contact> All => contacts.Values;
    public IEnumerable<Contact> Hostile => contacts.Values.Where(c => !c.IsSub);
    private string lastWarning = "";

    // turrets: which sides the sub covers
    public bool TopGuns { get; private set; }
    public bool BottomGuns { get; private set; }

    // TCAS
    public bool TaActive { get; private set; }
    public bool RaActive { get; private set; }
    private Vector2 raAway;
    private float nearestSubM = -1;

    public void Update(float dt)
    {
        Submarine sub = b.Sub;
        double now = Timing.TotalTime;
        var ours = sub.GetConnectedSubs().Append(sub).ToHashSet();
        Vector2 centre = sub.WorldPosition;

        // monsters: heard (their noise reaches us) or seen
        foreach (Character c in Character.CharacterList)
        {
            if (c == null || c.Removed || c.IsDead || c.IsHuman || c.IsPet || c.TeamID == CharacterTeamType.Team1 || c.TeamID == CharacterTeamType.FriendlyNPC) continue;
            if (c.Submarine != null && ours.Contains(c.Submarine)) continue;  // inside: the crew's business
            float dist = Vector2.Distance(c.WorldPosition, centre);
            if (dist > 3000f * Brain.U) continue;
            if (Heard(c.AiTarget, centre, dist) || Seen(c.WorldPosition, dist)) Sense(c, false, c.WorldPosition, now);
        }
        // other subs: ours (shuttle, drone, a second player sub) always; the rest heard (engines) or seen
        foreach (Submarine s in Submarine.Loaded)
        {
            if (s == null || ours.Contains(s) || s.Info == null) continue;
            if (s.Info.Type is not (SubmarineType.Player or SubmarineType.AIControlled)) continue;
            if (Moored(s)) continue;  // docked to an outpost, a beacon or a wreck: part of it, not traffic
            float dist = Vector2.Distance(s.WorldPosition, centre);
            if (dist > 3000f * Brain.U) continue;
            bool known = s.TeamID == sub.TeamID || Heard(s.SubBody?.Body != null ? AiTargetOf(s) : null, centre, dist) || Seen(s.WorldPosition, dist);
            if (known) Sense(s, true, s.WorldPosition, now);
        }
        // forget, keep the nearest
        foreach (var e in contacts.Where(kv => kv.Key.Removed || now - kv.Value.LastSensed > DropAfter).Select(kv => kv.Key).ToList()) contacts.Remove(e);
        if (contacts.Count > MaxContacts)
            foreach (var e in contacts.Values.OrderByDescending(c => c.RangeM).Take(contacts.Count - MaxContacts).Select(c => c.Entity).ToList()) contacts.Remove(e);

        Turrets(sub);
        Tcas(sub, ours);
        Warn();
    }

    private static AITarget AiTargetOf(Submarine s) =>
        s.GetItems(false).Select(i => i.AiTarget).Where(t => t != null).OrderByDescending(t => t.SoundRange).FirstOrDefault();

    private static bool Heard(AITarget t, Vector2 centre, float dist)
    {
        if (t == null || t.InDetectable || t.SoundRange <= 0 || float.IsNaN(t.SoundRange)) return false;
        return dist <= t.SoundRange * t.SoundRangeOnSonarMultiplier;
    }

    private bool Seen(Vector2 pos, float dist)
    {
        if (dist > SightM * Brain.U) return false;
        return Submarine.CheckVisibility(ConvertUnits.ToSimUnits(b.Sub.WorldPosition), ConvertUnits.ToSimUnits(pos), ignoreSubs: true) == null;
    }

    private void Sense(Entity e, bool isSub, Vector2 pos, double now)
    {
        if (!contacts.TryGetValue(e, out Contact c)) contacts[e] = c = new Contact { Entity = e, IsSub = isSub };
        c.Pos = pos;
        c.LastSensed = now;
        c.RangeM = Vector2.Distance(pos, b.Sub.WorldPosition) / Brain.U;
        c.Ranges.Enqueue((now, c.RangeM));
        while (c.Ranges.Count > 0 && now - c.Ranges.Peek().t > TrackFor) c.Ranges.Dequeue();
        if (c.Ranges.Count >= 2)
        {
            var first = c.Ranges.Peek();
            double span = now - first.t;
            float rate = span > 0.5 ? (float)((c.RangeM - first.range) / span) : 0;
            if (rate < -CloseRate) { c.Closing = true; c.ClosingUntil = now + 10; }
            else if (now > c.ClosingUntil) c.Closing = false;
        }
    }

    // The sub's guns, looked for again every 10 s (or when the sub changes): the search goes through all its items.
    private readonly List<Turret> guns = new();
    private Submarine gunsOf;
    private double gunsAt = -100;

    private void Turrets(Submarine sub)
    {
        TopGuns = BottomGuns = false;
        if (sub != gunsOf || Timing.TotalTime - gunsAt > 10)
        {
            gunsOf = sub;
            gunsAt = Timing.TotalTime;
            guns.Clear();
            foreach (Item it in sub.GetItems(true)) if (it.GetComponent<Turret>() is { } g) guns.Add(g);
        }
        foreach (Turret t in guns)
        {
            Item i = t.Item;
            if (i == null || i.Removed) continue;
            if (t.GetCurrentPowerConsumption() > 0 && t.Voltage < t.MinVoltage) continue;
            Vector2 lim = t.RotationLimits;  // degrees, 0 right, growing clockwise on screen
            float mid = MathHelper.ToRadians((lim.X + lim.Y) / 2f);
            float up = -MathF.Sin(mid);  // screen y points down
            if (up > 0.3f) TopGuns = true;
            else if (up < -0.3f) BottomGuns = true;
            else if (i.WorldPosition.Y > sub.WorldPosition.Y) TopGuns = true;
            else BottomGuns = true;
        }
    }

    // Hostiles near: pass on the guns' side, slower (quiet when not closing, gunners aiming when closing). EXPED or WARN ONLY: warns only.
    public Vector2 Avoid(Vector2 want, float speed)
    {
        if (b.Exped || b.HostileMode != Hostiles.Avoid) return want;
        Contact near = Hostile.Where(c => c.RangeM < NearM).OrderBy(c => c.RangeM).FirstOrDefault();
        if (near == null) return want;
        float factor = (near.Closing ? b.SpdClosing : b.SpdNotClosing) / 100f;
        Vector2 v = want.Length() > speed * factor && want.LengthSquared() > 0 ? Vector2.Normalize(want) * speed * factor : want;
        // keep it on the covered side: guns on top -> pass below it
        float dy = (near.Pos.Y - b.Sub.WorldPosition.Y) / Brain.U;  // + : it is above us
        float push = 0;
        if (TopGuns && !BottomGuns && dy < 25f) push = -1f;
        else if (BottomGuns && !TopGuns && dy > -25f) push = 1f;
        else if (!TopGuns && !BottomGuns) push = dy > 0 ? -1f : 1f;  // no guns: the wider way round
        if (push != 0)
        {
            float strength = near.Closing ? 0.6f : 1.2f;  // closing: turn the covered side to it, not run
            // only where there is room: 8 m from the rock all along the next 3 s
            Vector2 side = v + new Vector2(0, push * strength);
            bool room = b.Plan != null;
            for (int t = 1; t <= 3 && room; t++) room = b.Plan.Clearance(b.Sub.WorldPosition + side * t * Brain.U) is { } c && c >= 8f;
            if (room) v = side;
        }
        return v;
    }


    private void Warn()
    {
        string w = "";
        if (Hostile.Any(c => c.RangeM < NearM && c.Closing)) w = "HOSTILE CLOSING";
        else if (Hostile.Any(c => c.RangeM < NearM)) w = "HOSTILE DETECTED";
        if (TaActive && w == "") w = "TRAFFIC";
        if (w != lastWarning && w != "" && b.HostileMode != Hostiles.Off) b.Say(w);
        lastWarning = w;
    }

    // ---- TCAS

    private static bool Moored(Submarine s) =>
        s.DockedTo.Any() && s.GetConnectedSubs().Any(x => x.Info?.Type is SubmarineType.Outpost or SubmarineType.OutpostModule
            or SubmarineType.BeaconStation or SubmarineType.Wreck or SubmarineType.Ruin);

    private void Tcas(Submarine sub, HashSet<Submarine> ours)
    {
        TaActive = RaActive = false;
        nearestSubM = -1;
        TcasUnit unit = b.Tcas;
        if (unit == null || unit.Mode == TcasUnit.TcasMode.Off) return;
        Vector2[] mine = Planner.WorldHull(sub);
        foreach (Contact c in contacts.Values.Where(c => c.IsSub))
        {
            if (c.Entity is not Submarine s || s.Removed) continue;
            float d = Planner.Distance(mine, Planner.WorldHull(s)) / Brain.U;
            if (nearestSubM < 0 || d < nearestSubM) nearestSubM = d;
            if (d <= TaM) TaActive = true;
            if (d <= RaM && unit.Mode == TcasUnit.TcasMode.TaRa)
            {
                RaActive = true;
                Vector2 away = sub.WorldPosition - s.WorldPosition;
                raAway = away.LengthSquared() < 1 ? Vector2.UnitY : Vector2.Normalize(away);
            }
        }
    }

    public Vector2 RaEscape() => raAway * Math.Max(1.5f, b.TopSpeed * 0.5f);

    public void PublishTcas(TcasUnit t)
    {
        t.Ta = t.Working && TaActive;
        t.Ra = t.Working && RaActive;
        t.Contacts = t.Working ? contacts.Values.Count(c => c.IsSub) : 0;
        t.NearestM = t.Working && nearestSubM >= 0 ? (int)nearestSubM : -1;
    }
}
