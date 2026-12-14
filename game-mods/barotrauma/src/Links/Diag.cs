// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// A small log of what the Link devices did, to find out why something does not work: client.log (each player's game) and
// server.log (the server part: a server, or the host's own server process) in the game's ModData/McduCompanion folder.
// At most 256 KB each (the older half moves to .old).
namespace McduCompanion.Links;

internal static class Diag
{
    private const long Max = 256 * 1024;
    private static readonly string File_ = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
        "Daedalic Entertainment GmbH", "Barotrauma", "ModData", "McduCompanion",
#if SERVER
        "server.log");
#else
        "client.log");
#endif
    private static readonly object Gate = new();
    // Lines wait here and are written off the game's thread, many at once (opening the file for each line cost a frame its
    // time). At most this many wait: past that, new lines are dropped until the writer catches up.
    private const int MaxQueued = 1000;
    private static readonly System.Collections.Concurrent.ConcurrentQueue<string> Queue = new();
    private static int writing;

    public static void Log(string text)
    {
        try
        {
            if (Queue.Count >= MaxQueued) return;
            Queue.Enqueue($"{DateTime.Now:yyyy-MM-dd HH:mm:ss.fff} {text}\n");
            if (Interlocked.CompareExchange(ref writing, 1, 0) == 0) Task.Run(Write);
        }
        catch (Exception) { /* a log must never break the game */ }
    }

    // Writes what waits, then stops (started again by the next line).
    private static void Write()
    {
        try
        {
            lock (Gate)
            {
                Directory.CreateDirectory(Path.GetDirectoryName(File_)!);
                var info = new FileInfo(File_);
                if (info.Exists && info.Length > Max) File.Move(File_, File_ + ".old", overwrite: true);
                var batch = new System.Text.StringBuilder();
                while (batch.Length < 64 * 1024 && Queue.TryDequeue(out string line)) batch.Append(line);
                if (batch.Length > 0) File.AppendAllText(File_, batch.ToString());
            }
        }
        catch (Exception) { /* a log must never break the game */ }
        finally
        {
            Volatile.Write(ref writing, 0);
            if (!Queue.IsEmpty && Interlocked.CompareExchange(ref writing, 1, 0) == 0) Task.Run(Write);
        }
    }
}
