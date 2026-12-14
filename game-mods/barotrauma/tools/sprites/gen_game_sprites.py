# Renders the Link devices' SVGs (sprites3.py) to PNGs with real alpha: each drawn on black and on white, alpha from the difference.
import sys, os, re, subprocess
sys.path.insert(0, os.path.dirname(__file__))
import sprites3 as S
from PIL import Image
out = sys.argv[1]; prof = sys.argv[2]
DARK = '#262826'
def clean(svg):
    svg = svg.replace('{{lamp}}', DARK).replace('{{glow}}', '0').replace('{{rLamp}}', DARK).replace('{{rGlow}}', '0')
    for k in ('taLamp','raLamp'): svg = svg.replace('{{'+k+'}}', DARK)
    for k in ('taGlow','raGlow'): svg = svg.replace('{{'+k+'}}', '0')
    svg = svg.replace('{{dCol}}', '#f0a830')
    return re.sub(r'\{\{\s*[\w.]*\s*\}\}', '', svg)
items = {
  'mcdulink': (S.mcdu2('a', lines=['']*6), 150, 186),
  'fculink':  (S.fcu('b', vals=('x','x','x','x')), 260, 128),
  'tcasunit': (S.tcas('c', mode=''), 132, 112),
  'linkremote': (S.remote('d', text=''), 70, 130),
  'ecam': (S.ecam('e'), 150, 252),
  'ecamspeaker': (S.ecamspeaker('f'), 112, 82),
}
only = set(sys.argv[3:])  # optional: render only these
if only: items = {k: v for k, v in items.items() if k in only}
K = 2
for name, (svg, w, h) in items.items():
    svg = clean(svg).replace('<svg ', f'<svg width="{w*K}" height="{h*K}" ', 1)
    svg = re.sub(r'<text[^>]*>x</text>', '', svg)
    shots = {}
    for bg in ('black', 'white'):
        html = f'{out}/{name}_{bg}.html'
        open(html, 'w').write(f'<!doctype html><html><head><style>html,body{{margin:0;padding:0;background:{bg};overflow:hidden}} svg{{display:block}}</style></head><body>{svg}</body></html>')
        png = f'{out}/{name}_{bg}.png'
        subprocess.run(['nice','-n','19','firefox','--headless','--profile',prof,'--screenshot',png,f'--window-size={w*K},{h*K}','file://'+html],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=120)
        shots[bg] = Image.open(png).convert('RGB').crop((0,0,w*K,h*K))
    b, wh = shots['black'].load(), shots['white'].load()
    res = Image.new('RGBA', (w*K, h*K)); r = res.load()
    for y in range(h*K):
        for x in range(w*K):
            pb, pw = b[x,y], wh[x,y]
            a = 255 - max(0, min(255, round(sum(pw[i]-pb[i] for i in range(3))/3)))
            if a <= 0: r[x,y] = (0,0,0,0); continue
            r[x,y] = tuple(min(255, round(pb[i]*255/a)) for i in range(3)) + (a,)
    res.save(f'{out}/{name}.png')
    print(name, res.size, res.getbbox())
