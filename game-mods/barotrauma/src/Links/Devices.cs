// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The Link devices on the sub's wall: the MCDU Link (the computer), the FCU Link and the TCAS unit, both wired into the MCDU Link.
// Each is an onboard computer: it needs power, can be switched off from its window, and shows its state to everyone. The server part
// decides everything; the players' games draw what it sends (Draw.cs).
using Barotrauma;
using Barotrauma.Items.Components;
using Barotrauma.Networking;
using Microsoft.Xna.Framework;

namespace McduCompanion.Links;

public enum PowerState : byte { Off, NoPower, Test, Low, On }

// A powered Link device: its power state, its switch, and its state sent to the players once a second when it changed.
public abstract partial class LinkDevice : Powered, IServerSerializable
{
    public const float LowVoltage = 0.9f, OffVoltage = 0.5f, TestTime = 2f;
    private const float SyncEvery = 1f, ResendEvery = 10f;

    [Serialize(true, IsPropertySaveable.Yes, "Switched on in its window.")]
    public bool SwitchedOn { get; set; } = true;

    public PowerState State { get; protected set; } = PowerState.NoPower;
    public bool Working => State is PowerState.On or PowerState.Low;
    // Attached to a wall of a sub: crafted, carried or dropped it does nothing.
    public bool Installed => !item.Removed && item.ParentInventory == null && item.Submarine != null &&
        (item.GetComponent<Holdable>() is not { Attachable: true } h || h.Attached);

    private float testLeft, syncTimer, resendTimer;
    private string sentKey = "";

    protected LinkDevice(Item item, ContentXElement element) : base(item, element)
    {
        IsActive = true;
    }

    public override void OnItemLoaded()
    {
        base.OnItemLoaded();
        Sizes.Fix(item, 0.4f);
    }

    public override float GetCurrentPowerConsumption(Connection connection = null) =>
        SwitchedOn ? base.GetCurrentPowerConsumption(connection) : 0f;

    public override void Update(float deltaTime, Camera cam)
    {
        base.Update(deltaTime, cam);
        if (!Net.Authority) { ClientUpdate(deltaTime); return; }
        UpdateState(deltaTime);
        ServerUpdate(deltaTime);
        if ((syncTimer += deltaTime) >= SyncEvery)
        {
            syncTimer = 0;
            resendTimer += SyncEvery;
            string key = StateKey();
            if (key != sentKey || resendTimer >= ResendEvery)  // a player who joined late gets it too
            {
                sentKey = key;
                resendTimer = 0;
                Sync();
            }
        }
#if CLIENT
        ClientUpdate(deltaTime);
#endif
    }

    private void UpdateState(float deltaTime)
    {
        PowerState was = State;
        float v = powerIn == null ? 0f : Voltage;
        if (!SwitchedOn) State = PowerState.Off;
        else if (v < OffVoltage) State = PowerState.NoPower;
        else if (State is PowerState.Off or PowerState.NoPower) { State = PowerState.Test; testLeft = TestTime; }
        else if (State == PowerState.Test) { if ((testLeft -= deltaTime) <= 0) State = v < LowVoltage ? PowerState.Low : PowerState.On; }
        else State = v < LowVoltage ? PowerState.Low : PowerState.On;
        if (State != was) PowerChanged(was);
    }

    protected virtual void PowerChanged(PowerState was) { }
    protected virtual void ServerUpdate(float deltaTime) { }
    protected virtual void ClientUpdate(float deltaTime) { }

    // What the players see, as text: sent again only when it changes.
    protected abstract string StateKey();
    protected abstract void WriteState(IWriteMessage msg);
    protected abstract void ReadState(IReadMessage msg);

    // Sent within 0.1 s (if it changed): calls close together make one message.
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
        msg.WriteByte((byte)State);
        msg.WriteBoolean(SwitchedOn);
        WriteState(msg);
    }
#else
    public void ClientEventRead(IReadMessage msg, float sendingTime)
    {
        State = (PowerState)msg.ReadByte();
        SwitchedOn = msg.ReadBoolean();
        ReadState(msg);
    }
#endif

    // The devices wired to a connection of this item (directly, as the wiring board shows).
    public static IEnumerable<T> Wired<T>(Item item, string connection) where T : ItemComponent
    {
        var c = item?.Connections?.FirstOrDefault(x => x.Name == connection);
        if (c == null) yield break;
        foreach (Connection r in c.Recipients)
            if (r.Item?.GetComponent<T>() is { } t) yield return t;
    }

    public static bool WiredTo(Item item, string connection, Func<Connection, bool> target)
    {
        var c = item?.Connections?.FirstOrDefault(x => x.Name == connection);
        return c != null && c.Recipients.Any(target);
    }

    // Low power: characters lost here and there, as a weak screen.
    public static string Garble(string s)
    {
        if (string.IsNullOrEmpty(s)) return s;
        var chars = s.ToCharArray();
        for (int i = 0; i < chars.Length; i++)
            if (chars[i] != ' ' && Random.Shared.NextDouble() < 0.18) chars[i] = "#%*?/=-"[Random.Shared.Next(7)];
        return new string(chars);
    }
}

// The computer: drives the nav terminal through helm_out, the reactor through fission_out and turbine_out, docks the sub's ports.
// The FCU Link (fcu_in) and the TCAS unit (tcas_in) plug into it. Its 6-line screen and lamp are seen by everyone.
public sealed partial class McduLink : LinkDevice
{
    public const int Lines = 6, LineWidth = 16;

    public enum LampState : byte { Dark, Linked, Engaged }

    // what the players see
    public readonly string[] Screen = Enumerable.Repeat("", Lines).ToArray();
    public LampState Lamp { get; private set; }
    public FcuView Strip { get; private set; } = FcuView.Dark;
    public ushort PilotId { get; private set; }  // the character whose remote is linked, 0 none

    public Brain Brain { get; private set; }  // the server part

    // The reactors' MANAGED / MANUAL modes, saved with the sub so the next round drives them again (choosing one turns the
    // reactor's own AUTO off, which the game saves): "fission_out=Managed;feeding_out=Manual:50:50", by the wire it hangs on.
    // "?" = never saved (a sub from before 0.2.18).
    [Serialize("?", IsPropertySaveable.Yes, "")]
    public string ReactorModes { get; set; }

    public McduLink(Item item, ContentXElement element) : base(item, element) => Registry<McduLink>.Add(this);

    public FcuLink Fcu => Wired<FcuLink>(item, "fcu_in").FirstOrDefault(f => f.Installed);
    public TcasUnit Tcas => Wired<TcasUnit>(item, "tcas_in").FirstOrDefault(t => t.Installed);

    // The sub this computer belongs to, as placed in the editor.
    public Submarine Sub => item.Submarine;

    protected override void ServerUpdate(float deltaTime)
    {
        if (!Installed)  // taken off the wall: its autopilot stops
        {
            if (Brain != null) { Brain.Disengage("AP OFF", stop: true); Brain.Dispose(); Brain = null; }
            return;
        }
        Brain ??= new Brain(this);
        Brain.Update(deltaTime);
    }

    protected override void PowerChanged(PowerState was)
    {
        Brain?.PowerChanged(was, State);
    }

    // Set by the brain once a second.
    // The F-PLN for the nav terminal's display: the path (what is left of the one NAV flies, or the dashed one NAV would fly from
    // here: RouteFlown false) and the active waypoint.
    public List<Vector2> Route { get; private set; } = new();
    public bool RouteFlown { get; private set; }
    public Vector2? Target { get; private set; }
    // The modes, Airbus FMA style: "speed|vertical|lateral|armed|AP" (Brain.Fma); empty while the link is down.
    public string Fma { get; private set; } = "";

    public void Show(string[] lines, LampState lamp, FcuView strip, ushort pilot, List<Vector2> route, Vector2? target, string fma, bool flown)
    {
        Fma = fma ?? "";
        Route = route ?? new List<Vector2>();
        RouteFlown = flown;
        Target = target;
        for (int i = 0; i < Lines; i++) Screen[i] = i < lines.Length ? Text.Fit(lines[i] ?? "", LineWidth) : "";
        Lamp = lamp;
        Strip = strip;
        PilotId = pilot;
    }

    protected override string StateKey() =>
        string.Join("|", Screen) + "|" + (int)Lamp + "|" + Strip.Key + "|" + PilotId + "|" +
        (RouteFlown ? "F" : "D") + string.Join(";", Route.Select(p => $"{(int)p.X}:{(int)p.Y}")) + "|" + (Target is { } t ? $"{(int)t.X}:{(int)t.Y}" : "") + "|" + Fma;

    protected override void WriteState(IWriteMessage msg)
    {
        foreach (string l in Screen) msg.WriteString(l ?? "");
        msg.WriteByte((byte)Lamp);
        msg.WriteUInt16(PilotId);
        Strip.Write(msg);
        msg.WriteByte((byte)Math.Min(Route.Count, 255));
        foreach (Vector2 p in Route.Take(255)) { msg.WriteInt32((int)p.X); msg.WriteInt32((int)p.Y); }
        msg.WriteBoolean(RouteFlown);
        msg.WriteBoolean(Target.HasValue);
        if (Target is { } t) { msg.WriteInt32((int)t.X); msg.WriteInt32((int)t.Y); }
        msg.WriteString(Fma);
    }

    protected override void ReadState(IReadMessage msg)
    {
        for (int i = 0; i < Lines; i++) Screen[i] = msg.ReadString();
        Lamp = (LampState)msg.ReadByte();
        PilotId = msg.ReadUInt16();
        Strip = FcuView.Read(msg);
        int n = msg.ReadByte();
        var route = new List<Vector2>(n);
        for (int i = 0; i < n; i++) route.Add(new Vector2(msg.ReadInt32(), msg.ReadInt32()));
        Route = route;
        RouteFlown = msg.ReadBoolean();
        Target = msg.ReadBoolean() ? new Vector2(msg.ReadInt32(), msg.ReadInt32()) : null;
        Fma = msg.ReadString();
    }

    protected override void RemoveComponentSpecific()
    {
        base.RemoveComponentSpecific();
        Registry<McduLink>.Remove(this);
        Brain?.Dispose();
        Brain = null;
    }

    // every MCDU in the game (a registry: the game's item list is 10 000 items and more, too long to search each time)
    public static IEnumerable<McduLink> All => Registry<McduLink>.Live(m => m.item.Removed);

    // The computer of a sub (or of a sub docked to it): the one with power first.
    public static McduLink Of(Submarine sub)
    {
        if (sub == null) return null;
        var subs = sub.GetConnectedSubs().Append(sub).ToHashSet();
        McduLink best = null;
        foreach (McduLink m in All)
        {
            if (!m.Installed || !subs.Contains(m.item.Submarine)) continue;
            if (best == null || (m.Working && !best.Working) || (m.item.Submarine == sub && best.item.Submarine != sub)) best = m;
        }
        return best;
    }
}

// What the FCU shows (the FCU Link's strip and the real FCU's windows) and its lamps.
public sealed class FcuView
{
    public string Spd = "", Hdg = "", Alt = "", Vs = "", Sign = "";
    public byte Lamps, Flash;  // bits: FcuLamp

    public static FcuView Dark => new();
    public static FcuView Dashes => new() { Spd = "---", Hdg = "---", Alt = "-----", Vs = "----" };

    public string Key => $"{Spd},{Hdg},{Alt},{Vs},{Sign},{Lamps},{Flash}";

    public void Write(IWriteMessage msg)
    {
        msg.WriteString(Spd); msg.WriteString(Hdg); msg.WriteString(Alt); msg.WriteString(Vs); msg.WriteString(Sign);
        msg.WriteByte(Lamps); msg.WriteByte(Flash);
    }

    public static FcuView Read(IReadMessage msg) => new()
    {
        Spd = msg.ReadString(), Hdg = msg.ReadString(), Alt = msg.ReadString(), Vs = msg.ReadString(), Sign = msg.ReadString(),
        Lamps = msg.ReadByte(), Flash = msg.ReadByte(),
    };
}

public static class FcuLamp
{
    public const byte Ap1 = 1, Ap2 = 2, Athr = 4, Loc = 8, Exped = 16, Appr = 32;
    public static readonly (byte bit, string name)[] Names =
        { (Ap1, "ap1"), (Ap2, "ap2"), (Athr, "athr"), (Loc, "loc"), (Exped, "exped"), (Appr, "appr") };
}

// The FCU Link: what your FCU shows, on the wall, wired to the MCDU Link (data_out -> fcu_in).
public sealed partial class FcuLink : LinkDevice
{
    public FcuLink(Item item, ContentXElement element) : base(item, element) { }

    public McduLink Mcdu => Wired<McduLink>(item, "data_out").FirstOrDefault();

    protected override string StateKey() => "";
    protected override void WriteState(IWriteMessage msg) { }
    protected override void ReadState(IReadMessage msg) { }
}

// The TCAS unit: traffic for the Link autopilot, wired to the MCDU Link (data_out -> tcas_in). OFF, TA or TA/RA.
public sealed partial class TcasUnit : LinkDevice
{
    public enum TcasMode : byte { Off, Ta, TaRa }

    [Serialize(TcasMode.TaRa, IsPropertySaveable.Yes, "OFF, TA (traffic advisories) or TA/RA (also moves away).")]
    public TcasMode Mode { get; set; } = TcasMode.TaRa;

    public bool Ta { get; set; }
    public bool Ra { get; set; }
    public int Contacts { get; set; }
    public int NearestM { get; set; } = -1;

    public TcasUnit(Item item, ContentXElement element) : base(item, element) { }

    public McduLink Mcdu => Wired<McduLink>(item, "data_out").FirstOrDefault();

    public static string ModeName(TcasMode m) => m switch { TcasMode.Ta => "TA", TcasMode.TaRa => "TA/RA", _ => "OFF" };

    protected override string StateKey() => $"{Mode}|{Ta}|{Ra}|{Contacts}|{NearestM}";

    protected override void WriteState(IWriteMessage msg)
    {
        msg.WriteByte((byte)Mode);
        msg.WriteBoolean(Ta);
        msg.WriteBoolean(Ra);
        msg.WriteByte((byte)Math.Min(Contacts, 255));
        msg.WriteInt16((short)Math.Clamp(NearestM, -1, short.MaxValue));
    }

    protected override void ReadState(IReadMessage msg)
    {
        Mode = (TcasMode)msg.ReadByte();
        Ta = msg.ReadBoolean();
        Ra = msg.ReadBoolean();
        Contacts = msg.ReadByte();
        NearestM = msg.ReadInt16();
    }
}

// The windows' controls, from any player aboard (or the remote's holder for its range).
public static class Devices
{
    public static void OnDevice(Sender from, DeviceMsg m)
    {
        if (Entity.FindEntityByID(m.Item) is not Item item || item.Removed) return;
        Character c = from.Character;
        if (c == null || c.IsDead) return;
        switch (m.Field)
        {
            case DeviceField.Power when item.GetComponent<LinkDevice>() is { } d && Aboard(c, item):
                d.SwitchedOn = m.Value != 0;
                d.Sync();
                break;
            case DeviceField.TcasMode when item.GetComponent<TcasUnit>() is { } t && (Aboard(c, item) || LinkRemote.Of(c) is { Linked: true } r0 && r0.Mcdu?.Tcas == t):  // or the pilot's TCAS panel
                t.Mode = (TcasUnit.TcasMode)Math.Clamp(m.Value, 0, 2);
                t.Sync();
                break;
            case DeviceField.EcamKey when item.GetComponent<EcamDevice>() is { } e && InSub(c, item):  // the ECAM's keys, or CLR / RCL from an MCDU in the sub
                e.Key((byte)Math.Clamp(m.Value, 0, 255));
                break;
            case DeviceField.SpeakerVolume when item.GetComponent<EcamSpeaker>() is { } sp && Aboard(c, item):
                sp.SetVolume(m.Value);
                break;
            case DeviceField.ApuMaster when item.GetComponent<Apu>() is { } a1 && Aboard(c, item):
                a1.SetMaster(m.Value != 0);
                break;
            case DeviceField.ApuStart when item.GetComponent<Apu>() is { } a2 && Aboard(c, item):
                a2.PressStart();
                break;
            case DeviceField.ApuGen when item.GetComponent<Apu>() is { } a3 && Aboard(c, item):
                a3.SetGen(m.Value != 0);
                break;
            case DeviceField.ApuLimit when item.GetComponent<Apu>() is { } a4 && Aboard(c, item):
                a4.SetLimit(m.Value);
                break;
        }
    }

    private static bool InSub(Character c, Item item) =>
        c.Submarine != null && item.Submarine != null && (c.Submarine == item.Submarine || c.Submarine.GetConnectedSubs().Contains(item.Submarine));

    // In the same sub as the device (or one docked to it), close enough to use it.
    private static bool Aboard(Character c, Item item) =>
        c.Submarine != null && item.Submarine != null &&
        (c.Submarine == item.Submarine || c.Submarine.GetConnectedSubs().Contains(item.Submarine)) &&
        Vector2.Distance(c.WorldPosition, item.WorldPosition) < 500f;
}

// Each item saves its own scale and rectangle: ones made by an older version keep its larger size. Those old sizes go back to the
// current one (a size chosen in the sub editor is kept), and the rectangle always matches the scale, around the same centre
// (changing only the scale keeps the old rectangle: the sprite then sits in a corner of it).
internal static class Sizes
{
    public static void Fix(Item item, params float[] old)
    {
        foreach (float o in old)
            if (MathF.Abs(item.Scale - o) < 0.001f && MathF.Abs(item.Scale - item.Prefab.Scale) > 0.001f) { item.Scale = item.Prefab.Scale; break; }
        int w = Math.Max(1, (int)Math.Round(item.Prefab.Size.X * item.Scale)), h = Math.Max(1, (int)Math.Round(item.Prefab.Size.Y * item.Scale));
        Rectangle r = item.Rect;
        if (Math.Abs(r.Width - w) <= 1 && Math.Abs(r.Height - h) <= 1) return;
        var centre = new Point(r.X + r.Width / 2, r.Y - r.Height / 2);
        var fixedRect = new Rectangle(centre.X - w / 2, centre.Y + h / 2, w, h);
        item.DefaultRect = fixedRect;
        item.Rect = fixedRect;
    }
}
