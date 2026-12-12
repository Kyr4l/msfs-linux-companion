// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#if SERVER
using Barotrauma;
using Barotrauma.Plugins;

namespace McduCompanion.Links;

// The server part's entry: the Link devices, the network handlers, the pages sent to the players.
public sealed class ServerPlugin : IBarotraumaPlugin
{
    private static readonly ISimpleHookService Hooks = PluginServiceProvider.GetService<ISimpleHookService>();
    private static readonly IDebugConsole Console = PluginServiceProvider.GetService<IDebugConsole>();
    private int errors;

    public void Init()
    {
        Core.Init();
        Hooks.RegisterHook<PluginOnPostUpdateDelegate>(OnUpdate);
        Hooks.RegisterHook<PluginRoundStartedDelegate>(_ => Fms.Reset());
        Console.NewMessage("MCDU Companion (server): loaded");
    }

    public void OnContentLoaded() { }

    private void OnUpdate(float deltaTime)
    {
        try { Fms.Update(deltaTime); }
        catch (Exception e) { if (++errors <= 3) Console.NewMessage($"MCDU Companion: {e.GetType().Name}: {e.Message}"); }
    }

    public void Dispose() => Core.Dispose();
}
#endif
