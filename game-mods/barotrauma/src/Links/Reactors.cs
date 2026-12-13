// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The sub's reactor, either kind: the game's fission reactor, or the Home & Harbor DLC's singularity reactor. Both derive from the
// game's ReactorBase (power, load, AUTO); the singularity reactor's own class lives in the DLC's DLL, which not every player has, so
// its values are read by name. Its two controls: the feeding rate (fuel into the singularity: its strength, so the power and the fuel
// burnt) and the containment rate (the stabilizers' field: steadier, but it costs some of the power). The singularity escapes when its
// instability stays over the reactor's limit (75 %) for 10 s; over 95 % strength it damages the reactor.
using System.Reflection;
using Barotrauma;
using Barotrauma.Items.Components;
using Microsoft.Xna.Framework;

namespace McduCompanion.Links;

public static class Reactors
{
    private const BindingFlags Any = BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic;
    private static readonly Dictionary<(Type, string), MemberInfo> Members = new();

    public static bool IsSingularity(ReactorBase r) => r != null && r is not Reactor && r.GetType().Name == "SingularityReactor";

    // The reactor's wire inputs the MCDU Link's two outputs go to (fission_out, turbine_out).
    public static string RateInput(ReactorBase r) => IsSingularity(r) ? "set_feedingrate" : "set_fissionrate";
    public static string OutputInput(ReactorBase r) => IsSingularity(r) ? "set_containmentrate" : "set_turbineoutput";

    // The power rate (fission / feeding) and the output control (turbine / containment), 0-100.
    public static float Rate(ReactorBase r) => r is Reactor v ? v.FissionRate : Get(r, "FeedingRate");
    public static float Output(ReactorBase r) => r is Reactor v ? v.TurbineOutput : Get(r, "ContainmentRate");

    // ---- the singularity reactor
    public static float Strength(ReactorBase r) => Get(r, "SingularityStrength");                 // 0-100
    public static float Instability(ReactorBase r) => Get(r, "currentInstability") * 100f;        // %, escapes over the limit
    public static float EscapeLimit(ReactorBase r) => GetOr(r, "SingularityEscapeMinInstability", 75f);
    public static float DamageStrength(ReactorBase r) => GetOr(r, "SingularityStrengthDamageThreshold", 95f);
    public static float EscapeTimer(ReactorBase r) => Get(r, "escapeContainmentTimer");
    public static float EscapeDelay(ReactorBase r) => GetOr(r, "EscapeContainmentDelay", 10f);
    // the most containment the working stabilizers give (each 5 to 50 % with its condition)
    public static float MaxContainment(ReactorBase r) => GetOr(r, "maxContainmentRate", 100f);
    public static bool Escaping(ReactorBase r) => GetBool(r, "IsSingularityEscaping");
    public static bool Critical(ReactorBase r) => GetBool(r, "InCriticalCondition");

    // The power it gives now, kW.
    public static float PowerOut(ReactorBase r) => r is Reactor v ? r.MaxPowerOutput * v.TurbineOutput / 100f : Math.Max(0f, -r.CurrPowerConsumption);

    // ---- the singularity's steady state (the DLC's own formulas)
    // Strength settles at feeding x (2 at no containment .. 0.5 at full).
    public static float StrengthGain(float containment) => MathHelper.Lerp(2f, 0.5f, MathF.Sqrt(Math.Clamp(containment, 0f, 100f) / 100f));
    // Power = (strength - 0.2 x containment) / 100 of the maximum.
    public static float PowerFraction(float strength, float containment) => Math.Max(0f, strength / 100f - 0.2f * containment / 100f);
    // The instability before the field's match error multiplies it (fractions, as the DLC keeps it).
    public static float BaseInstability(float strength, float containment)
    {
        float s = strength / 100f, c = containment / 100f;
        float v = 0.1f + 1.5f * s * s;
        if (containment < 20f) v += MathHelper.Lerp(0.5f, 0f, containment / 20f);
        else if (containment > 90f) v += MathHelper.Lerp(0f, -0.5f, (containment - 90f) / 10f);
        return v + MathHelper.Lerp(0.5f, 0.15f, c * c);
    }

    private static float Get(ReactorBase r, string name) => GetOr(r, name, 0f);

    private static float GetOr(ReactorBase r, string name, float fallback)
    {
        object v = Value(r, name);
        return v is float f ? f : fallback;
    }

    private static bool GetBool(ReactorBase r, string name) => Value(r, name) is true;

    private static object Value(ReactorBase r, string name)
    {
        if (r == null) return null;
        Type t = r.GetType();
        if (!Members.TryGetValue((t, name), out MemberInfo m))
        {
            m = (MemberInfo)t.GetProperty(name, Any) ?? t.GetField(name, Any);
            Members[(t, name)] = m;
        }
        try
        {
            return m switch { PropertyInfo p => p.GetValue(r), FieldInfo f => f.GetValue(r), _ => null };
        }
        catch (Exception) { return null; }
    }
}

// One of the sub's reactors as the MCDU Link controls it: LINK, AUTO or MANUAL, and the Link's outputs wired to it
// (fission_out / turbine_out, or feeding_out / containment_out for a singularity reactor).
public sealed class ReactorUnit
{
    public readonly ReactorBase Device;
    public ReactorControl Control = ReactorControl.Auto;
    public float ManualRate = 50, ManualOutput = 50;
    public float LastRate, LastOutput, Trim;
    public bool Sent, WasEscaping, WasCritical;
    public string RateOut, OutputOut;  // null: not wired

    public ReactorUnit(ReactorBase device) => Device = device;

    public bool Wired => RateOut != null && OutputOut != null;
    public bool Singularity => Reactors.IsSingularity(Device);
}
