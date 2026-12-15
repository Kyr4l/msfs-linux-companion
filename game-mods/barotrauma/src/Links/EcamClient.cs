// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The ECAM and its speaker in each player's game: the ECAM's two screens and master lights drawn on its sprite, its window (the
// upper screen E/WD with the gauges and alerts, the lower one SD with the system pages, the control panel's keys), and the speaker's
// chimes and volume.
#if CLIENT
using Barotrauma;
using Barotrauma.Items.Components;
using Barotrauma.Sounds;
using Microsoft.Xna.Framework;
using Microsoft.Xna.Framework.Graphics;

namespace McduCompanion.Links;

internal static class EcamPaint
{
    public static readonly Color White = new(232, 232, 232), Green = new(61, 245, 107), Amber = new(255, 179, 64), Red = new(255, 90, 80),
        Cyan = new(47, 216, 255), Grey = new(140, 140, 140), Water = new(29, 95, 168), WetWater = new(18, 61, 94), Edge = new(138, 138, 138),
        WetEdge = new(61, 109, 140);

    public static Color Of(char c) => c switch { 'g' => Green, 'a' => Amber, 'r' => Red, 'c' => Cyan, 'k' => Grey, _ => White };

    public static GUIFont Font => GUIStyle.MonospacedFont ?? GUIStyle.SmallFont;

    public static void Text(SpriteBatch sb, string s, Vector2 at, Color c, float scale, int align = -1)
    {
        if (string.IsNullOrEmpty(s) || Font?.Value == null) return;
        if (align >= 0)
        {
            float w = Font.MeasureString(s).X * scale;
            at.X -= align == 0 ? w / 2f : w;
        }
        Font.DrawString(sb, s, new Vector2(MathF.Round(at.X), MathF.Round(at.Y)), c, 0f, Vector2.Zero, scale, SpriteEffects.None, 0f);
    }

    public static void Arc(SpriteBatch sb, Vector2 c, float r, float fromDeg, float toDeg, Color colour, float width)
    {
        int n = Math.Max(2, (int)(Math.Abs(toDeg - fromDeg) / 8f));
        Vector2 prev = Polar(c, r, fromDeg);
        for (int i = 1; i <= n; i++)
        {
            Vector2 p = Polar(c, r, fromDeg + (toDeg - fromDeg) * i / n);
            GUI.DrawLine(sb, prev, p, colour, 0f, width);
            prev = p;
        }
    }

    public static Vector2 Polar(Vector2 c, float r, float deg) => c + new Vector2(MathF.Cos(MathHelper.ToRadians(deg)), -MathF.Sin(MathHelper.ToRadians(deg))) * r;

    public static void Dashed(SpriteBatch sb, Rectangle r, Color c)
    {
        void Line(Vector2 a, Vector2 b)
        {
            float len = Vector2.Distance(a, b);
            Vector2 d = len > 0 ? (b - a) / len : Vector2.Zero;
            for (float t = 0; t < len; t += 6f) GUI.DrawLine(sb, a + d * t, a + d * Math.Min(len, t + 3f), c);
        }
        Line(new(r.Left, r.Top), new(r.Right, r.Top));
        Line(new(r.Right, r.Top), new(r.Right, r.Bottom));
        Line(new(r.Right, r.Bottom), new(r.Left, r.Bottom));
        Line(new(r.Left, r.Bottom), new(r.Left, r.Top));
    }
}

public sealed partial class EcamDevice : IDrawableComponent
{
    private const float VbW = 150;
    public Vector2 DrawSize => Paint.Size(item);

    // the small screens' lines, made again when the reading or the ECAM's state changes
    private Reading linesOf;
    private int linesVersion = -1;
    private List<Ecam.Line> upper = new(), lower = new();
    private const int Cols = 24;

    private void MakeLines()
    {
        Reading r = Reading;
        if (r == linesOf && Version == linesVersion) return;
        linesOf = r;
        linesVersion = Version;
        upper = new List<Ecam.Line>();
        lower = new List<Ecam.Line>();
        if (r == null) return;
        string apu = r.Apus.Count > 0 ? "APU " + (int)r.ApuKw + "KW" : "";
        if (r.Station)
        {
            upper.Add(new Ecam.Line(r.Stn is { Pop: >= 0 } st ? "POP " + (int)st.Pop : "STATION", 'g', r.Stn is { Food: >= 0 } sf ? "FOOD " + (int)sf.Food : "", 'g'));
            upper.Add(new Ecam.Line(apu, 'g', r.HasReactor ? "RCT " + (int)r.OutKw + "KW" : "", 'g'));
        }
        else
        {
            upper.Add(new Ecam.Line("DEPTH " + (int)r.Depth, 'g', (int)Math.Round(r.SpeedKmh) + " KMH", 'g'));
            upper.Add(new Ecam.Line(r.HasReactor ? "RCT " + (int)r.OutKw + "KW" : apu, 'g', r.HasEngine ? "ENG " + (int)r.Thrust + "%" : "", r.EngCondition < 30 ? 'a' : 'g'));
        }
        upper.AddRange(Ecam.Warnings(r, Cleared, Cols, 7));
        EcamPage page = Page;
        lower.Add(new Ecam.Line(Ecam.PageTitles[(int)page], 'w'));
        lower.AddRange(Ecam.Page(r, page, Cols, 6));
    }

    public void Draw(SpriteBatch sb, bool editing, float itemDepth = -1, Color? overrideColor = null)
    {
        if (item.ParentInventory != null) return;
        float a = Paint.Flicker(this);
        bool test = State == PowerState.Test;
        float depth = Math.Max(item.SpriteDepth - 0.0002f, 0f);
        bool flash = Timing.TotalTime % 1.0 < 0.5;
        if (test || MasterWarn && flash) LitButton(sb, 76, 22, EcamPaint.Red * a, "WARN", depth);
        if (test || MasterCaut) LitButton(sb, 110, 22, EcamPaint.Amber * a, "CAUT", depth);
        if (!Working && !test) return;
        if (test)
        {
            Paint.Text(sb, item, VbW, "TEST", 75, 82, 7, EcamPaint.White * a, 0);
            Paint.Text(sb, item, VbW, "TEST", 75, 165, 7, EcamPaint.White * a, 0);
            return;
        }
        MakeLines();
        DrawLines(sb, upper, 51, 8, a);
        DrawLines(sb, lower, 137, 7, a);
    }

    private void DrawLines(SpriteBatch sb, List<Ecam.Line> lines, float top, int max, float a)
    {
        for (int i = 0; i < Math.Min(lines.Count, max); i++)
        {
            Ecam.Line l = lines[i];
            float y = top + i * 8.4f;
            Paint.Text(sb, item, VbW, l.Left, 19, y, 6.4f, EcamPaint.Of(l.LeftColour) * a, -1);
            if (l.Right != "") Paint.Text(sb, item, VbW, l.Right, 131, y, 6.4f, EcamPaint.Of(l.RightColour) * a, 1);
        }
    }

    private void LitButton(SpriteBatch sb, float x, float y, Color c, string word, float depth)
    {
        Vector2 p = Paint.At(item, VbW, item.FlippedX ? x + 30 : x, y);
        GUI.DrawRectangle(sb, p, new Vector2(30, 15) * 2f * item.Scale, c, isFilled: true, depth: depth);
        Paint.Text(sb, item, VbW, "MASTER", x + 15, y + 2.2f, 5.2f, Color.Black, 0, GUIStyle.SmallFont);
        Paint.Text(sb, item, VbW, word, x + 15, y + 8f, 5.2f, Color.Black, 0, GUIStyle.SmallFont);
    }

    // ---------------------------------------------------------------- the window

    private GUIButton warnButton, cautButton, powerButton;
    private GUIButton[] pageButtons;
    private int[] pageOf;

    public override void UpdateHUDComponentSpecific(Character character, float deltaTime, Camera cam)
    {
        if (GuiFrame == null) return;
        if (warnButton == null) Build();
        bool flash = Timing.TotalTime % 1.0 < 0.5;
        warnButton.TextBlock.TextColor = MasterWarn ? (flash ? EcamPaint.Red : EcamPaint.Red * 0.5f) : EcamPaint.Grey;
        cautButton.TextBlock.TextColor = MasterCaut ? EcamPaint.Amber : EcamPaint.Grey;
        powerButton.Selected = SwitchedOn;
        EcamPage page = Page;
        for (int i = 0; i < pageButtons.Length; i++) pageButtons[i].Selected = pageOf[i] == (int)page;
    }

    private void Build()
    {
        var body = new GUILayoutGroup(new RectTransform(new Vector2(0.95f, 0.92f), GuiFrame.RectTransform, Anchor.Center)) { RelativeSpacing = 0.015f, Stretch = true };
        var top = new GUILayoutGroup(new RectTransform(new Vector2(1f, 0.07f), body.RectTransform), isHorizontal: true) { Stretch = true, RelativeSpacing = 0.01f };
        new GUITextBlock(new RectTransform(new Vector2(0.4f, 1f), top.RectTransform), "ECAM", font: GUIStyle.SubHeadingFont);
        powerButton = Button(top, 0.14f, "POWER", () => Net.Device(item, DeviceField.Power, SwitchedOn ? 0 : 1));
        warnButton = Button(top, 0.2f, "MASTER WARN", () => Press(KeyWarn));
        cautButton = Button(top, 0.2f, "MASTER CAUT", () => Press(KeyCaut));
        new GUICustomComponent(new RectTransform(new Vector2(1f, 0.72f), body.RectTransform), (sb, c) => DrawScreens(sb, c.Rect));
        var keys = new GUILayoutGroup(new RectTransform(new Vector2(1f, 0.08f), body.RectTransform), isHorizontal: true) { Stretch = true, RelativeSpacing = 0.008f };
        // ENG .. WPN, APU, ALL (the next page), STS; on a station (an outpost) APU and STN take the places of ENG and BALL
        bool station = item.Submarine?.Info?.Type == SubmarineType.Outpost;
        pageOf = station ? new[] { (int)EcamPage.Apu, 1, 2, (int)EcamPage.Stn, 4, 5, 6, -1, (int)EcamPage.Sts }
            : new[] { 0, 1, 2, 3, 4, 5, 6, (int)EcamPage.Apu, -1, (int)EcamPage.Sts };
        pageButtons = new GUIButton[pageOf.Length];
        for (int i = 0; i < pageOf.Length; i++)
        {
            int p = pageOf[i];
            byte key = p < 0 ? KeyAll : (byte)(KeyPage + p);
            pageButtons[i] = Button(keys, 1f / pageOf.Length, p < 0 ? "ALL" : Ecam.PageNames[p], () => Press(key));
        }
        var keys2 = new GUILayoutGroup(new RectTransform(new Vector2(1f, 0.08f), body.RectTransform), isHorizontal: true) { Stretch = true, RelativeSpacing = 0.008f };
        Button(keys2, 0.33f, "CLR", () => Press(KeyClr));
        Button(keys2, 0.33f, "RCL", () => Press(KeyRcl));
        Button(keys2, 0.33f, "EMER CANC", () => Press(KeyEmer));
    }

    private static GUIButton Button(GUILayoutGroup row, float width, string text, Action click) =>
        new(new RectTransform(new Vector2(width, 1f), row.RectTransform), text) { OnClicked = (_, _) => { click(); return true; } };

    private void Press(byte key) => Net.Device(item, DeviceField.EcamKey, key);

    private void DrawScreens(SpriteBatch sb, Rectangle area)
    {
        int gap = 12, w = (area.Width - gap) / 2;
        var ewd = new Rectangle(area.X, area.Y, w, area.Height);
        var sd = new Rectangle(area.X + w + gap, area.Y, w, area.Height);
        GUI.DrawRectangle(sb, ewd, Color.Black, isFilled: true);
        GUI.DrawRectangle(sb, sd, Color.Black, isFilled: true);
        if (State == PowerState.Test)
        {
            float s0 = area.Height / 20f / Math.Max(EcamPaint.Font.LineHeight, 1);
            EcamPaint.Text(sb, "TEST", ewd.Center.ToVector2(), EcamPaint.White, s0, 0);
            EcamPaint.Text(sb, "TEST", sd.Center.ToVector2(), EcamPaint.White, s0, 0);
            return;
        }
        if (!Working) return;
        Reading r = Reading;
        if (r == null) return;
        float lh = area.Height / 25f, scale = lh / Math.Max(EcamPaint.Font.LineHeight, 1);
        float cw = Math.Max(1f, EcamPaint.Font.MeasureString("M").X * scale);
        if (State == PowerState.Low && Random.Shared.NextDouble() < 0.25) return;  // a weak screen
        DrawEwd(sb, Inset(ewd, 10), r, lh, scale, cw);
        DrawSd(sb, Inset(sd, 10), r, lh, scale, cw);
    }

    private static Rectangle Inset(Rectangle r, int d) => new(r.X + d, r.Y + d, r.Width - 2 * d, r.Height - 2 * d);

    private void DrawEwd(SpriteBatch sb, Rectangle a, Reading r, float lh, float scale, float cw)
    {
        // the gauges: ENGINE (reverse to forward, 0 at the top), then the reactor's
        float gaugeW = a.Width * 0.72f / 4f, radius = Math.Min(gaugeW * 0.42f, a.Height * 0.14f);
        float gy = a.Y + radius + lh * 0.5f;
        bool sing = r.Singularity;
        for (int i = 0; i < 4; i++)
        {
            var c = new Vector2(a.X + gaugeW * (i + 0.5f), gy);
            string label; float v01; string val; Color col; float redFrom = -1;
            switch (i)
            {
                case 0 when r.Station:
                    ApuRow ap = r.Apus.FirstOrDefault();
                    label = "APU N"; v01 = (ap?.N ?? 0f) / 100f; val = ap == null ? "--" : ((int)ap.N).ToString();
                    col = ap == null ? EcamPaint.Grey : ap.Fault != ApuFault.None ? EcamPaint.Amber : EcamPaint.Green;
                    break;
                case 0:
                    label = "ENGINE"; v01 = (r.Thrust + 100f) / 200f;
                    val = !r.HasEngine ? "--" : r.Thrust < 0 ? "R" + (int)Math.Round(-r.Thrust) : ((int)Math.Round(r.Thrust)).ToString();
                    col = !r.HasEngine ? EcamPaint.Grey : r.EngCondition < 30 ? EcamPaint.Amber : r.Thrust < 0 ? EcamPaint.Cyan : EcamPaint.Green;
                    break;
                case 1:
                    label = sing ? "INSTAB" : "TEMP"; v01 = r.Temp / 100f; val = r.HasReactor ? ((int)r.Temp).ToString() : "--"; redFrom = 0.9f;
                    col = !r.HasReactor ? EcamPaint.Grey : r.Temp >= 90 ? EcamPaint.Red : r.Temp >= 80 ? EcamPaint.Amber : EcamPaint.Green;
                    break;
                case 2:
                    label = sing ? "FEEDING" : "FISSION"; v01 = r.Fission / 100f; val = r.HasReactor ? ((int)r.Fission).ToString() : "--";
                    col = r.HasReactor ? EcamPaint.Green : EcamPaint.Grey;
                    break;
                default:
                    label = sing ? "CONTAIN" : "TURBINE"; v01 = r.Turbine / 100f; val = r.HasReactor ? ((int)r.Turbine).ToString() : "--";
                    col = r.HasReactor ? EcamPaint.Green : EcamPaint.Grey;
                    break;
            }
            Gauge(sb, c, radius, Math.Clamp(v01, 0f, 1f), redFrom, i == 0 && !r.Station, col);
            EcamPaint.Text(sb, val, c + new Vector2(0, radius * 0.35f), col, scale * 1.2f, 0);
            EcamPaint.Text(sb, label, c + new Vector2(0, radius + lh * 0.2f), EcamPaint.White, scale * 0.85f, 0);
        }
        // the values on the right
        float x = a.X + a.Width * 0.74f, xr = a.Right;
        float y = a.Y, colBottom = gy + radius + lh * 1.4f;
        GUI.DrawLine(sb, new Vector2(x - 6, a.Y), new Vector2(x - 6, colBottom), EcamPaint.Grey * 0.6f);
        // the rows fit above the alerts: with an APU line CRUSH goes (DEPTH turns red near it), then smaller rows if needed
        bool apuRow = r.Apus.Count > 0, crushRow = !r.Station && !apuRow;
        int nRows = (r.Station ? 3 : crushRow ? 4 : 3) + (apuRow ? 1 : 0) + 2;
        float step = Math.Min(lh * 0.95f, (colBottom - a.Y) / nRows), fs = scale * 0.85f * Math.Min(1f, step / (lh * 0.95f));
        void Pair(string l, string v, Color c) { EcamPaint.Text(sb, l, new Vector2(x, y), EcamPaint.White, fs); EcamPaint.Text(sb, v, new Vector2(xr, y), c, fs, 1); y += step; }
        if (r.Station)
        {
            StationRow st = r.Stn;
            Pair("POP", st is { Pop: >= 0 } ? (int)st.Pop + (st.Bunks >= 0 ? "/" + (int)st.Bunks : "") : "--", st != null && st.Bunks >= 0 && st.Pop > st.Bunks ? EcamPaint.Amber : EcamPaint.Green);
            Pair("FOOD", st is { Food: >= 0 } ? ((int)st.Food).ToString() : "--", st != null && st.Food >= 0 && st.Food < st.Pop ? EcamPaint.Amber : EcamPaint.Green);
            Pair("ETH", st is { Ethanol: >= 0 } ? ((int)st.Ethanol).ToString() : "--", st != null && st.Ethanol >= 0 && st.Ethanol < 4 ? EcamPaint.Amber : EcamPaint.Green);
        }
        else
        {
            Pair("DEPTH", (int)r.Depth + " M", r.Crush > 0 && r.Depth > r.Crush - 200 ? EcamPaint.Red : EcamPaint.Green);
            if (crushRow) Pair("CRUSH", r.Crush > 0 ? (int)r.Crush + "" : "--", EcamPaint.White);
            Pair("V/S", r.Vs.ToString("+0.0;-0.0"), EcamPaint.Green);
            Pair("SPD", ((int)Math.Round(r.SpeedKmh)).ToString(), EcamPaint.Green);
        }
        if (apuRow) Pair("APU", ((int)r.ApuKw).ToString(), r.Apus.Any(x => x.Fault != ApuFault.None || x.Fire) ? EcamPaint.Amber : EcamPaint.Green);
        Pair("OUT", r.HasReactor ? ((int)r.OutKw).ToString() : "--", r.OutKw < r.LoadKw * 0.95f ? EcamPaint.Amber : EcamPaint.Green);
        Pair("LOAD", r.HasReactor ? ((int)r.LoadKw).ToString() : "--", EcamPaint.Green);

        // the alerts (and actions) on the left, the memos on the right
        float top = gy + radius + lh * 1.6f;
        GUI.DrawLine(sb, new Vector2(a.X, top - lh * 0.3f), new Vector2(a.Right, top - lh * 0.3f), EcamPaint.Grey * 0.7f);
        int rows = (int)((a.Bottom - top) / lh);
        bool alerts = Ecam.Shown(r, Cleared).Count > 0;
        int leftCols = alerts ? (int)(a.Width * 0.64f / cw) : (int)(a.Width / cw);
        var lines = Ecam.Warnings(r, Cleared, leftCols, rows);
        for (int i = 0; i < lines.Count; i++) EcamPaint.Text(sb, lines[i].Left, new Vector2(a.X, top + i * lh), EcamPaint.Of(lines[i].LeftColour), scale);
        if (alerts)
        {
            float mx = a.X + a.Width * 0.67f;
            GUI.DrawLine(sb, new Vector2(mx - 6, top), new Vector2(mx - 6, a.Bottom), EcamPaint.Grey * 0.4f);
            for (int i = 0; i < Math.Min(r.Memos.Count, rows); i++) EcamPaint.Text(sb, r.Memos[i].text, new Vector2(mx, top + i * lh), EcamPaint.Of(r.Memos[i].colour), scale);
        }
    }

    private static void Gauge(SpriteBatch sb, Vector2 c, float r, float v01, float redFrom, bool centreTick, Color col)
    {
        static float Ang(float v) => 210f - 240f * v;
        EcamPaint.Arc(sb, c, r, 210f, -30f, EcamPaint.White, 2f);
        if (redFrom >= 0) EcamPaint.Arc(sb, c, r, Ang(redFrom), -30f, EcamPaint.Red, 4f);
        if (centreTick) GUI.DrawLine(sb, EcamPaint.Polar(c, r * 0.8f, 90f), EcamPaint.Polar(c, r * 1.05f, 90f), EcamPaint.White, 0f, 3f);
        GUI.DrawLine(sb, c, EcamPaint.Polar(c, r * 0.88f, Ang(v01)), col, 0f, 3f);
    }

    private void DrawSd(SpriteBatch sb, Rectangle a, Reading r, float lh, float scale, float cw)
    {
        EcamPage page = Page;
        string title = Ecam.PageTitles[(int)page];
        EcamPaint.Text(sb, title, new Vector2(a.X, a.Y), EcamPaint.White, scale * 1.1f);
        float tw = EcamPaint.Font.MeasureString(title).X * scale * 1.1f;
        GUI.DrawLine(sb, new Vector2(a.X, a.Y + lh * 1.15f), new Vector2(a.X + tw, a.Y + lh * 1.15f), EcamPaint.White);
        float y = a.Y + lh * 1.8f;
        float bottom = a.Bottom - lh * 1.6f;
        int cols = (int)(a.Width / cw);

        if (page == EcamPage.Hull) y = DrawHull(sb, new Rectangle(a.X, (int)y, a.Width, (int)(a.Height * 0.38f)), r, scale) + lh * 0.5f;
        if (page == EcamPage.Apu && r.Apus.Count > 0)
        {
            ApuRow ap = r.Apus[0];
            float gr = Math.Min(a.Width * 0.16f, lh * 2.6f);
            Apu.DrawApuGauges(sb, new Vector2(a.X + a.Width * 0.27f, y + gr), new Vector2(a.X + a.Width * 0.73f, y + gr), gr, lh, scale, ap.N, ap.Egt, ap.Phase != ApuPhase.Off || ap.N > 1f);
            y += gr * 2f + lh * 1.4f;
        }
        if (page == EcamPage.Eng && r.HasEngine) y = DrawThrust(sb, new Rectangle(a.X, (int)y, a.Width, (int)lh), r, scale, lh) + lh * 0.4f;

        int rows = Math.Max(0, (int)((bottom - y) / lh));
        List<Ecam.Line> lines = page == EcamPage.Hull ? HullLines(r, cols) : Ecam.Page(r, page, cols, rows);
        for (int i = 0; i < Math.Min(lines.Count, rows); i++)
        {
            Ecam.Line l = lines[i];
            float s = l.Small ? scale * 0.8f : scale;
            EcamPaint.Text(sb, l.Left, new Vector2(a.X, y), EcamPaint.Of(l.LeftColour), s);
            if (l.Right != "") EcamPaint.Text(sb, l.Right, new Vector2(a.Right, y), EcamPaint.Of(l.RightColour), s, 1);
            y += lh;
        }

        // the bottom strip, as on every page
        GUI.DrawLine(sb, new Vector2(a.X, bottom + lh * 0.3f), new Vector2(a.Right, bottom + lh * 0.3f), EcamPaint.Grey * 0.7f);
        float by = bottom + lh * 0.55f;
        EcamPaint.Text(sb, $"PRESS {(int)(Math.Max(0f, r.Depth) / 10f)} BAR", new Vector2(a.X, by), EcamPaint.Green, scale * 0.85f);
        EcamPaint.Text(sb, $"CREW {r.CrewAboard}/{r.Crew}", new Vector2(a.X + a.Width * 0.5f, by), EcamPaint.Green, scale * 0.85f, 0);
        if (r.O2Gens > 0) EcamPaint.Text(sb, $"O2 {r.O2GensOk}/{r.O2Gens}", new Vector2(a.Right, by), r.O2GensOk < r.O2Gens ? EcamPaint.Amber : EcamPaint.Green, scale * 0.85f, 1);
    }

    // The sub as it is built: each room where it is, its water, wet rooms dashed, rooms with a breach, fire or intruder in red.
    private static float DrawHull(SpriteBatch sb, Rectangle box, Reading r, float scale)
    {
        Rectangle b = r.Bounds;
        if (b.Width <= 0 || b.Height <= 0) return box.Y;
        float k = Math.Min(box.Width / (float)b.Width, box.Height / (float)b.Height);
        float ox = box.X + (box.Width - b.Width * k) / 2f;
        foreach (Room m in r.Rooms)
        {
            var rr = new Rectangle((int)(ox + (m.Rect.X - b.X) * k), (int)(box.Y + (b.Y - m.Rect.Y) * k), Math.Max(1, (int)(m.Rect.Width * k)), Math.Max(1, (int)(m.Rect.Height * k)));
            int wh = (int)(rr.Height * Math.Clamp(m.Water, 0f, 100f) / 100f);
            if (wh > 0) GUI.DrawRectangle(sb, new Rectangle(rr.X, rr.Bottom - wh, rr.Width, wh), m.Wet ? EcamPaint.WetWater : EcamPaint.Water, isFilled: true);
            bool alarm = m.Breaches > 0 || m.Fires > 0 || m.Intruders > 0;
            if (m.Wet && !alarm) EcamPaint.Dashed(sb, rr, EcamPaint.WetEdge);
            else GUI.DrawRectangle(sb, rr, alarm ? EcamPaint.Red : EcamPaint.Edge);
            float s = scale * 0.6f;
            if (!m.Wet && EcamPaint.Font.MeasureString(m.Name).X * s < rr.Width - 4)
                EcamPaint.Text(sb, m.Name, new Vector2(rr.X + 3, rr.Y + 2), alarm ? EcamPaint.Red : EcamPaint.White, s);
        }
        return box.Y + b.Height * k;
    }

    // Under the drawing: only the rooms with something to say.
    private static List<Ecam.Line> HullLines(Reading r, int cols)
    {
        var lines = new List<Ecam.Line>();
        foreach (Room m in r.Rooms.Where(m => !m.Wet && (m.Breaches > 0 || m.Fires > 0 || m.Intruders > 0 || m.Water >= 5 || m.O2 < 70))
                     .OrderByDescending(m => m.Breaches + m.Fires + m.Intruders).ThenByDescending(m => m.Water))
        {
            string flag = m.Breaches > 0 ? "BREACH " + m.Breaches : m.Fires > 0 ? "FIRE" : m.Intruders > 0 ? "INTRUDER" : "";
            string vals = $"H2O {(int)m.Water}%  O2 {(int)m.O2}%";
            bool red = flag != "";
            lines.Add(new Ecam.Line(Text.Fit(m.Name + (red ? " " + flag : ""), Math.Max(4, cols - vals.Length - 1)), red ? 'r' : m.Water >= 30 ? 'a' : 'w',
                vals, m.O2 < 70 ? 'a' : 'c'));
        }
        int breaches = r.Rooms.Sum(m => m.Breaches), fires = r.Rooms.Sum(m => m.Fires);
        lines.Add(new Ecam.Line($"BREACH {breaches}  FIRE {fires}", breaches + fires > 0 ? 'a' : 'g', "PUMPS " + (r.PumpsMax ? "MAX" : "AUTO"), 'g'));
        return lines;
    }

    private static float DrawThrust(SpriteBatch sb, Rectangle a, Reading r, float scale, float lh)
    {
        var bar = new Rectangle(a.X, a.Y, a.Width, (int)(lh * 0.9f));
        GUI.DrawRectangle(sb, bar, EcamPaint.Grey);
        int mid = bar.X + bar.Width / 2;
        GUI.DrawLine(sb, new Vector2(mid, bar.Y), new Vector2(mid, bar.Bottom), EcamPaint.White);
        int w = (int)(bar.Width / 2f * Math.Clamp(Math.Abs(r.Thrust), 0f, 100f) / 100f);
        Color c = r.EngCondition < 30 ? EcamPaint.Amber : r.Thrust < 0 ? EcamPaint.Cyan : EcamPaint.Green;
        if (w > 0) GUI.DrawRectangle(sb, new Rectangle(r.Thrust >= 0 ? mid : mid - w, bar.Y + 4, w, bar.Height - 8), c, isFilled: true);
        float y = bar.Bottom + 2;
        EcamPaint.Text(sb, "REV 100", new Vector2(a.X, y), EcamPaint.Grey, scale * 0.75f);
        EcamPaint.Text(sb, "0", new Vector2(mid, y), EcamPaint.Grey, scale * 0.75f, 0);
        EcamPaint.Text(sb, "FWD 100", new Vector2(a.Right, y), EcamPaint.Grey, scale * 0.75f, 1);
        return y + lh;
    }
}

public sealed partial class EcamSpeaker
{
    // the two sounds, loaded once for every speaker
    private static readonly Dictionary<string, Sound> sounds = new();
    private SoundChannel warnChannel;
    private bool cautWas;

    private static Sound Load(string path)
    {
        if (string.IsNullOrEmpty(path) || GameMain.SoundManager == null || GameMain.SoundManager.Disabled) return null;
        if (sounds.TryGetValue(path, out Sound s) && s != null && !s.Disposed) return s;
        try { s = GameMain.SoundManager.LoadSound(path); }
        catch (Exception e) { Diag.Log("ecam speaker: " + e.Message); s = null; }
        sounds[path] = s;
        return s;
    }

    private bool Muffle() => SoundPlayer.ShouldMuffleSound(Character.Controlled, item.WorldPosition, Range, item.CurrentHull);

    protected override void ClientUpdate(float deltaTime)
    {
        bool live = Working && Installed && Volume > 0;
        double now = Timing.TotalTime;
        bool warn = live && now - warnAt < 0.25, caut = live && now - cautAt < 0.25;
        float gain = Volume / 100f;
        if (warn)
        {
            if (warnChannel == null || !warnChannel.IsPlaying)
            {
                warnChannel?.Dispose();
                warnChannel = Load(warningPath)?.Play(gain, Range, item.WorldPosition, Muffle());
                if (warnChannel != null) warnChannel.Looping = true;
            }
            else
            {
                warnChannel.Gain = gain;
                warnChannel.Position = new Vector3(item.WorldPosition, 0f);
            }
        }
        else StopSound();
        if (caut && !cautWas) Load(cautionPath)?.Play(gain, Range, item.WorldPosition, Muffle());
        cautWas = caut;
    }

    partial void StopSound()
    {
        if (warnChannel == null) return;
        warnChannel.Looping = false;
        warnChannel.FadeOutAndDispose();
        warnChannel = null;
    }

    // ---------------------------------------------------------------- the window: volume, slider and number

    private GUIScrollBar slider;
    private GUINumberInput number;
    private GUITextBlock powerText, ecamText;
    private int shown = -1, sent = -1;
    private bool updating;

    public override void UpdateHUDComponentSpecific(Character character, float deltaTime, Camera cam)
    {
        if (GuiFrame == null) return;
        if (slider == null)
        {
            var body = Paint.Body(GuiFrame, "ECAM SPEAKER");
            var row = new GUILayoutGroup(new RectTransform(new Vector2(1f, 0.18f), body.RectTransform), isHorizontal: true) { Stretch = true, RelativeSpacing = 0.03f };
            new GUITextBlock(new RectTransform(new Vector2(0.2f, 1f), row.RectTransform), "VOL", font: GUIStyle.SubHeadingFont);
            slider = new GUIScrollBar(new RectTransform(new Vector2(0.5f, 1f), row.RectTransform), barSize: 0.1f, style: "GUISlider")
            {
                Step = 0.05f,
                OnMoved = (_, v) => { if (!updating) Send((int)Math.Round(v * 20f) * 5); return true; },
            };
            number = new GUINumberInput(new RectTransform(new Vector2(0.3f, 1f), row.RectTransform), NumberType.Int)
            {
                MinValueInt = 0, MaxValueInt = 100, ValueStep = 5,
                OnValueChanged = n => { if (!updating) Send(n.IntValue); },
            };
            Paint.Row(body, "POWER", out powerText);
            Paint.Row(body, "ECAM", out ecamText);
        }
        if (Volume != shown)
        {
            shown = Volume;
            updating = true;
            slider.BarScroll = Volume / 100f;
            number.IntValue = Volume;
            updating = false;
        }
        powerText.Text = Paint.Status(this);
        EcamDevice ecam = Wired<EcamDevice>(item, "warning_in").FirstOrDefault() ?? Wired<EcamDevice>(item, "caution_in").FirstOrDefault();
        ecamText.Text = Paint.Status(ecam);
    }

    private void Send(int v)
    {
        v = Math.Clamp(v, 0, 100);
        if (v == sent && v == Volume) return;
        sent = v;
        Net.Device(item, DeviceField.SpeakerVolume, v);
    }
}
#endif
