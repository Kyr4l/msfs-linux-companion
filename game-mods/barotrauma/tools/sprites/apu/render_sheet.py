# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Kyr4l
# The APU's sprite sheet for the game, from the Builder's chosen parts (SPR1-001020000011210002-2s3g23190z0z):
# every layer rendered by Firefox on black and on white (exact alpha), then cut and packed.
#   python3 render_sheet.py html  -> sheet.html          (render it twice, see run_sheet.sh)
#   python3 render_sheet.py pack  -> apu.png + apu_icon preview
import json, math, os, re, sys
import gen_apu2 as G
import gen_apu3 as G3
from gen_apu2 import CX, CY, RI

here = os.path.dirname(os.path.abspath(__file__))
P = json.load(open(os.path.join(here, 'apu3_parts.json')))
L = json.load(open(os.path.join(here, 'apu3_looks.json')))
PICK = dict(zip([g['key'] for g in P], [0, 0, 1, 0, 2, 0, 0, 0, 0, 0, 1, 1, 2, 1, 0, 0, 0]))
SHADE = {'sh.amp': '1', 'sh.exp': '1.24', 'sh.sat': '0.75', 'sh.ol': '0.45', 'sh.mot': '0.35', 'sh.top': '0.35'}
DARK = '#262826'
SHUT = [1 - k * 0.88 / 7 for k in range(8)]   # frame 0 closed .. frame 7 open (0.12)

def values(wear, shut=1.0, show_dyn=False):
    v = {'blur': '0', 'blades': '1', 'shut': f'{shut:.3f}', 'irisA': '0', 'hot': '0', 'hotCore': '0', 'flame': '0', 'haze': '0', 'smoke': '0',
         'lampB': DARK, 'lampG': DARK, 'lampF': DARK, 'glowB': '0', 'glowG': '0', 'glowF': '0', 'nTxt': '', 'rotorRef': '',
         'nAng': '9999', 'eAng': '9999', 'count': '', 'fuelCol': '#9fc3d6', 'fuelY': '249', 'fuelH': '0'}
    v.update(SHADE)
    for k in range(6): v[f'fb.b{k}'] = '1'
    pa = L['paints'][PICK['paint']]
    v.update({f'p.{c}': pa[j] for j, c in enumerate('abcde')})
    v.update({f'w.{k}': str(x) for k, x in L['wear'][wear].items()})
    for g in P:
        for o in range(len(g['opts'])):
            on = PICK[g['key']] == o
            if g['key'] in ('wheel', 'hub', 'shutter', 'guard') and not show_dyn: on = False
            v[f"d.{g['key']}_{o}"] = 'inline' if on else 'none'
    return v

def fill(t, v): return re.sub(r'\{\{([\w.]+)\}\}', lambda m: v[m.group(1)], t)

RIM = (f'<circle cx="{CX}" cy="{CY}" r="{RI}" fill="none" stroke="#0e0f0e" stroke-width="2"></circle>'
       f'<path d="M{CX-52} {CY-40} A66 66 0 0 1 {CX+30} {CY-60}" stroke="#ffffff" stroke-width="3" opacity="0.10" fill="none"></path>')

def body(wear):
    s = fill(open(os.path.join(here, 'apu3.svg.txt')).read(), values(wear))
    assert RIM in s
    s = s.replace(RIM, '')
    s = re.sub(r'<g transform="rotate\(9999 [\d.]+ [\d.]+\)">.*?</g>', '', s)   # the needles: drawn by the game
    return s

def part(inner, v):
    # the same defs and grade as the whole sprite, around one moving part
    s = '<svg viewBox="0 0 448 300">' + G3.defs() + '<g id="v3all"><g filter="url(#v3grade)" style="--ol:{{sh.ol}}">' + inner + '</g></g></svg>'
    s = fill(s, v)
    def mark(m):
        t = m.group(0)
        sw = re.search(r'stroke-width="([\d.]+)"', t); fl = re.search(r' fill="([^"]+)"', t)
        if 'class=' in t or not sw or not fl or fl.group(1) == 'none' or float(sw.group(1)) > 1.8: return t
        return t.replace(' ', ' class="ol" ', 1)
    return re.sub(r'<(?:path|rect|circle|ellipse)\b[^>]*stroke="#[0-3][0-9a-f]{2,5}"[^>]*>', mark, s)

def layers():
    dyn = values(PICK['wear'], show_dyn=True)
    out = [('body', body(PICK['wear'])), ('broken', body(3))]
    rot = G3.rotor().replace('opacity="{{blur}}"', 'opacity="0"')
    out.append(('rotor', part(rot, dyn)))
    blur = (f'<g clip-path="url(#v2throatClip)"><circle cx="{CX}" cy="{CY}" r="{RI-2}" fill="url(#v2blur)"></circle>'
            f'<circle cx="{CX}" cy="{CY}" r="16" fill="url(#v2hub)"></circle></g>')
    out.append(('blur', part(blur, dyn)))
    out.append(('guard', part(G3.guards() + RIM, dyn)))
    for k, sh in enumerate(SHUT):
        out.append((f'shut{k}', part(G3.shutters(), values(PICK['wear'], shut=sh, show_dyn=True))))
    return out

COLS = 2
def html(bg):
    ls = layers()
    h = ('<!doctype html><html><head><link href="https://fonts.googleapis.com/css2?family=Share+Tech+Mono&family=Black+Ops+One&display=swap" rel="stylesheet">'
         f'<style>.ol{{stroke-opacity:var(--ol,1)}}body{{margin:0;background:{bg};overflow:hidden}}div{{position:absolute;width:448px;height:300px}}</style></head><body>')
    for i, (name, s) in enumerate(ls):
        s = s.replace('v2', f'k{i}v2').replace('v3', f'k{i}v3').replace('<svg ', '<svg width="448" height="300" ', 1)
        h += f'<div style="left:{(i % COLS) * 448}px;top:{(i // COLS) * 300}px">{s}</div>'
    return h + '</body></html>', [n for n, _ in ls]

if __name__ == '__main__' and sys.argv[1] == 'html':
    for bg, name in (('#000', 'sheet_b.html'), ('#fff', 'sheet_w.html')):
        t, names = html(bg)
        open(os.path.join(here, name), 'w').write(t)
    json.dump(names, open(os.path.join(here, 'sheet_names.json'), 'w'))
    rows = (len(names) + COLS - 1) // COLS
    print(f'{COLS * 448}x{rows * 300}')

if __name__ == '__main__' and sys.argv[1] == 'pack':
    import numpy as np
    from PIL import Image
    B = np.asarray(Image.open(os.path.join(here, 'sheet_b.png')).convert('RGB')).astype(np.float32)
    Wh = np.asarray(Image.open(os.path.join(here, 'sheet_w.png')).convert('RGB')).astype(np.float32)
    a = np.clip(1 - (Wh - B).mean(axis=2) / 255, 0, 1)
    rgb = np.where(a[..., None] > 0.003, np.clip(B / np.maximum(a[..., None], 1e-3), 0, 255), 0)
    full = Image.fromarray(np.dstack([rgb, a * 255]).astype(np.uint8), 'RGBA')
    names = json.load(open(os.path.join(here, 'sheet_names.json')))
    cell = {n: full.crop(((i % COLS) * 448, (i // COLS) * 300, (i % COLS) * 448 + 448, (i // COLS) * 300 + 300)) for i, n in enumerate(names)}
    sheet = Image.new('RGBA', (1024, 600), (0, 0, 0, 0))
    sheet.paste(cell['body'], (0, 0)); sheet.paste(cell['broken'], (448, 0))
    box120 = (CX - 60, CY - 60, CX + 60, CY + 60); box140 = (CX - 70, CY - 70, CX + 70, CY + 70)
    sheet.paste(cell['rotor'].crop(box120), (0, 300)); sheet.paste(cell['blur'].crop(box120), (120, 300))
    sheet.paste(cell['guard'].crop(box140), (240, 300))
    # a soft white glow, tinted by the game
    yy, xx = np.mgrid[0:64, 0:64]; r = np.hypot(xx - 31.5, yy - 31.5) / 32
    ga = np.clip(1 - r, 0, 1) ** 1.6
    sheet.paste(Image.fromarray(np.dstack([np.full((64, 64, 3), 255), ga * 255]).astype(np.uint8), 'RGBA'), (380, 300))
    for k in range(8): sheet.paste(cell[f'shut{k}'].crop(box120), (k * 120, 460))
    # the inventory icon: the machine with its fan and guard, flap open
    comp = cell['body'].copy()
    for n in ('rotor', 'shut7', 'guard'): comp.alpha_composite(cell[n])
    bbox = comp.getbbox()
    comp = comp.crop(bbox); comp.thumbnail((192, 128), Image.LANCZOS)
    sheet.paste(comp, (448 + (192 - comp.width) // 2, 300 + (128 - comp.height) // 2))
    sheet.save(os.path.join(here, 'apu.png'))
    # a check picture: the whole machine as the game draws it, running (fan + light blur + open flap + guard) on a dark wall
    run = Image.new('RGBA', (448, 300), (42, 46, 49, 255)); run.alpha_composite(cell['body'])
    for n in ('rotor', 'shut7', 'guard'): run.alpha_composite(cell[n])
    run.save(os.path.join(here, 'apu_check.png'))
    print('apu.png', sheet.size, 'icon', comp.size, 'bbox', bbox)
