// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
using System.Text.Json;

namespace McduCompanion;

// The token the companion gave at pairing, in the game's ModData folder (not in the mod's own folder,
// which an update of the mod replaces).
internal sealed class Settings
{
    public const int DefaultPort = 52200;

    public string Token { get; set; } = "";

    private static string FilePath => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
        "Daedalic Entertainment GmbH", "Barotrauma", "ModData", "McduCompanion", "config.json");

    public static Settings Load()
    {
        try
        {
            if (File.Exists(FilePath))
                return JsonSerializer.Deserialize<Settings>(File.ReadAllText(FilePath)) ?? new Settings();
        }
        catch (Exception e)
        {
            Plugin.Log($"settings not read ({e.Message}), using the defaults");
        }
        return new Settings();
    }

    public void Save()
    {
        try
        {
            Directory.CreateDirectory(Path.GetDirectoryName(FilePath)!);
            string tmp = FilePath + ".tmp";
            File.WriteAllText(tmp, JsonSerializer.Serialize(this, new JsonSerializerOptions { WriteIndented = true }));
            File.Move(tmp, FilePath, true);
        }
        catch (Exception e)
        {
            Plugin.Log($"settings not saved: {e.Message}");
        }
    }
}
