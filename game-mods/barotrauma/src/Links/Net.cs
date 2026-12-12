// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// What the client and server parts say to each other (the game's plugin network service). In single player there is no network: the
// same handlers are called directly.
using Barotrauma;
using Barotrauma.Networking;
using Barotrauma.Plugins;

namespace McduCompanion.Links;

public enum LinkHeader
{
    Key,     // client -> server: an MCDU key on a Link page
    FcuKey,  // client -> server: an FCU button or knob click
    View,    // client -> server: the Link page shown on this player's MCDU ("" none)
    Hello,   // client -> server: whether this player has the companion connected
    Device,  // client -> server: a device window's control (power, TCAS mode, remote range)
    Rows,    // server -> client: the Link page's rows
}

[NetworkSerialize] public readonly record struct KeyMsg(string Key) : INetSerializableStruct;
[NetworkSerialize] public readonly record struct ViewMsg(string Page) : INetSerializableStruct;
[NetworkSerialize] public readonly record struct HelloMsg(bool Companion) : INetSerializableStruct;
[NetworkSerialize] public readonly record struct DeviceMsg(ushort Item, byte Field, int Value) : INetSerializableStruct;
[NetworkSerialize] public readonly record struct RowsMsg(string Page, string Rows) : INetSerializableStruct;

// Fields of DeviceMsg.
public static class DeviceField
{
    public const byte Power = 0, TcasMode = 1, RangeLimit = 2;
}

// Who sent something: a player in multiplayer, or the local player in single player (Client null).
public readonly record struct Sender(Client Client)
{
    public Character Character => Client != null ? Client.Character : Character.Controlled;
    public int Id => Client?.SessionId ?? -1;
}

public static class Net
{
    private static readonly IGameNetwork Service = PluginServiceProvider.GetService<IGameNetwork>();

    public static bool Multiplayer => GameMain.NetworkMember != null;
    // The server part runs here: a server, or single player.
    public static bool Authority => GameMain.NetworkMember == null || GameMain.NetworkMember.IsServer;

    public static void Register()
    {
        Service.RegisterNetworkHeaders<LinkHeader>();
#if SERVER
        Service.RegisterHandler<LinkHeader, KeyMsg>(LinkHeader.Key, (m, c) => Fms.OnKey(new Sender(c), m.Key));
        Service.RegisterHandler<LinkHeader, KeyMsg>(LinkHeader.FcuKey, (m, c) => Fms.OnFcuKey(new Sender(c), m.Key));
        Service.RegisterHandler<LinkHeader, ViewMsg>(LinkHeader.View, (m, c) => Fms.OnView(new Sender(c), m.Page));
        Service.RegisterHandler<LinkHeader, HelloMsg>(LinkHeader.Hello, (m, c) => Fms.OnHello(new Sender(c), m.Companion));
        Service.RegisterHandler<LinkHeader, DeviceMsg>(LinkHeader.Device, (m, c) => Devices.OnDevice(new Sender(c), m));
#else
        Service.RegisterHandler<LinkHeader, RowsMsg>(LinkHeader.Rows, m => Rows.Received(m.Page, m.Rows));
#endif
    }

#if CLIENT
    // To the server part: over the network, or straight to it in single player.
    public static void Key(string key) { if (Multiplayer) Service.Send(LinkHeader.Key, new KeyMsg(key)); else Fms.OnKey(new Sender(null), key); }
    public static void FcuKey(string key) { if (Multiplayer) Service.Send(LinkHeader.FcuKey, new KeyMsg(key)); else Fms.OnFcuKey(new Sender(null), key); }
    public static void View(string page) { if (Multiplayer) Service.Send(LinkHeader.View, new ViewMsg(page ?? "")); else Fms.OnView(new Sender(null), page ?? ""); }
    public static void Hello(bool companion) { if (Multiplayer) Service.Send(LinkHeader.Hello, new HelloMsg(companion)); else Fms.OnHello(new Sender(null), companion); }
    public static void Device(Item item, byte field, int value)
    {
        var m = new DeviceMsg(item.ID, field, value);
        if (Multiplayer) Service.Send(LinkHeader.Device, m); else Devices.OnDevice(new Sender(null), m);
    }
#endif

    // From the server part to one player's MCDU (single player: straight to the page).
    public static void SendRows(Sender to, string page, string rows)
    {
#if SERVER
        if (to.Client != null) Service.SendToClient(to.Client, LinkHeader.Rows, new RowsMsg(page, rows));
#else
        Rows.Received(page, rows);
#endif
    }
}

// The rows of a Link page as text: 14 lines of 24 characters, each followed by a colour per character and an "s" for a small row.
// Row: text(24) + colours(24) + size(1). Colours: w white, c cyan, g green, a amber, m magenta, y yellow, r red, k grey.
public static class Rows
{
    public const int W = 24, H = 14;

#if CLIENT
    public static event Action<string, string> OnReceived;
    public static void Received(string page, string rows) => OnReceived?.Invoke(page, rows);
#endif

    public sealed class Screen
    {
        private readonly char[,] text = new char[H, W], colour = new char[H, W];
        private readonly bool[] small = new bool[H];

        public Screen()
        {
            for (int r = 0; r < H; r++)
                for (int x = 0; x < W; x++) { text[r, x] = ' '; colour[r, x] = 'w'; }
        }

        public Screen Put(int row, int col, string s, char c = 'w')
        {
            if (row < 0 || row >= H || s == null) return this;
            for (int i = 0; i < s.Length; i++)
            {
                int x = col + i;
                if (x < 0 || x >= W) continue;
                text[row, x] = char.ToUpperInvariant(s[i]);
                colour[row, x] = c;
            }
            return this;
        }

        public Screen Left(int row, string s, char c = 'w') => Put(row, 0, s, c);
        public Screen Right(int row, string s, char c = 'w') => Put(row, W - (s?.Length ?? 0), s, c);
        public Screen Centre(int row, string s, char c = 'w') => Put(row, (W - (s?.Length ?? 0)) / 2, s, c);
        public Screen Small(int row) { if (row >= 0 && row < H) small[row] = true; return this; }

        public string Encode()
        {
            var sb = new System.Text.StringBuilder(H * (2 * W + 2));
            for (int r = 0; r < H; r++)
            {
                for (int x = 0; x < W; x++) sb.Append(text[r, x] is '\n' or '\r' ? ' ' : text[r, x]);
                for (int x = 0; x < W; x++) sb.Append(colour[r, x]);
                sb.Append(small[r] ? 's' : 'l');
                sb.Append('\n');
            }
            return sb.ToString();
        }
    }
}
