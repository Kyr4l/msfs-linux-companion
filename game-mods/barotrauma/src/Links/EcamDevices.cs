// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The ECAM (the sub's warnings, two screens on the wall) and the ECAM speaker it sounds through. Standalone: no MCDU needed.
// The server part watches the sub's alerts (Ecam.cs): a new red one lights MASTER WARN, a new amber one MASTER CAUT, until pressed or
// gone. The lights go out on warning_out / caution_out ("1" lit, "0" not), so vanilla circuits can use them too. Which alerts were
// cleared (CLR) and the page shown are the server's, the same for all; each player's game reads the values itself.
using Barotrauma;
using Barotrauma.Items.Components;
using Barotrauma.Networking;

namespace McduCompanion.Links;

public sealed partial class EcamDevice : LinkDevice
{
    public const byte KeyClr = 0, KeyRcl = 1, KeyEmer = 2, KeyWarn = 3, KeyCaut = 4, KeyAll = 5, KeyPage = 16, AutoPage = 255;
    private const float WatchEvery = 0.5f;

    public byte PageSel { get; private set; } = AutoPage;  // a page asked for, or AutoPage: the first alert's
    public bool MasterWarn { get; private set; }
    public bool MasterCaut { get; private set; }
    public readonly HashSet<string> Cleared = new();
    private readonly HashSet<string> seen = new();
    private float watchTimer;
    public int Version { get; private set; }  // changes with the lights, the cleared alerts or the page

    public EcamDevice(Item item, ContentXElement element) : base(item, element) => Registry<EcamDevice>.Add(this);

    public Reading Reading => Installed ? Ecam.Of(item.Submarine) : null;
    public EcamPage Page => PageSel == AutoPage ? Ecam.AutoPage(Reading, Cleared) : (EcamPage)PageSel;

    protected override void ServerUpdate(float deltaTime)
    {
        if ((watchTimer += deltaTime) >= WatchEvery) { watchTimer = 0; Watch(); }
        Outputs();
    }

    protected override void ClientUpdate(float deltaTime)
    {
        if (!Net.Authority) Outputs();  // single player: done above
    }

    private void Outputs()
    {
        if (!Installed) return;
        item.SendSignal(MasterWarn ? "1" : "0", "warning_out");
        item.SendSignal(MasterCaut ? "1" : "0", "caution_out");
    }

    // New alerts light the master lights; alerts gone are forgotten (they light them again if they come back).
    private void Watch()
    {
        Reading r = Reading;
        bool changed = false;
        if (!Working || r == null)
        {
            if (MasterWarn || MasterCaut) { MasterWarn = MasterCaut = false; Version++; SyncSoon(); }
            return;
        }
        foreach (Alert a in r.Alerts)
        {
            if (!seen.Add(a.Key)) continue;
            if (a.Level == AlertLevel.Warning) MasterWarn = true; else MasterCaut = true;
            changed = true;
        }
        seen.RemoveWhere(k => !r.Has(k));
        if (Cleared.RemoveWhere(k => !r.Has(k)) > 0) changed = true;
        if (MasterWarn && !r.Alerts.Any(a => a.Level == AlertLevel.Warning)) { MasterWarn = false; changed = true; }
        if (MasterCaut && !r.Alerts.Any(a => a.Level == AlertLevel.Caution)) { MasterCaut = false; changed = true; }
        if (changed) { Version++; SyncSoon(); }
    }

    public void Key(byte key)
    {
        switch (key)
        {
            case KeyClr:
                if (Ecam.Shown(Reading, Cleared).FirstOrDefault() is { } top) Cleared.Add(top.Key);
                PageSel = AutoPage;
                break;
            case KeyRcl: Cleared.Clear(); PageSel = AutoPage; break;
            case KeyEmer: MasterWarn = MasterCaut = false; break;
            case KeyWarn: MasterWarn = false; break;
            case KeyCaut: MasterCaut = false; break;
            case KeyAll: PageSel = (byte)(((int)Page + 1) % (int)EcamPage.Sts); break;
            default:
                if (key >= KeyPage && key <= KeyPage + (int)EcamPage.Sts)
                {
                    byte p = (byte)(key - KeyPage);
                    PageSel = PageSel == p ? AutoPage : p;  // pressed again: back to the automatic page
                }
                break;
        }
        Version++;
        SyncSoon();
    }

    protected override string StateKey() => $"{PageSel}|{MasterWarn}|{MasterCaut}|{string.Join(",", Cleared.OrderBy(k => k))}";

    protected override void WriteState(IWriteMessage msg)
    {
        msg.WriteByte(PageSel);
        msg.WriteBoolean(MasterWarn);
        msg.WriteBoolean(MasterCaut);
        var keys = Cleared.Take(255).ToList();
        msg.WriteByte((byte)keys.Count);
        foreach (string k in keys) msg.WriteString(k);
    }

    protected override void ReadState(IReadMessage msg)
    {
        PageSel = msg.ReadByte();
        MasterWarn = msg.ReadBoolean();
        MasterCaut = msg.ReadBoolean();
        int n = msg.ReadByte();
        Cleared.Clear();
        for (int i = 0; i < n; i++) Cleared.Add(msg.ReadString());
        Version++;
    }

    protected override void RemoveComponentSpecific()
    {
        base.RemoveComponentSpecific();
        Registry<EcamDevice>.Remove(this);
    }

    public static IEnumerable<EcamDevice> All => Registry<EcamDevice>.Live(e => e.item.Removed);

    // The ECAM of a sub (or of a sub docked to it): one with power first.
    public static EcamDevice Of(Submarine sub)
    {
        if (sub == null) return null;
        EcamDevice best = null;
        foreach (EcamDevice e in All)
        {
            if (!e.Installed) continue;
            Submarine s = e.item.Submarine;
            if (s != sub && !sub.GetConnectedSubs().Contains(s)) continue;
            if (best == null || (e.Working && !best.Working) || (s == sub && best.item.Submarine != sub)) best = e;
        }
        return best;
    }
}

// The ECAM speaker: the repetitive chime while warning_in gets "1", one chime when caution_in starts getting "1". Each player's game
// plays it (the signals run in every game); the volume is the speaker's, saved with the sub.
public sealed partial class EcamSpeaker : LinkDevice
{
    public const int DefaultVolume = 25;
    private const float Range = 2500f;

    [Serialize(DefaultVolume, IsPropertySaveable.Yes, "Volume, 0-100 %.")]
    public int Volume { get; set; } = DefaultVolume;

    private readonly string warningPath, cautionPath;
    private double warnAt = -100, cautAt = -100;

    public EcamSpeaker(Item item, ContentXElement element) : base(item, element)
    {
        warningPath = element.GetAttributeContentPath("warningsound")?.Value;
        cautionPath = element.GetAttributeContentPath("cautionsound")?.Value;
    }

    public override void ReceiveSignal(Signal signal, Connection connection)
    {
        if (signal.value is null or "" or "0") return;
        if (connection.Name == "warning_in") warnAt = Timing.TotalTime;
        else if (connection.Name == "caution_in") cautAt = Timing.TotalTime;
    }

    public void SetVolume(int v)
    {
        Volume = Math.Clamp(v, 0, 100);
        SyncSoon();
    }

    protected override string StateKey() => Volume.ToString();
    protected override void WriteState(IWriteMessage msg) => msg.WriteByte((byte)Math.Clamp(Volume, 0, 100));
    protected override void ReadState(IReadMessage msg) => Volume = msg.ReadByte();

    partial void StopSound();

    protected override void RemoveComponentSpecific()
    {
        base.RemoveComponentSpecific();
        StopSound();
    }
}
