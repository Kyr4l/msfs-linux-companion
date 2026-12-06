// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
using Barotrauma;
using Barotrauma.Items.Components;
using FarseerPhysics;
using Microsoft.Xna.Framework;
using Voronoi2;

namespace McduCompanion;

// What the sub's sonar shows, worked out with the game's own rules (its client Sonar.cs): the game only computes its blips while
// someone looks at the sonar screen, so the MCDU cannot read them.
//  - Active: one ping from the sub out to the sonar's range (its range divided by its zoom).
//  - Passive (or active without power): everything making noise pings from where it is, as far as its noise carries on the sonar.
//    The sub's own engines are noise too, so the walls near the sub show up.
//  - A ping shows the cave walls facing it, the level's top and bottom, other subs' hulls and the creatures outside a sub.
//  - Big creatures further away than the screen shows are a direction only. Markers (outposts, missions, subs, labelled
//    things) are shown at any distance, as on the game's screen.
// Positions are relative to the sub, in the game's world units (y up).
internal static class SonarScan
{
    public enum Size { Small, Large, Huge, Diver }

    public sealed record Contact(int Id, Vector2 At, Size Size, float ClosingMs, bool Far);
    public sealed record Marker(string Label, Vector2 At);

    private const int MaxWallPoints = 20000, MaxSources = 32, MaxContacts = 64, MaxMarkers = 32;
    private const float MinRadius = 100f;

    public static bool Scanned { get; private set; }
    public static bool Active { get; private set; }
    public static float Range { get; private set; }  // world units: what the game's sonar screen shows
    public static readonly List<(Vector2 at, Vector2 along, bool sub)> Walls = new();  // points on walls, with the wall's direction
    public static readonly List<Contact> Contacts = new();
    public static readonly List<Marker> Markers = new();

    private static DateTime scannedAt;
    private static Dictionary<int, float> lastDistance = new();
    private static readonly HashSet<string> loggedMass = new();

    // Again at most twice a second, with walls sampled finely enough for a map showing viewRadius across 24 columns.
    public static void Update(float viewRadius)
    {
        DateTime now = DateTime.UtcNow;
        double seconds = (now - scannedAt).TotalSeconds;
        if (Scanned && seconds < 0.45) return;
        scannedAt = now;
        Walls.Clear();
        Contacts.Clear();
        Markers.Clear();
        Scanned = false;
        ItemComponent sonar = Game.Sonar;
        Submarine sub = Game.Sub;
        if (sonar == null || sub == null || Level.Loaded == null) return;
        Scanned = true;

        Vector2 center = sub.WorldPosition;  // a nav terminal is fixed in the sub: the game centres on the sub
        Range = Math.Max(Game.SonarRange / Math.Max(Game.SonarZoom, 1f), MinRadius);
        Active = Game.SonarActive && Game.SonarPowered;
        var connected = sub.GetConnectedSubs().ToHashSet();  // the sub and what is docked to it: not drawn, as in the game
        connected.Add(sub);

        // the pings: (from, radius, sector of a noise source)
        var pings = new List<(Vector2 from, float radius, AITarget sector)>();
        if (Active)
        {
            pings.Add((center, Range, null));
        }
        else
        {
            foreach (AITarget t in AITarget.List)
            {
                if (t.Entity is Character c && !c.IsUnconscious && c.Params.HideInSonar) continue;
                if (t.SoundRange <= 0f || float.IsNaN(t.SoundRange) || float.IsInfinity(t.SoundRange)) continue;
                float radius = t.SoundRange * t.SoundRangeOnSonarMultiplier;
                if (Vector2.DistanceSquared(t.WorldPosition, center) > radius * radius * 2) continue;
                pings.Add((t.WorldPosition, radius, t));
            }
            // the sub's engines, reactor and pumps are all noise at about the same place: the loudest at each place is enough
            pings = pings.GroupBy(p => (MathF.Round(p.from.X / 500f), MathF.Round(p.from.Y / 500f)))
                .Select(g => g.OrderByDescending(p => p.radius).First())
                .OrderBy(p => Vector2.DistanceSquared(p.from, center)).Take(MaxSources).ToList();
        }

        float step = Math.Max(viewRadius / 24f, 20f);  // half a map column
        bool Shown(Vector2 point, (Vector2 from, float radius, AITarget sector) ping) =>
            Vector2.DistanceSquared(point, center) <= Range * Range &&
            Vector2.DistanceSquared(point, ping.from) <= ping.radius * ping.radius &&
            (ping.sector == null || ping.sector.IsWithinSector(point));

        void Line(Vector2 a, Vector2 b, (Vector2, float, AITarget) ping, bool ofSub)
        {
            float length = Vector2.Distance(a, b);
            if (length < 1f) return;
            Vector2 along = (b - a) / length;
            for (float x = 0; x <= length && Walls.Count < MaxWallPoints; x += step)
            {
                Vector2 p = a + along * x;
                if (Shown(p, ping)) Walls.Add((p - center, along, ofSub));
            }
        }

        var seen = new Dictionary<int, Character>();
        foreach (var ping in pings)
        {
            // the cave walls facing the ping
            foreach (VoronoiCell cell in Level.Loaded.GetCells(ping.from, 7))
            {
                foreach (GraphEdge edge in cell.Edges)
                {
                    if (!edge.IsSolid) continue;
                    if (Vector2.Dot(edge.Center + cell.Translation - ping.from, edge.GetNormal(cell)) > 0) continue;
                    Line(edge.Point1 + cell.Translation, edge.Point2 + cell.Translation, ping, false);
                }
            }
            // the level's top and bottom
            float top = Level.Loaded.Size.Y, bottom = Level.Loaded.BottomPos;
            if (top - ping.from.Y < Range) Line(new Vector2(ping.from.X - Range, top), new Vector2(ping.from.X + Range, top), ping, false);
            if (ping.from.Y - bottom < Range) Line(new Vector2(ping.from.X - Range, bottom), new Vector2(ping.from.X + Range, bottom), ping, false);
            // other subs' hulls
            foreach (Submarine other in Submarine.Loaded)
            {
                if (connected.Contains(other) || other.HullVertices == null) continue;
                var v = other.HullVertices;
                for (int i = 0; i < v.Count; i++)
                    Line(ConvertUnits.ToDisplayUnits(v[i]) + other.WorldPosition, ConvertUnits.ToDisplayUnits(v[(i + 1) % v.Count]) + other.WorldPosition, ping, true);
            }
            // the creatures outside a sub
            foreach (Character c in Character.CharacterList)
            {
                if (c == null || c.Removed || seen.ContainsKey(c.ID) || !c.Enabled || c.AnimController?.CurrentHull != null) continue;
                if (!c.IsUnconscious && c.Params.HideInSonar) continue;
                if (c.InDetectable) continue;
                if (Shown(c.WorldPosition, ping)) seen[c.ID] = c;
            }
            // in passive mode the noise itself shows where it comes from
            if (ping.sector?.Entity is Character loud && !loud.Removed && loud.AnimController?.CurrentHull == null &&
                ping.sector.IsWithinSector(center) && Vector2.DistanceSquared(loud.WorldPosition, center) <= Range * Range)
                seen.TryAdd(loud.ID, loud);
        }

        var distances = new Dictionary<int, float>();
        foreach (Character c in seen.Values)
        {
            if (Contacts.Count >= MaxContacts) break;
            Vector2 d = c.WorldPosition - center;
            AddContact(c, d, false, seconds, distances);
        }
        // big creatures further away: a direction only, in both modes
        foreach (Character c in Character.CharacterList)
        {
            if (Contacts.Count >= MaxContacts) break;
            if (c == null || c.Removed || seen.ContainsKey(c.ID) || !c.Enabled || c.IsUnconscious || c.AnimController?.CurrentHull != null) continue;
            if (c.Params.HideInSonar || c.Params.DistantSonarRange <= 0f) continue;
            Vector2 d = c.WorldPosition - center;
            if (d.LengthSquared() <= Range * Range || d.LengthSquared() > c.Params.DistantSonarRange * c.Params.DistantSonarRange) continue;
            AddContact(c, d, true, seconds, distances);
        }
        lastDistance = distances;

        AddMarkers(center, connected);
    }

    private static void AddContact(Character c, Vector2 d, bool far, double seconds, Dictionary<int, float> distances)
    {
        float metres = d.Length() * Physics.DisplayToRealWorldRatio;
        float closing = lastDistance.TryGetValue(c.ID, out float before) && seconds > 0 && seconds < 2 ? (float)((before - metres) / seconds) : 0f;
        distances[c.ID] = metres;
        Contacts.Add(new Contact(c.ID, d, SizeOf(c), closing, far));
    }

    // From the creature's mass, as the game sizes its blips. The limits are a first guess: each kind's mass is logged once.
    private static Size SizeOf(Character c)
    {
        if (c.IsHuman) return Size.Diver;
        string species = c.SpeciesName.Value;
        if (loggedMass.Count < 64 && loggedMass.Add(species)) Plugin.Log($"sonar: {species} mass {c.Mass:0}");
        return c.Mass < 100f ? Size.Small : c.Mass < 1000f ? Size.Large : Size.Huge;
    }

    private static void AddMarkers(Vector2 center, HashSet<Submarine> connected)
    {
        void Add(string label, Vector2 at)
        {
            if (Markers.Count < MaxMarkers && !string.IsNullOrWhiteSpace(label)) Markers.Add(new Marker(label, at - center));
        }

        foreach (AITarget t in AITarget.List)
        {
            if (t.InDetectable || string.IsNullOrEmpty(t.SonarLabel?.Value) || t.SoundRange <= 0f) continue;
            float radius = t.SoundRange * t.SoundRangeOnSonarMultiplier;
            if (Vector2.DistanceSquared(t.WorldPosition, center) < radius * radius) Add(t.SonarLabel.Value, t.WorldPosition);
        }
        Level level = Level.Loaded;
        void Outpost(Location location, Submarine outpost, Vector2 at)
        {
            DockingPort port = DockingPort.List.FirstOrDefault(p => p.Item.Submarine == outpost && !p.Docked);
            if (port != null) at.X = port.Item.WorldPosition.X;
            Add(location.DisplayName.Value, at);
        }
        if (level.StartLocation?.Type is { ShowSonarMarker: true }) Outpost(level.StartLocation, level.StartOutpost, level.StartExitPosition);
        if (level is { EndLocation.Type.ShowSonarMarker: true, Type: LevelData.LevelType.LocationConnection })
            Outpost(level.EndLocation, level.EndOutpost, level.EndExitPosition);
        foreach (var cave in level.Caves)
            if (cave.MissionsToDisplayOnSonar.Any()) Add("CAVE", cave.StartPos.ToVector2());
        foreach (Mission mission in GameMain.GameSession?.Missions ?? Enumerable.Empty<Mission>())
        {
            if (!mission.Prefab.ShowSonarLabels) continue;
            foreach (var (label, at) in mission.SonarLabels) Add(label.Value, at);
        }
        CharacterTeamType team = Game.Team;
        foreach (Submarine other in Submarine.Loaded)
        {
            if (!other.ShowSonarMarker || connected.Contains(other) || other.IsAboveLevel) continue;
            if ((other.TeamID == CharacterTeamType.Team1 && team == CharacterTeamType.Team2) ||
                (other.TeamID == CharacterTeamType.Team2 && team == CharacterTeamType.Team1)) continue;  // the other team's sub, hidden as in the game
            Add(other.Info.DisplayName.Value, other.WorldPosition);
        }
    }

    // Metres from the sub's hull to the nearest wall seen straight up, down, left and right (-1: none seen).
    public static (float up, float down, float left, float right) Clearance()
    {
        Submarine sub = Game.Sub;
        if (sub == null || Walls.Count == 0) return (-1, -1, -1, -1);
        Rectangle b = sub.Borders;  // relative to the sub's position, y up: Y is the top
        float x0 = b.X, x1 = b.X + b.Width, y1 = b.Y, y0 = b.Y - b.Height;
        float up = float.MaxValue, down = float.MaxValue, left = float.MaxValue, right = float.MaxValue;
        foreach (var (at, _, ofSub) in Walls)
        {
            if (ofSub) continue;
            if (at.X >= x0 && at.X <= x1)
            {
                if (at.Y > y1) up = Math.Min(up, at.Y - y1);
                else if (at.Y < y0) down = Math.Min(down, y0 - at.Y);
            }
            if (at.Y >= y0 && at.Y <= y1)
            {
                if (at.X > x1) right = Math.Min(right, at.X - x1);
                else if (at.X < x0) left = Math.Min(left, x0 - at.X);
            }
        }
        static float M(float v) => v == float.MaxValue ? -1 : v * Physics.DisplayToRealWorldRatio;
        return (M(up), M(down), M(left), M(right));
    }
}
