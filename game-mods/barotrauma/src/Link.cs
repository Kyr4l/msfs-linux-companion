// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
using System.Collections.Concurrent;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.Json.Nodes;

namespace McduCompanion;

// The connection to the companion: its own thread connects, pairs, pings, and queues what the companion says for the game's thread.
// Sends happen on the caller's thread: small, and at once. A round can last an hour: when a round starts it tries once (2 s), then
// again every "Retry every" seconds, up to "Reconnect attempts" times; lost during the round, the count starts again. After that it
// is off (no cost) until Reconnect now (the settings' tickbox, or mcdu_reconnect in the console).
internal sealed class Link : IDisposable
{
    private const int MaxQueued = 256;
    private static readonly TimeSpan PingEvery = TimeSpan.FromSeconds(3);
    private static readonly TimeSpan ConnectTimeout = TimeSpan.FromSeconds(2);

    private readonly Settings settings;
    private readonly Func<int> port, attempts, retrySeconds;
    private readonly ConcurrentQueue<JsonObject> incoming = new();
    private readonly object sendLock = new();
    private Thread thread;
    private volatile bool stop, giveUp;
    private Socket socket;

    public string Code { get; private set; } = "";
    public volatile bool Ready;  // paired and connected: pages can be sent

    public Link(Settings settings, Func<int> port, Func<int> attempts, Func<int> retrySeconds)
    {
        this.settings = settings;
        this.port = port;
        this.attempts = attempts;
        this.retrySeconds = retrySeconds;
    }

    public void Start()
    {
        thread = new Thread(Run) { IsBackground = true, Name = "MCDU Companion" };
        thread.Start();
    }

    public bool TryTake(out JsonObject message) => incoming.TryDequeue(out message);

    public bool Send(JsonObject message)
    {
        byte[] bytes = Encoding.UTF8.GetBytes(message.ToJsonString() + "\n");
        lock (sendLock)
        {
            if (socket == null) return false;
            try
            {
                socket.Send(bytes);
                return true;
            }
            catch (Exception)
            {
                try { socket.Shutdown(SocketShutdown.Both); } catch { }
                return false;
            }
        }
    }

    private void Queue(JsonObject message)
    {
        if (incoming.Count < MaxQueued) incoming.Enqueue(message);
    }

    // Why there is no connection, for a notice in the game ("" once connected).
    public volatile string Problem = "";
    public int Port { get; private set; }

    // Connect again at once, the count back to 0 (Reconnect now, or the port was changed in the game's settings).
    public void Reconnect()
    {
        giveUp = false;
        Kick();
        lock (sendLock)
        {
            try { socket?.Shutdown(SocketShutdown.Both); } catch { }
        }
    }

    // A round started (or Reconnect now): try at once, then the retries.
    public void Kick()
    {
        tries = 0;
        active = true;
        retryNow = true;
    }

    private volatile bool retryNow, active;
    private volatile int tries;
    public bool Off => !active && !Ready;

    private void Run()
    {
        while (!stop)
        {
            if (active && !giveUp && retryNow)
            {
                retryNow = false;
                bool wasConnected = false;
                try { wasConnected = Session(); }
                catch (Exception e) { Problem = $"companion not found on port {Port} ({(e.InnerException ?? e).Message})"; }
                lock (sendLock) socket = null;
                if (Ready) Queue(new JsonObject { ["t"] = "_disconnected" });
                Ready = false;
                if (wasConnected) tries = 0;  // lost during the round: the count starts again
                else tries++;
                if (tries > Math.Clamp(attempts(), 0, 20))
                {
                    active = false;
                    Queue(new JsonObject { ["t"] = "_off" });
                }
                else nextTry = DateTime.UtcNow + TimeSpan.FromSeconds(Math.Clamp(retrySeconds(), 10, 300));
            }
            if (active && !retryNow && DateTime.UtcNow >= nextTry) retryNow = true;
            Thread.Sleep(100);
        }
    }

    private DateTime nextTry = DateTime.MaxValue;

    // One connection: false when the companion was not there.
    private bool Session()
    {
        Port = port();
        using var s = new Socket(AddressFamily.InterNetwork, SocketType.Stream, ProtocolType.Tcp) { NoDelay = true, ReceiveTimeout = 1000, SendTimeout = 250 };
        if (!s.ConnectAsync(IPAddress.Loopback, Port).Wait(ConnectTimeout) || !s.Connected)  // the companion is not running, or its API is off
        {
            Problem = $"companion not found on port {Port}";
            return false;
        }
        Problem = "";
        lock (sendLock) socket = s;
        var hello = new JsonObject { ["t"] = "hello", ["v"] = 1, ["app"] = "Barotrauma" };
        if (!string.IsNullOrEmpty(settings.Token))
        {
            hello["token"] = settings.Token;
        }
        else
        {
            Code = Random.Shared.Next(1000, 10000).ToString();
            hello["code"] = Code;
            hello["want"] = new JsonArray("screen", "keys", "fcu");
        }
        Send(hello);

        var buffer = new byte[16384];
        var line = new List<byte>();
        DateTime lastPing = DateTime.UtcNow;
        while (!stop)
        {
            int n;
            try
            {
                n = s.Receive(buffer);
            }
            catch (SocketException e) when (e.SocketErrorCode == SocketError.TimedOut || e.SocketErrorCode == SocketError.WouldBlock)
            {
                n = -1;
            }
            if (n == 0) return true;  // closed by the companion
            for (int i = 0; i < n; i++)
            {
                if (buffer[i] != (byte)'\n')
                {
                    if (line.Count < 65536) line.Add(buffer[i]);
                    continue;
                }
                Handle(Encoding.UTF8.GetString(line.ToArray()));
                line.Clear();
            }
            if (DateTime.UtcNow - lastPing >= PingEvery)
            {
                lastPing = DateTime.UtcNow;
                if (!Send(new JsonObject { ["t"] = "ping" })) return true;
            }
        }
        return true;
    }

    private void Handle(string text)
    {
        JsonObject msg;
        try { msg = JsonNode.Parse(text) as JsonObject; }
        catch { return; }
        if (msg == null) return;
        switch ((string)msg["t"])
        {
            case "pong":
                return;
            case "ok":
                Ready = true;
                break;
            case "paired":
                settings.Token = (string)msg["token"] ?? "";
                settings.Save();
                Ready = true;
                break;
            case "denied":
                giveUp = true;  // not asked again until the game starts again
                break;
            case "revoked":
                settings.Token = "";
                settings.Save();
                giveUp = true;
                break;
        }
        Queue(msg);
    }

    public void Dispose()
    {
        stop = true;
        Send(new JsonObject { ["t"] = "bye" });
        lock (sendLock)
        {
            try { socket?.Close(); } catch { }
            socket = null;
        }
        thread?.Join(2000);
    }
}
