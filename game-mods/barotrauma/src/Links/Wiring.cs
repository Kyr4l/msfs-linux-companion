// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// Saved wires find the mod's connections by name. The game gives a saved item's wires back to its connections by position
// (ConnectionPanel.Load), so a connection added to or removed from one of the mod's devices would move every wire after it to the
// wrong one on the subs players saved (0.2.14 removed the MCDU's dock_out: fission_out's wires would have gone to turbine_out).
// Before the game reads them, the saved connections of the mod's devices are put in the device's own order, by name; a missing one
// is added empty, one the device no longer has is dropped (its wire keeps its other end).
using System.Xml.Linq;
using Barotrauma;
using Barotrauma.Items.Components;
using HarmonyLib;

namespace McduCompanion.Links;

public static class Wiring
{
    private static readonly HashSet<string> Ours = new(StringComparer.OrdinalIgnoreCase) { "mcdulink", "fculink", "tcasunit", "linkremote", "ecam", "ecamspeaker" };

    public static void Patch(Harmony harmony)
    {
        if (harmony == null) return;
        var target = AccessTools.Method(typeof(ConnectionPanel), nameof(ConnectionPanel.Load));
        if (target != null) harmony.Patch(target, prefix: new HarmonyMethod(typeof(Wiring), nameof(BeforeLoad)));
    }

    private static void BeforeLoad(ConnectionPanel __instance, ContentXElement element)
    {
        try
        {
            if (element?.Element == null || __instance?.Item?.Prefab == null || !Ours.Contains(__instance.Item.Prefab.Identifier.Value)) return;
            XElement root = element.Element;
            static bool IsConnection(XElement e) => e.Name.LocalName.Equals("input", StringComparison.OrdinalIgnoreCase)
                                                  || e.Name.LocalName.Equals("output", StringComparison.OrdinalIgnoreCase);
            List<XElement> saved = root.Elements().Where(IsConnection).ToList();
            var ordered = new List<XElement>();
            bool same = saved.Count == __instance.Connections.Count;
            for (int i = 0; i < __instance.Connections.Count; i++)
            {
                Connection c = __instance.Connections[i];
                string kind = c.IsOutput ? "output" : "input";
                XElement match = saved.FirstOrDefault(e => e.Name.LocalName.Equals(kind, StringComparison.OrdinalIgnoreCase)
                    && string.Equals((string)e.Attribute("name"), c.Name, StringComparison.OrdinalIgnoreCase));
                same &= i < saved.Count && match == saved[i];
                ordered.Add(match ?? new XElement(kind, new XAttribute("name", c.Name)));
            }
            if (same) return;
            foreach (XElement e in saved) e.Remove();
            root.Add(ordered);
            Diag.Log($"wires of {__instance.Item.Prefab.Identifier} matched by name ({saved.Count} saved, {ordered.Count} now)");
        }
        catch (Exception e) { Diag.Log($"wires by name: {e.GetType().Name}: {e.Message}"); }
    }
}
