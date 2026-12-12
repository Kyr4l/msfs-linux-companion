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

    public static void Log(string text)
    {
        try
        {
            lock (Gate)
            {
                Directory.CreateDirectory(Path.GetDirectoryName(File_)!);
                var info = new FileInfo(File_);
                if (info.Exists && info.Length > Max) File.Move(File_, File_ + ".old", overwrite: true);
                File.AppendAllText(File_, $"{DateTime.Now:yyyy-MM-dd HH:mm:ss.fff} {text}\n");
            }
        }
        catch (Exception) { /* a log must never break the game */ }
    }
}
