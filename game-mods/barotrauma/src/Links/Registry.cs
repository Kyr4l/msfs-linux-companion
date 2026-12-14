// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The mod's own devices of one kind, kept as they are made and removed: finding them is a look at a handful, not a search of the
// game's whole item list. Read as a snapshot (an array replaced on each change), so a loop over it may add or remove one safely.
namespace McduCompanion.Links;

internal static class Registry<T> where T : class
{
    private static readonly object Gate = new();
    private static T[] items = Array.Empty<T>();

    public static void Add(T x)
    {
        lock (Gate) if (Array.IndexOf(items, x) < 0) items = items.Append(x).ToArray();
    }

    public static void Remove(T x)
    {
        lock (Gate) if (Array.IndexOf(items, x) >= 0) items = items.Where(i => i != x).ToArray();
    }

    // The ones not gone (removed is the item's own test; one removed without the game telling us is skipped, then dropped).
    public static IEnumerable<T> Live(Func<T, bool> removed)
    {
        T[] now = items;
        bool stale = false;
        foreach (T x in now)
        {
            if (removed(x)) { stale = true; continue; }
            yield return x;
        }
        if (stale) lock (Gate) items = items.Where(i => !removed(i)).ToArray();
    }
}
