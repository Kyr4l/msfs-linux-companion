// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The client part of the MCDU Companion mod. On Linux it shows the crew, the sub, the sonar ... on a WINCTRL MCDU through the
// companion's Game API (docs/GAME_API.md), turns the MCDU's keys into orders and chat, and flies the sub through the Link devices
// (src/Links, with the server part). On any OS it draws the Link devices and their windows; in single player it also runs the
// server part (the Link autopilot).
using System.Reflection;
using System.Runtime.Loader;
using Barotrauma;
using Barotrauma.Plugins;
using McduCompanion.Links;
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
    private IntSetting attempts, retryEvery;
    private BooleanSetting reconnectNow, panelsWithApi;
    private bool inRound;
    private int lastPort;
    private Link link;
    private Pages pages;
    private int errors;

    public void Init()
    {
        // one DLL for every OS: the game's graphics library has another name on Windows and Mac
        AssemblyLoadContext.Default.Resolving += ResolveMonoGame;
        AssemblyLoadContext.GetLoadContext(typeof(Plugin).Assembly)!.Resolving += ResolveMonoGame;
        Core.Init();
        Hooks.RegisterHook<PluginOnPostUpdateDelegate>(OnUpdate);
        Panels.Patch(HarmonyProvider.GetHarmony());
        Terminal.Patch(HarmonyProvider.GetHarmony());
        if (!OperatingSystem.IsLinux())
        {
            Log("loaded (the companion connection works on Linux only)");
            return;
        }
        settings = Settings.Load();
        // the port of the companion's Game API: a field of the game's own settings, saved by the game, never sent to a server
        port = new PortSetting("companion_port".ToIdentifier(), Settings.DefaultPort.ToString(), "MCDU companion port")
        {
            MaxSize = 5,
            SyncMode = SettingSyncMode.NoSync,
            ShowInUI = true,
        };
        attempts = new IntSetting("companion_attempts".ToIdentifier(), 5, "Reconnect attempts") { Range = new Point(0, 20), SyncMode = SettingSyncMode.NoSync, ShowInUI = true };
        retryEvery = new IntSetting("companion_retry".ToIdentifier(), 30, "Retry every (s)") { Range = new Point(10, 300), StepValue = 5, SyncMode = SettingSyncMode.NoSync, ShowInUI = true };
        reconnectNow = new BooleanSetting("companion_reconnect".ToIdentifier(), false, "Reconnect now") { SyncMode = SettingSyncMode.NoSync, ShowInUI = true };
        SettingsService.RegisterSetting(port);
        SettingsService.RegisterSetting(attempts);
        SettingsService.RegisterSetting(retryEvery);
        SettingsService.RegisterSetting(reconnectNow);
        // the in-game MCDU / FCU / TCAS panels hide while the companion is connected; this shows them anyway (mostly to debug)
        panelsWithApi = new BooleanSetting("ingame_panels".ToIdentifier(), false, "Panels with companion") { SyncMode = SettingSyncMode.NoSync, ShowInUI = true };
        SettingsService.RegisterSetting(panelsWithApi);
        SettingsService.Load();
        lastPort = port.Port;
        link = new Link(settings, () => port.Port, () => attempts.Value, () => retryEvery.Value);
        pages = new Pages(link);
        Panels.ApiActive = () => pages.Ready;
        Panels.ShowWithApi = () => panelsWithApi.Value;
        Panels.CompanionKey = pages.PanelKey;
        ChatLog.Patch(HarmonyProvider.GetHarmony());
        Console.RegisterCommand("mcdu_reconnect", "mcdu_reconnect: connect to the MCDU companion again now", CommandFlags.None, _ => ReconnectNow());
        link.Start();
        Log("loaded");
    }

    private void ReconnectNow()
    {
        if (link == null) return;
        link.Reconnect();
        Log("reconnecting to the companion");
    }

    private static readonly string[] MonoGameNames = { "MonoGame.Framework.Linux.NetStandard", "MonoGame.Framework.Windows.NetStandard", "MonoGame.Framework.MacOS.NetStandard" };

    private static Assembly ResolveMonoGame(AssemblyLoadContext context, AssemblyName name)
    {
        if (!MonoGameNames.Contains(name.Name)) return null;
        return AppDomain.CurrentDomain.GetAssemblies().FirstOrDefault(a => a.GetName().Name is { } n && n.StartsWith("MonoGame.Framework", StringComparison.Ordinal) && n != name.Name);
    }

    public void OnContentLoaded() { }

    private void OnUpdate(float deltaTime)
    {
        try
        {
            if (Net.Authority && GameMain.GameSession?.IsRunning == true) Fms.Update(deltaTime);  // single player: the server part is here
            Panels.Tick();
            if (link == null) return;
            bool round = GameMain.GameSession?.IsRunning == true && Submarine.MainSub != null;
            if (round && !inRound) { link.Kick(); if (Net.Authority) Fms.Reset(); }
            inRound = round;
            if (port.Port != lastPort)  // changed in the settings: connect there at once
            {
                lastPort = port.Port;
                link.Reconnect();
            }
            if (reconnectNow.Value)  // a tickbox that unticks itself: the game's settings have no buttons
            {
                reconnectNow.Value = false;
                SettingsService.Save();
                ReconnectNow();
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
        AssemblyLoadContext.Default.Resolving -= ResolveMonoGame;
        Core.Dispose();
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
