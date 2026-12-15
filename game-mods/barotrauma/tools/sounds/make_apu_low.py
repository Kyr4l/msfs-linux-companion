# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Kyr4l
# Whine-free APU sounds: no steady tone above ~250 Hz, broadband noise steeply low-passed (<= ~1 kHz).
# Spool-up is heard as the rumble's cutoff and the low hum rising (40 -> 120 Hz), not as a whine.
#   python3 make_apu_low.py <out dir>
import sys
import numpy as np
import make_apu_sounds as M
from make_apu_sounds import SR, band, noise, tone, norm, save, whoomp, clunk, metal_ticks

def low_turbine(N, cut=850, hum=1.0, throb=0.0, rumble=1.0):
    n = len(N)
    # broadband roar in layers whose level follows N: the higher layer only comes in as N rises
    l1 = band(noise(n), 25, 180, 4) * 1.2
    l2 = band(noise(n), 180, 450, 4) * 0.7
    l3 = band(noise(n), 450, cut, 6) * 0.35
    roar = l1 * np.sqrt(N) * rumble + l2 * N ** 1.5 + l3 * N ** 3
    f = 40 + 80 * N                                   # shaft rumble 40 -> 120 Hz
    h = tone(f, 0.25 * N) + tone(f * 2, 0.10 * N ** 2)  # 2nd harmonic tops out at 240 Hz
    out = roar + hum * h
    if throb:
        am = 1 + throb * np.sin(2 * np.pi * np.cumsum(3 + 4 * N) / SR)
        out = out * am
    return out

def loop(**kw):
    n = 8 * SR   # 8 s, f = 120 Hz and 240 Hz make whole cycles, FFT noise is circular: seamless
    return norm(low_turbine(np.ones(n), **kw), 0.7)

def start_low():
    T = 22.0; t = np.arange(int(T * SR)) / SR; lo = 5.0
    g = lambda x: np.where(x < lo, 0.07 * (x / lo) ** 1.3, 0.07 + 0.93 * (1 - np.exp(-np.clip(x - lo, 0, None) / 5.2)))
    N = np.clip(g(t) / g(20.0), 0, 1)
    k = np.clip(t / 11, 0, 1) * (t < 11)
    starter = tone(45 + 70 * k, 0.25 * (t < 11)) + band(noise(len(t)), 60, 300, 4) * 0.25 * k * (t < 11)   # low starter grind
    out = low_turbine(N) + starter + clunk(t, 0.2, 0.7) + whoomp(t, lo, 1.2)
    return norm(out * np.clip((T - t) / 0.4, 0, 1))

def stop_low(ticks=False):
    T = 16.0; t = np.arange(int(T * SR)) / SR
    N = np.where(t < 1.0, 1.0, np.exp(-(t - 1.0) / 3.4))
    out = low_turbine(N) + band(noise(len(t)), 150, 700, 4) * 0.3 * np.exp(-np.clip(t - 1, 0, None) / 0.8) * (t >= 1)
    if ticks:
        tk = metal_ticks(t, 7.0, 16.0, 12, 0.25)
        out += band(tk, 300, 1500, 4) * 2.5        # duller ticks: knocks, not pings
    return norm(out * np.clip((T - t) / 0.3, 0, 1) * np.clip(t / 0.05, 0, 1))

if __name__ == '__main__':
    d = sys.argv[1]
    for name, make in {
        'low_run_roar': lambda: loop(),
        'low_run_rumble': lambda: loop(cut=500, hum=1.4, rumble=1.4),
        'low_run_throb': lambda: loop(throb=0.35),
        'low_run_soft': lambda: norm(loop(cut=400, hum=0.6) * 0.5, 0.4),
        'low_start': start_low,
        'low_stop': lambda: stop_low(False),
        'low_stop_knocks': lambda: stop_low(True),
    }.items():
        save(f'{d}/{name}.wav', make()); print(name)
