// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
using Barotrauma;
using Barotrauma.Networking;
using HarmonyLib;

namespace McduCompanion;

// The last chat lines, as the chat box shows them: a postfix on ChatBox.AddMessage keeps the newest few (the COMMS page).
internal static class ChatLog
{
    private const int Keep = 8;
    private static readonly object Gate = new();
    private static readonly List<string> Lines = new();
    public static int Version { get; private set; }

    public static void Patch(Harmony harmony)
    {
        var target = AccessTools.Method(typeof(ChatBox), nameof(ChatBox.AddMessage), new[] { typeof(ChatMessage) });
        if (target == null)
        {
            Plugin.Log("chat box not found: the COMMS page shows no messages");
            return;
        }
        harmony.Patch(target, postfix: new HarmonyMethod(typeof(ChatLog), nameof(AfterAddMessage)));
    }

    private static void AfterAddMessage(ChatMessage message)
    {
        if (message == null || string.IsNullOrWhiteSpace(message.Text)) return;
        if (message.Type != ChatMessageType.Default && message.Type != ChatMessageType.Radio && message.Type != ChatMessageType.Order) return;
        string sender = string.IsNullOrEmpty(message.SenderName) ? "" : Text.LastWord(message.SenderName) + ": ";
        Add(sender + message.Text);
    }

    public static void Add(string line)
    {
        lock (Gate)
        {
            Lines.Add(Text.Upper(line));
            if (Lines.Count > Keep) Lines.RemoveAt(0);
            Version++;
        }
    }

    public static List<string> Last(int count)
    {
        lock (Gate) return Lines.Skip(Math.Max(0, Lines.Count - count)).ToList();
    }

    public static void Clear()
    {
        lock (Gate) Lines.Clear();
    }
}
