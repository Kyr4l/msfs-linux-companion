// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
using Barotrauma;
using Barotrauma.Items.Components;
using Microsoft.Xna.Framework;

namespace McduCompanion;

// What the pages read from the game. Everything here is what the player's own client knows (no server data), and the sonar contacts
// only what the sub's own sonar shows.
internal static class Game
{
    public enum Region { Head, Torso, LeftArm, RightArm, LeftLeg, RightLeg, Other }

    public static Submarine Sub => Submarine.MainSub;
    public static bool InRound => GameMain.GameSession?.IsRunning == true && Submarine.MainSub != null;
    public static CharacterTeamType Team => Character.Controlled?.TeamID ?? CharacterTeamType.Team1;

    // The sub's devices: looked for again every few seconds, not on every update.
    private static Submarine cachedFor;
    private static DateTime cachedAt;
    private static readonly List<Item> items = new();
    public static Steering Steering { get; private set; }
    public static Reactor Reactor { get; private set; }
    // The game's Sonar class is internal: its component is found by name and read through reflection (twice a second, cached members).
    public static ItemComponent Sonar { get; private set; }
    private static System.Reflection.PropertyInfo sonarMode, sonarRange;
    public static bool SonarActive => Sonar != null && sonarMode?.GetValue(Sonar)?.ToString() == "Active";
    public static float SonarRange => Sonar != null && sonarRange?.GetValue(Sonar) is float r ? r : 0;
    public static readonly List<PowerContainer> Batteries = new();

    public static void Refresh()
    {
        if (Sub == cachedFor && DateTime.UtcNow - cachedAt < TimeSpan.FromSeconds(5)) return;
        cachedFor = Sub;
        cachedAt = DateTime.UtcNow;
        items.Clear();
        Batteries.Clear();
        Steering = null;
        Reactor = null;
        Sonar = null;
        if (Sub == null) return;
        items.AddRange(Sub.GetItems(false));
        foreach (Item item in items)
        {
            Steering ??= item.GetComponent<Steering>();
            Reactor ??= item.GetComponent<Reactor>();
            Sonar ??= item.Components.FirstOrDefault(c => c.GetType().Name == "Sonar");
            if (item.HasTag("battery".ToIdentifier()) && item.GetComponent<PowerContainer>() is { } pc) Batteries.Add(pc);
        }
        if (Sonar != null && sonarMode == null)
        {
            sonarMode = Sonar.GetType().GetProperty("CurrentMode");
            sonarRange = Sonar.GetType().GetProperty("Range");
        }
    }

    // ---- crew ----

    public static List<Character> Crew() =>
        Character.CharacterList.Where(c => c != null && !c.Removed && c.IsHuman && c.Info != null && c.TeamID == Team)
            .OrderBy(c => c.IsDead).ThenBy(c => c.Name).ToList();

    public static string Job(Character c) => Text.Upper(c.Info?.Job?.Name.Value ?? "");

    public static float VitalityPercent(Character c) =>
        c.MaxVitality <= 0 ? 0 : Math.Clamp(c.Vitality / c.MaxVitality * 100f, 0f, 100f);

    private static IEnumerable<Affliction> Bad(Character c) =>
        c.CharacterHealth.GetAllAfflictions().Where(a => !a.Prefab.IsBuff && a.Strength >= Math.Max(a.Prefab.ShowIconThreshold, 1f));

    public static Affliction Worst(Character c) => Bad(c).OrderByDescending(Severity).FirstOrDefault();

    public static float Severity(Affliction a) => a.Prefab.MaxStrength > 0 ? a.Strength / a.Prefab.MaxStrength : 0;

    public static string AfflictionName(Affliction a) => Text.Upper(a.Prefab.Name.Value);

    public static Dictionary<Region, Affliction> ByRegion(Character c)
    {
        var worst = new Dictionary<Region, Affliction>();
        foreach (Affliction a in Bad(c))
        {
            Limb limb = c.CharacterHealth.GetAfflictionLimb(a);
            Region r = limb == null ? Region.Other : RegionOf(limb.type);
            if (!worst.TryGetValue(r, out Affliction w) || Severity(a) > Severity(w)) worst[r] = a;
        }
        return worst;
    }

    private static Region RegionOf(LimbType t) => t switch
    {
        LimbType.Head or LimbType.Jaw => Region.Head,
        LimbType.Torso or LimbType.Waist or LimbType.Tail => Region.Torso,
        LimbType.LeftArm or LimbType.LeftForearm or LimbType.LeftHand => Region.LeftArm,
        LimbType.RightArm or LimbType.RightForearm or LimbType.RightHand => Region.RightArm,
        LimbType.LeftLeg or LimbType.LeftThigh or LimbType.LeftFoot or LimbType.Legs => Region.LeftLeg,
        LimbType.RightLeg or LimbType.RightThigh or LimbType.RightFoot => Region.RightLeg,
        _ => Region.Other,
    };

    // ---- the sub ----

    public static string SubName => Text.Upper(Sub?.Info?.Name ?? "");
    public static float DepthMeters => Sub?.RealWorldDepth ?? 0;
    public static float SpeedKmh => (Sub?.Velocity.Length() ?? 0) * 3.6f;  // sim units are metres a second

    private static IEnumerable<Hull> Hulls => Sub?.GetHulls(false) ?? Enumerable.Empty<Hull>();
    // Without the rooms meant to hold water (ballast, bilge, airlocks: the game's "wet room" setting).
    private static IEnumerable<Hull> DryHulls => Hulls.Where(h => !h.IsWetRoom);

    // A hole in an outer wall, as the game counts the leaks its bots weld: a damaged wall makes one even when hardly any water gets in.
    private static IEnumerable<Gap> Holes => Sub == null ? Enumerable.Empty<Gap>()
        : Gap.GapList.Where(g => g.Submarine == Sub && g.ConnectedWall != null && g.ConnectedDoor == null && !g.IsRoomToRoom && g.Open > 0f);
    // Water flowing in, by the flow the game draws its water particles from (a full room or a blocked hole lets none in).
    private const float FlowingIn = 20f;
    public static int Breaches => Holes.Count(g => g.LerpedFlowForce.LengthSquared() > FlowingIn * FlowingIn);
    public static int Damaged => Holes.Count(g => g.LerpedFlowForce.LengthSquared() <= FlowingIn * FlowingIn);

    public static float OxygenPercent
    {
        get
        {
            var hulls = DryHulls.ToList();
            return hulls.Count == 0 ? 0 : hulls.Average(h => h.OxygenPercentage);
        }
    }

    public static List<(string room, float percent)> Flooded(int count) =>
        DryHulls.Where(h => h.WaterPercentage >= 5f).OrderByDescending(h => h.WaterPercentage)
            .Take(count).Select(h => (Text.Upper(h.DisplayName?.Value ?? h.RoomName ?? ""), h.WaterPercentage)).ToList();

    public static (int count, string room) Fires
    {
        get
        {
            var burning = Hulls.Where(h => h.FireCount > 0).OrderByDescending(h => h.FireCount).ToList();
            return (burning.Sum(h => h.FireCount), burning.Count == 0 ? "" : Text.Upper(burning[0].DisplayName?.Value ?? ""));
        }
    }

    public static int Intruders => Sub == null ? 0 : Character.CharacterList.Count(c => c != null && !c.IsDead && !c.Removed && c.Submarine == Sub && c.TeamID != Team && !c.IsPet);

    public static float BatteryPercent => Batteries.Count == 0 ? -1 : Batteries.Average(b => b.ChargePercentage);

    public static int Count(Func<Item, bool> what) => items.Count(i => i != null && !i.Removed && what(i));
    public static bool Is(Item i, string idPart) => i.Prefab.Identifier.Value.Contains(idPart, StringComparison.OrdinalIgnoreCase);
    public static bool Tagged(Item i, string tag) => i.HasTag(tag.ToIdentifier());

    // ---- the level ----

    public static string StartName => Text.Upper(Level.Loaded?.StartLocation?.DisplayName?.Value ?? "");
    public static string EndName => Text.Upper(Level.Loaded?.EndLocation?.DisplayName?.Value ?? "");
    public static string Biome => Text.Upper(Level.Loaded?.LevelData?.Biome?.DisplayName.Value ?? "");

    public static float KmToEnd => Level.Loaded == null || Sub == null ? -1
        : Vector2.Distance(Level.Loaded.EndPosition, Sub.WorldPosition) * Physics.DisplayToRealWorldRatio / 1000f;

    public static float Progress
    {
        get
        {
            if (Level.Loaded == null || Sub == null) return 0;
            float start = Level.Loaded.StartPosition.X, end = Level.Loaded.EndPosition.X;
            return Math.Abs(end - start) < 1 ? 0 : Math.Clamp((Sub.WorldPosition.X - start) / (end - start), 0f, 1f);
        }
    }

    // ---- what the player may change from the MCDU ----

    // In multiplayer the server takes a change to a device only from the player using it; in single player it is the player's own game.
    public static bool CanUse(Item item) =>
        item != null && (GameMain.IsSingleplayer || Character.Controlled?.SelectedItem == item || Character.Controlled?.SelectedSecondaryItem == item);
}
