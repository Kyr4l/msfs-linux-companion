# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Kyr4l
# Bakes the whine tuner's filters into the APU's normal sounds.
#   python3 tune_apu_sounds.py SND1-xxxxxxxxxxxx <dir with make_apu_sounds.py's wavs> <Content/Sounds>
# The code holds 6 values, 2 base-36 characters each: whine cut (dB), whine width (Q x 10), overtones cut (dB),
# treble cut (dB, shelf at 2 kHz), high cut (Hz / 100, 160 = off), volume (dB + 20).
# Same filters as the tuner board (RBJ biquads, Web Audio = ffmpeg): peaking 3.5 kHz, peaking 1190/2380/7000 Hz Q 4,
# high shelf 2 kHz (slope 1), two 2-pole low-passes. The running loop is filtered three times over and the middle copy
# kept, so it still loops without a click.
import os, subprocess, sys, tempfile

SOUNDS = [('run_rattle', 'apu_run', True), ('start_hard', 'apu_start', False), ('stop_spooldown', 'apu_stop', False)]

def decode(code):
    if not code.startswith('SND1-') or len(code) != 17:
        sys.exit('expected SND1- and 12 characters')
    v = [int(code[5 + 2 * i:7 + 2 * i], 36) for i in range(6)]
    return {'whine': v[0], 'q': v[1] / 10, 'over': v[2], 'treble': v[3], 'hicut': v[4] * 100, 'vol': v[5] - 20}

def chain(p):
    f = []
    if p['whine']: f.append(f"equalizer=f=3500:t=q:w={p['q']}:g={-p['whine']}")
    if p['over']: f += [f"equalizer=f={hz}:t=q:w=4:g={-p['over']}" for hz in (1190, 2380, 7000)]
    if p['treble']: f.append(f"highshelf=f=2000:t=q:w=0.7071:g={-p['treble']}")
    if p['hicut'] < 16000: f += [f"lowpass=f={p['hicut']}:t=q:w=0.7071"] * 2
    if p['vol']: f.append(f"volume={p['vol']}dB")
    return ','.join(f) or 'anull'

def run(*a):
    subprocess.run(a, check=True)

def main():
    p = decode(sys.argv[1]); src, out = sys.argv[2], sys.argv[3]
    af = chain(p)
    print(p, '\n', af)
    with tempfile.TemporaryDirectory() as tmp:
        for name, dest, loop in SOUNDS:
            wav, tuned = os.path.join(src, name + '.wav'), os.path.join(tmp, dest + '.wav')
            if loop:
                run('ffmpeg', '-v', 'error', '-y', '-stream_loop', '2', '-i', wav, '-af', af, '-c:a', 'pcm_s16le', os.path.join(tmp, 'x3.wav'))
                n = int(subprocess.run(['ffprobe', '-v', 'error', '-select_streams', 'a:0', '-count_packets', '-show_entries',
                                        'stream=duration_ts', '-of', 'csv=p=0', wav], capture_output=True, text=True, check=True).stdout.strip())
                run('ffmpeg', '-v', 'error', '-y', '-i', os.path.join(tmp, 'x3.wav'), '-af', f'atrim=start_sample={n}:end_sample={2 * n}',
                    '-c:a', 'pcm_s16le', tuned)
            else:
                run('ffmpeg', '-v', 'error', '-y', '-i', wav, '-af', af, '-c:a', 'pcm_s16le', tuned)
            run('oggenc', '-Q', '-q', '4', '-o', os.path.join(out, dest + '.ogg'), tuned)
            print('wrote', dest + '.ogg')

if __name__ == '__main__':
    main()
