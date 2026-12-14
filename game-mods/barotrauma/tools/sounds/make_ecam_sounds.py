# The ECAM speaker's two sounds, synthesized (no recording): a 1 kHz chime with a quick decay.
#   warning: one beep in exactly 0.25 s, looped by the game (4 beeps a second, as long as MASTER WARN is lit)
#   caution: the same beep once
#   python3 make_ecam_sounds.py <out dir>      (then oggenc makes the .ogg files)
import math, struct, sys, wave
RATE = 44100
def beep(length_s, tail_fade_s=0.0):
    n = int(RATE * length_s)
    out = []
    for i in range(n):
        t = i / RATE
        env = min(1.0, t / 0.003) * math.exp(-t / 0.045)          # 3 ms attack, fast decay
        if t > 0.2: env *= max(0.0, 1 - (t - 0.2) / 0.03)          # nothing left before the next beep
        if tail_fade_s and t > length_s - tail_fade_s: env *= max(0.0, (length_s - t) / tail_fade_s)
        s = (math.sin(2 * math.pi * 1000 * t) + 0.25 * math.sin(2 * math.pi * 3000 * t) + 0.08 * math.sin(2 * math.pi * 5000 * t)) / 1.33
        out.append(int(max(-1, min(1, s * env * 0.8)) * 32767))
    return out
def save(path, samples):
    with wave.open(path, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE)
        w.writeframes(struct.pack('<%dh' % len(samples), *samples))
d = sys.argv[1]
save(f'{d}/ecam_warning.wav', beep(0.25))
save(f'{d}/ecam_caution.wav', beep(0.30, tail_fade_s=0.01))
