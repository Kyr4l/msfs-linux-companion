// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
using System.Globalization;
using System.Text;

namespace McduCompanion;

internal static class Text
{
    // Upper case without accents ("Café" -> "CAFE"): the MCDU has plain capitals.
    public static string Upper(string s)
    {
        if (string.IsNullOrEmpty(s)) return "";
        var sb = new StringBuilder(s.Length);
        foreach (char c in s.Normalize(NormalizationForm.FormD))
        {
            if (CharUnicodeInfo.GetUnicodeCategory(c) == UnicodeCategory.NonSpacingMark) continue;
            sb.Append(c < 0x20 ? ' ' : char.ToUpperInvariant(c));
        }
        return sb.ToString();
    }

    public static string Fit(string s, int width) => s.Length <= width ? s : s.Substring(0, width);

    public static string LastWord(string name)
    {
        string[] words = (name ?? "").Split(' ', StringSplitOptions.RemoveEmptyEntries);
        return words.Length == 0 ? "" : words[^1];
    }

    // "R. HALVORSEN" from "Ragnar Halvorsen": a name that fits a 24-column row next to something else
    public static string ShortName(string name, int width)
    {
        string upper = Upper(name);
        if (upper.Length <= width) return upper;
        string[] words = upper.Split(' ', StringSplitOptions.RemoveEmptyEntries);
        if (words.Length >= 2) upper = words[0][0] + ". " + words[^1];
        return Fit(upper, width);
    }

    public static string Signed(float v) => (v >= 0 ? "+" : "") + ((int)Math.Round(v)).ToString(CultureInfo.InvariantCulture);
}
