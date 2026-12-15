// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
using Barotrauma;
using Barotrauma.Networking;
using Barotrauma.Plugins;
using Microsoft.Xna.Framework;

namespace McduCompanion.Links;

// What both parts set up: the Link devices (item components) and the network.
public static class Core
{
    private static readonly IItemComponentRegistrar Components = PluginServiceProvider.GetService<IItemComponentRegistrar>();
    private static readonly ISettingsService Settings = PluginServiceProvider.GetService<ISettingsService>();

    // The Link remote's range: the server's value, set by whoever may change the server's settings.
    public static IntSetting Range { get; private set; }

    public static void Init()
    {
        Components.RegisterItemComponents(typeof(McduLink), typeof(FcuLink), typeof(TcasUnit), typeof(LinkRemote), typeof(EcamDevice), typeof(EcamSpeaker), typeof(Apu));
        Net.Register();
        Wiring.Patch(PluginServiceProvider.GetService<IHarmonyProvider>()?.GetHarmony());
        Range = new IntSetting("link_range".ToIdentifier(), LinkRemote.FreeRange, "Remote range (m)")
        {
            Range = new Point(LinkRemote.FreeRange, LinkRemote.MaxRange),
            StepValue = 50,
            SyncMode = SettingSyncMode.ServerAuthority,
            ShowInUI = true,
            IsAllowedToSet = (_, client) => client == null || client.Permissions.HasFlag(ClientPermissions.ManageSettings),
        };
        Settings.RegisterSetting(Range);
        Settings.Load();
        Diag.Log($"loaded {typeof(Core).Assembly.GetName().Version}");
    }

    public static void Dispose()
    {
        foreach (McduLink m in McduLink.All.ToList()) m.Brain?.Dispose();
        Fms.Reset();
    }
}
