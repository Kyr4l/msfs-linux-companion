// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The server part of one MCDU Link: the Link autopilot (HDG, SPD, ALT, V/S, NAV), the F-PLN, the sensors and TCAS, the precise
// reactor control, the device's screen and the FCU strip. Steering goes out on helm_out to the nav terminal's velocity_in twice a
// second (no network traffic: the wire is on the server); the terminal takes back 1 s after the signal stops.
using System.Globalization;
using Barotrauma;
using Barotrauma.Items.Components;
using Microsoft.Xna.Framework;

namespace McduCompanion.Links;

public enum Lateral { Hdg, Nav, Tcas }
public enum Vertical { Fpa, Vs, Alt }
public enum ReactorControl { Managed, Auto, Manual }
public enum Hostiles { Avoid, WarnOnly, Off }

public sealed class Brain : IDisposable
{
    public const float SteerEvery = 0.5f, SenseEvery = 1f;
    public const float U = 100f;  // display units in a metre

    public readonly McduLink Link;
    public Brain(McduLink link)
    {
        Link = link;
        Plan = new FlightPlan(this);
        Sensors = new Sensors(this);
    }

    // ---- autopilot state (what the FCU and the MCDU set)
    public bool Ap { get; private set; }
    public Lateral Lat { get; private set; } = Lateral.Hdg;
    public Vertical Vert { get; private set; } = Vertical.Alt;
    public float HdgT = 90, SpdT, AltT, VsT;  // deg, km/h (signed), m (negative under water), km/h
    public int AltStep = 100;
    public bool SpdManaged;         // SPD pushed: the cruise speed (0.9 x the top speed); pulled: the selected one
    public bool Touched;            // an FCU knob was used since the AP was last off
    public bool Exped { get; private set; }
    private Lateral latBeforeTcas = Lateral.Nav;
    private readonly Dictionary<string, double> shownUntil = new();  // FCU window -> show the target until

    // ---- settings (SURV)
    public Hostiles HostileMode = Hostiles.Avoid;
    public bool WrecksDock = true;
    public string DockPort = "AUTO";  // AUTO, TOP, BOTTOM, LEFT, RIGHT
    public int SpdClosing = 60, SpdNotClosing = 50;
    public bool Reverse = true;


    public readonly FlightPlan Plan;
    public readonly Sensors Sensors;

    // ---- messages to the pilot (scratchpad) and the screen's last line
    public string Message { get; private set; } = "";
    public double MessageAt { get; private set; }
    public void Say(string text)
    {
        if (string.IsNullOrEmpty(text)) return;
        Message = text;
        MessageAt = Timing.TotalTime;
        Fms.Notify(this);
    }

    public Submarine Sub => Link.Sub;
    public Steering Steering { get; private set; }
    public LinkRemote Pilot => LinkRemote.AllOn.FirstOrDefault(r => r.Bound == Link.Item.ID && r.Linked);
    public Character PilotCharacter => Pilot?.Holder;

    public bool HelmWired => Link.Item.Connections != null &&
        LinkDevice.WiredTo(Link.Item, "helm_out", c => c.Name == "velocity_in" && c.Item.GetComponent<Steering>() != null);
    public bool FcuAvail => Link.Fcu is { Working: true };
    public TcasUnit Tcas => Link.Tcas is { Working: true } t ? t : null;

    private float steerTimer, senseTimer, findTimer = 99;
    private Vector2 lastSent;      // the last helm signal, as the terminal stores it (SteeringInput)
    private bool sending;          // the helm signal is ours: a different input is a hand on the terminal
    private bool stopOnce;
    private bool heldByGame;       // a stop: the terminal's own autopilot holds the point (set by the Link AP)

    // velocity control: per-axis integral, and how fast the sub goes at 100 % (learnt)
    private Vector2 integral;
    private Vector2 vmax = new(6f, 3f);
    private Vector2 lastVel;

    // An FCU knob or button: what everyone sees is made again on the next frame and sent within 0.1 s (a knob turned detent by
    // detent must show each value as it comes, or the target can't be set precisely). Many in one frame make one.
    private bool publishSoon;
    public void PublishSoon() => publishSoon = true;

    public void Update(float deltaTime)
    {
        if (Sub == null || Link.Item.Removed) return;
        if ((findTimer += deltaTime) >= 5f) { findTimer = 0; Find(); }
        if ((senseTimer += deltaTime) >= SenseEvery)
        {
            float dt = senseTimer;
            senseTimer = 0;
            Plan.Update(dt);
            if (Link.Working) Sensors.Update(dt);
            ReactorLink(dt);
            Publish();
        }
        if (publishSoon)
        {
            publishSoon = false;
            Publish();
            Link.SyncSoon();
        }
        if ((steerTimer += deltaTime) >= SteerEvery)
        {
            float dt = steerTimer;
            steerTimer = 0;
            Steer(dt);
        }
    }

    private ItemComponent sonar;

    private void Find()
    {
        sonar = Vanilla.SonarOf(Sub);
        Steering = LinkDevice.Wired<Steering>(Link.Item, "helm_out").FirstOrDefault()
            ?? Sub.GetItems(false).Select(i => i.GetComponent<Steering>()).FirstOrDefault(s => s != null);
        FindReactors();
    }

    public void PowerChanged(PowerState was, PowerState now)
    {
        if (now is PowerState.Off or PowerState.NoPower)
        {
            if (Ap) Disengage(now == PowerState.Off ? "AP OFF" : "MCDU NO POWER", stop: true);
            else Say(now == PowerState.Off ? "" : "MCDU NO POWER");
        }
        else if (now == PowerState.Low) Say("MCDU POWER LOW");
    }

    // The remote's pilot gone (remote off, out of range): the AP flies on, as the nav terminal's own does when its user walks away.
    public void PilotGone(string why) => Say(why);

    // Players at one of the Link's devices (the MCDU Link, its FCU Link or TCAS unit selected): they work it as the pilot does.
    public bool IsOperator(Character c)
    {
        if (c == null || c.IsDead) return false;
        Item a = c.SelectedItem, s = c.SelectedSecondaryItem;
        bool At(Item i) => i != null && (a == i || s == i);
        return At(Link.Item) || At(Link.Fcu?.Item) || At(Link.Tcas?.Item);
    }

    public bool HasOperator => Character.CharacterList.Any(IsOperator);

    // ---------------------------------------------------------------- engage / disengage

    public string Engage(Lateral lat)
    {
        if (!Link.Working) return "MCDU NO POWER";
        if (!HelmWired) return "CHECK HELM WIRE";
        if (Steering == null) Find();
        if (Steering == null) return "NO NAV TERMINAL";
        if (!Ap)
        {
            Ap = true;
            integral = Vector2.Zero;
            if (Steering.AutoPilot) { Steering.AutoPilot = false; Vanilla.Unsent(Steering); }  // the game's own lets go
            sending = false;
        }
        SetLat(lat);
        return null;
    }

    public void Disengage(string why, bool stop)
    {
        if (!Ap) return;
        Ap = false;
        Touched = false;
        Lat = Lateral.Hdg;  // AP1 comes back in HDG from what the sub does then (HDG push arms NAV again)
        sending = false;
        if (heldByGame)
        {
            heldByGame = false;
            if (stop && Steering != null) Vanilla.Hold(Steering, false);  // AP OFF: the terminal's hold stops too
        }
        stopOnce = stop;
        Say(why);
    }

    public void SetLat(Lateral lat)
    {
        Lat = lat;
        if (lat == Lateral.Nav && Ap) Plan.Activate();  // AP off: NAV is armed, AP1 starts it
    }

    // A selected vertical mode: the path of NAV is two-dimensional (it keeps clear of the rock), so NAV reverts to HDG on the
    // current track, as an Airbus reverts to HDG when NAV is lost.
    public void SetVert(Vertical v)
    {
        Vert = v;
        if (Lat == Lateral.Nav) { HdgT = MathF.Round(TrackDeg / 5f) * 5f % 360f; Lat = Lateral.Hdg; }
    }

    public float TrackDeg => Vel.Length() < 0.3f ? HdgT : (MathHelper.ToDegrees(MathF.Atan2(Vel.X, Vel.Y)) + 360f) % 360f;

    // AP1 with no knob touched since the AP was last off: the targets start from what the sub does now.
    public void SyncTargets()
    {
        if (Touched) return;
        Vector2 vel = Vel;
        HdgT = vel.X < 0 ? 270 : 90;
        SpdT = MathF.Round(Math.Abs(vel.X) * 3.6f);
        SpdManaged = false;
        AltT = MathF.Round(AltM / 10f) * 10f;
        Vert = Vertical.Alt;
        Exped = false;
        Lat = Lateral.Hdg;
    }

    public float ManagedKmh => Plan.SpeedMs * 3.6f;

    // V/S toward the selected depth: ALT is armed, and captures it.
    public bool AltArmed => Vert == Vertical.Vs && Lat != Lateral.Nav && Math.Abs(VsT) > 0.1f && Math.Sign(AltT - AltM) == Math.Sign(VsT);

    // The modes, Airbus FMA style: speed | vertical | lateral, then the armed ones, then the AP. Sent to the players.
    public string Fma()
    {
        bool nav = Lat == Lateral.Nav;
        string spd = SpdManaged ? "SPD MAN" : "SPD SEL";
        string vert = Exped ? "EXPED" : nav ? "PATH" : Vert switch
        {
            Vertical.Vs => "V/S",
            Vertical.Alt => AltT - AltM > 3f ? "OP CLB" : AltT - AltM < -3f ? "OP DES" : "ALT",
            _ => "FPA",
        };
        string lat = Lat switch
        {
            Lateral.Tcas => "TCAS",
            Lateral.Nav when !Ap => "",
            Lateral.Nav when Plan.Final => "APPR",
            Lateral.Nav when Plan.WantsHold => "HOLD",
            Lateral.Nav => "NAV",
            _ => "HDG",
        };
        var armed = new List<string>();
        if (nav && (Plan.Planning || !Ap)) armed.Add("NAV");
        if (AltArmed) armed.Add("ALT");
        if (nav && Plan.DockLeg && !Plan.Final) armed.Add("APPR");
        string ap = Ap ? "AP1" : Steering is { AutoPilot: true, MaintainPos: true } ? "AP2" : "";
        return $"{spd}|{vert}|{lat}|{string.Join(" ", armed)}|{ap}";
    }

    public void ToggleExped()
    {
        Exped = !Exped;
        Say(Exped ? "EXPED" : "");
    }

    public void Shown(string window) => shownUntil[window] = Timing.TotalTime + 3.0;
    public bool IsShown(string window) => shownUntil.TryGetValue(window, out double t) && Timing.TotalTime < t;

    // ---------------------------------------------------------------- the sub now

    public Vector2 Pos => Sub.WorldPosition;
    public Vector2 Vel => Sub.Velocity;  // m/s, y up
    public float AltM => -Sub.RealWorldDepth;
    public float KmhOf(float ms) => ms * 3.6f;

    // ---------------------------------------------------------------- steering

    private void Steer(float dt)
    {
        if (stopOnce)
        {
            stopOnce = false;
            Link.Item.SendSignal(Sig.Of("0,0"), "helm_out");
        }
        if (!Ap) return;
        if (!Link.Working) { Disengage("MCDU NO POWER", stop: true); return; }
        if (!HelmWired || Steering == null) { Disengage("CHECK HELM WIRE", stop: false); return; }
        // a hand on the terminal, or the game's autopilot: the Link AP lets go at once (silently, as a takeover)
        if (heldByGame)
        {
            if (!Steering.AutoPilot || !Steering.MaintainPos) { heldByGame = false; Disengage("AP OFF", stop: false); return; }
        }
        else if (Steering.AutoPilot) { Disengage("AP OFF", stop: false); return; }
        if (sending && Vector2.DistanceSquared(Steering.SteeringInput, lastSent) > 4f) { Disengage("AP OFF", stop: false); return; }

        if (Lat == Lateral.Tcas && !Sensors.RaActive) SetLat(latBeforeTcas);
        if (Lat != Lateral.Tcas && Sensors.RaActive) { latBeforeTcas = Lat; Lat = Lateral.Tcas; Say("TCAS"); }
        Vector2 want = Lat switch
        {
            Lateral.Nav => Plan.Desired(dt),
            Lateral.Tcas => Sensors.RaEscape(),
            _ => Selected(),
        };
        if (Lat == Lateral.Nav && !SpdManaged)  // SPD pulled in NAV: no faster than the selected speed
        {
            float cap = Math.Abs(SpdT) / 3.6f;
            if (want.Length() > cap) want = want.LengthSquared() < 1e-4f ? Vector2.Zero : Vector2.Normalize(want) * cap;
        }
        // a diver of ours close to the hull: creep (a sub moving against the rock crushes whoever is between); not for a TCAS RA
        bool diver = Lat != Lateral.Tcas && DiverNear();
        if (diver && want.Length() > DiverSpeed) want = Vector2.Normalize(want) * DiverSpeed;
        if (diver && !diverSaid) Say("DIVER NEAR");
        diverSaid = diver;
        if (AltArmed && Math.Abs(AltT - AltM) < 3f) Vert = Vertical.Alt;  // ALT captured
        // a stop on the F-PLN: the terminal's own hold keeps the sub there (steadier than steering it by signal)
        if (Lat == Lateral.Nav && Plan.WantsHold)
        {
            Vector2 at = Plan.HoldPoint;
            if (!heldByGame || Steering.PosToMaintain is not { } p || Vector2.Distance(p, at) > 2f * U) Vanilla.HoldAt(Steering, at);
            heldByGame = true;
            sending = false;
            integral = Vector2.Zero;
            return;
        }
        if (heldByGame) { heldByGame = false; Vanilla.Hold(Steering, false); sending = false; }
        Vector2 cmd = Control(want, dt);
        // the terminal stores the signal with y turned over, clamped to 100
        Vector2 signal = new(MathHelper.Clamp(cmd.X, -100, 100), MathHelper.Clamp(-cmd.Y, -100, 100));
        lastSent = new Vector2(signal.X, -signal.Y);
        sending = true;
        Link.Item.SendSignal(Sig.Of(signal.X.ToString("0.##", CultureInfo.InvariantCulture) + "," + signal.Y.ToString("0.##", CultureInfo.InvariantCulture)), "helm_out");
    }

    private const float DiverSpeed = 0.3f, DiverM = 12f;  // m/s, m from the hull
    private bool diverSaid;

    private bool DiverNear()
    {
        Vector2[] hull = null;
        foreach (Character c in Character.CharacterList)
        {
            if (c == null || c.IsDead || c.Removed || c.CurrentHull != null || c.TeamID != Sub.TeamID) continue;
            if (Vector2.Distance(c.WorldPosition, Pos) > 200f * U) continue;
            hull ??= Planner.WorldHull(Sub);
            if (Planner.InsideConvex(hull, c.WorldPosition) || Planner.DistanceToPolygon(hull, c.WorldPosition) < DiverM * U) return true;
        }
        return false;
    }

    // The selected modes: HDG and SPD, with ALT or V/S, or along the heading (FPA).
    private Vector2 Selected()
    {
        float h = MathHelper.ToRadians(HdgT);
        float spd = (SpdManaged ? ManagedKmh : SpdT) / 3.6f;
        if (Vert == Vertical.Fpa) return new Vector2(spd * MathF.Sin(h), spd * MathF.Cos(h));
        float side = MathF.Abs(MathF.Sin(h)) < 0.01f ? 0 : MathF.Sign(MathF.Sin(h));
        float vy;
        if (Vert == Vertical.Vs) vy = VsT / 3.6f;
        else
        {
            float err = AltT - AltM;  // + : go up
            float rate = Math.Max(Math.Abs(VsT), 8f);  // km/h
            vy = Math.Abs(err) < 1f ? 0 : MathHelper.Clamp(err * 0.3f, -rate, rate) / 3.6f;
        }
        return new Vector2(spd * side, vy);
    }

    // Velocity (m/s) -> helm percent: a feed-forward from how fast the sub goes at 100 %, plus PI on the error.
    private Vector2 Control(Vector2 want, float dt)
    {
        Vector2 v = Vel;
        Vector2 err = want - v;
        // the signal is engine force (x) and ballast (y): mostly feed-forward, soft corrections (the ballast lags: softer still)
        integral += new Vector2(err.X * 3f, err.Y * 1f) * dt;
        integral = Vector2.Clamp(integral, new Vector2(-30), new Vector2(30));
        Vector2 cmd = new(
            want.X / vmax.X * 100f + err.X / vmax.X * 35f + integral.X,
            want.Y / vmax.Y * 100f + err.Y / vmax.Y * 15f + integral.Y);
        // learn the top speed while pushing hard and steady
        Vector2 acc = (v - lastVel) / Math.Max(dt, 0.01f);
        lastVel = v;
        if (Math.Abs(cmd.X) > 60 && Math.Abs(acc.X) < 0.05f && Math.Sign(v.X) == Math.Sign(cmd.X))
            vmax.X = MathHelper.Clamp(MathHelper.Lerp(vmax.X, Math.Abs(v.X) * 100f / Math.Min(Math.Abs(cmd.X), 100f), 0.1f), 1f, 30f);
        if (Math.Abs(cmd.Y) > 60 && Math.Abs(acc.Y) < 0.05f && Math.Sign(v.Y) == Math.Sign(cmd.Y))
            vmax.Y = MathHelper.Clamp(MathHelper.Lerp(vmax.Y, Math.Abs(v.Y) * 100f / Math.Min(Math.Abs(cmd.Y), 100f), 0.1f), 0.5f, 30f);
        if (Math.Abs(cmd.X) >= 100) integral.X -= err.X * dt * 3f;  // no wind-up against the stop
        if (Math.Abs(cmd.Y) >= 100) integral.Y -= err.Y * dt * 1f;
        return cmd;
    }

    public float TopSpeed => vmax.X;  // m/s

    // ---------------------------------------------------------------- reactor

    // The sub's reactors (a nuclear one and a singularity one can be aboard together), each with its own control and wires; the
    // ones wired to the MCDU Link first, then nuclear before singularity. Kept across the 5 s search, so a reactor keeps its mode.
    public const int MaxReactors = 4;
    public static readonly string[] RateOuts = { "fission_out", "feeding_out" }, OutputOuts = { "turbine_out", "containment_out" };
    public List<ReactorUnit> ReactorUnits { get; private set; } = new();

    private void FindReactors()
    {
        var found = new List<ReactorBase>();
        foreach (string o in RateOuts.Concat(OutputOuts))
            foreach (ReactorBase r in LinkDevice.Wired<ReactorBase>(Link.Item, o))
                if (!found.Contains(r)) found.Add(r);
        foreach (ReactorBase r in Sub.GetItems(false).Select(i => i.GetComponent<ReactorBase>()).Where(r => r != null)
                     .OrderBy(r => Reactors.IsSingularity(r) ? 1 : 0).ThenBy(r => r.Item.ID))
            if (!found.Contains(r)) found.Add(r);
        var units = new List<ReactorUnit>();
        foreach (ReactorBase r in found.Where(r => !r.Item.Removed).Take(MaxReactors))
        {
            ReactorUnit known = ReactorUnits.FirstOrDefault(x => x.Device == r), u = known ?? new ReactorUnit(r);
            u.RateOut = RateOuts.FirstOrDefault(o => LinkDevice.WiredTo(Link.Item, o, c => c.Item == r.Item && c.Name == Reactors.RateInput(r)));
            u.OutputOut = OutputOuts.FirstOrDefault(o => LinkDevice.WiredTo(Link.Item, o, c => c.Item == r.Item && c.Name == Reactors.OutputInput(r)));
            if (known == null) RestoreMode(u);
            units.Add(u);
        }
        ReactorUnits = units;
        if (units.Count > 0) SaveModes();
    }

    // A reactor found for the first time (a new round): the mode saved with the MCDU. Only when its AUTO is still off, as the
    // mode left it; someone turned AUTO on at the reactor since: AUTO.
    private void RestoreMode(ReactorUnit u)
    {
        if (!u.Wired || u.Device.AutoTemp) return;
        if (Link.ReactorModes == "?")  // saved before 0.2.18: its AUTO off and wired to the MCDU, MANAGED (or MANUAL) left it so
        {
            if (u.Device.PowerOn) { u.Control = ReactorControl.Managed; Diag.Log($"reactor {u.Device.Item.Prefab.Identifier}: AUTO off, MANAGED"); }
            return;
        }
        foreach (string entry in (Link.ReactorModes ?? "").Split(';', StringSplitOptions.RemoveEmptyEntries))
        {
            string[] kv = entry.Split('=', 2);
            if (kv.Length != 2 || kv[0] != u.RateOut) continue;
            string[] v = kv[1].Split(':');
            if (v[0] == nameof(ReactorControl.Managed)) u.Control = ReactorControl.Managed;
            else if (v[0] == nameof(ReactorControl.Manual) && v.Length == 3
                     && float.TryParse(v[1], NumberStyles.Float, CultureInfo.InvariantCulture, out float rate)
                     && float.TryParse(v[2], NumberStyles.Float, CultureInfo.InvariantCulture, out float output))
            {
                u.Control = ReactorControl.Manual;
                u.ManualRate = Math.Clamp(rate, 0f, 100f);
                u.ManualOutput = Math.Clamp(output, 0f, 100f);
            }
            if (u.Control != ReactorControl.Auto) Diag.Log($"reactor {u.Device.Item.Prefab.Identifier}: {u.Control} again (saved)");
            return;
        }
    }

    // Kept up to date on each search (5 s) and on each mode change: what the next round restores.
    public void SaveModes()
    {
        string modes = string.Join(";", ReactorUnits.Where(u => u.Wired && u.Control != ReactorControl.Auto).Select(u =>
            u.RateOut + "=" + (u.Control == ReactorControl.Manual
                ? FormattableString.Invariant($"Manual:{u.ManualRate:0.#}:{u.ManualOutput:0.#}")
                : nameof(ReactorControl.Managed))));
        if (modes != Link.ReactorModes) Link.ReactorModes = modes;
    }

    private void ReactorLink(float dt)
    {
        if (!Link.Working) return;
        foreach (ReactorUnit u in ReactorUnits)
        {
            ReactorBase rb = u.Device;
            if (rb == null || rb.Item.Removed) continue;
            ReactorWarnings(u);
            if (u.Control == ReactorControl.Auto) continue;
            if (!u.Wired) { u.Control = ReactorControl.Auto; Say("CHECK REACTOR WIRE"); SaveModes(); continue; }
            float rate, output;
            if (u.Control == ReactorControl.Manual) { rate = u.ManualRate; output = u.ManualOutput; }
            else if (Reactors.IsSingularity(rb)) SingularityLink(u, dt, out rate, out output);
            else if (rb is Reactor r) NuclearLink(r, out rate, out output);
            else continue;
            SendReactor(u, rate, output);
        }
    }

    // The steady point, worked out from the game's reactor: the turbine at the output the load needs (the game's own
    // CorrectTurbineOutput), and the fission rate that holds the temperature there. The temperature settles at heat - turbine,
    // heat = 2 x fission x fuel / 100, and the power is capped by it too: output <= max x min(turbine, 2 x temperature) / 100.
    // So the aim is 55: over 50 the temperature caps nothing, and inside the optimal band (40-60) the game lets the output
    // follow the load more loosely. Still less fission, so less fuel, than the game's automatic control, which keeps fission
    // mid-range. Fission can't pass the fuel (the sum of the rods' condition): with too little fuel for the load at the aim,
    // the most power the rods give is at turbine = 2/3 of the heat (where turbine = 2 x temperature), fission at its most.
    private static void NuclearLink(Reactor r, out float fission, out float turbine)
    {
        const float Aim = 55f;
        turbine = MathHelper.Clamp(r.CorrectTurbineOutput, 0f, 100f);
        float fuel = Vanilla.ReactorFuel(r);
        if (fuel < 1f) { fission = 0f; return; }
        float maxFission = Math.Min(100f, fuel), maxHeat = 2f * maxFission * fuel / 100f;
        if (maxHeat < Aim + turbine)
        {
            turbine = Math.Min(turbine, maxHeat * 2f / 3f);
            fission = maxFission;
            return;
        }
        fission = (Aim + turbine) * 50f / fuel;
        fission += MathHelper.Clamp((Aim - r.Temperature) * 0.3f, -8f, 8f);  // a small pull back to the aim
        fission = MathHelper.Clamp(fission, 0f, maxFission);
    }

    // The singularity's steady point. For each containment from 20 %: the strength the load needs (8 % over, the singularity
    // flickers), no more than the reactor can reach there (feeding 100 %), than 10 under the damage threshold, nor than keeps the
    // instability a quarter under the escape limit. The least containment that gives the power is taken (least feeding, so least
    // fuel: containment costs power); none does: the one that gives the most. The field's match error multiplies the instability
    // (a player's work at the reactor, or the DLC's AUTO): measured from what the reactor shows. The feeding is trimmed on the
    // strength it gives. Near the limit, or the escape timer running: full containment and less feeding, as the DLC's AUTO does.
    // Checked against the DLC's formulas in a simulation: no escape from 15 to 90 % load, match error 0.05 to 0.8.
    private static void SingularityLink(ReactorUnit u, float dt, out float feed, out float contain)
    {
        ReactorBase r = u.Device;
        float max = Math.Max(1f, r.MaxPowerOutput);
        float strength = Reactors.Strength(r);
        float inst = Reactors.Instability(r) / 100f, limit = Reactors.EscapeLimit(r) / 100f;
        float cNow = Reactors.Output(r), cMax = Math.Clamp(Reactors.MaxContainment(r), 0f, 100f);
        float timer = Reactors.EscapeTimer(r), delay = Math.Max(1f, Reactors.EscapeDelay(r));
        float mult = strength < 1f ? 0.45f : Math.Clamp(inst / Math.Max(Reactors.BaseInstability(strength, cNow) + timer / delay, 0.05f), 0.05f, 2.5f);
        float aim = limit * 0.75f, sMax = Reactors.DamageStrength(r) - 10f;
        float need = Math.Clamp(r.Load / max * 1.08f + 0.01f, 0f, 1f);
        float bestPower = -1f, want = 0f;
        contain = cMax;
        for (float c = Math.Min(20f, cMax); c <= cMax + 0.01f; c += 2f)
        {
            float safe = MathF.Sqrt(Math.Max(0f, (aim / mult - Reactors.BaseInstability(0f, c)) / 1.5f)) * 100f;
            float sc = Math.Min(Math.Min(need * 100f + 0.2f * c, sMax), Math.Min(100f * Reactors.StrengthGain(c), safe));
            float power = Reactors.PowerFraction(sc, c);
            bool enough = power >= need - 0.001f;
            if (power > bestPower + 0.0001f || enough) { bestPower = power; contain = c; want = sc; }
            if (enough) break;
        }
        u.Trim = strength < 1f ? 0f : Math.Clamp(u.Trim + (want - strength) / Reactors.StrengthGain(contain) * 0.05f * dt, -15f, 15f);
        feed = want / Reactors.StrengthGain(contain) + u.Trim;
        if (inst > limit * 0.9f || timer > 0.5f || Reactors.Escaping(r))
        {
            contain = cMax;
            feed = Math.Min(feed, Reactors.Rate(r) - 10f);
            u.Trim = Math.Min(u.Trim, 0f);
        }
        if (strength > sMax + 5f) feed = Math.Min(feed, Reactors.Rate(r) - 5f);
        feed = Math.Clamp(feed, 0f, 100f);
        contain = Math.Clamp(contain, 0f, cMax);
    }

    // The singularity reactor's warnings, in any control mode: once each time they come on.
    private void ReactorWarnings(ReactorUnit u)
    {
        if (!Reactors.IsSingularity(u.Device)) return;
        bool escaping = Reactors.Escaping(u.Device), critical = Reactors.Critical(u.Device);
        if (escaping && !u.WasEscaping) Say("SINGULARITY ESCAPING");
        else if (critical && !u.WasCritical) Say("REACTOR CRITICAL");
        u.WasEscaping = escaping;
        u.WasCritical = critical;
    }

    // Reactor signals hold for 1 s: sent again on each steering tick too. Each reactor on the outputs wired to it.
    public void SendReactor(ReactorUnit u, float rate, float output)
    {
        if (u.RateOut != null) Link.Item.SendSignal(Sig.Of(rate.ToString("0.0", CultureInfo.InvariantCulture)), u.RateOut);
        if (u.OutputOut != null) Link.Item.SendSignal(Sig.Of(output.ToString("0.0", CultureInfo.InvariantCulture)), u.OutputOut);
        u.LastRate = rate;
        u.LastOutput = output;
        u.Sent = true;
    }

    // A/THR: the reactors' own automatic control on all of them, or off on all.
    public void ToggleAthr()
    {
        bool auto = !ReactorUnits.Any(u => u.Device.AutoTemp || u.Control == ReactorControl.Managed);
        foreach (ReactorUnit u in ReactorUnits)
        {
            u.Control = ReactorControl.Auto;
            Vanilla.ReactorAuto(u.Device, auto);
        }
        SaveModes();
    }

    // ---------------------------------------------------------------- what everyone sees

    private void Publish()
    {
        // between two reactor ticks the signals must not lapse (they hold 1 s)
        if (Link.Working)
            foreach (ReactorUnit u in ReactorUnits)
                if (u.Control != ReactorControl.Auto && u.Wired && u.Sent) SendReactor(u, u.LastRate, u.LastOutput);
        bool linked = PilotCharacter != null || Ap || HasOperator;  // someone flies it, or the AP does
        var lamp = !Link.Working || !linked ? McduLink.LampState.Dark : Ap ? McduLink.LampState.Engaged : McduLink.LampState.Linked;
        string[] lines;
        FcuView strip;
        if (Link.State == PowerState.Test)
        {
            lines = Enumerable.Repeat(new string('8', McduLink.LineWidth), McduLink.Lines).ToArray();
            strip = new FcuView { Spd = "888", Hdg = "888", Alt = "88888", Vs = "8888", Sign = "+", Lamps = 63 };
            lamp = McduLink.LampState.Engaged;
        }
        else if (!Link.Working)
        {
            lines = new string[McduLink.Lines];
            strip = FcuView.Dark;
        }
        else
        {
            lines = ScreenLines(linked);
            strip = linked && FcuAvail ? Strip() : FcuView.Dashes;
            if (Link.State == PowerState.Low)
            {
                lines = lines.Select(LinkDevice.Garble).ToArray();
                strip.Spd = LinkDevice.Garble(strip.Spd);
                strip.Alt = LinkDevice.Garble(strip.Alt);
            }
        }
        if (Link.Fcu is { } f && f.State == PowerState.Test) strip = new FcuView { Spd = "888", Hdg = "888", Alt = "88888", Vs = "8888", Sign = "+", Lamps = 63 };
        bool flown = false;
        List<Vector2> route = Link.Working ? Plan.Route(24, out flown) : null;
        Link.Show(lines, lamp, strip, PilotCharacter?.ID ?? 0,
            route, Link.Working && Plan.To != null ? (Vector2?)Plan.To.Wpt.Pos : null,
            Link.Working && linked ? Fma() : "", flown);
        if (Link.Tcas is { } t) Sensors.PublishTcas(t);
    }

    private string[] ScreenLines(bool linked)
    {
        string ap = Ap ? "AP1" : "AP OFF";
        string mode = Lat switch { Lateral.Nav => "NAV", Lateral.Tcas => "TCAS", _ => "HDG" };
        if (Exped) mode = "EXPED";
        string l1 = linked ? $"{Fms.PilotPageName(this),-6} {mode,-5}{ap}" : "NOT LINKED";
        string l2, l3;
        if (Lat == Lateral.Nav && Plan.To is { } to)
        {
            l2 = $"TO {to.Wpt.Ident,-6} C{Plan.CourseTo:000}";
            l3 = $"{Plan.DistToKm:0.0}KM ETA {Plan.EtaText}";
        }
        else
        {
            l2 = $"HDG {Fmt.Hdg(HdgT)} SPD {(SpdManaged ? "MAN" : ((int)SpdT).ToString(CultureInfo.InvariantCulture))}";
            l3 = Vert switch { Vertical.Alt => $"ALT {Fmt.Alt(AltT)}", Vertical.Vs => $"V/S {Fmt.Vs(VsT)}", _ => "FPA" };
        }
        string l4 = $"SPD {(int)Math.Round(KmhOf(Vel.Length()))} ALT{Fmt.Alt(AltM)}";
        string l5 = Link.Tcas == null ? "TCAS NOT AVAIL" : $"TCAS {TcasUnit.ModeName(Link.Tcas.Mode)}";
        string l6 = Timing.TotalTime - MessageAt < 30 ? Message : "";
        return new[] { l1, l2, l3, l4, l5, l6 };
    }

    // The FCU, Airbus style: the selected targets; dashes where NAV manages (SPD pushed, HDG in NAV) or V/S is not flown. A target
    // turned while managed shows for 3 s.
    private FcuView Strip()
    {
        bool nav = Lat == Lateral.Nav;
        var s = new FcuView
        {
            Spd = SpdManaged && !IsShown("spd") ? "---" : ((int)SpdT).ToString(CultureInfo.InvariantCulture),
            Hdg = nav && !IsShown("hdg") ? "---" : Fmt.Hdg(HdgT),
            Alt = Fmt.Alt(AltT),
        };
        if (Vert == Vertical.Vs && !nav || IsShown("vs"))
        {
            int vsr = (int)Math.Round(VsT);
            s.Vs = Math.Abs(vsr).ToString("00", CultureInfo.InvariantCulture);
            s.Sign = vsr < 0 ? "-" : "+";
        }
        else { s.Vs = "----"; s.Sign = ""; }
        byte lamps = 0, flash = 0;
        if (Ap) lamps |= FcuLamp.Ap1;
        if (Steering is { AutoPilot: true, MaintainPos: true }) lamps |= FcuLamp.Ap2;
        if (ReactorUnits.Any(u => u.Device.PowerOn && (u.Device.AutoTemp || u.Control == ReactorControl.Managed))) lamps |= FcuLamp.Athr;
        if (Vanilla.SonarActive(sonar)) lamps |= FcuLamp.Loc;
        if (Exped) lamps |= FcuLamp.Exped;
        if (Sub.DockedTo.Any()) lamps |= FcuLamp.Appr;
        else if (Steering is { DockingModeEnabled: true }) flash |= FcuLamp.Appr;
        s.Lamps = lamps;
        s.Flash = flash;
        return s;
    }

    public void Dispose() => Plan.Dispose();
}

public static class Fmt
{
    public static string Hdg(float deg)
    {
        int v = ((int)Math.Round(deg) % 360 + 360) % 360;
        return v == 0 ? "360" : v.ToString("000", CultureInfo.InvariantCulture);
    }

    // altitude: negative under water, to 10 m
    public static string Alt(float m)
    {
        int r = (int)Math.Round(m / 10f) * 10;
        return r >= 0 ? "0" : r.ToString(CultureInfo.InvariantCulture);
    }

    public static string Vs(float kmh)
    {
        int r = (int)Math.Round(kmh);
        return (r < 0 ? "-" : "+") + Math.Abs(r).ToString("00", CultureInfo.InvariantCulture);
    }

    public static string Time(float seconds)
    {
        if (float.IsNaN(seconds) || float.IsInfinity(seconds) || seconds < 0) return "----";
        int s = (int)Math.Min(seconds, 99 * 60 + 59);
        return (s / 60).ToString("00", CultureInfo.InvariantCulture) + (s % 60).ToString("00", CultureInfo.InvariantCulture);
    }
}
