// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The in-game MCDU, FCU and TCAS panels, for players without the hardware: all of them while you hold a Link remote that is on (the
// FCU and TCAS panels only when an FCU Link or TCAS unit is wired to the MCDU Link), or the one of the device you are at (a click on
// the MCDU Link opens the MCDU, on the FCU Link the FCU, on the TCAS unit the TCAS). They show the same pages and send the same keys as the
// real MCDU and FCU (the server part makes the pages). With the companion connected they stay hidden, unless the mod setting
// "Panels with companion" shows them anyway; then the MCDU keys go through the companion's pages, so both show the same page.
#if CLIENT
using Barotrauma;
using HarmonyLib;
using Microsoft.Xna.Framework;
using Microsoft.Xna.Framework.Graphics;

namespace McduCompanion.Links;

internal static class Panels
{
    // Set by the plugin: the companion is paired and connected / the setting that shows the panels anyway.
    public static Func<bool> ApiActive = () => false;
    public static Func<bool> ShowWithApi = () => false;
    // With the companion: an MCDU key goes through its pages (function keys pick the same pages as the real MCDU).
    public static Action<string> CompanionKey;

    private static readonly Color Back = new(10, 12, 11), Grey = new(150, 150, 140), Cyan = new(80, 200, 230), Magenta = new(230, 90, 220),
        Yellow = new(240, 230, 80);

    private static GUIFrame mcdu, fcu, tcas;
    private static GUIButton[] fcuButtons;  // AP1 AP2 A/THR LOC EXPED APPR
    private static GUIButton alt100, alt1000;
    private static GUIButton[] tcasModes;
    private static Point builtFor;
    private static float u = 1f;

    private static McduLink link;        // the Link the panels show (null: an FCU Link or TCAS unit wired to none)
    private static TcasUnit tcasUnit;
    private static double mcduAt = -10, fcuAt = -10, tcasAt = -10, rowsAt = -100, askedAt = -100;
    private static double mcduAdded = -1, fcuAdded = -1, tcasAdded = -1;  // a panel joins the GUI once a frame
    private static bool driving;          // the panel picks the page the server sends (no companion)
    private static string page = "fpln", rows = "";
    private static Submarine roundSub;
    private static bool step1000 = true;  // the ALT switch as the panel last set it
    private static bool Recent(double at) => Timing.TotalTime - at < 0.2;

    static Panels() => Rows.OnReceived += OnRows;

    private static void OnRows(string p, string r)
    {
        rows = r;
        rowsAt = Timing.TotalTime;
        if (driving && !string.IsNullOrEmpty(p)) page = p;  // LAT REV from F-PLN, and back
    }

    private static bool Hidden => ApiActive() && !ShowWithApi();

    // From the remote, each frame it is held: all the panels join the GUI.
    public static void Add(LinkRemote r, int order)
    {
        if (Hidden || !r.On || r.Mcdu is not { } m) return;
        Show(m, true, m.Fcu != null, m.Tcas, order);
    }

    // From a Link device, each frame a player is at it: its own panel.
    public static void Add(LinkDevice d, int order)
    {
        if (Hidden || !d.Installed) return;
        switch (d)
        {
            case McduLink m: Show(m, true, false, null, order); break;
            case FcuLink f: Show(LinkOf(f), false, true, null, order); break;
            case TcasUnit t: Show(LinkOf(t), false, false, t, order); break;
        }
    }

    // The MCDU Link an FCU Link or TCAS unit is wired to (looked up again every 2 s: the item list is long).
    private static LinkDevice cachedFor;
    private static McduLink cachedLink;
    private static double cachedAt = -10;
    private static McduLink LinkOf(LinkDevice d)
    {
        if (d != cachedFor || Timing.TotalTime - cachedAt > 2)
        {
            cachedFor = d;
            cachedAt = Timing.TotalTime;
            cachedLink = McduLink.All.FirstOrDefault(m => m.Installed && (m.Fcu == d || m.Tcas == d));
        }
        return cachedLink;
    }

    private static void Show(McduLink m, bool showMcdu, bool showFcu, TcasUnit t, int order)
    {
        double now = Timing.TotalTime;
        var screen = new Point(GameMain.GraphicsWidth, GameMain.GraphicsHeight);
        if (mcdu == null || screen != builtFor) Build(screen);
        link = m;
        if (showMcdu) mcduAt = now;
        if (showFcu) { fcuAt = now; RefreshFcu(); }
        if (t != null) { tcasUnit = t; tcasAt = now; RefreshTcas(t); }
        tcas.RectTransform.AbsoluteOffset = new Point(0, (int)((Recent(fcuAt) ? 168 : 10) * u));
        if (showMcdu && mcduAdded != now) { mcduAdded = now; mcdu.AddToGUIUpdateList(order: order); }
        if (showFcu && fcuAdded != now) { fcuAdded = now; fcu.AddToGUIUpdateList(order: order); }
        if (t != null && tcasAdded != now) { tcasAdded = now; tcas.AddToGUIUpdateList(order: order); }
    }

    // Each frame (the plugin's update): tells the server which page to send while the panel shows, and stops it afterwards.
    public static void Tick()
    {
        double now = Timing.TotalTime;
        if (Submarine.MainSub != roundSub) { roundSub = Submarine.MainSub; driving = false; rows = ""; }  // a new round: ask again
        bool want = now - mcduAt < 0.5 && !ApiActive() && GameMain.GameSession?.IsRunning == true;
        if (want && !driving) { driving = true; Ask(); }
        else if (!want && driving)
        {
            driving = false;
            if (!ApiActive() && GameMain.GameSession?.IsRunning == true) Net.View("");
        }
        else if (driving && now - rowsAt > 10 && now - askedAt > 10) Ask();  // nothing for a while: the server may have lost the page
    }

    private static void Ask()
    {
        askedAt = Timing.TotalTime;
        Net.View(page);
    }

    // A click on a panel must not also use the held remote (that would switch it off), nor the device: the game blocks item use only over the
    // inventory. Cleared right after the game reads the local player's keys, so neither this game nor the server sees it.
    public static void Patch(Harmony harmony)
    {
        var target = AccessTools.Method(typeof(Character), nameof(Character.ControlLocalPlayer));
        if (target != null) harmony.Patch(target, postfix: new HarmonyMethod(typeof(Panels), nameof(AfterControl)));
    }

    private static void AfterControl(Character __instance)
    {
        if (mcdu == null) return;
        Point m = PlayerInput.MousePosition.ToPoint();
        bool on = (Recent(mcduAt) && mcdu.Rect.Contains(m)) || (Recent(fcuAt) && fcu.Rect.Contains(m)) || (Recent(tcasAt) && tcas.Rect.Contains(m));
        if (!on) return;
        __instance.ClearInput(InputType.Use);
        __instance.ClearInput(InputType.Shoot);
    }

    // ---------------------------------------------------------------- keys

    private static void McduKey(string k)
    {
        if (ApiActive() && CompanionKey != null) { CompanionKey(k); return; }
        string target = k switch
        {
            "DIR" => "dirto", "FPLN" => "fpln", "PERF" => "reactor",
            "DATA" => page == "surv" ? "wpts" : "surv",  // DATA: SURV, again: WAYPOINTS
            _ => null,
        };
        if (target != null) { page = target; Ask(); return; }
        Net.Key(k);
    }

    // ---------------------------------------------------------------- building

    private static void Build(Point screen)
    {
        foreach (var f in new[] { mcdu, fcu, tcas }) if (f != null) f.RectTransform.Parent = null;
        builtFor = screen;
        u = Math.Clamp(screen.Y / 1080f, 0.6f, 2f);
        BuildMcdu();
        BuildFcu();
        BuildTcas();
    }

    private static Point P(float x, float y) => new((int)(x * u), (int)(y * u));

    private static GUIButton Key(GUIComponent parent, float x, float y, float w, float h, string label, Action click)
    {
        var b = new GUIButton(new RectTransform(P(w, h), parent.RectTransform) { AbsoluteOffset = P(x, y) }, label, style: "GUIButtonSmall")
        {
            OnClicked = (_, _) => { click(); return true; },
        };
        b.TextBlock.Font = GUIStyle.SmallFont;
        return b;
    }

    // 430 x 640 at 1080p: screen with line keys, function keys, digits and letters.
    private static void BuildMcdu()
    {
        mcdu = new GUIFrame(new RectTransform(P(430, 640), GUI.Canvas, Anchor.CenterLeft) { AbsoluteOffset = P(16, 0) }, "ItemUI");
        const float sx = 50, sy = 18, sw = 330, sh = 266;
        new GUICustomComponent(new RectTransform(P(sw, sh), mcdu.RectTransform) { AbsoluteOffset = P(sx, sy) }, (sb, c) => DrawScreen(sb, c.Rect));
        float rowH = sh / Rows.H;
        for (int n = 1; n <= 6; n++)
        {
            float y = sy + rowH * (2 * n) + rowH / 2 - 11;
            string l = "L" + n, r = "R" + n;
            Key(mcdu, 8, y, 36, 22, "-", () => McduKey(l));
            Key(mcdu, sx + sw + 6, y, 36, 22, "-", () => McduKey(r));
        }
        string[] fn = { "DIR", "F-PLN", "PERF", "DATA", "UP", "DOWN" };
        string[] fk = { "DIR", "FPLN", "PERF", "DATA", "UP", "DOWN" };
        for (int i = 0; i < fn.Length; i++) { string k = fk[i]; Key(mcdu, 11 + i * 68, 298, 62, 32, fn[i], () => McduKey(k)); }
        string[] digits = { "1", "2", "3", "4", "5", "6", "7", "8", "9", ".", "0", "+/-" };
        for (int i = 0; i < digits.Length; i++) { string k = digits[i]; Key(mcdu, 14 + i % 3 * 50, 346 + i / 3 * 50, 44, 42, k, () => McduKey(k)); }
        string[] letters = { "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z", "/", "SP", "", "CLR" };
        for (int i = 0; i < letters.Length; i++)
        {
            if (letters[i] == "") continue;
            string k = letters[i];
            Key(mcdu, 172 + i % 5 * 50, 346 + i / 5 * 48, 44, 42, k, () => McduKey(k));
        }
    }

    // 760 x 150 at 1080p: SPD, HDG, ALT, V/S windows with their knobs, what PUSH and PULL do now, then the buttons.
    private static void BuildFcu()
    {
        fcu = new GUIFrame(new RectTransform(P(760, 150), GUI.Canvas, Anchor.TopCenter) { AbsoluteOffset = P(0, 10) }, "ItemUI");
        string[] names = { "SPD", "HDG", "ALT", "V/S" }, keys = { "SPD", "HDG", "ALT", "VS" };
        for (int g = 0; g < 4; g++)
        {
            float x = 14 + g * 186;
            int idx = g;
            new GUICustomComponent(new RectTransform(P(168, 44), fcu.RectTransform) { AbsoluteOffset = P(x, 8) }, (sb, c) => DrawWindow(sb, c.Rect, names[idx], idx));
            string k = keys[g];
            Key(fcu, x, 56, 38, 28, "-", () => Net.FcuKey(k + "_DEC"));
            Key(fcu, x + 42, 56, 38, 28, "+", () => Net.FcuKey(k + "_INC"));
            Key(fcu, x + 84, 56, 40, 28, "PUSH", () => Net.FcuKey(k + "_PUSH"));
            Key(fcu, x + 128, 56, 40, 28, "PULL", () => Net.FcuKey(k + "_PULL"));
            new GUICustomComponent(new RectTransform(P(168, 16), fcu.RectTransform) { AbsoluteOffset = P(x, 88) }, (sb, c) => DrawKnob(sb, c.Rect, idx));
        }
        string[] bn = { "AP1", "AP2", "A/THR", "LOC", "EXPED", "APPR" }, bk = { "AP1", "AP2", "ATHR", "LOC", "EXPED", "APPR" };
        fcuButtons = new GUIButton[bn.Length];
        for (int i = 0; i < bn.Length; i++) { string k = bk[i]; fcuButtons[i] = Key(fcu, 14 + i * 96, 110, 88, 30, bn[i], () => Net.FcuKey(k)); }
        alt100 = Key(fcu, 14 + 6 * 96, 110, 70, 30, "100", () => { step1000 = false; Net.FcuKey("ALT_100"); });
        alt1000 = Key(fcu, 14 + 6 * 96 + 74, 110, 70, 30, "1000", () => { step1000 = true; Net.FcuKey("ALT_1000"); });
    }

    // 330 x 74 at 1080p, under the FCU: lamps, mode, contacts.
    private static void BuildTcas()
    {
        tcas = new GUIFrame(new RectTransform(P(330, 74), GUI.Canvas, Anchor.TopCenter) { AbsoluteOffset = P(0, 168) }, "ItemUI");
        new GUICustomComponent(new RectTransform(P(140, 58), tcas.RectTransform) { AbsoluteOffset = P(8, 8) }, (sb, c) => DrawTcas(sb, c.Rect));
        var modes = new[] { TcasUnit.TcasMode.Off, TcasUnit.TcasMode.Ta, TcasUnit.TcasMode.TaRa };
        tcasModes = new GUIButton[modes.Length];
        for (int i = 0; i < modes.Length; i++)
        {
            var m = modes[i];
            tcasModes[i] = Key(tcas, 156 + i * 56, 22, 52, 30, TcasUnit.ModeName(m), () =>
            {
                if (tcasUnit is { } t) Net.Device(t.Item, DeviceField.TcasMode, (int)m);
            });
        }
    }

    // ---------------------------------------------------------------- live state

    private static FcuView Strip() => link is { Working: true, Fcu: { Working: true } } ? link.Strip : FcuView.Dashes;

    private static void RefreshFcu()
    {
        FcuView v = Strip();
        bool blink = Timing.TotalTime % 1.0 < 0.5;
        byte[] bits = { FcuLamp.Ap1, FcuLamp.Ap2, FcuLamp.Athr, FcuLamp.Loc, FcuLamp.Exped, FcuLamp.Appr };
        for (int i = 0; i < bits.Length; i++)
        {
            bool lit = (v.Lamps & bits[i]) != 0 || ((v.Flash & bits[i]) != 0 && blink);
            Colour(fcuButtons[i], lit ? Paint.Green : Paint.White);
        }
        Colour(alt100, step1000 ? Grey : Paint.Amber);
        Colour(alt1000, step1000 ? Paint.Amber : Grey);
    }

    private static void RefreshTcas(TcasUnit t)
    {
        for (int i = 0; i < tcasModes.Length; i++) Colour(tcasModes[i], (int)t.Mode == i ? Paint.Amber : Grey);
    }

    private static void Colour(GUIButton b, Color c)
    {
        b.TextColor = c;
        b.HoverTextColor = c;
    }

    // ---------------------------------------------------------------- drawing

    private static GUIFont Mono => GUIStyle.MonospacedFont?.Value != null ? GUIStyle.MonospacedFont : GUIStyle.SmallFont;

    private static Color ColourOf(char c) => c switch
    {
        'c' => Cyan, 'g' => Paint.Green, 'a' => Paint.Amber, 'm' => Magenta, 'y' => Yellow, 'r' => Paint.Red, 'k' => Grey, _ => Paint.White,
    };

    private static void DrawScreen(SpriteBatch sb, Rectangle rect)
    {
        GUI.DrawRectangle(sb, rect, Back, isFilled: true);
        GUI.DrawRectangle(sb, rect, Grey * 0.6f);
        GUIFont font = Mono;
        if (font?.Value == null) return;
        if (rows == "")
        {
            string wait = driving ? "PLEASE WAIT" : "";
            if (wait != "") font.DrawString(sb, wait, new Vector2(rect.Center.X - font.MeasureString(wait).X / 2, rect.Center.Y), Paint.White);
            return;
        }
        float cw = (rect.Width - 8) / (float)Rows.W, rh = (rect.Height - 6) / (float)Rows.H;
        Vector2 m = font.MeasureString("M");
        float large = Math.Min(cw / Math.Max(m.X, 1), rh / Math.Max(m.Y, 1));
        string[] lines = rows.Split('\n');
        for (int r = 0; r < Math.Min(lines.Length, Rows.H); r++)
        {
            string l = lines[r];
            if (l.Length < 2 * Rows.W + 1) continue;
            bool small = l[2 * Rows.W] == 's';
            float scale = small ? large * 0.78f : large;
            float y = rect.Y + 3 + r * rh + (rh - m.Y * scale);
            for (int x = 0; x < Rows.W; x++)
            {
                char ch = l[x];
                if (ch == ' ') continue;
                float px = rect.X + 4 + x * cw + (cw - m.X * scale) / 2;
                font.DrawString(sb, ch.ToString(), new Vector2(px, y), ColourOf(l[Rows.W + x]), 0f, Vector2.Zero, scale, SpriteEffects.None, 0f);
            }
        }
    }

    private static void DrawWindow(SpriteBatch sb, Rectangle rect, string name, int idx)
    {
        GUI.DrawRectangle(sb, rect, Back, isFilled: true);
        GUIFont font = Mono;
        if (font?.Value == null) return;
        FcuView v = Strip();
        string value = idx switch { 0 => v.Spd, 1 => v.Hdg, 2 => v.Alt, _ => (v.Sign ?? "") + v.Vs };
        GUIStyle.SmallFont.DrawString(sb, name, new Vector2(rect.X + 4, rect.Y + 2), Grey);
        float scale = rect.Height * 0.62f / Math.Max(font.LineHeight, 1);
        Vector2 size = font.MeasureString(value ?? "") * scale;
        font.DrawString(sb, value ?? "", new Vector2(rect.Right - size.X - 6, rect.Bottom - size.Y - 2), Paint.Amber, 0f, Vector2.Zero, scale, SpriteEffects.None, 0f);
    }

    private static void DrawKnob(SpriteBatch sb, Rectangle rect, int idx)
    {
        if (link is not { Working: true, Fcu: { Working: true } }) return;
        string text = new Fma(link.Fma).Knob(idx);
        if (text == "") return;
        GUIFont font = GUIStyle.SmallFont;
        Vector2 size = font.MeasureString(text);
        float scale = Math.Min(1f, rect.Width / Math.Max(size.X, 1));
        font.DrawString(sb, text, new Vector2(rect.Center.X - size.X * scale / 2, rect.Y), Cyan, 0f, Vector2.Zero, scale, SpriteEffects.None, 0f);
    }

    private static void DrawTcas(SpriteBatch sb, Rectangle rect)
    {
        GUI.DrawRectangle(sb, rect, Back, isFilled: true);
        if (tcasUnit is not { } t) return;
        GUIFont font = GUIStyle.SmallFont;
        bool on = t.Working;
        font.DrawString(sb, "TCAS", new Vector2(rect.X + 6 * u, rect.Y + 4 * u), Grey);
        (string state, Color colour) = !on ? ("", Grey) : t.Ra ? ("RA", Paint.Red) : t.Ta ? ("TRAFFIC", Paint.TaAmber) : ("CLEAR", Grey);
        font.DrawString(sb, state, new Vector2(rect.X + 56 * u, rect.Y + 4 * u), colour);
        string info = !on ? "--" : t.Contacts == 0 ? "NO TFC" : t.NearestM >= 0 ? $"TFC {t.Contacts} · {t.NearestM} M" : $"TFC {t.Contacts}";
        font.DrawString(sb, info, new Vector2(rect.X + 6 * u, rect.Bottom - font.LineHeight - 4 * u), on ? Paint.White : Grey);
    }
}

public abstract partial class LinkDevice
{
    // Open at the device (its window shows): its in-game panel too.
    public override void AddToGUIUpdateList(int order = 0)
    {
        base.AddToGUIUpdateList(order);
        if (Character.Controlled is { } c && (c.SelectedItem == item || c.SelectedSecondaryItem == item)) Panels.Add(this, order);
    }
}

public sealed partial class LinkRemote
{
    public override void AddToGUIUpdateList(int order = 0)
    {
        base.AddToGUIUpdateList(order);
        Panels.Add(this, order);
    }
}
#endif
