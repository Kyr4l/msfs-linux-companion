# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Kyr4l
# APU sounds, synthesized (no recordings): 6 running loops, 3 starts, 3 shutdowns.
#   python3 make_apu_sounds.py <out dir>   -> <name>.wav (mono 44.1 kHz)
# Model: shaft tone fs(N) = 700 Hz at 100 % N, compressor whine at 5 x fs, gear mesh at 1.7 x fs,
# broadband roar (noise) growing with N^2, starter motor whine, igniter ticks, light-off whoomp.
import sys, wave
import numpy as np

SR = 44100
rng = np.random.default_rng(7)

def band(x, lo, hi, order=3):
    # FFT band-pass, Butterworth-like magnitude (order 3 = 18 dB/octave)
    X = np.fft.rfft(x); f = np.fft.rfftfreq(len(x), 1 / SR)
    g = np.ones_like(f)
    if lo > 0: g *= 1 / np.sqrt(1 + (lo / np.maximum(f, 1)) ** (2 * order))
    if hi > 0: g *= 1 / np.sqrt(1 + (f / hi) ** (2 * order))
    return np.fft.irfft(X * g, len(x))

def lowpass(x, hi): return band(x, 0, hi)

def noise(n): return rng.standard_normal(n)

def tone(freq, amp):
    ph = 2 * np.pi * np.cumsum(freq) / SR
    return amp * np.sin(ph)

def norm(x, peak=0.85):
    m = np.max(np.abs(x)) or 1
    return x / m * peak

def turbine(N, whine=1.0, roar=1.0, gear=0.3, hum=0.0, rattle=0.0, bright=1.0, wander=True):
    # N: array 0..1 per sample
    n = len(N); fs = 700 * N
    jitter = 1 + 0.002 * lowpass(noise(n), 3) if wander else 1.0   # slow speed wander (off in loops: they must repeat exactly)
    w = (tone(fs * 5 * jitter, 0.22 * N ** 1.5) + tone(fs * 5.02 * jitter, 0.12 * N ** 1.5)   # beating pair = turbine shimmer
         + tone(fs * 10 * jitter, 0.05 * N ** 2) + tone(fs * jitter, 0.10 * N))
    g = tone(fs * 1.7, 0.12 * N) + tone(fs * 3.4, 0.05 * N)
    r_low = band(noise(n), 30, 650, 4) * 1.1
    r_mid = band(noise(n), 650, 3000, 4) * 0.14 * bright
    r = (r_low * N ** 2 + r_mid * N ** 3)
    h = (tone(np.full(n, 60.0), 0.10) + tone(np.full(n, 120.0), 0.06) + tone(np.full(n, 180.0), 0.03)) * np.minimum(1, N * 1.5)
    out = whine * w + roar * r * 0.5 + gear * g + hum * h
    if rattle:
        am = 1 + rattle * band(noise(n), 8, 40) * 3
        out = out * np.clip(am, 0.3, 2)
    return out

def starter(t, on_until, rise_to=0.25):
    # electric starter: motor whine rising, gear chatter
    k = np.clip(t / on_until, 0, 1) * (t < on_until)
    f = 120 + 480 * k
    s = tone(f, 0.18 * (t < on_until)) + tone(f * 2.03, 0.08 * (t < on_until)) + tone(f * 3.1, 0.04 * (t < on_until))
    s += band(noise(len(t)), 1500, 5000) * 0.05 * (t < on_until) * k
    return s

def ticks(t, t0, t1, rate=4.0, amp=0.5):
    out = np.zeros(len(t)); click = band(noise(400), 2500, 9000) * np.exp(-np.arange(400) / 40)
    k = t0
    while k < t1:
        i = int(k * SR)
        if i + 400 < len(out): out[i:i + 400] += click * amp
        k += 1 / rate
    return out

def whoomp(t, at, amp=1.0, length=0.9):
    n = len(t); out = np.zeros(n); i = int(at * SR); m = int(length * SR)
    env = (1 - np.exp(-np.arange(m) / (0.02 * SR))) * np.exp(-np.arange(m) / (0.25 * SR))
    burst = lowpass(noise(m), 220) * 3 + band(noise(m), 220, 1200) * 0.6
    out[i:i + m] = burst[:max(0, min(m, n - i))] * env[:max(0, min(m, n - i))] * amp
    return out

def clunk(t, at, amp=0.8):
    n = len(t); out = np.zeros(n); i = int(at * SR); m = int(0.25 * SR)
    env = np.exp(-np.arange(m) / (0.03 * SR))
    out[i:i + m] = (band(noise(m), 80, 900) * 2 + tone(np.full(m, 95.0), 1.0)) * env * amp
    return out

def metal_ticks(t, t0, t1, count=14, amp=0.3):
    out = np.zeros(len(t))
    for k in np.sort(rng.uniform(t0, t1, count)):
        i = int(k * SR); m = 1200
        if i + m < len(out):
            f = rng.uniform(2500, 6000)
            out[i:i + m] += np.sin(2 * np.pi * f * np.arange(m) / SR) * np.exp(-np.arange(m) / 150) * amp * rng.uniform(0.4, 1)
    return out

def loopify(x, fade=0.6):
    # seamless: crossfade the tail into the head
    m = int(fade * SR); head, tail = x[:m], x[-m:]
    a = np.linspace(0, 1, m)
    y = x[m:].copy(); y[-m:] = tail * (1 - a) + head * a
    return y

def run_loop(seconds=8, **kw):
    # exactly 8 s: every tone makes whole cycles and the FFT-shaped noise is circular, so the end meets the start
    n = int(seconds * SR)
    return norm(turbine(np.ones(n), wander=False, **kw), 0.7)

def start(kind):
    T = 22.0; t = np.arange(int(T * SR)) / SR
    lightoff = 5.0 if kind != 'electric' else 6.0
    # N: starter to 7 % by light-off, then accelerating, 95 % at 18 s, 100 % at 20 s
    N = np.where(t < lightoff, 0.07 * (t / lightoff) ** 1.3,
                 0.07 + 0.93 * (1 - np.exp(-np.clip(t - lightoff, 0, None) / 5.2)))
    N = np.clip(N / N[int(20 * SR)], 0, 1)
    out = turbine(N, whine=1.0, roar=1.0, gear=0.3)
    out += starter(t, on_until=11.0) * (1.6 if kind == 'electric' else 1.0)
    out += clunk(t, 0.2, 0.9 if kind == 'electric' else 0.5)
    out += ticks(t, lightoff - 1.0, 11.0, rate=3.0 if kind != 'hard' else 2.0, amp=0.35)
    out += whoomp(t, lightoff, 1.0 if kind == 'a320' else 1.6 if kind == 'hard' else 0.6)
    if kind == 'hard':
        for k in (lightoff + 0.5, lightoff + 0.9, lightoff + 1.6):
            out += whoomp(t, k, 0.6, 0.35)
    fade = np.clip((T - t) / 0.4, 0, 1)
    return norm(out * fade)

def stop(kind):
    T = 16.0; t = np.arange(int(T * SR)) / SR
    if kind == 'flameout':
        N = np.where(t < 1.0, 1.0, np.exp(-(t - 1.0) / 2.6))
        out = turbine(N, whine=1.0, roar=1.0) * np.where(t < 1.0, 1, 0.7)
        out += whoomp(t, 1.0, 1.4, 0.5) + band(noise(len(t)), 800, 6000) * 0.25 * np.exp(-np.clip(t - 1.0, 0, None) / 0.4) * (t >= 1.0)
    else:
        N = np.where(t < 1.0, 1.0, np.exp(-(t - 1.0) / 3.4))
        out = turbine(N, whine=1.0, roar=1.0)
        out += band(noise(len(t)), 1500, 7000) * 0.25 * np.exp(-np.clip(t - 1.0, 0, None) / 0.8) * (t >= 1.0)   # fuel cut sigh
        if kind == 'ticks':
            out += metal_ticks(t, 7.0, 16.0, 16, 0.35)
    fade = np.clip((T - t) / 0.3, 0, 1) * np.clip(t / 0.05, 0, 1)
    return norm(out * fade)

def save(path, x):
    y = (np.clip(x, -1, 1) * 32767).astype('<i2')
    with wave.open(path, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR); w.writeframes(y.tobytes())

if __name__ == '__main__':
    d = sys.argv[1]
    sounds = {
        'run_whine':    lambda: run_loop(whine=1.3, roar=0.8, gear=0.25),
        'run_roar':     lambda: run_loop(whine=0.35, roar=1.6, gear=0.15, bright=0.6),
        'run_hull':     lambda: norm(lowpass(run_loop(whine=1.2, roar=1.0), 700), 0.7),
        'run_gearhum':  lambda: run_loop(whine=0.9, roar=0.8, gear=0.9, hum=1.0),
        'run_rattle':   lambda: run_loop(whine=0.8, roar=1.2, gear=0.4, rattle=0.35),
        'run_quiet':    lambda: norm(run_loop(whine=0.5, roar=0.5, gear=0.1, bright=0.4) * 0.5, 0.4),
        'start_a320':   lambda: start('a320'),
        'start_hard':   lambda: start('hard'),
        'start_electric': lambda: start('electric'),
        'stop_spooldown': lambda: stop('spool'),
        'stop_ticks':   lambda: stop('ticks'),
        'stop_flameout': lambda: stop('flameout'),
    }
    for name, make in sounds.items():
        save(f'{d}/{name}.wav', make()); print(name)
