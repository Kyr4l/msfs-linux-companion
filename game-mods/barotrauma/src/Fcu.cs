// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
using System.Globalization;
using System.Text.Json.Nodes;
using Barotrauma;
using Barotrauma.Items.Components;
using Microsoft.Xna.Framework;

namespace McduCompanion;

// The WINCTRL FCU, with the companion's "fcu" scope (docs/GAME_API.md): SPD the speed, HDG the direction of travel (the fission rate
// for a moment while it is set), ALT the depth, V/S the climb or dive; the lamps say what the helm, the reactor, the sonar and the hull
// are doing; the knobs and buttons steer.
internal static class Fcu
{
    private const float KnobStep = 5f;  // a knob's click: 5 % of the helm's or the reactor's range
    private const float StillKmh = 1f;  // slower than this the direction of travel means nothing: dashes
    private static readonly TimeSpan ReactorShownFor = TimeSpan.FromSeconds(3);
    private static DateTime reactorShownUntil;  // the reactor was just set: HDG shows its fission rate until then

    public static JsonObject View()
    {
        var m = new JsonObject { ["t"] = "fcu" };
        if (!Game.InRound) return m;  // the menus: dark displays, no lamps
        Vector2 v = Game.Sub.Velocity * 3.6f;  // km/h (sim units are metres a second)
        m["spd"] = Number(Math.Abs(v.X));
        m["alt"] = Number(Game.DepthMeters);
        m["vs"] = Number(Math.Abs(v.Y));
        int vs = (int)Math.Round(v.Y);
        m["sign"] = vs > 0 ? "+" : vs < 0 ? "-" : "";
        Reactor r = Game.Reactor;
        if (DateTime.UtcNow < reactorShownUntil) m["hdg"] = r == null || !r.PowerOn ? "--" : Number(r.FissionRate);
        else m["hdg"] = v.Length() < StillKmh ? "---" : Heading(v);

        var lamps = new JsonArray();
        var flash = new JsonArray();
        Steering s = Game.Steering;
        if (s != null && s.AutoPilot) lamps.Add(s.MaintainPos ? "ap2" : "ap1");
        if (r != null && r.PowerOn && r.AutoTemp) lamps.Add("athr");
        if (Game.SonarActive) lamps.Add("loc");
        if (Game.Breaches > 0 || Game.Fires.count > 0 || Game.Flooded(1).Count > 0) flash.Add("exped");
        if (s != null && (s.DockingModeEnabled || Game.Sub.DockedTo.Any())) lamps.Add("appr");
        m["lamps"] = lamps;
        m["flash"] = flash;
        return m;
    }

    // 000 straight up, 090 right, 180 down, 270 left (clockwise, as a compass; the sim's y points up)
    private static string Heading(Vector2 v)
    {
        int deg = (int)Math.Round(MathHelper.ToDegrees(MathF.Atan2(v.X, v.Y)));
        return ((deg % 360 + 360) % 360).ToString("000", CultureInfo.InvariantCulture);
    }

    private static string Number(float value) => ((int)Math.Round(Math.Min(value, 99999f))).ToString(CultureInfo.InvariantCulture);

    // A button or a knob's click ("AP1", "HDG_INC" ...). Returns what to say on the scratchpad, or null.
    public static string Press(string k)
    {
        if (!Game.InRound) return null;
        switch (k)
        {
            case "LOC": return Game.ToggleSonarMode();
            case "ATHR" or "HDG_PUSH": return Reactor(r => r.AutoTemp = !r.AutoTemp);
            case "HDG_INC": return Reactor(r => { r.AutoTemp = false; r.TargetFissionRate = Math.Clamp(r.TargetFissionRate + KnobStep, 0f, 100f); });
            case "HDG_DEC": return Reactor(r => { r.AutoTemp = false; r.TargetFissionRate = Math.Clamp(r.TargetFissionRate - KnobStep, 0f, 100f); });
            case "AP1": return Helm(s => { if (s.AutoPilot && !s.MaintainPos) s.AutoPilot = false; else { s.AutoPilot = true; s.SetDestinationLevelEnd(); } });
            case "AP2" or "ALT_PUSH": return Helm(s => { if (s.AutoPilot && s.MaintainPos) s.AutoPilot = false; else { s.AutoPilot = true; s.SetMaintainPosition(); } });
            case "SPD_INC": return Steer(s => s.SteeringInput + new Vector2(KnobStep, 0));
            case "SPD_DEC": return Steer(s => s.SteeringInput - new Vector2(KnobStep, 0));
            case "SPD_PUSH": return Steer(s => new Vector2(0, s.SteeringInput.Y));  // stop going forward or back
            case "VS_INC": return Steer(s => s.SteeringInput + new Vector2(0, KnobStep));
            case "VS_DEC": return Steer(s => s.SteeringInput - new Vector2(0, KnobStep));
            case "VS_PUSH": return Steer(s => new Vector2(s.SteeringInput.X, 0));  // level off
            case "APPR": return Helm(s => { }, dock: true);
        }
        return null;
    }

    private static string Reactor(Action<Reactor> change)
    {
        reactorShownUntil = DateTime.UtcNow + ReactorShownFor;
        Reactor r = Game.Reactor;
        if (r == null) return "NO REACTOR";
        if (!Game.CanUse(r.Item)) return "USE THE REACTOR";
        change(r);
        if (GameMain.Client != null) r.Item.CreateClientEvent(r);
        return null;
    }

    private static string Helm(Action<Steering> change, bool dock = false)
    {
        Steering s = Game.Steering;
        if (s == null) return "NO NAV TERMINAL";
        if (!Game.CanUse(s.Item)) return "USE THE NAV TERMINAL";
        if (dock) return Game.ToggleDocking(s);
        change(s);
        Game.SteeringChanged(s);
        return null;
    }

    // By hand, as dragging on the nav terminal: the autopilot lets go.
    private static string Steer(Func<Steering, Vector2> input) => Helm(s =>
    {
        s.AutoPilot = false;
        s.SteeringInput = input(s);
    });
}
