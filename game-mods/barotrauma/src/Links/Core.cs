// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
using Barotrauma.Plugins;

namespace McduCompanion.Links;

// What both parts set up: the Link devices (item components) and the network.
public static class Core
{
    private static readonly IItemComponentRegistrar Components = PluginServiceProvider.GetService<IItemComponentRegistrar>();

    public static void Init()
    {
        Components.RegisterItemComponents(typeof(McduLink), typeof(FcuLink), typeof(TcasUnit), typeof(LinkRemote));
        Net.Register();
    }

    public static void Dispose()
    {
        foreach (McduLink m in McduLink.All.ToList()) m.Brain?.Dispose();
        Fms.Reset();
    }
}
