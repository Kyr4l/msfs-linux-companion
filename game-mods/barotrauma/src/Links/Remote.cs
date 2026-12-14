// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The Link remote: Use switches it on (aboard a sub with an MCDU Link) or off; then it can be stowed anywhere. On = you fly that sub
// with your MCDU and FCU. Up to 100 m from the MCDU Link it costs nothing; further, up to its range limit (100 to 1000 m), it draws
// from its battery cell as a radio would: path loss 50 + 20 log10(d) dB, the MCDU Link hears down to -90 dBm, so it transmits
// loss - 90 dBm (never under 0), and draws 0.4 x (mW - 1) power units (a flashlight draws 10). Docked to a station: no draw.
using Barotrauma;
using Barotrauma.Items.Components;
using Barotrauma.Networking;
using Microsoft.Xna.Framework;

namespace McduCompanion.Links;

public sealed partial class LinkRemote : ItemComponent, IServerSerializable
{
    public const int FreeRange = 100, MaxRange = 1000;
    // A flashlight's battery drain: 0.2 condition a second for 10 power units (its XML), so 0.02 a second per unit.
    private const float ConditionPerUnitSecond = 0.02f;
    private const float CheckEvery = 1f;

    public enum RemoteStatus : byte { Off, Linked, NoBattery, LinkLost, NotAllowed, NoLink }

    // Past this the remote loses the link: the mod setting "Remote range (m)", the server's value.
    public static int RangeLimit => Math.Clamp(Core.Range?.Value ?? FreeRange, FreeRange, MaxRange);

    // Switched on by its holder and not switched off since: saved with the item, so the next round links it again.
    [Serialize(false, IsPropertySaveable.Yes, "Switched on by its holder.")]
    public bool KeepOn { get; set; }

    public bool On { get; private set; }
    public RemoteStatus Status { get; private set; }
    public ushort Bound { get; private set; }  // the MCDU Link's item
    public float DistanceM { get; private set; }
    public float TxDbm { get; private set; }
    public float DrawUnits { get; private set; }

    private float checkTimer;
    private double lastUse;

    public LinkRemote(Item item, ContentXElement element) : base(item, element)
    {
        Registry<LinkRemote>.Add(this);
        IsActive = true;
#if CLIENT
        DrawHudWhenEquipped = true;  // held: its window (range limit, battery, signal)
#endif
    }

    public override bool UpdateWhenInactive => true;

    protected override void RemoveComponentSpecific()
    {
        base.RemoveComponentSpecific();
        Registry<LinkRemote>.Remove(this);
    }

    public Character Holder => item.GetRootInventoryOwner() as Character;
    public McduLink Mcdu => Bound != 0 && Entity.FindEntityByID(Bound) is Item i && !i.Removed && i.GetComponent<McduLink>() is { Installed: true } m ? m : null;
    public bool Linked => On && Status == RemoteStatus.Linked;

    private Item Battery => item.OwnInventory?.AllItems.FirstOrDefault(i => i.HasTag("mobilebattery".ToIdentifier()));

    // Use (left click while held): called every frame while held down, so once per press.
    public override bool Use(float deltaTime, Character character = null)
    {
        bool press = Timing.TotalTime - lastUse > 0.3;
        lastUse = Timing.TotalTime;
        if (press) Diag.Log($"remote {item.ID}: use by {character?.Name ?? "nobody"} (authority {Net.Authority}, on {On}, status {Status})");
        if (press && Net.Authority) Toggle(character);
        return press;
    }

    public override void OnItemLoaded()
    {
        base.OnItemLoaded();
        Sizes.Fix(item, 0.25f, 0.12f);
    }

    public override void Update(float deltaTime, Camera cam)
    {
        if (!Net.Authority) return;
        if ((checkTimer += deltaTime) < CheckEvery) return;
        float dt = checkTimer;
        checkTimer = 0;
        Check(dt);
    }

    private void Toggle(Character c)
    {
        if (On) { Diag.Log($"remote {item.ID}: off"); KeepOn = false; SwitchOff(RemoteStatus.Off); return; }
        if (c == null) { Diag.Log($"remote {item.ID}: no user"); return; }
        KeepOn = true;
        TryLink(c, quiet: false);
    }

    // Links to the MCDU Link of the holder's sub; quiet = the automatic try of a remote left on (a new round): no messages until it works.
    private bool TryLink(Character c, bool quiet)
    {
        Item battery = Battery;
        if (battery == null || battery.Condition <= 0f)
        {
            if (quiet) return false;
            Diag.Log($"remote {item.ID}: no battery (contains {string.Join(", ", item.OwnInventory?.AllItems.Select(i => i.Prefab.Identifier.Value) ?? Array.Empty<string>())})");
            Say(c, "NO BATT"); Status = RemoteStatus.NoBattery; Sync(); return false;
        }
        McduLink m = McduLink.Of(c.Submarine);
        if (m == null)
        {
            if (quiet) return false;
            Diag.Log($"remote {item.ID}: no MCDU Link for sub {c.Submarine?.Info?.Name ?? "none"}; MCDU Links: " +
                string.Join("; ", McduLink.All.Select(x => $"{x.Item.ID} sub {x.Item.Submarine?.Info?.Name ?? "none"} installed {x.Installed} inv {x.Item.ParentInventory != null}")));
            Say(c, "NO MCDU"); Status = RemoteStatus.NoLink; Sync(); return false;
        }
        if (AllOn.Any(r => r != this && r.On && r.Bound == m.Item.ID))
        {
            if (quiet) return false;
            Say(c, "NOT ALLOWED"); Status = RemoteStatus.NotAllowed; Sync(); return false;
        }
        On = true;
        Bound = m.Item.ID;
        Status = RemoteStatus.Linked;
        Diag.Log($"remote {item.ID}: linked to MCDU Link {m.Item.ID}{(quiet ? " (left on)" : "")}");
        Say(c, quiet ? "LINKED" : "ON");
        Sync();
        return true;
    }

    public void SwitchOff(RemoteStatus why)
    {
        McduLink m = Mcdu;
        On = false;
        Status = why;
        Bound = 0;
        DrawUnits = 0;
        m?.Brain?.PilotGone(why == RemoteStatus.Off ? "REMOTE OFF" : "");
        Sync();
    }

    private void Check(float dt)
    {
        if (!On)
        {
            DrawUnits = 0;
            // Left on (a new round, or put down and picked up again): link again once its holder is aboard a sub with an MCDU Link.
            if (KeepOn && Holder is { IsDead: false } h) TryLink(h, quiet: true);
            return;
        }
        McduLink m = Mcdu;
        Character c = Holder;
        if (m == null || c == null || c.IsDead) { SwitchOff(RemoteStatus.Off); return; }
        Item battery = Battery;
        bool aboard = c.Submarine != null && m.Sub != null && (c.Submarine == m.Sub || c.Submarine.GetConnectedSubs().Contains(m.Sub));
        DistanceM = aboard ? 0 : Vector2.Distance(c.WorldPosition, m.Item.WorldPosition) * Physics.DisplayToRealWorldRatio;
        bool atStation = m.Sub != null && m.Sub.DockedTo.Any(s => s.Info?.Type is SubmarineType.Outpost or SubmarineType.OutpostModule or SubmarineType.BeaconStation);
        TxDbm = TransmitDbm(DistanceM);
        DrawUnits = atStation ? 0 : DrawFor(DistanceM);
        RemoteStatus status;
        if (battery == null || battery.Condition <= 0f) status = RemoteStatus.LinkLost;
        else if (DistanceM > RangeLimit) status = RemoteStatus.LinkLost;
        else status = RemoteStatus.Linked;
        if (status == RemoteStatus.Linked && battery != null && DrawUnits > 0)
        {
            battery.Condition = Math.Max(0f, battery.Condition - DrawUnits * ConditionPerUnitSecond * dt);
        }
        if (status != Status)
        {
            if (status == RemoteStatus.LinkLost) m.Brain?.PilotGone("LINK LOST");
            Status = status;
        }
        Sync();
    }

    public static float PathLossDb(float m) => 50f + 20f * MathF.Log10(Math.Max(m, 1f));
    public static float TransmitDbm(float m) => Math.Max(0f, PathLossDb(m) - 90f);
    public static float DrawFor(float m) => m <= FreeRange ? 0f : 0.4f * (MathF.Pow(10f, TransmitDbm(m) / 10f) - 1f);

    private static void Say(Character c, string text)
    {
#if CLIENT
        if (c == Character.Controlled) GUI.AddMessage(text, Color.Orange);
#else
        if (GameMain.Server?.ConnectedClients.FirstOrDefault(x => x.Character == c) is { } client)
            GameMain.Server.SendDirectChatMessage("Pilot remote: " + text, client, ChatMessageType.Server);
#endif
    }

    public static IEnumerable<LinkRemote> AllOn => Registry<LinkRemote>.Live(r => r.item.Removed).Where(r => r.On);

    // The remote this character has on and linked, if any.
    public static LinkRemote Of(Character c) =>
        c == null ? null : AllOn.FirstOrDefault(r => r.Holder == c);

    // ---- sync

    private string sentKey = "";
    public void Sync()
    {
#if SERVER
        string key = $"{On}|{Status}|{Bound}|{(int)DistanceM}|{(int)TxDbm}|{DrawUnits:0.00}";
        if (key == sentKey) return;
        sentKey = key;
        if (GameMain.Server != null && !item.Removed) item.CreateServerEvent(this);
#endif
    }

#if SERVER
    public void ServerEventWrite(IWriteMessage msg, Client c, NetEntityEvent.IData extraData = null)
    {
        msg.WriteBoolean(On);
        msg.WriteByte((byte)Status);
        msg.WriteUInt16(Bound);
        msg.WriteSingle(DistanceM);
        msg.WriteSingle(TxDbm);
        msg.WriteSingle(DrawUnits);
    }
#else
    public void ClientEventRead(IReadMessage msg, float sendingTime)
    {
        bool wasOn = On;
        RemoteStatus was = Status;
        On = msg.ReadBoolean();
        Status = (RemoteStatus)msg.ReadByte();
        if (On != wasOn || Status != was) Diag.Log($"remote {item.ID}: from the server: on {On}, status {Status}");
        Bound = msg.ReadUInt16();
        DistanceM = msg.ReadSingle();
        TxDbm = msg.ReadSingle();
        DrawUnits = msg.ReadSingle();
    }
#endif

    public string ScreenText => Status switch
    {
        RemoteStatus.Linked => "ON",
        RemoteStatus.NoBattery => "NO BATT",
        RemoteStatus.LinkLost => "LOST",
        RemoteStatus.NotAllowed => "N/A",
        _ => "OFF",
    };
}
