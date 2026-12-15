// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The APU: a small gas turbine with a generator, between the ethanol generator (400 kW) and a reactor. It starts like an A320's:
// MASTER SW opens the air intake flap (15 s), START spins it up (about 45 s), AVAIL at 95 % N, then the generator's output ramps up.
// Switched off it cools down for a minute at idle, then spools down. It burns ethanol or any "generatorfuel" (EK Dockyard's diesel,
// tried first), needs air with oxygen in its room and uses some, stops in water, and can catch fire. The server part decides;
// every player's game draws it and plays its sounds (ApuClient.cs).
using Barotrauma;
using Barotrauma.Items.Components;
using Barotrauma.Networking;
using Microsoft.Xna.Framework;

namespace McduCompanion.Links;

public enum ApuPhase : byte { Off, Flap, Starting, Avail, Cooling, SpoolDown }

// Why it shut itself down (the FAULT light on MASTER SW, until MASTER SW goes off).
public enum ApuFault : byte { None, Fuel, Air, Water, Fire, Egt, Broken }

public sealed partial class Apu : Powered, IServerSerializable
{
    // the A320's sequence
    public const float FlapTime = 15f, StartTime = 49f, AvailDelay = 2f, CoolTime = 60f, RestartBelow = 7f, LightOff = 7f;
    public const float EgtLimit = 700f, EgtRed = 750f, Ambient = 20f, MinO2 = 15f;
    // slot 0 burns one bottle at a time; slots 1 and 2 hold the queue (stacks of 32)
    public const int Burner = 0, QueueSlots = 2, StackSize = 32, Capacity = 1 + QueueSlots * StackSize;
    private const float SyncEvery = 0.5f, ResendEvery = 10f, OutputDownTime = 10f, O2PerSecond = 150f, EgtLag = 3f;

    [Serialize(1500f, IsPropertySaveable.No, "Most power out (kW).")]
    public float MaxOutput { get; set; }

    [Serialize(240f, IsPropertySaveable.No, "Energy in one bottle of ethanol (MJ); diesel 1.8 times, incendium diesel 3.6 times.")]
    public float EnergyPerEthanol { get; set; }

    [Serialize(0.35f, IsPropertySaveable.No, "Fuel burnt without load, of the full-load burn.")]
    public float IdleBurn { get; set; }

    [Serialize(40f, IsPropertySaveable.No, "Seconds from AVAIL to full output.")]
    public float RampTime { get; set; }

    [Serialize(false, IsPropertySaveable.Yes, "MASTER SW.")]
    public bool MasterSw { get; set; }

    [Serialize(true, IsPropertySaveable.Yes, "APU GEN.")]
    public bool GenOn { get; set; } = true;

    [Serialize(1500f, IsPropertySaveable.Yes, "Output limit (kW), set in its window or by set_max_output.")]
    public float Limit { get; set; } = 1500f;

    // saved, so a station's APU (or a sub's) is still running when the round loads again
    [Serialize(0, IsPropertySaveable.Yes, "")]
    public int SavedPhase { get => (int)Phase; set => Phase = (ApuPhase)Math.Clamp(value, 0, 5); }

    [Serialize(0f, IsPropertySaveable.Yes, "")]
    public float SavedN { get => N; set => N = Math.Clamp(value, 0f, 100f); }

    // for Home & Harbor's station economy (its fuel use while the crew is away) and status effects
    [Serialize(false, IsPropertySaveable.No, "")]
    public bool IsRunning { get => Phase is ApuPhase.Avail or ApuPhase.Cooling; set { } }

    [Serialize(false, IsPropertySaveable.No, "Output disabled by disable_output.")]
    public bool OutputDisabled { get; set; }

    public ApuPhase Phase { get; private set; }
    public ApuFault Fault { get; private set; }
    public float N { get; private set; }         // %
    public float Egt { get; private set; } = Ambient;  // °C
    public float Ramp { get; private set; }      // 0..1, the output ramp after AVAIL
    public float Timer { get; private set; }     // in the phase
    public bool StartLatched { get; private set; }
    public float OutKw { get; private set; }
    public float LoadKw { get; private set; }
    public float FuelPct { get; private set; }   // the stored energy, of 65 bottles of ethanol (burner + 2 x 32)
    public int Bottles { get; private set; }
    public bool Diesel { get; private set; }     // the fuel it burns now (or next)
    public float MinutesLeft { get; private set; } = -1;  // at the current burn, -1 not burning

    public bool Avail => Phase == ApuPhase.Avail && N >= 95f;
    public bool OnFire { get; private set; }
    public float Condition => item.ConditionPercentage;
    public Submarine Sub => item.Submarine;

    private float syncTimer, resendTimer, egtOverFor, spoolFrom, fireCheck;
    private string sentKey = "";
    private string lastMasterSignal, lastStartSignal;
    private bool dlcHooked;

    public Apu(Item item, ContentXElement element) : base(item, element)
    {
        IsActive = true;
        Registry<Apu>.Add(this);
#if CLIENT
        InitClient(element);
#endif
    }

    protected override PowerPriority Priority => PowerPriority.Reactor;

    // ---------------------------------------------------------------- power: a source sharing the load with the reactors

    // What it can give now.
    public float Available()
    {
        if (item.Condition <= 0f || OutputDisabled) return 0f;
        if (Phase is not (ApuPhase.Avail or ApuPhase.Cooling)) return 0f;
        return Math.Clamp(Limit, 0f, MaxOutput) * Ramp;
    }

    public override float GetCurrentPowerConsumption(Connection connection = null) =>
        connection != null && connection == powerOut ? -1f : 0f;

    public override PowerRange MinMaxPowerOut(Connection connection, float load)
    {
        if (connection != powerOut) return PowerRange.Zero;
        float max = Available();
        return new PowerRange(0f, max, max);
    }

    // As the reactors do: the group's share of what the higher groups left, spread by each one's range.
    public override float GetConnectionPowerOut(Connection connection, float power, PowerRange minMaxPower, float load)
    {
        if (connection != powerOut) return 0f;
        float loadLeft = Math.Max(load - power, 0f);
        float expected = Math.Clamp(loadLeft, minMaxPower.Min, minMaxPower.Max);
        float span = minMaxPower.Max - minMaxPower.Min;
        float ratio = span > 0.001f ? Math.Max((expected - minMaxPower.Min) / span, 0f) : 0f;
        float max = Available();
        OutKw = Math.Clamp(ratio * max, 0f, max);
        LoadKw = loadLeft;
        return OutKw;
    }

    // ---------------------------------------------------------------- the controls (window, wires)

    public void SetMaster(bool on)
    {
        if (on == MasterSw) return;
        MasterSw = on;
        if (!on) { Fault = ApuFault.None; StartLatched = false; }
        SyncSoon();
    }

    public void PressStart()
    {
        if (!MasterSw || Fault != ApuFault.None) return;
        if (Phase is ApuPhase.Flap or ApuPhase.Off) { StartLatched = true; SyncSoon(); }
    }

    public void SetGen(bool on) { GenOn = on; SyncSoon(); }

    public void SetLimit(float kw) { Limit = Math.Clamp(kw, 0f, MaxOutput); SyncSoon(); }

    public override void ReceiveSignal(Signal signal, Connection connection)
    {
        string v = signal.value ?? "";
        switch (connection.Name)
        {
            case "master_in":
                if (v != lastMasterSignal && Net.Authority) SetMaster(v is not ("" or "0"));  // a change only: the window's switch still works
                lastMasterSignal = v;
                break;
            case "start_in":
                if (v != lastStartSignal && v is not ("" or "0") && Net.Authority) PressStart();
                lastStartSignal = v;
                break;
            case "set_max_output":
                if (float.TryParse(v, System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out float kw) && Net.Authority)
                    Limit = Math.Clamp(kw, 0f, MaxOutput);
                break;
            case "disable_output":
                OutputDisabled = v is not ("" or "0");
                break;
        }
    }

    // ---------------------------------------------------------------- the machine

    public override void Update(float deltaTime, Camera cam)
    {
        base.Update(deltaTime, cam);
        Tick(deltaTime);
    }

    // broken: it still spools down, shows its fault and sends its outputs
    public override void UpdateBroken(float deltaTime, Camera cam)
    {
        base.UpdateBroken(deltaTime, cam);
        Tick(deltaTime);
    }

    private void Tick(float deltaTime)
    {
        if (Net.Authority) Run(deltaTime);
        else Predict(deltaTime);
        if (!dlcHooked) { dlcHooked = true; CoroutineManager.Invoke(() => { if (!item.Removed) StationEconomy.Hook(this); }, 0f); }  // not while the item's parts update
        Signals();
        Noise(deltaTime);
#if CLIENT
        ClientUpdate(deltaTime);
#endif
        if (!Net.Authority) return;
        if ((syncTimer += deltaTime) >= SyncEvery)
        {
            syncTimer = 0;
            resendTimer += SyncEvery;
            string key = $"{Phase}|{Fault}|{MasterSw}|{GenOn}|{StartLatched}|{(int)Limit}|{OutputDisabled}|{OnFire}|{(int)(Ramp * 20)}";
            if (key != sentKey || resendTimer >= ResendEvery || Phase is ApuPhase.Starting or ApuPhase.SpoolDown)
            {
                sentKey = key;
                resendTimer = 0;
                Sync();
            }
        }
    }

    // The server's run: the phases, the fuel, the air, the faults.
    private void Run(float dt)
    {
        Timer += dt;
        Hull hull = item.CurrentHull;
        ReadFuel();
        if (Phase is ApuPhase.Starting or ApuPhase.Avail or ApuPhase.Cooling) CheckFaults(hull);

        switch (Phase)
        {
            case ApuPhase.Off:
                N = 0f;
                if (MasterSw && Fault == ApuFault.None) Enter(ApuPhase.Flap);
                break;
            case ApuPhase.Flap:
                N = 0f;
                if (!MasterSw) { Enter(ApuPhase.Off); break; }
                if (StartLatched && Timer >= FlapTime) { StartLatched = false; Enter(ApuPhase.Starting); }
                break;
            case ApuPhase.Starting:
                if (!MasterSw) { SpoolDown(); break; }
                N = StartN(Timer);
                if (N >= 95f && Timer >= StartTime * 0.87f + AvailDelay) { N = 100f; Ramp = 0f; Enter(ApuPhase.Avail); }
                break;
            case ApuPhase.Avail:
                N = 100f;
                Ramp = GenOn ? Math.Min(1f, Ramp + dt / Math.Max(1f, RampTime)) : Math.Max(0f, Ramp - dt / 2f);
                if (!MasterSw) Enter(ApuPhase.Cooling);
                break;
            case ApuPhase.Cooling:
                N = 100f;
                Ramp = Math.Max(0f, Ramp - dt / OutputDownTime);
                if (MasterSw) Enter(ApuPhase.Avail);
                else if (Timer >= CoolTime) SpoolDown();
                break;
            case ApuPhase.SpoolDown:
                N = SpoolN(spoolFrom, Timer);
                Ramp = 0f;
                if (N < 0.5f) { N = 0f; Enter(ApuPhase.Off); }
                else if (MasterSw && Fault == ApuFault.None && N < RestartBelow) Enter(ApuPhase.Flap);
                break;
        }
        Burn(dt, hull);
        UpdateEgt(dt);
    }

    // Between the server's messages: the same curves, so the turbine spins smoothly.
    private void Predict(float dt)
    {
        Timer += dt;
        switch (Phase)
        {
            case ApuPhase.Starting: N = StartN(Timer); break;
            case ApuPhase.SpoolDown: N = SpoolN(spoolFrom, Timer); break;
            case ApuPhase.Avail: N = 100f; Ramp = GenOn ? Math.Min(1f, Ramp + dt / Math.Max(1f, RampTime)) : Math.Max(0f, Ramp - dt / 2f); break;
            case ApuPhase.Cooling: N = 100f; Ramp = Math.Max(0f, Ramp - dt / OutputDownTime); break;
            default: N = 0f; break;
        }
        UpdateEgt(dt);
        ReadFuel();
    }

    // N while starting: slow at first, light-off at 7 %, 95 % after about 43 s.
    public static float StartN(float t) { float x = Math.Clamp(t / StartTime, 0f, 1f); return 100f * x * x * (3f - 2f * x); }
    public static float SpoolN(float from, float t) => from * MathF.Exp(-t / 5f);

    private void Enter(ApuPhase p)
    {
        if (p == ApuPhase.SpoolDown) spoolFrom = N;
        Phase = p;
        Timer = 0f;
        SyncSoon();
    }

    private void SpoolDown() { Enter(ApuPhase.SpoolDown); }

    private void Shutdown(ApuFault why)
    {
        if (Fault == ApuFault.None) Fault = why;
        StartLatched = false;
        if (Phase is ApuPhase.Starting or ApuPhase.Avail or ApuPhase.Cooling) SpoolDown();
        SyncSoon();
    }

    private void CheckFaults(Hull hull)
    {
        if (item.Condition <= 0f) { Shutdown(ApuFault.Broken); return; }
        if (item.InWater) { Shutdown(ApuFault.Water); return; }
        if (OnFire) { Shutdown(ApuFault.Fire); return; }
        if (hull == null || hull.OxygenPercentage < MinO2) { Shutdown(ApuFault.Air); return; }
        bool burning = Phase != ApuPhase.Starting || N >= LightOff;
        if (burning && Bottles == 0) { Shutdown(ApuFault.Fuel); return; }
        if (egtOverFor >= 5f) Shutdown(ApuFault.Egt);
    }

    // The fuel it burns, in kW of heat: 35 % of the full burn without load, more with it.
    public float BurnKw()
    {
        float full = MaxOutput;
        return Phase switch
        {
            ApuPhase.Starting when N >= LightOff => full * IdleBurn * N / 100f,
            ApuPhase.Avail or ApuPhase.Cooling => full * (IdleBurn + (1f - IdleBurn) * Math.Clamp(OutKw / Math.Max(1f, full), 0f, 1f)),
            _ => 0f,
        };
    }

    private static readonly Identifier GenFuel = "generatorfuel".ToIdentifier(), Ethanol = "ethanol".ToIdentifier();

    public static float FuelFactor(Item fuel)
    {
        if (fuel == null) return 0f;
        if (fuel.Prefab.Identifier == Ethanol) return 1f;
        return fuel.Prefab.Identifier.Value.Contains("incendium", StringComparison.OrdinalIgnoreCase) ? 3.6f : 1.8f;
    }

    private static bool IsFuel(Item it) => it != null && !it.Removed && it.Condition > 0f && (it.Prefab.Identifier == Ethanol || it.HasTag(GenFuel));

    // The bottle in the burner slot; with none, the one that goes in next.
    private Item NextFuel()
    {
        var box = item.GetComponent<ItemContainer>();
        if (box == null) return null;
        Item burner = box.Inventory.GetItemAt(Burner);
        return IsFuel(burner) ? burner : NextQueued(box);
    }

    // From the queue: diesel first, then ethanol; within each, the emptiest bottle first.
    private static Item NextQueued(ItemContainer box)
    {
        Item best = null;
        for (int slot = 0; slot < box.Inventory.Capacity; slot++)
        foreach (Item it in box.Inventory.GetItemsAt(slot))
        {
            if (slot == Burner || !IsFuel(it)) continue;
            bool diesel = it.Prefab.Identifier != Ethanol;
            if (best == null) { best = it; continue; }
            bool bestDiesel = best.Prefab.Identifier != Ethanol;
            if (diesel && !bestDiesel || diesel == bestDiesel && it.Condition < best.Condition) best = it;
        }
        return best;
    }

    private void ReadFuel()
    {
        var box = item.GetComponent<ItemContainer>();
        int n = 0;
        float energy = 0f;
        if (box != null)
            foreach (Item it in box.Inventory.AllItems)
                if (IsFuel(it)) { n++; energy += it.Condition / Math.Max(1f, it.MaxCondition) * FuelFactor(it); }
        Bottles = n;
        FuelPct = Math.Clamp(energy / Capacity * 100f, 0f, 100f);
        Diesel = NextFuel() is { } f && f.Prefab.Identifier != Ethanol;
        float kw = BurnKw();
        MinutesLeft = kw > 1f ? energy * EnergyPerEthanol * 1000f / kw / 60f : -1f;
    }

    // The server (or a single player game) moves the next bottle from the queue into the empty burner slot.
    // An empty bottle left there (put in by hand) is thrown away like a burnt one.
    private Item Feed()
    {
        var box = item.GetComponent<ItemContainer>();
        if (box == null) return null;
        Item burner = box.Inventory.GetItemAt(Burner);
        if (IsFuel(burner)) return burner;
        if (burner != null)
        {
            if (burner.Removed || burner.Condition > 0f) return null;   // something else sits there: wait for the crew
            box.Inventory.RemoveItem(burner);
            Entity.Spawner?.AddEntityToRemoveQueue(burner);
        }
        Item next = NextQueued(box);
        if (next == null) return null;
        if (!box.Inventory.TryPutItem(next, Burner, false, false, null, true, false, false, false, false)) return null;
        return box.Inventory.GetItemAt(Burner) == next ? next : null;
    }

    private void Burn(float dt, Hull hull)
    {
        float kw = BurnKw();
        if (kw <= 0f) return;
        // the fuel: a bottle's condition is its fuel; only the bottle in the burner slot burns
        Item fuel = Feed();
        if (fuel != null)
        {
            float mj = kw / 1000f * dt;
            fuel.Condition -= mj / (EnergyPerEthanol * FuelFactor(fuel)) * fuel.MaxCondition;
            if (fuel.Condition <= 0f)
            {
                fuel.ParentInventory?.RemoveItem(fuel);   // the burner slot frees now, the next bottle goes in at once
                Entity.Spawner?.AddEntityToRemoveQueue(fuel);
            }
        }
        // the air
        if (hull != null) hull.Oxygen = Math.Max(0f, hull.Oxygen - O2PerSecond * kw / Math.Max(1f, MaxOutput) * dt);
        // a worn APU running hot can catch fire
        if ((fireCheck += dt) >= 1f)
        {
            fireCheck = 0f;
            if (hull != null && item.ConditionPercentage < 15f && Rand.Range(0f, 1f) < 0.004f)
                new FireSource(item.WorldPosition, hull);
        }
    }

    // EGT: about 750 °C while lighting off, 420 °C at idle, 650 °C at full load, hotter when worn.
    private void UpdateEgt(float dt)
    {
        float target = Phase switch
        {
            ApuPhase.Starting when N >= LightOff => N < 40f ? 300f + 450f * (N - LightOff) / 33f : 750f - 330f * (N - 40f) / 60f,
            ApuPhase.Avail or ApuPhase.Cooling => 420f + 230f * Math.Clamp(OutKw / Math.Max(1f, MaxOutput), 0f, 1f) + (100f - Condition) * 1.2f,
            _ => Ambient,
        };
        float tau = target > Egt ? EgtLag : EgtLag * 4f;
        Egt += (target - Egt) * Math.Min(1f, dt / tau);
        egtOverFor = Phase is ApuPhase.Avail or ApuPhase.Cooling && Egt > EgtRed ? egtOverFor + dt : 0f;
        // the fire under the APU's own hood
        Hull hull = item.CurrentHull;
        OnFire = hull != null && hull.FireSources.Any(f => !f.Removed && Vector2.Distance(f.WorldPosition, item.WorldPosition) < item.Rect.Width * 0.6f);
    }

    private void Signals()
    {
        item.SendSignal(((int)Math.Round(item.ConditionPercentage)).ToString(), "condition_out");
        item.SendSignal(((int)Math.Round(LoadKw)).ToString(), "load_value_out");
        item.SendSignal(((int)Math.Round(OutKw)).ToString(), "power_value_out");
        item.SendSignal(Avail ? "1" : "0", "avail_out");
        item.SendSignal(Fault != ApuFault.None || OnFire ? "1" : "0", "fault_out");
        item.SendSignal(((int)Math.Round(N)).ToString(), "n_out");
        item.SendSignal(((int)Math.Round(FuelPct)).ToString(), "fuel_out");
        item.SendSignal(((int)Math.Round(Egt)).ToString(), "egt_out");
    }

    // Loud: monsters hear it from far when it runs.
    private void Noise(float dt)
    {
        if (item.AiTarget == null) return;
        item.AiTarget.MaxSoundRange = Math.Max(item.AiTarget.MaxSoundRange, 6000f);
        float range = N <= 1f ? 0f : 500f + 5500f * N / 100f;
        item.AiTarget.SoundRange = Math.Max(item.AiTarget.SoundRange - 2000f * dt, range);
    }

    // ---------------------------------------------------------------- the players' games

    public void SyncSoon() => syncTimer = Math.Max(syncTimer, SyncEvery - 0.1f);

    public void Sync()
    {
#if SERVER
        if (GameMain.Server != null && !item.Removed) item.CreateServerEvent(this);
#endif
    }

#if SERVER
    public void ServerEventWrite(IWriteMessage msg, Client c, NetEntityEvent.IData extraData = null)
    {
        msg.WriteByte((byte)Phase);
        msg.WriteByte((byte)Fault);
        msg.WriteBoolean(MasterSw);
        msg.WriteBoolean(GenOn);
        msg.WriteBoolean(StartLatched);
        msg.WriteBoolean(OutputDisabled);
        msg.WriteBoolean(OnFire);
        msg.WriteSingle(Timer);
        msg.WriteSingle(N);
        msg.WriteSingle(spoolFrom);
        msg.WriteSingle(Ramp);
        msg.WriteSingle(Egt);
        msg.WriteSingle(Limit);
    }
#else
    public void ClientEventRead(IReadMessage msg, float sendingTime)
    {
        Phase = (ApuPhase)msg.ReadByte();
        Fault = (ApuFault)msg.ReadByte();
        MasterSw = msg.ReadBoolean();
        GenOn = msg.ReadBoolean();
        StartLatched = msg.ReadBoolean();
        OutputDisabled = msg.ReadBoolean();
        OnFire = msg.ReadBoolean();
        Timer = msg.ReadSingle();
        N = msg.ReadSingle();
        spoolFrom = msg.ReadSingle();
        Ramp = msg.ReadSingle();
        Egt = msg.ReadSingle();
        Limit = msg.ReadSingle();
    }
#endif

    protected override void RemoveComponentSpecific()
    {
        base.RemoveComponentSpecific();
        Registry<Apu>.Remove(this);
#if CLIENT
        StopSounds();
#endif
    }

    public static IEnumerable<Apu> All => Registry<Apu>.Live(a => a.item.Removed);

    // What the window, the ECAM and the MCDU call it: APU, or APU 1, APU 2 ... when there are several on the sub.
    public string Label
    {
        get
        {
            var mine = All.Where(a => a.Sub == Sub && a.item.ParentInventory == null).OrderBy(a => a.item.Position.X).ToList();
            return mine.Count <= 1 ? "APU" : "APU " + (mine.IndexOf(this) + 1);
        }
    }
}

// Home & Harbor (the DLC): its station economy gives the ethanol generator a part that burns the station's ethanol while the crew
// is away. The APU gets the same, burning 3 bottles a world step while it runs, when the DLC is loaded (added by code: the part
// does not exist without the DLC, so it cannot be in the item's XML).
internal static class StationEconomy
{
    private static Type part;
    private static bool looked;

    public static void Hook(Apu apu)
    {
        try
        {
            if (!looked)
            {
                looked = true;
                part = AppDomain.CurrentDomain.GetAssemblies()
                    .Select(a => a.GetType("HomeAndHarbor.ConditionalResourceGeneratorComponent", false))
                    .FirstOrDefault(t => t != null);
            }
            Item item = apu.Item;
            if (part == null || item.Components.Any(c => c.GetType() == part)) return;
            var xml = new System.Xml.Linq.XElement("ConditionalResourceGeneratorComponent",
                new System.Xml.Linq.XAttribute("ShowOnInterfaceIdentifier", "EthanolFuel"),
                new System.Xml.Linq.XElement("Conditional", new System.Xml.Linq.XAttribute("IsRunning", "true"), new System.Xml.Linq.XAttribute("targetitemcomponent", "Apu")),
                new System.Xml.Linq.XElement("ResourceGenerator",
                    new System.Xml.Linq.XElement("ProducedResource", new System.Xml.Linq.XAttribute("identifier", "ethanol"), new System.Xml.Linq.XAttribute("amount", "-3"))));
            var element = new ContentXElement(item.Prefab.ContentPackage, xml);
            if (Activator.CreateInstance(part, item, element) is not ItemComponent c) return;
            item.AddComponent(c);
            c.OnItemLoaded();
        }
        catch (Exception e) { Diag.Log("apu: station economy: " + e.Message); }
    }
}
