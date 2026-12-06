// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The Barotrauma connector of the MCDU companion: shows the crew, the sub, the sonar ... on a WINCTRL MCDU through the companion's
// Game API (docs/GAME_API.md), and turns the MCDU's keys into orders, autopilot targets and chat. Client only: nothing is sent to or
// needed on a server.
using Barotrauma;
using Barotrauma.Plugins;
using Microsoft.Xna.Framework;

namespace McduCompanion;

public sealed class Plugin : IBarotraumaPlugin
{
    private static readonly IDebugConsole Console = PluginServiceProvider.GetService<IDebugConsole>();
    private static readonly ISimpleHookService Hooks = PluginServiceProvider.GetService<ISimpleHookService>();
    private static readonly IHarmonyProvider HarmonyProvider = PluginServiceProvider.GetService<IHarmonyProvider>();

    private static readonly ISettingsService SettingsService = PluginServiceProvider.GetService<ISettingsService>();

    private Settings settings;
    private PortSetting port;
    private int lastPort;
    private Link link;
    private Pages pages;
    private int errors;

    public void Init()
    {
        settings = Settings.Load();
        // the port of the companion's Game API: a field of the game's own settings, saved by the game, never sent to a server
        port = new PortSetting("companion_port".ToIdentifier(), Settings.DefaultPort.ToString(), "MCDU companion port")
        {
            MaxSize = 5,
            SyncMode = SettingSyncMode.NoSync,
            ShowInUI = true,
        };
        SettingsService.RegisterSetting(port);
        SettingsService.Load();
        lastPort = port.Port;
        link = new Link(settings, () => port.Port);
        pages = new Pages(link);
        ChatLog.Patch(HarmonyProvider.GetHarmony());
        Hooks.RegisterHook<PluginOnPostUpdateDelegate>(OnUpdate);
        link.Start();
        Log("loaded");
    }

    public void OnContentLoaded() { }

    private void OnUpdate(float deltaTime)
    {
        try
        {
            if (port.Port != lastPort)  // changed in the settings: connect there at once
            {
                lastPort = port.Port;
                link.Reconnect();
            }
            pages.Update(deltaTime);
        }
        catch (Exception e)
        {
            // never the game's problem: said a few times, then quietly skipped
            if (++errors <= 3) Console.NewMessage($"MCDU Companion: {e.GetType().Name}: {e.Message}", Color.Orange);
        }
    }

    public void Dispose()
    {
        link?.Dispose();
        ChatLog.Clear();
        Log("unloaded");
    }

    internal static void Log(string text) => Console.NewMessage("MCDU Companion: " + text, Color.LightGreen);

    // A message in the middle of the screen, as the game shows its own notices.
    internal static void Notice(string text, Color color)
    {
        try { GUI.AddMessage("MCDU Companion: " + text, color, 8f); }
        catch { Log(text); }
    }
}

// The port as a text field you can type into (the game's IntSetting is a number spinner): digits only, read as a port, anything
// else is the default.
internal sealed class PortSetting : StringSetting
{
    public PortSetting(Identifier identifier, string defaultValue, LocalizedString label) : base(identifier, defaultValue, label) { }

    public int Port => int.TryParse(Value, out int p) && p is >= 1 and <= 65535 ? p : Settings.DefaultPort;

    public override void CreateUI()
    {
        base.CreateUI();
        if (TextBox != null) TextBox.textFilterFunction = text => new string(text.Where(char.IsAsciiDigit).ToArray());
    }
}
