// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The Link F-PLN on the nav terminal's display, drawn after the game's own: the path NAV flies (green) and the active waypoint
// (a white diamond, at the edge when it is further than the display shows). Same scale and place as the game's hold marker.
#if CLIENT
using Barotrauma;
using Barotrauma.Items.Components;
using HarmonyLib;
using Microsoft.Xna.Framework;
using Microsoft.Xna.Framework.Graphics;

namespace McduCompanion.Links;

internal static class Terminal
{
    private static readonly Color Route = new(95, 209, 122), Wpt = new(232, 228, 214);
    private static Steering cachedFor;
    private static McduLink cachedLink;
    private static double cachedAt = -10;

    public static void Patch(Harmony harmony)
    {
        var target = AccessTools.Method(typeof(Steering), nameof(Steering.DrawHUD), new[] { typeof(SpriteBatch), typeof(Rectangle) });
        if (target != null) harmony.Patch(target, postfix: new HarmonyMethod(typeof(Terminal), nameof(AfterDraw)));
    }

    // The MCDU Link that steers this terminal (looked up again every 2 s: the item list is long).
    private static McduLink LinkOf(Steering s)
    {
        if (s != cachedFor || Timing.TotalTime - cachedAt > 2)
        {
            cachedFor = s;
            cachedAt = Timing.TotalTime;
            cachedLink = McduLink.All.FirstOrDefault(m => m.Installed && LinkDevice.Wired<Steering>(m.Item, "helm_out").Contains(s))
                ?? McduLink.Of(s.Item.Submarine);
        }
        return cachedLink;
    }

    private static void AfterDraw(Steering __instance, SpriteBatch spriteBatch, Rectangle rect)
    {
        try
        {
            if (!__instance.HasPower || LinkOf(__instance) is not { Working: true } link || link.Sub == null) return;
            if (link.Route.Count == 0 && link.Target == null) return;
            ItemComponent sonar = __instance.Item.Components.FirstOrDefault(c => c.GetType().Name == "Sonar");
            if (sonar?.GetType().GetProperty("DisplayScale")?.GetValue(sonar) is not float scale) return;
            Vector2 centre = rect.Center.ToVector2();
            float radius = (rect.Width - 40) / 2f;
            Vector2 sub = link.Sub.WorldPosition;
            Vector2 Map(Vector2 w) { Vector2 v = (w - sub) * scale; v.Y = -v.Y; return v; }

            Vector2 prev = Vector2.Zero;
            foreach (Vector2 p in link.Route)
            {
                Vector2 next = Map(p);
                if (Clip(prev, next, radius, out Vector2 a, out Vector2 b)) GUI.DrawLine(spriteBatch, centre + a, centre + b, Route, 0f, 2f);
                prev = next;
            }
            if (link.Target is { } t)
            {
                Vector2 m = Map(t).ClampLength(radius);
                Vector2 c = centre + m;
                const float r = 7f;
                GUI.DrawLine(spriteBatch, c + new Vector2(0, -r), c + new Vector2(r, 0), Wpt, 0f, 2f);
                GUI.DrawLine(spriteBatch, c + new Vector2(r, 0), c + new Vector2(0, r), Wpt, 0f, 2f);
                GUI.DrawLine(spriteBatch, c + new Vector2(0, r), c + new Vector2(-r, 0), Wpt, 0f, 2f);
                GUI.DrawLine(spriteBatch, c + new Vector2(-r, 0), c + new Vector2(0, -r), Wpt, 0f, 2f);
            }
        }
        catch (Exception) { /* never break the game's display */ }
    }

    // The part of a segment inside the display's circle.
    private static bool Clip(Vector2 p, Vector2 q, float r, out Vector2 a, out Vector2 b)
    {
        a = p; b = q;
        bool pin = p.LengthSquared() <= r * r, qin = q.LengthSquared() <= r * r;
        if (pin && qin) return true;
        Vector2 d = q - p;
        float A = d.LengthSquared(), B = 2 * Vector2.Dot(p, d), C = p.LengthSquared() - r * r;
        float disc = B * B - 4 * A * C;
        if (A < 1e-4f || disc < 0) return false;
        float s = MathF.Sqrt(disc), t1 = (-B - s) / (2 * A), t2 = (-B + s) / (2 * A);
        float lo = Math.Max(0, t1), hi = Math.Min(1, t2);
        if (lo >= hi) return false;
        a = p + d * lo;
        b = p + d * hi;
        return true;
    }
}
#endif
