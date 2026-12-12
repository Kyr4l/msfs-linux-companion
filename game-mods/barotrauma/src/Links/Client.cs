// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The Link devices in each player's game: their live screens and lamps drawn on the sprites (what the server sends, the game's own
// font, not 7-segment digits), and their windows, opened by selecting the device like a terminal. Drawn by the mod: any OS, no
// companion needed.
#if CLIENT
using Barotrauma;
using Barotrauma.Items.Components;
using Microsoft.Xna.Framework;
using Microsoft.Xna.Framework.Graphics;

namespace McduCompanion.Links;

internal static class Paint
{
    public static readonly Color Amber = new(240, 168, 48), Green = new(95, 209, 122), White = new(232, 228, 214),
        Red = new(232, 69, 44), Screen = new(63, 224, 122), TaAmber = new(245, 166, 35);

    // A point of the sprite's design (its SVG units: the texture is twice as large) in the world's draw space.
    public static Vector2 At(Item item, float vbWidth, float x, float y)
    {
        if (item.FlippedX) x = vbWidth - x;
        Vector2 topLeft = new(item.DrawPosition.X - item.Rect.Width / 2f, -(item.DrawPosition.Y + item.Rect.Height / 2f));
        return topLeft + new Vector2(x, y) * 2f * item.Scale;
    }

    // Text of a given height (design units), left, centre or right of the point.
    public static void Text(SpriteBatch sb, Item item, float vbWidth, string text, float x, float y, float height, Color color, int align, GUIFont font = null)
    {
        if (string.IsNullOrEmpty(text)) return;
        font ??= GUIStyle.MonospacedFont ?? GUIStyle.UnscaledSmallFont;
        if (font?.Value == null) return;
        float scale = height * 2f * item.Scale / Math.Max(font.LineHeight, 1f);
        Vector2 size = font.MeasureString(text) * scale;
        Vector2 p = At(item, vbWidth, x, y);
        if (align == 0) p.X -= size.X / 2f;
        else if (align > 0) p.X -= size.X;
        font.DrawString(sb, text, p, color, 0f, Vector2.Zero, scale, SpriteEffects.None, Math.Max(item.SpriteDepth - 0.0002f, 0f));
    }

    public static void Lamp(SpriteBatch sb, Item item, float vbWidth, float x, float y, float r, Color color, bool glow = true)
    {
        Vector2 c = At(item, vbWidth, x, y);
        float rr = r * 2f * item.Scale;
        if (glow) sb.DrawCircle(c, rr * 1.9f, 16, color * 0.18f, rr * 1.8f);
        sb.DrawCircle(c, rr * 0.5f, 16, color, rr);
    }

    // Low power: the screens flicker.
    public static float Flicker(LinkDevice d) => d.State == PowerState.Low && Random.Shared.NextDouble() < 0.25 ? 0.35f : 1f;

    // A window's on / off pair, segmented as the game's.
    public static (GUIButton off, GUIButton on) Pair(GUILayoutGroup parent, string label, Action<bool> set)
    {
        var row = new GUILayoutGroup(new RectTransform(new Vector2(1f, 0.16f), parent.RectTransform), isHorizontal: true) { Stretch = true, RelativeSpacing = 0.02f };
        new GUITextBlock(new RectTransform(new Vector2(0.4f, 1f), row.RectTransform), label, font: GUIStyle.SubHeadingFont);
        var off = new GUIButton(new RectTransform(new Vector2(0.3f, 1f), row.RectTransform), "OFF") { OnClicked = (_, _) => { set(false); return true; } };
        var on = new GUIButton(new RectTransform(new Vector2(0.3f, 1f), row.RectTransform), "ON") { OnClicked = (_, _) => { set(true); return true; } };
        return (off, on);
    }

    public static GUITextBlock Row(GUILayoutGroup parent, string label, out GUITextBlock value)
    {
        var row = new GUILayoutGroup(new RectTransform(new Vector2(1f, 0.12f), parent.RectTransform), isHorizontal: true) { Stretch = true };
        var l = new GUITextBlock(new RectTransform(new Vector2(0.5f, 1f), row.RectTransform), label);
        value = new GUITextBlock(new RectTransform(new Vector2(0.5f, 1f), row.RectTransform), "", textAlignment: Alignment.CenterRight);
        return l;
    }

    public static GUILayoutGroup Body(GUIFrame frame, string title)
    {
        var body = new GUILayoutGroup(new RectTransform(new Vector2(0.88f, 0.84f), frame.RectTransform, Anchor.Center)) { RelativeSpacing = 0.03f, Stretch = true };
        new GUITextBlock(new RectTransform(new Vector2(1f, 0.14f), body.RectTransform), title, font: GUIStyle.LargeFont);
        return body;
    }

    public static string Avail(bool ok) => ok ? "AVAIL" : "NOT AVAIL";
}

public sealed partial class McduLink : IDrawableComponent
{
    private const float VbW = 150;
    public Vector2 DrawSize => new(item.Rect.Width, item.Rect.Height);

    public void Draw(SpriteBatch sb, bool editing, float itemDepth = -1, Color? overrideColor = null)
    {
        if (item.ParentInventory != null) return;
        float a = Paint.Flicker(this);
        if (Working || State == PowerState.Test)
            for (int i = 0; i < Lines; i++) Paint.Text(sb, item, VbW, Screen[i], 30, 28.5f + 12 * i, 9, Paint.Screen * a, -1);
        if (Lamp != LampState.Dark) Paint.Lamp(sb, item, VbW, 128, 113, 5, (Lamp == LampState.Engaged ? Paint.Green : Paint.White) * a);
    }

    private GUIButton powerOff, powerOn;
    private GUITextBlock fcuText, tcasText, helmText, supplyText;

    protected override void ClientUpdate(float deltaTime) { }

    public override void UpdateHUDComponentSpecific(Character character, float deltaTime, Camera cam)
    {
        if (GuiFrame == null) return;
        if (powerOn == null)
        {
            var body = Paint.Body(GuiFrame, "MCDU LINK");
            (powerOff, powerOn) = Paint.Pair(body, "Power", on => Net.Device(item, DeviceField.Power, on ? 1 : 0));
            Paint.Row(body, "FCU LINK", out fcuText);
            Paint.Row(body, "TCAS", out tcasText);
            Paint.Row(body, "HELM WIRE", out helmText);
            Paint.Row(body, "SUPPLY", out supplyText);
        }
        powerOn.Selected = SwitchedOn;
        powerOff.Selected = !SwitchedOn;
        fcuText.Text = Paint.Avail(Fcu is { Working: true });
        tcasText.Text = Tcas is { Working: true } t ? TcasUnit.ModeName(t.Mode) : "NOT AVAIL";
        helmText.Text = WiredTo(item, "helm_out", c => c.Name == "velocity_in") ? "OK" : "CHECK";
        supplyText.Text = State switch { PowerState.Off => "OFF", PowerState.NoPower => "NO POWER", PowerState.Low => "LOW", PowerState.Test => "TEST", _ => "NORMAL" };
    }
}

public sealed partial class FcuLink : IDrawableComponent
{
    private const float VbW = 260;
    private static readonly float[] Cells = { 43, 101, 159, 217 };
    public Vector2 DrawSize => new(item.Rect.Width, item.Rect.Height);

    public void Draw(SpriteBatch sb, bool editing, float itemDepth = -1, Color? overrideColor = null)
    {
        if (item.ParentInventory != null || !(Working || State == PowerState.Test)) return;
        McduLink m = Mcdu;
        FcuView v = m == null || !m.Working ? FcuView.Dashes : m.Strip;
        if (State == PowerState.Test) v = new FcuView { Spd = "888", Hdg = "888", Alt = "88888", Vs = "+8888" };
        float a = Paint.Flicker(this);
        string[] vals = { v.Spd, v.Hdg, v.Alt, (v.Sign ?? "") + v.Vs };
        for (int i = 0; i < 4; i++) Paint.Text(sb, item, VbW, vals[i], Cells[i], 38.5f, 12, Paint.Amber * a, 0);
        if (m != null && m.Lamp != McduLink.LampState.Dark)
            Paint.Lamp(sb, item, VbW, 238, 90, 5, (m.Lamp == McduLink.LampState.Engaged ? Paint.Green : Paint.White) * a);
    }

    private GUIButton powerOff, powerOn;
    private GUITextBlock mcduText, displayText;

    public override void UpdateHUDComponentSpecific(Character character, float deltaTime, Camera cam)
    {
        if (GuiFrame == null) return;
        if (powerOn == null)
        {
            var body = Paint.Body(GuiFrame, "FCU LINK");
            (powerOff, powerOn) = Paint.Pair(body, "Power", on => Net.Device(item, DeviceField.Power, on ? 1 : 0));
            Paint.Row(body, "MCDU LINK", out mcduText);
            Paint.Row(body, "DISPLAY", out displayText);
        }
        powerOn.Selected = SwitchedOn;
        powerOff.Selected = !SwitchedOn;
        mcduText.Text = Paint.Avail(Mcdu is { Working: true });
        displayText.Text = State switch { PowerState.Off => "OFF", PowerState.NoPower => "NO POWER", PowerState.Low => "LOW", PowerState.Test => "TEST", _ => "ON" };
    }
}

public sealed partial class TcasUnit : IDrawableComponent
{
    private const float VbW = 132;
    public Vector2 DrawSize => new(item.Rect.Width, item.Rect.Height);

    public void Draw(SpriteBatch sb, bool editing, float itemDepth = -1, Color? overrideColor = null)
    {
        if (item.ParentInventory != null || !(Working || State == PowerState.Test)) return;
        float a = Paint.Flicker(this);
        Paint.Text(sb, item, VbW, State == PowerState.Test ? "8888" : ModeName(Mode), 96, 31.5f, 9, Paint.Amber * a, 0);
        if (Ta || State == PowerState.Test) Paint.Lamp(sb, item, VbW, 86, 60, 4, Paint.TaAmber * a);
        if (Ra || State == PowerState.Test) Paint.Lamp(sb, item, VbW, 107, 60, 4, Paint.Red * a);
    }

    private GUIButton[] modes;
    private GUITextBlock mcduText, contactsText, nearestText;

    public override void UpdateHUDComponentSpecific(Character character, float deltaTime, Camera cam)
    {
        if (GuiFrame == null) return;
        if (modes == null)
        {
            var body = Paint.Body(GuiFrame, "TCAS UNIT");
            var row = new GUILayoutGroup(new RectTransform(new Vector2(1f, 0.16f), body.RectTransform), isHorizontal: true) { Stretch = true, RelativeSpacing = 0.02f };
            new GUITextBlock(new RectTransform(new Vector2(0.28f, 1f), row.RectTransform), "Mode", font: GUIStyle.SubHeadingFont);
            modes = new GUIButton[3];
            for (int i = 0; i < 3; i++)
            {
                int mode = i;
                modes[i] = new GUIButton(new RectTransform(new Vector2(0.24f, 1f), row.RectTransform), ModeName((TcasMode)i))
                {
                    OnClicked = (_, _) => { Net.Device(item, DeviceField.TcasMode, mode); return true; },
                };
            }
            Paint.Row(body, "MCDU LINK", out mcduText);
            Paint.Row(body, "CONTACTS", out contactsText);
            Paint.Row(body, "NEAREST", out nearestText);
        }
        for (int i = 0; i < 3; i++) modes[i].Selected = (int)Mode == i;
        mcduText.Text = Paint.Avail(Mcdu is { Working: true });
        contactsText.Text = Working ? Contacts.ToString() : "--";
        nearestText.Text = Working && NearestM >= 0 ? NearestM + " m" : "--";
    }
}

public sealed partial class LinkRemote : IDrawableComponent
{
    private const float VbW = 70;
    public Vector2 DrawSize => new(item.Rect.Width, item.Rect.Height);

    public void Draw(SpriteBatch sb, bool editing, float itemDepth = -1, Color? overrideColor = null)
    {
        if (item.ParentInventory != null) return;
        Paint.Text(sb, item, VbW, ScreenText, 35, 21.5f, 8, Paint.Amber, 0);
        Color lamp = Status switch { RemoteStatus.Linked => Paint.Green, RemoteStatus.LinkLost or RemoteStatus.NoBattery => Paint.Amber, _ => Color.Transparent };
        if (lamp != Color.Transparent) Paint.Lamp(sb, item, VbW, 35, 81, 3.2f, lamp);
    }

    private GUIScrollBar rangeBar;
    private GUINumberInput rangeInput;
    private GUITextBlock statusText, batteryText, signalText, drawText;
    private int pendingRange = -1;
    private float pendingFor;

    public override void UpdateHUDComponentSpecific(Character character, float deltaTime, Camera cam)
    {
        if (GuiFrame == null) return;
        if (rangeBar == null)
        {
            var body = Paint.Body(GuiFrame, "LINK REMOTE");
            Paint.Row(body, "LINK", out statusText);
            new GUITextBlock(new RectTransform(new Vector2(1f, 0.1f), body.RectTransform), "Range limit (m)");
            var row = new GUILayoutGroup(new RectTransform(new Vector2(1f, 0.14f), body.RectTransform), isHorizontal: true) { Stretch = true, RelativeSpacing = 0.03f };
            rangeBar = new GUIScrollBar(new RectTransform(new Vector2(0.65f, 1f), row.RectTransform), barSize: 0.1f, style: "GUISlider")
            {
                Range = new Vector2(FreeRange, MaxRange),
                StepValue = 10,
                OnMoved = (_, _) => { Want((int)Math.Round(rangeBar.BarScrollValue)); rangeInput.IntValue = pendingRange; return true; },
            };
            rangeInput = new GUINumberInput(new RectTransform(new Vector2(0.35f, 1f), row.RectTransform), NumberType.Int)
            {
                MinValueInt = FreeRange,
                MaxValueInt = MaxRange,
                OnValueChanged = n => { Want(n.IntValue); rangeBar.BarScrollValue = n.IntValue; },
            };
            Paint.Row(body, "BATTERY", out batteryText);
            Paint.Row(body, "SIGNAL", out signalText);
            Paint.Row(body, "DRAW", out drawText);
            rangeBar.BarScrollValue = RangeLimit;
            rangeInput.IntValue = RangeLimit;
        }
        if (pendingRange >= 0 && (pendingFor += deltaTime) > 0.3f)
        {
            if (pendingRange != RangeLimit) Net.Device(item, DeviceField.RangeLimit, pendingRange);
            pendingRange = -1;
        }
        if (pendingRange < 0 && !rangeInput.TextBox.Selected && rangeInput.IntValue != RangeLimit)
        {
            rangeInput.IntValue = RangeLimit;
            rangeBar.BarScrollValue = RangeLimit;
        }
        statusText.Text = Status switch
        {
            RemoteStatus.Linked => "LINKED", RemoteStatus.LinkLost => "LINK LOST", RemoteStatus.NoBattery => "NO BATT",
            RemoteStatus.NotAllowed => "NOT ALLOWED", RemoteStatus.NeedsCompanion => "NO COMPANION", RemoteStatus.NoLink => "NO MCDU LINK", _ => "OFF",
        };
        Item battery = item.OwnInventory?.AllItems.FirstOrDefault(i => i.HasTag("mobilebattery".ToIdentifier()));
        batteryText.Text = battery == null ? "NONE" : $"{(int)battery.ConditionPercentage} %";
        signalText.Text = On ? $"{DistanceM:0} m  +{TxDbm:0} dBm" : "--";
        drawText.Text = On ? (DrawUnits <= 0 ? "0" : DrawUnits.ToString("0.00")) : "--";
    }

    private void Want(int value)
    {
        pendingRange = Math.Clamp(value, FreeRange, MaxRange);
        pendingFor = 0;
    }
}
#endif
