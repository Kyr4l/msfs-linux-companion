// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
using System.Text.Json.Nodes;
using Barotrauma;
using McduCompanion.Links;

namespace McduCompanion;

// The WINCTRL FCU, with the companion's "fcu" scope (docs/GAME_API.md), through the Link devices: while your Link remote is on and
// linked, it shows what the MCDU Link's server part sends (the FCU Link's strip: SPD, HDG, ALT, V/S and the lamps); its buttons and
// knobs go to the server part (Pages: fcu_key). Not linked, or no FCU Link: dashes.
internal static class Fcu
{
    public static JsonObject View()
    {
        var m = new JsonObject { ["t"] = "fcu" };
        if (!Game.InRound) return m;  // the menus: dark displays, no lamps
        LinkRemote remote = LinkRemote.Of(Character.Controlled);
        McduLink mcdu = remote is { Linked: true } ? remote.Mcdu : null;
        FcuView v = mcdu == null || !mcdu.Working || mcdu.Fcu is not { Working: true } ? FcuView.Dashes : mcdu.Strip;
        m["spd"] = Seven(v.Spd);
        m["hdg"] = Seven(v.Hdg);
        m["alt"] = Seven(v.Alt);
        m["vs"] = Seven(v.Vs);
        m["sign"] = v.Sign ?? "";
        var lamps = new JsonArray();
        var flash = new JsonArray();
        foreach (var (bit, name) in FcuLamp.Names)
        {
            if ((v.Lamps & bit) != 0) lamps.Add(name);
            else if ((v.Flash & bit) != 0) flash.Add(name);
        }
        m["lamps"] = lamps;
        m["flash"] = flash;
        return m;
    }

    // What 7 segments can draw: digits, space, minus; anything else (a low-power glitch) is a dash.
    private static string Seven(string s)
    {
        if (string.IsNullOrEmpty(s)) return "";
        var chars = s.ToCharArray();
        for (int i = 0; i < chars.Length; i++) if (!char.IsDigit(chars[i]) && chars[i] != ' ' && chars[i] != '-') chars[i] = '-';
        return new string(chars);
    }
}
