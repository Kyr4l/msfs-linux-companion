// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// What has no wire in the game, set by the server part directly and sent to the players as the game's own devices do: the game's
// hold position, the sonar's active / passive, the reactor's automatic and power.
using System.Reflection;
using Barotrauma;
using Barotrauma.Items.Components;
using Microsoft.Xna.Framework;

namespace McduCompanion.Links;

public static class Vanilla
{
    private const BindingFlags Any = BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic;

    public static void Hold(Steering s, bool on)
    {
        s.AutoPilot = on;
        if (on) s.SetMaintainPosition();
        Unsent(s);
        Changed(s);
    }

    // The terminal's own autopilot holding a given point (its hold is steady: it looks 10 s ahead with the sub's speed).
    public static void HoldAt(Steering s, Vector2 world)
    {
        s.AutoPilot = true;
        s.SetMaintainPosition();
        s.PosToMaintain = world;
        Unsent(s);
        Changed(s);
    }

    // How much heat the reactor's fuel gives (the game's prevAvailableFuel: the rods' sum, 0 without fuel).
    private static FieldInfo reactorFuel;
    public static float ReactorFuel(Reactor r)
    {
        reactorFuel ??= typeof(Reactor).GetField("prevAvailableFuel", Any);
        return reactorFuel?.GetValue(r) is float f ? f : 0f;
    }

    // The terminal sends its state to the players when this is set (a property on the server, a field in the player's game).
    private static FieldInfo steeringUnsent;
    public static void Unsent(Steering s)
    {
        steeringUnsent ??= typeof(Steering).GetField("unsentChanges", Any);
        steeringUnsent?.SetValue(s, true);
    }

    // The nav terminal's sonar (the game's Sonar class is internal: found by name).
    public static ItemComponent SonarOf(Submarine sub)
    {
        if (sub == null) return null;
        ItemComponent any = null;
        foreach (Item i in sub.GetItems(false))
        {
            ItemComponent c = i.Components.FirstOrDefault(x => x.GetType().Name == "Sonar");
            if (c == null) continue;
            if (i.HasTag("navterminal".ToIdentifier())) return c;
            any ??= c;
        }
        return any;
    }

    public static bool SonarActive(ItemComponent sonar) => sonar?.GetType().GetProperty("CurrentMode")?.GetValue(sonar)?.ToString() == "Active";

    public static string ToggleSonar(Submarine sub)
    {
        ItemComponent sonar = SonarOf(sub);
        PropertyInfo mode = sonar?.GetType().GetProperty("CurrentMode");
        if (mode == null) return "NO SONAR";
        mode.SetValue(sonar, Enum.Parse(mode.PropertyType, SonarActive(sonar) ? "Passive" : "Active"));
        Changed(sonar);
        return null;
    }

    public static void ReactorAuto(ReactorBase r, bool auto)
    {
        r.AutoTemp = auto;
        Changed(r);
    }

    public static void ReactorPower(ReactorBase r, bool on)
    {
        r.PowerOn = on;
        if (!on) r.AutoTemp = false;
        Changed(r);
    }

    // The server tells the players, as when someone uses the device (Item.CreateServerEvent<T>, T the component's own type).
    private static void Changed(ItemComponent c)
    {
#if SERVER
        if (GameMain.Server == null) return;
        try
        {
            MethodInfo m = typeof(Item).GetMethods().FirstOrDefault(x => x.Name == "CreateServerEvent" && x.IsGenericMethod && x.GetParameters().Length == 1);
            m?.MakeGenericMethod(c.GetType()).Invoke(c.Item, new object[] { c });
        }
        catch (Exception e)
        {
            Barotrauma.Plugins.PluginServiceProvider.GetService<Barotrauma.Plugins.IDebugConsole>().NewMessage("Sub Avionics: " + e.Message);
        }
#endif
    }
}

// A wire signal (the game's constructor is not public; its fields are).
public static class Sig
{
    public static Signal Of(string value) => new() { value = value, strength = 1f };
    // with the character it comes from: the game logs it, and docking to an outpost from a signal without one asks the players first
    public static Signal Of(string value, Character sender) => new() { value = value, strength = 1f, sender = sender };
}
