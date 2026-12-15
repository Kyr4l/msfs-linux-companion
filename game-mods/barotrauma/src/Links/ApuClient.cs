// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The APU in each player's game: the turbine spinning behind its intake guard (faster with N, a blur when fast), the flap's slats,
// the panel's N and EGT needles and lamps, the day tank's level, the glow of the flame and the hot section; its sounds (the run
// loop's pitch follows N; "APU sounds: no whine" swaps them for low ones); and its window, laid out like the A320's APU panel.
#if CLIENT
using Barotrauma;
using Barotrauma.Items.Components;
using Barotrauma.Sounds;
using Microsoft.Xna.Framework;
using Microsoft.Xna.Framework.Graphics;

namespace McduCompanion.Links;

// The mod settings' switch: this player's game only.
public static class ApuSounds
{
    public static Func<bool> NoWhine = () => false;
}

public sealed partial class Apu : IDrawableComponent
{
    // the texture's design: 448 x 300, the intake's centre and the panel's dials and lamps
    private const float W = 448, H = 300, Cx = 112, Cy = 158, ShutFrames = 8, OpenShut = 0.12f;
    private static readonly Vector2 NDial = new(395, 167), EgtDial = new(421, 167);
    private static readonly Color Blue = new(62, 160, 255), Green = new(63, 224, 122), Amber = new(245, 166, 35), Flame = new(255, 168, 72), Hot = new(255, 120, 40);

    private Sprite rotor, blur, shutter, guard, glow;
    private Rectangle shutterFrame0;
    private string runPath, startPath, stopPath, runLowPath, startLowPath, stopLowPath;
    private float soundRange = 800f, soundGain = 0.6f;
    private float angle, shut = 1f, flicker = 0.85f;

    public Vector2 DrawSize => new Vector2(W, H) * item.Scale;

    private void InitClient(ContentXElement element)
    {
        foreach (var sub in element.Elements())
        {
            switch (sub.Name.ToString().ToLowerInvariant())
            {
                case "rotorsprite": rotor = new Sprite(sub); break;
                case "blursprite": blur = new Sprite(sub); break;
                case "shuttersprite": shutter = new Sprite(sub); shutterFrame0 = shutter.SourceRect; break;
                case "guardsprite": guard = new Sprite(sub); break;
                case "glowsprite": glow = new Sprite(sub); break;
            }
        }
        string P(string a) => element.GetAttributeContentPath(a)?.Value;
        runPath = P("runsound"); startPath = P("startsound"); stopPath = P("stopsound");
        runLowPath = P("runsoundlow"); startLowPath = P("startsoundlow"); stopLowPath = P("stopsoundlow");
        soundRange = element.GetAttributeFloat("soundrange", soundRange);
        soundGain = element.GetAttributeFloat("soundvolume", soundGain);
    }

    // a point of the design in the world's draw space
    private Vector2 At(float x, float y)
    {
        if (item.FlippedX) x = W - x;
        Vector2 size = DrawSize;
        return new Vector2(item.DrawPosition.X - size.X / 2f, -(item.DrawPosition.Y + size.Y / 2f)) + new Vector2(x, y) * item.Scale;
    }

    private bool Lit => Phase switch
    {
        ApuPhase.Starting => N >= LightOff,
        ApuPhase.Avail or ApuPhase.Cooling => true,
        ApuPhase.SpoolDown => Timer < 1f,
        _ => false,
    };

    public void Draw(SpriteBatch sb, bool editing, float itemDepth = -1, Color? overrideColor = null)
    {
        if (item.ParentInventory != null) return;
        float d = item.SpriteDepth;
        SpriteEffects fx = item.FlippedX ? SpriteEffects.FlipHorizontally : SpriteEffects.None;
        Vector2 c = At(Cx, Cy);
        float s = item.Scale;
        float b = Math.Clamp((N / 100f - 0.2f) / 0.5f, 0f, 0.85f);
        rotor?.Draw(sb, c, Color.White * (1f - 0.5f * b), rotor.size / 2f, item.FlippedX ? -angle : angle, s, fx, d - 0.00010f);
        if (b > 0.01f) blur?.Draw(sb, c, Color.White * b, blur.size / 2f, 0f, s, fx, d - 0.00011f);
        if (shutter != null)
        {
            int frame = (int)Math.Round((1f - shut) / (1f - OpenShut) * (ShutFrames - 1));
            frame = Math.Clamp(frame, 0, (int)ShutFrames - 1);
            shutter.SourceRect = new Rectangle(shutterFrame0.X + frame * shutterFrame0.Width, shutterFrame0.Y, shutterFrame0.Width, shutterFrame0.Height);
            shutter.Draw(sb, c, Color.White, shutter.size / 2f, 0f, s, fx, d - 0.00012f);
        }
        guard?.Draw(sb, c, Color.White, guard.size / 2f, 0f, s, fx, d - 0.00013f);

        // the panel: needles (pointing left at 0, -45 to 225 degrees as the dial's scale), lamps
        float egt01 = Math.Clamp(Egt / 1000f, 0f, 1f);
        Needle(sb, NDial, -45f + 270f * N / 100f, d - 0.00014f);
        Needle(sb, EgtDial, -45f + 270f * egt01, d - 0.00014f);
        bool starting = Phase is ApuPhase.Flap or ApuPhase.Starting || StartLatched;
        bool fault = Fault != ApuFault.None || OnFire || Bottles == 0 && MasterSw;
        if (starting) Lamp(sb, 392, 184, Blue, d);
        if (Avail) Lamp(sb, 406, 184, Green, d);
        if (fault && (Fault == ApuFault.None || Timing.TotalTime % 1.0 < 0.6)) Lamp(sb, 420, 184, Amber, d);

        // the day tank's sight glass
        float fh = 44f * FuelPct / 100f;
        if (fh > 0.2f)
        {
            Vector2 top = At(item.FlippedX ? 426 : 421, 249 - fh);
            GUI.DrawRectangle(sb, top, new Vector2(5f, fh) * s, (Diesel ? new Color(211, 154, 53) : new Color(159, 195, 214)) * 0.9f, isFilled: true, depth: d - 0.00014f);
        }

        // the flame through its peephole, the hot section, the exhaust
        if (glow == null) return;
        if (Lit)
        {
            flicker += (0.75f + 0.2f * (float)Random.Shared.NextDouble() - flicker) * 0.3f;
            Glow(sb, 284, 152, 14, 14, Flame * flicker, d - 0.00015f);
            Glow(sb, 320, 156, 128, 112, Hot * (0.1f + 0.15f * N / 100f), d - 0.00015f);
        }
        float hot = Lit ? Math.Min(0.55f, 0.15f + 0.4f * N / 100f) : Math.Max(0f, 0.4f * N / 100f - 0.05f);
        if (hot > 0.01f) Glow(sb, 410, 70, 40, 80, Hot * hot, d - 0.00015f);
    }

    private void Needle(SpriteBatch sb, Vector2 at, float deg, float depth)
    {
        float r = MathHelper.ToRadians(deg);
        var dir = new Vector2(-MathF.Cos(r), -MathF.Sin(r));  // the needle points left at 0 degrees, turning clockwise
        Vector2 a = At(at.X, at.Y), tip = At(at.X + dir.X * 6.5f, at.Y + dir.Y * 6.5f);
        GUI.DrawLine(sb, a, tip, new Color(240, 235, 216), depth, Math.Max(1f, 1.1f * item.Scale * 2f));
    }

    private void Lamp(SpriteBatch sb, float x, float y, Color c, float d)
    {
        Glow(sb, x, y, 14, 14, c * 0.6f, d - 0.00015f);
        Glow(sb, x, y, 6.5f, 6.5f, c, d - 0.00016f);
    }

    private void Glow(SpriteBatch sb, float x, float y, float w, float h, Color c, float depth)
    {
        Vector2 sc = new Vector2(w / glow.size.X, h / glow.size.Y) * item.Scale;
        glow.Draw(sb, At(x, y), c, glow.size / 2f, 0f, sc, SpriteEffects.None, depth);
    }

    // ---------------------------------------------------------------- moving parts and sounds

    private static readonly Dictionary<string, Sound> sounds = new();
    private SoundChannel runChannel, shotChannel;
    private ApuPhase heard = ApuPhase.Off;
    private bool heardLow;

    private static Sound Load(string path)
    {
        if (string.IsNullOrEmpty(path) || GameMain.SoundManager == null || GameMain.SoundManager.Disabled) return null;
        if (sounds.TryGetValue(path, out Sound s) && s != null && !s.Disposed) return s;
        try { s = GameMain.SoundManager.LoadSound(path); }
        catch (Exception e) { Diag.Log("apu sound: " + e.Message); s = null; }
        sounds[path] = s;
        return s;
    }

    private bool Muffle() => SoundPlayer.ShouldMuffleSound(Character.Controlled, item.WorldPosition, soundRange, item.CurrentHull);

    private void ClientUpdate(float dt)
    {
        // the turbine: up to 6 turns a second on screen (faster only blurs)
        angle = (angle + N / 100f * 6f * MathHelper.TwoPi * dt) % MathHelper.TwoPi;
        // the flap: opens in 15 s after MASTER SW, closes when the turbine has stopped
        float target = Phase switch
        {
            ApuPhase.Flap => 1f - (1f - OpenShut) * Math.Clamp(Timer / FlapTime, 0f, 1f),
            ApuPhase.Starting or ApuPhase.Avail or ApuPhase.Cooling => OpenShut,
            ApuPhase.SpoolDown => N < 5f ? 1f : OpenShut,
            _ => 1f,
        };
        shut += Math.Clamp(target - shut, -(1f - OpenShut) / FlapTime * dt * 2f, (1f - OpenShut) / 8f * dt);
        UpdateApuSounds();
    }

    private void UpdateApuSounds()
    {
        bool low = ApuSounds.NoWhine();
        if (low != heardLow) { heardLow = low; StopLoop(); }
        if (Phase != heard)
        {
            if (Phase == ApuPhase.Starting) OneShot(low ? startLowPath : startPath);
            else if (Phase == ApuPhase.SpoolDown && heard is ApuPhase.Starting or ApuPhase.Avail or ApuPhase.Cooling) OneShot(low ? stopLowPath : stopPath);
            heard = Phase;
        }
        float gain = soundGain * Math.Clamp((N - 8f) / 40f, 0f, 1f);
        if (gain < 0.005f || item.Removed) { StopLoop(); return; }
        if (runChannel == null || !runChannel.IsPlaying)
        {
            runChannel?.Dispose();
            runChannel = Load(low ? runLowPath : runPath)?.Play(gain, soundRange, item.WorldPosition, Muffle());
            if (runChannel != null) runChannel.Looping = true;
        }
        if (runChannel == null) return;
        runChannel.Gain = gain;
        runChannel.FrequencyMultiplier = 0.55f + 0.45f * Math.Clamp(N / 100f, 0f, 1f);
        runChannel.Position = new Vector3(item.WorldPosition, 0f);
    }

    private void OneShot(string path)
    {
        shotChannel?.FadeOutAndDispose();
        shotChannel = Load(path)?.Play(soundGain, soundRange, item.WorldPosition, Muffle());
    }

    private void StopLoop()
    {
        if (runChannel == null) return;
        runChannel.Looping = false;
        runChannel.FadeOutAndDispose();
        runChannel = null;
    }

    private void StopSounds()
    {
        StopLoop();
        shotChannel?.FadeOutAndDispose();
        shotChannel = null;
    }

    // ---------------------------------------------------------------- the window

    private GUIButton masterButton, startButton, genButton;
    private GUITextBlock masterLight, startLight, genLight, stateText;
    private GUIScrollBar limitSlider;
    private GUINumberInput limitNumber;
    private int shownLimit = -1;
    private bool updating;

    public override void UpdateHUDComponentSpecific(Character character, float deltaTime, Camera cam)
    {
        if (GuiFrame == null) return;
        if (masterButton == null) Build();
        // A320 lights: MASTER SW ON blue / FAULT amber, START ON blue / AVAIL green, GEN OFF white / FAULT amber
        masterLight.Text = Fault != ApuFault.None || OnFire ? "FAULT" : MasterSw ? "ON" : "";
        masterLight.TextColor = Fault != ApuFault.None || OnFire ? Amber : Blue;
        startLight.Text = Avail ? "AVAIL" : Phase == ApuPhase.Starting || StartLatched ? "ON" : "";
        startLight.TextColor = Avail ? Green : Blue;
        genLight.Text = !GenOn ? "OFF" : Avail && OutputDisabled ? "FAULT" : "";
        genLight.TextColor = !GenOn ? Color.White : Amber;
        stateText.Text = StateText();
        stateText.TextColor = Fault != ApuFault.None || OnFire ? Amber : Avail ? Green : Color.White;
        int lim = (int)Math.Round(Limit);
        if (lim != shownLimit)
        {
            shownLimit = lim;
            updating = true;
            limitSlider.BarScroll = Limit / Math.Max(1f, MaxOutput);
            limitNumber.IntValue = lim;
            updating = false;
        }
    }

    public string StateText() => OnFire ? "APU FIRE" : Fault switch
    {
        ApuFault.Fuel => "SHUT DOWN: FUEL",
        ApuFault.Air => "SHUT DOWN: NO AIR",
        ApuFault.Water => "SHUT DOWN: WATER",
        ApuFault.Fire => "SHUT DOWN: FIRE",
        ApuFault.Egt => "SHUT DOWN: EGT",
        ApuFault.Broken => "SHUT DOWN: DAMAGE",
        _ => Phase switch
        {
            ApuPhase.Flap => StartLatched ? "FLAP OPENING" : Timer >= FlapTime ? "FLAP OPEN" : "FLAP OPENING",
            ApuPhase.Starting => "STARTING",
            ApuPhase.Avail => Ramp < 1f && GenOn ? "AVAIL  GEN " + (int)(Ramp * 100) + " %" : "AVAIL",
            ApuPhase.Cooling => "COOLING " + (int)Math.Max(0f, CoolTime - Timer) + " S",
            ApuPhase.SpoolDown => "SPOOL DOWN",
            _ => "OFF",
        },
    };

    private void Build()
    {
        var body = new GUILayoutGroup(new RectTransform(new Vector2(0.92f, 0.9f), GuiFrame.RectTransform, Anchor.Center)) { RelativeSpacing = 0.02f, Stretch = true };
        var top = new GUILayoutGroup(new RectTransform(new Vector2(1f, 0.09f), body.RectTransform), isHorizontal: true) { Stretch = true };
        new GUITextBlock(new RectTransform(new Vector2(0.3f, 1f), top.RectTransform), Label, font: GUIStyle.SubHeadingFont);
        stateText = new GUITextBlock(new RectTransform(new Vector2(0.7f, 1f), top.RectTransform), "", textAlignment: Alignment.CenterRight, font: GUIStyle.SubHeadingFont);

        var keys = new GUILayoutGroup(new RectTransform(new Vector2(1f, 0.2f), body.RectTransform), isHorizontal: true) { Stretch = true, RelativeSpacing = 0.03f };
        (masterButton, masterLight) = Push(keys, "MASTER SW", () => Net.Device(item, DeviceField.ApuMaster, MasterSw ? 0 : 1));
        (startButton, startLight) = Push(keys, "START", () => Net.Device(item, DeviceField.ApuStart, 1));
        (genButton, genLight) = Push(keys, "APU GEN", () => Net.Device(item, DeviceField.ApuGen, GenOn ? 0 : 1));

        new GUICustomComponent(new RectTransform(new Vector2(1f, 0.5f), body.RectTransform), (sb, c) => DrawGauges(sb, c.Rect));

        var row = new GUILayoutGroup(new RectTransform(new Vector2(1f, 0.11f), body.RectTransform), isHorizontal: true) { Stretch = true, RelativeSpacing = 0.03f };
        new GUITextBlock(new RectTransform(new Vector2(0.2f, 1f), row.RectTransform), "LIMIT", font: GUIStyle.SubHeadingFont);
        limitSlider = new GUIScrollBar(new RectTransform(new Vector2(0.5f, 1f), row.RectTransform), barSize: 0.1f, style: "GUISlider")
        {
            Step = 50f / Math.Max(50f, MaxOutput),
            OnMoved = (_, v) => { if (!updating) Net.Device(item, DeviceField.ApuLimit, (int)(Math.Round(v * MaxOutput / 50f) * 50f)); return true; },
        };
        limitNumber = new GUINumberInput(new RectTransform(new Vector2(0.3f, 1f), row.RectTransform), NumberType.Int)
        {
            MinValueInt = 0, MaxValueInt = (int)MaxOutput, ValueStep = 50,
            OnValueChanged = n => { if (!updating) Net.Device(item, DeviceField.ApuLimit, n.IntValue); },
        };
    }

    private static (GUIButton, GUITextBlock) Push(GUILayoutGroup row, string name, Action click)
    {
        var b = new GUIButton(new RectTransform(new Vector2(0.32f, 1f), row.RectTransform), "") { OnClicked = (_, _) => { click(); return true; } };
        new GUITextBlock(new RectTransform(new Vector2(1f, 0.45f), b.RectTransform, Anchor.TopCenter), name, textAlignment: Alignment.Center) { CanBeFocused = false };
        var light = new GUITextBlock(new RectTransform(new Vector2(1f, 0.5f), b.RectTransform, Anchor.BottomCenter), "", textAlignment: Alignment.Center, font: GUIStyle.SubHeadingFont) { CanBeFocused = false };
        return (b, light);
    }

    // N and EGT as on the ECAM's APU page, then the generator and the fuel.
    private void DrawGauges(SpriteBatch sb, Rectangle a)
    {
        GUI.DrawRectangle(sb, a, Color.Black, isFilled: true);
        float lh = a.Height / 9f, scale = lh / Math.Max(EcamPaint.Font.LineHeight, 1);
        float r = Math.Min(a.Width * 0.12f, a.Height * 0.3f);
        DrawApuGauges(sb, new Vector2(a.X + a.Width * 0.17f, a.Y + r + lh * 0.6f), new Vector2(a.X + a.Width * 0.47f, a.Y + r + lh * 0.6f), r, lh, scale, N, Egt, Phase != ApuPhase.Off || N > 1f);
        float x = a.X + a.Width * 0.66f, xr = a.Right - 8, y = a.Y + lh * 0.4f;
        void Pair(string l, string v, Color c) { EcamPaint.Text(sb, l, new Vector2(x, y), EcamPaint.White, scale * 0.9f); EcamPaint.Text(sb, v, new Vector2(xr, y), c, scale * 0.9f, 1); y += lh * 1.05f; }
        Pair("GEN", GenOn ? (Avail ? "ON" : "--") : "OFF", GenOn ? EcamPaint.Green : EcamPaint.White);
        Pair("OUT", (int)OutKw + " KW", EcamPaint.Green);
        Pair("LOAD", (int)LoadKw + " KW", OutKw < LoadKw * 0.95f && Avail ? EcamPaint.Amber : EcamPaint.Green);
        Pair("FUEL", Bottles + (Diesel ? " DSL" : " ETH"), Bottles <= 2 ? EcamPaint.Amber : EcamPaint.Green);
        Pair("FUEL QTY", (int)FuelPct + " %", FuelPct < 5f ? EcamPaint.Amber : EcamPaint.Green);
        Pair("ENDUR", MinutesLeft < 0 ? "--" : (int)MinutesLeft + " MIN", MinutesLeft >= 0 && MinutesLeft < 10 ? EcamPaint.Amber : EcamPaint.Green);
        Pair("COND", (int)Condition + " %", Condition < 30 ? EcamPaint.Amber : EcamPaint.Green);
    }

    // Shared with the ECAM's APU page.
    public static void DrawApuGauges(SpriteBatch sb, Vector2 nAt, Vector2 egtAt, float r, float lh, float scale, float n, float egt, bool live)
    {
        static float Ang(float v) => 210f - 240f * v;
        void One(Vector2 c, float v01, float redFrom, float amberFrom, string val, string label)
        {
            EcamPaint.Arc(sb, c, r, 210f, -30f, EcamPaint.White, 2f);
            if (amberFrom >= 0) EcamPaint.Arc(sb, c, r, Ang(amberFrom), Ang(redFrom), EcamPaint.Amber, 4f);
            EcamPaint.Arc(sb, c, r, Ang(redFrom), -30f, EcamPaint.Red, 4f);
            Color col = !live ? EcamPaint.Grey : v01 >= redFrom ? EcamPaint.Red : amberFrom >= 0 && v01 >= amberFrom ? EcamPaint.Amber : EcamPaint.Green;
            if (live) GUI.DrawLine(sb, c, EcamPaint.Polar(c, r * 0.88f, Ang(Math.Clamp(v01, 0f, 1f))), col, 0f, 3f);
            EcamPaint.Text(sb, live ? val : "XX", c + new Vector2(0, r * 0.3f), col, scale * 1.2f, 0);
            EcamPaint.Text(sb, label, c + new Vector2(0, r + lh * 0.15f), EcamPaint.White, scale * 0.9f, 0);
        }
        One(nAt, n / 120f, 107f / 120f, -1f, ((int)Math.Round(n)).ToString(), "N %");
        One(egtAt, egt / 1000f, EgtRed / 1000f, EgtLimit / 1000f, ((int)Math.Round(egt / 5f) * 5).ToString(), "EGT °C");
    }
}
#endif
