# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Kyr4l
# APU sprite v2: a real-looking turbine APU in the Barotrauma look (grimy painted steel, rust, cast housings, braided lines, skid).
# viewBox 448 x 300 (2x the ethanol generator's 224 x 160 sheet size, plus room for the stack).
# Holes: {{spin}} {{play}} {{blur}} {{blades}} {{shut}} {{hot}} {{flame}} {{haze}} {{smoke}} {{shake}}
#        {{lampB}} {{lampG}} {{lampF}} {{glowB}} {{glowG}} {{glowF}} {{nTxt}} {{fuelY}} {{fuelH}}
#   python3 gen_apu2.py  -> apu2.svg.txt
import math, os

CX, CY = 112, 158          # intake centre
RI = 60                    # throat radius

def f(x): return f'{x:.1f}'

def defs():
    return '''<defs>
<linearGradient id="v2paint" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#6f7866"></stop><stop offset="0.45" stop-color="#58614f"></stop><stop offset="1" stop-color="#3a4135"></stop></linearGradient>
<linearGradient id="v2paintD" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#555d4c"></stop><stop offset="1" stop-color="#2e342a"></stop></linearGradient>
<linearGradient id="v2steel" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#4a4d4c"></stop><stop offset="0.18" stop-color="#b9bcb8"></stop><stop offset="0.32" stop-color="#8d918e"></stop><stop offset="0.7" stop-color="#4f5352"></stop><stop offset="1" stop-color="#252827"></stop></linearGradient>
<linearGradient id="v2cast" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#7d7f77"></stop><stop offset="0.25" stop-color="#a6a79d"></stop><stop offset="0.6" stop-color="#6c6e66"></stop><stop offset="1" stop-color="#34362f"></stop></linearGradient>
<linearGradient id="v2heat" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="#8d918e"></stop><stop offset="0.25" stop-color="#8f8670"></stop><stop offset="0.5" stop-color="#7a6650"></stop><stop offset="0.75" stop-color="#5a5866"></stop><stop offset="1" stop-color="#46434f"></stop></linearGradient>
<linearGradient id="v2heatV" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#000" stop-opacity="0.55"></stop><stop offset="0.2" stop-color="#fff" stop-opacity="0.25"></stop><stop offset="0.35" stop-color="#000" stop-opacity="0"></stop><stop offset="0.75" stop-color="#000" stop-opacity="0.35"></stop><stop offset="1" stop-color="#000" stop-opacity="0.75"></stop></linearGradient>
<linearGradient id="v2rubber" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#2a2a28"></stop><stop offset="0.3" stop-color="#4a4a46"></stop><stop offset="1" stop-color="#141413"></stop></linearGradient>
<linearGradient id="v2beam" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#5a4a33"></stop><stop offset="0.15" stop-color="#8c7a5a"></stop><stop offset="0.4" stop-color="#4b3e2b"></stop><stop offset="1" stop-color="#211c15"></stop></linearGradient>
<radialGradient id="v2castR" gradientUnits="userSpaceOnUse" cx="112" cy="158" r="100"><stop offset="0.78" stop-color="#4a4c45"></stop><stop offset="0.84" stop-color="#a9aa9f"></stop><stop offset="0.9" stop-color="#8a8b82"></stop><stop offset="1" stop-color="#3b3d37"></stop></radialGradient>
<linearGradient id="v2drip" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#7a3c18" stop-opacity="0.75"></stop><stop offset="1" stop-color="#7a3c18" stop-opacity="0"></stop></linearGradient>
<linearGradient id="v2ao" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#000" stop-opacity="0.55"></stop><stop offset="1" stop-color="#000" stop-opacity="0"></stop></linearGradient>
<radialGradient id="v2throat" cx="0.5" cy="0.5" r="0.5"><stop offset="0" stop-color="#0b0c0c"></stop><stop offset="0.7" stop-color="#1b1d1c"></stop><stop offset="0.92" stop-color="#3a3c3a"></stop><stop offset="1" stop-color="#101111"></stop></radialGradient>
<radialGradient id="v2lip" cx="0.42" cy="0.35" r="0.62"><stop offset="0.78" stop-color="#e4e4dc"></stop><stop offset="0.86" stop-color="#8e908a"></stop><stop offset="0.95" stop-color="#3a3c38"></stop><stop offset="1" stop-color="#1e201d"></stop></radialGradient>
<radialGradient id="v2hub" cx="0.38" cy="0.32" r="0.7"><stop offset="0" stop-color="#f1f1ea"></stop><stop offset="0.35" stop-color="#9ea19b"></stop><stop offset="1" stop-color="#2b2d2a"></stop></radialGradient>
<linearGradient id="v2blade" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#d8dad2"></stop><stop offset="0.5" stop-color="#8b8f8a"></stop><stop offset="1" stop-color="#4a4e4a"></stop></linearGradient>
<radialGradient id="v2blur" cx="0.5" cy="0.5" r="0.5"><stop offset="0.25" stop-color="#9da19a" stop-opacity="0.9"></stop><stop offset="0.6" stop-color="#6d716b" stop-opacity="0.75"></stop><stop offset="0.85" stop-color="#3f423e" stop-opacity="0.6"></stop><stop offset="1" stop-color="#1b1d1c" stop-opacity="0"></stop></radialGradient>
<radialGradient id="v2glow" cx="0.5" cy="0.5" r="0.5"><stop offset="0" stop-color="#ffd08a" stop-opacity="0.95"></stop><stop offset="0.35" stop-color="#ff8a2a" stop-opacity="0.6"></stop><stop offset="1" stop-color="#ff4a10" stop-opacity="0"></stop></radialGradient>
<radialGradient id="v2lamp" cx="0.4" cy="0.35" r="0.7"><stop offset="0" stop-color="#fff" stop-opacity="0.8"></stop><stop offset="0.3" stop-color="#fff" stop-opacity="0.1"></stop><stop offset="1" stop-color="#000" stop-opacity="0.5"></stop></radialGradient>
<radialGradient id="v2bolt" cx="0.35" cy="0.3" r="0.8"><stop offset="0" stop-color="#c9c8bd"></stop><stop offset="1" stop-color="#3e3d37"></stop></radialGradient>
<pattern id="v2mesh" width="4" height="4" patternUnits="userSpaceOnUse" patternTransform="rotate(45)"><rect width="4" height="4" fill="none"></rect><path d="M0 0 H4 M0 0 V4" stroke="#c8c9c0" stroke-width="0.55"></path></pattern>
<pattern id="v2perf" width="6" height="6" patternUnits="userSpaceOnUse"><rect width="6" height="6" fill="#9a9a90"></rect><circle cx="3" cy="3" r="1.35" fill="#262725"></circle></pattern>
<pattern id="v2hz" width="10" height="10" patternUnits="userSpaceOnUse" patternTransform="rotate(45)"><rect width="5" height="10" fill="#c99a25"></rect><rect x="5" width="5" height="10" fill="#1f1e1a"></rect></pattern>
<pattern id="v2braid" width="3" height="3" patternUnits="userSpaceOnUse" patternTransform="rotate(30)"><rect width="3" height="3" fill="#8a8c86"></rect><path d="M0 0 L3 3 M3 0 L0 3" stroke="#3a3c38" stroke-width="0.7"></path></pattern>
<filter id="v2grime" x="0" y="0" width="100%" height="100%"><feTurbulence type="fractalNoise" baseFrequency="0.035" numOctaves="5" seed="7"></feTurbulence><feColorMatrix type="matrix" values="0 0 0 0 0.10  0 0 0 0 0.09  0 0 0 0 0.06  0 0 0 -2.6 1.45"></feColorMatrix></filter>
<filter id="v2rust" x="0" y="0" width="100%" height="100%"><feTurbulence type="fractalNoise" baseFrequency="0.11" numOctaves="4" seed="23"></feTurbulence><feColorMatrix type="matrix" values="0 0 0 0 0.40  0 0 0 0 0.18  0 0 0 0 0.07  0 0 0 -16 5.6"></feColorMatrix></filter>
<filter id="v2streak" x="0" y="0" width="100%" height="100%"><feTurbulence type="fractalNoise" baseFrequency="0.9 0.025" numOctaves="2" seed="5"></feTurbulence><feColorMatrix type="matrix" values="0 0 0 0 0.30  0 0 0 0 0.16  0 0 0 0 0.08  0 0 0 -5 2.35"></feColorMatrix></filter>
<filter id="v2scratch" x="0" y="0" width="100%" height="100%"><feTurbulence type="fractalNoise" baseFrequency="0.05 0.9" numOctaves="1" seed="31"></feTurbulence><feColorMatrix type="matrix" values="0 0 0 0 0.9  0 0 0 0 0.9  0 0 0 0 0.85  0 0 0 -12 7.6"></feColorMatrix></filter>
<filter id="v2grain" x="0" y="0" width="100%" height="100%"><feTurbulence type="fractalNoise" baseFrequency="0.85" numOctaves="2" seed="3"></feTurbulence><feColorMatrix type="matrix" values="0 0 0 0 0.15  0 0 0 0 0.15  0 0 0 0 0.13  0 0 0 -1.3 0.85"></feColorMatrix></filter>
<filter id="v2soft" x="-50%" y="-50%" width="200%" height="200%"><feGaussianBlur stdDeviation="1.4"></feGaussianBlur></filter>
<filter id="v2soft4" x="-50%" y="-50%" width="200%" height="200%"><feGaussianBlur stdDeviation="4"></feGaussianBlur></filter>
<filter id="v2drop" x="-10%" y="-10%" width="120%" height="130%"><feDropShadow dx="0" dy="2" stdDeviation="2" flood-color="#000" flood-opacity="0.6"></feDropShadow></filter>
<clipPath id="v2throatClip"><circle cx="''' + f(CX) + '''" cy="''' + f(CY) + '''" r="''' + f(RI) + '''"></circle></clipPath>
<filter id="v2white"><feColorMatrix type="matrix" values="0 0 0 0 1  0 0 0 0 1  0 0 0 0 1  0 0 0 1 0"></feColorMatrix></filter>
<mask id="v2bodyMask" maskUnits="userSpaceOnUse" x="0" y="0" width="448" height="300"><use href="#v2body" filter="url(#v2white)"></use><circle cx="112" cy="158" r="62" fill="#000"></circle><circle cx="284" cy="152" r="8" fill="#000"></circle><rect x="380" y="152" width="56" height="40" fill="#000"></rect></mask>
</defs>'''

def bolt(x, y, r=2.2):
    # hex bolt head with shadow
    pts = ' '.join(f'{f(x + r*math.cos(math.pi/3*i + 0.3))},{f(y + r*math.sin(math.pi/3*i + 0.3))}' for i in range(6))
    return (f'<circle cx="{f(x+0.5)}" cy="{f(y+0.9)}" r="{f(r+0.6)}" fill="#000" opacity="0.45"></circle>'
            f'<polygon points="{pts}" fill="url(#v2bolt)" stroke="#1e1d1a" stroke-width="0.5"></polygon>'
            f'<circle cx="{f(x)}" cy="{f(y)}" r="{f(r*0.45)}" fill="#6a685e"></circle>')

def rivet(x, y): return f'<circle cx="{f(x)}" cy="{f(y+0.5)}" r="1.3" fill="#000" opacity="0.4"></circle><circle cx="{f(x)}" cy="{f(y)}" r="1.1" fill="url(#v2bolt)"></circle>'

def stencil(x, y, text, size=7, rot=0, op=0.7, col='#d8d4c2'):
    t = f' transform="rotate({rot} {x} {y})"' if rot else ''
    return f'<text x="{x}" y="{y}"{t} font-family="\'Black Ops One\',\'Stardos Stencil\',Impact,sans-serif" font-size="{size}" fill="{col}" opacity="{op}" letter-spacing="0.6">{text}</text>'

def skid():
    s = ''
    # I-beam skid with flanges, web holes and feet
    s += '<rect x="10" y="262" width="428" height="5" fill="url(#v2beam)" stroke="#120f0b" stroke-width="0.8"></rect>'
    s += '<rect x="14" y="267" width="420" height="13" fill="#2c251b"></rect>'
    s += ''.join(f'<ellipse cx="{x}" cy="273.5" rx="9" ry="4" fill="#0e0c09" stroke="#4a3e2c" stroke-width="0.8"></ellipse>' for x in range(46, 420, 46))
    s += '<rect x="10" y="280" width="428" height="5" fill="url(#v2beam)" stroke="#120f0b" stroke-width="0.8"></rect>'
    for x in (22, 214, 410):
        s += f'<rect x="{x}" y="285" width="18" height="10" fill="#2a2620" stroke="#0f0d0a" stroke-width="0.8"></rect><rect x="{x-4}" y="293" width="26" height="5" rx="1" fill="#3c362c" stroke="#0f0d0a" stroke-width="0.8"></rect>' + bolt(x+4, 296, 1.5) + bolt(x+14, 296, 1.5)
    s += ''.join(bolt(x, 264.5, 1.6) for x in range(24, 432, 34))
    s += '<rect x="150" y="268" width="64" height="11" fill="url(#v2hz)" opacity="0.85"></rect>'
    return s

def mount(x, y):
    # rubber anti-vibration mount between machine and skid
    return (f'<rect x="{x-11}" y="{y}" width="22" height="4" fill="url(#v2steel)" stroke="#111" stroke-width="0.6"></rect>'
            f'<path d="M{x-9} {y+4} Q{x-12} {y+8} {x-9} {y+12} H{x+9} Q{x+12} {y+8} {x+9} {y+4} Z" fill="url(#v2rubber)" stroke="#0a0a09" stroke-width="0.6"></path>'
            f'<rect x="{x-12}" y="{y+12}" width="24" height="4" fill="url(#v2steel)" stroke="#111" stroke-width="0.6"></rect>' + bolt(x-8, y+14, 1.3) + bolt(x+8, y+14, 1.3))

def volute():
    # cast intake/compressor housing: a snail around the intake with its outlet going up into the bleed duct
    pts = []
    for i in range(0, 331, 10):
        a = math.radians(i - 60)
        r = 84 + 14 * i / 330
        pts.append((CX + r * math.cos(a), CY + r * math.sin(a)))
    d = 'M' + ' L'.join(f'{f(x)} {f(y)}' for x, y in pts)
    d += f' C{f(CX+70)} {f(CY-100)} {f(CX+54)} {f(CY-96)} {f(CX+54)} {f(CY-94)} L{f(CX+88)} {f(CY-94)} C{f(CX+88)} {f(CY-80)} {f(CX+92)} {f(CY-70)} {f(CX+97)} {f(CY-62)} Z'
    return (f'<path id="v2voluteP" d="{d}" fill="url(#v2castR)" stroke="#191a16" stroke-width="1.6" filter="url(#v2drop)"></path>'
            f'<path d="{d}" fill="none" stroke="#e6e5da" stroke-width="0.9" opacity="0.35" transform="translate(-0.8,-0.8)"></path>')

def housing():
    # the painted intake housing block (plenum) behind the volute
    return ('<path d="M22 84 Q22 72 34 72 H206 Q214 72 214 80 V250 Q214 258 206 258 H34 Q22 258 22 246 Z" fill="url(#v2paint)" stroke="#161814" stroke-width="1.8"></path>'
            '<path d="M24 86 Q24 75 35 75 H205" stroke="#a7ad98" stroke-width="1" fill="none" opacity="0.6"></path>'
            '<path d="M212 82 V248 Q212 256 204 256 H36" stroke="#1d201a" stroke-width="1.4" fill="none" opacity="0.8"></path>'
            + ''.join(rivet(x, 79) for x in range(34, 206, 14)) + ''.join(rivet(x, 252) for x in range(34, 206, 14))
            + ''.join(rivet(28, y) for y in range(92, 248, 14)))

def intake():
    s = ''
    # hazard ring painted on the housing face
    s += f'<circle cx="{CX}" cy="{CY}" r="80" fill="none" stroke="url(#v2hz)" stroke-width="5" opacity="0.8"></circle>'
    # cast bellmouth lip
    s += f'<circle cx="{CX}" cy="{CY}" r="74" fill="url(#v2lip)" stroke="#111" stroke-width="1.4"></circle>'
    s += ''.join(bolt(CX + 70 * math.cos(math.radians(a)), CY + 70 * math.sin(math.radians(a)), 2) for a in range(0, 360, 24))
    s += f'<circle cx="{CX}" cy="{CY}" r="{RI+3}" fill="#121312"></circle>'
    s += f'<circle cx="{CX}" cy="{CY}" r="{RI}" fill="url(#v2throat)"></circle>'
    # shroud rings deeper in the throat
    s += f'<circle cx="{CX}" cy="{CY}" r="{RI-4}" fill="none" stroke="#4a4d49" stroke-width="1.2" opacity="0.7"></circle>'
    s += '<!--dyn-->'
    # the impeller (spins): 11 main blades + 11 splitters, curved; hub with a spiral
    blades = ''
    for i in range(11):
        a0 = 360 / 11 * i
        main = f'M{f(CX+15)} {f(CY-2)} C{f(CX+30)} {f(CY-6)} {f(CX+44)} {f(CY-18)} {f(CX+56)} {f(CY-26)} L{f(CX+57)} {f(CY-19)} C{f(CX+44)} {f(CY-10)} {f(CX+30)} {f(CY+2)} {f(CX+15)} {f(CY+4)} Z'
        split = f'M{f(CX+30)} {f(CY+8)} C{f(CX+38)} {f(CY+6)} {f(CX+48)} {f(CY+1)} {f(CX+56)} {f(CY-4)} L{f(CX+56)} {f(CY+2)} C{f(CX+48)} {f(CY+7)} {f(CX+38)} {f(CY+11)} {f(CX+30)} {f(CY+12)} Z'
        blades += (f'<g transform="rotate({f(a0)} {CX} {CY})"><path d="{main}" fill="url(#v2blade)" stroke="#1b1c1a" stroke-width="0.7"></path>'
                   f'<path d="{split}" fill="#7d817b" stroke="#1b1c1a" stroke-width="0.6"></path>'
                   f'<path d="M{f(CX+16)} {f(CY-1.2)} C{f(CX+30)} {f(CY-5)} {f(CX+44)} {f(CY-16)} {f(CX+56)} {f(CY-24.5)}" stroke="#f4f4ec" stroke-width="0.7" fill="none" opacity="0.7"></path></g>')
    spiral = ' '.join(('M' if k == 0 else 'L') + f'{f(CX + (1 + k*0.55) * math.cos(k*0.42))} {f(CY + (1 + k*0.55) * math.sin(k*0.42))}' for k in range(26))
    hub = (f'<circle cx="{CX}" cy="{CY}" r="16" fill="url(#v2hub)" stroke="#161715" stroke-width="1"></circle>'
           f'<path d="{spiral}" stroke="#f6f5ee" stroke-width="2.4" fill="none" stroke-linecap="round"></path>'
           f'<path d="{spiral}" stroke="#1b1c1a" stroke-width="0.5" fill="none" opacity="0.6" transform="translate(0.6,0.6)"></path>')
    s += (f'<g clip-path="url(#v2throatClip)"><g ref="{{{{rotorRef}}}}" transform="rotate(0 {CX} {CY})">'
          f'<g opacity="{{{{blades}}}}">{blades}</g>{hub}</g>'
          f'<circle cx="{CX}" cy="{CY}" r="{RI-2}" fill="url(#v2blur)" opacity="{{{{blur}}}}"></circle>'
          f'<circle cx="{CX}" cy="{CY}" r="16" fill="url(#v2hub)" opacity="{{{{blur}}}}"></circle></g>')
    # the shutter: 6 slats that turn open (scaleY 1 = closed, 0.12 = open)
    slat_h = 2 * RI / 6
    slats = ''
    for k in range(6):
        y0 = CY - RI + k * slat_h; yc = y0 + slat_h / 2
        slats += (f'<g transform="translate(0,{f(yc)}) scale(1,{{{{shut}}}}) translate(0,{f(-yc)})">'
                  f'<rect x="{CX-RI}" y="{f(y0)}" width="{2*RI}" height="{f(slat_h+0.6)}" fill="url(#v2paintD)" stroke="#121310" stroke-width="0.7"></rect>'
                  f'<rect x="{CX-RI}" y="{f(y0+0.8)}" width="{2*RI}" height="1.2" fill="#a6ab98" opacity="0.45"></rect></g>')
        slats += f'<rect x="{CX-RI}" y="{f(yc-0.9)}" width="{2*RI}" height="1.8" fill="#2a2c28"></rect>'
    s += f'<g clip-path="url(#v2throatClip)">{slats}</g>'
    # FOD screen + guard bars
    s += f'<circle cx="{CX}" cy="{CY}" r="{RI}" fill="url(#v2mesh)" opacity="0.32"></circle>'
    s += ''.join(f'<line x1="{CX-RI+2}" y1="{f(CY+dy)}" x2="{CX+RI-2}" y2="{f(CY+dy)}" stroke="#1a1b19" stroke-width="2.2"></line><line x1="{CX-RI+2}" y1="{f(CY+dy-0.8)}" x2="{CX+RI-2}" y2="{f(CY+dy-0.8)}" stroke="#9b9f94" stroke-width="0.6" opacity="0.7"></line>' for dy in (-30, 30))
    s += f'<circle cx="{CX}" cy="{CY}" r="{RI}" fill="none" stroke="#0e0f0e" stroke-width="2"></circle>'
    s += f'<path d="M{CX-52} {CY-40} A66 66 0 0 1 {CX+30} {CY-60}" stroke="#ffffff" stroke-width="3" opacity="0.10" fill="none"></path>'
    return s

def bleed():
    # volute outlet -> flex bellows -> butterfly valve with actuator -> silencer on top
    s = ''
    s += '<rect x="166" y="38" width="34" height="8" fill="url(#v2steel)" stroke="#121312" stroke-width="0.8"></rect>'
    s += ''.join(f'<rect x="168" y="{y}" width="30" height="3" rx="1.4" fill="#4c4f4b" stroke="#1b1c1a" stroke-width="0.5"></rect>' for y in range(46, 60, 3))
    s += '<rect x="166" y="58" width="34" height="6" fill="url(#v2steel)" stroke="#121312" stroke-width="0.8"></rect>' + ''.join(bolt(x, 61, 1.4) for x in (170, 183, 196))
    # actuator box with a cable
    s += '<rect x="202" y="42" width="22" height="18" rx="2" fill="url(#v2paintD)" stroke="#121310" stroke-width="0.9"></rect><rect x="205" y="45" width="16" height="4" fill="#c99a25" opacity="0.8"></rect>'
    s += '<path d="M213 60 C214 70 222 70 224 80" stroke="#151514" stroke-width="2.4" fill="none"></path>'
    # silencer drum
    s += '<rect x="40" y="22" width="166" height="20" rx="10" fill="url(#v2steel)" stroke="#121312" stroke-width="1.2"></rect>'
    s += ''.join(f'<rect x="{x}" y="21" width="5" height="22" rx="1" fill="url(#v2steel)" stroke="#161716" stroke-width="0.6"></rect>' for x in (58, 120, 182))
    s += '<rect x="30" y="26" width="12" height="12" rx="2" fill="url(#v2perf)" stroke="#121312" stroke-width="0.8"></rect>'
    # two support brackets: each stands on the scroll housing with a saddle that follows its curve (the curve's y under the
    # saddle is computed from the scroll's own path, so nothing overlaps it)
    for x in (66, 160):
        sx = [x - 5 + k for k in range(19)]
        ys = [volute_top(v) for v in sx]
        top = min(ys) - 3
        s += f'<rect x="{x}" y="42" width="8" height="{f(top - 42 + 0.5)}" fill="url(#v2steel)" stroke="#0f100f" stroke-width="0.6"></rect>'
        s += f'<rect x="{x + 1}" y="42" width="1.4" height="{f(top - 42)}" fill="#fff" opacity="0.2"></rect>'
        saddle = f'M{sx[0]} {f(top)} H{sx[-1]} ' + ' '.join(f'L{v} {f(y - 0.3)}' for v, y in zip(reversed(sx), reversed(ys))) + ' Z'
        s += f'<path d="{saddle}" fill="url(#v2steel)" stroke="#0f100f" stroke-width="0.6"></path>'
        s += bolt(sx[2], top + 1.6, 1.1) + bolt(sx[-3], top + 1.6, 1.1)
    return s

def volute_top(x):
    # the scroll housing's top edge at x (point-in-path test on the same outline volute() draws)
    pts = []
    for i in range(0, 331):
        a = math.radians(i - 60); r = 84 + 14 * i / 330
        pts.append((CX + r * math.cos(a), CY + r * math.sin(a)))
    pts += [(CX + 70, CY - 100), (CX + 54, CY - 94), (CX + 88, CY - 94), (CX + 92, CY - 70), (CX + 97, CY - 62)]
    def inside(px, py):
        c = False
        for (x1, y1), (x2, y2) in zip(pts, pts[1:] + pts[:1]):
            if (y1 > py) != (y2 > py) and px < x1 + (py - y1) * (x2 - x1) / (y2 - y1): c = not c
        return c
    y = 40.0
    while y < 130 and not inside(x, y): y += 0.25
    return y

def core():
    s = ''
    # compressor case / diffuser
    s += '<rect x="206" y="104" width="38" height="104" rx="6" fill="url(#v2steel)" stroke="#111" stroke-width="1.4"></rect>'
    s += '<rect x="240" y="98" width="7" height="116" rx="2" fill="url(#v2steel)" stroke="#111" stroke-width="1"></rect>' + ''.join(bolt(243.5, y, 1.5) for y in range(104, 212, 12))
    # combustor (reverse flow, bigger), heat tint from left to right
    s += '<rect x="247" y="92" width="74" height="128" rx="10" fill="url(#v2heat)" stroke="#111" stroke-width="1.4"></rect>'
    s += '<rect x="247" y="92" width="74" height="128" rx="10" fill="url(#v2heatV)"></rect>'
    s += ''.join(f'<rect x="{x}" y="90" width="4" height="132" rx="1.5" fill="url(#v2steel)" stroke="#121212" stroke-width="0.6" opacity="0.95"></rect>' for x in (266, 296))
    # fuel nozzle bosses + manifold
    for x in (258, 284, 310):
        s += f'<rect x="{x-4}" y="84" width="8" height="10" rx="1.5" fill="url(#v2steel)" stroke="#111" stroke-width="0.7"></rect><circle cx="{x}" cy="84" r="2.4" fill="#c4a24a" stroke="#3a2f12" stroke-width="0.6"></circle>'
    s += '<path d="M258 82 C262 72 280 72 284 82 C288 72 306 72 310 82" stroke="url(#v2braid)" stroke-width="3.4" fill="none"></path>'
    # igniter plug + lead
    s += '<rect x="274" y="214" width="8" height="12" rx="1.5" fill="url(#v2steel)" stroke="#111" stroke-width="0.7"></rect><path d="M278 226 C278 238 300 236 306 246" stroke="url(#v2braid)" stroke-width="3" fill="none"></path>'
    # flame sight port
    s += '<circle cx="284" cy="152" r="11" fill="url(#v2steel)" stroke="#111" stroke-width="1.1"></circle><circle cx="284" cy="152" r="7" fill="#170d06"></circle>'
    s += ''.join(bolt(284 + 9.5 * math.cos(math.radians(a)), 152 + 9.5 * math.sin(math.radians(a)), 1.1) for a in (45, 135, 225, 315))
    # turbine section, most heat
    s += '<rect x="321" y="106" width="36" height="100" rx="6" fill="url(#v2heat)" stroke="#111" stroke-width="1.3"></rect><rect x="321" y="106" width="36" height="100" rx="6" fill="url(#v2heatV)"></rect>'
    s += '<rect x="318" y="101" width="6" height="110" rx="2" fill="#4a4a5e" stroke="#111" stroke-width="0.9"></rect>' + ''.join(bolt(321, y, 1.4) for y in range(108, 206, 12))
    s += '<rect x="354" y="104" width="6" height="104" rx="2" fill="#40394f" stroke="#111" stroke-width="0.9"></rect>'
    # glow on the hot section
    # HOT label
    s += '<path d="M332 120 l7 -12 l7 12 z" fill="#c99a25" stroke="#1d1a10" stroke-width="0.8"></path><text x="339" y="119" font-family="Impact,sans-serif" font-size="8" fill="#1d1a10" text-anchor="middle">!</text>'
    return s

def exhaust():
    s = ''
    # collector -> elbow -> stack with perforated heat shield and rain cap
    s += '<path d="M360 114 H372 Q394 114 394 92 V40 H426 V92 Q426 146 372 146 V200 H360 Z" fill="url(#v2heat)" stroke="#111" stroke-width="1.3"></path>'
    s += '<path d="M360 114 H372 Q394 114 394 92 V40 H426 V92 Q426 146 372 146 V200 H360 Z" fill="url(#v2heatV)" opacity="0.6"></path>'
    # the shield sleeves the straight part only (y 40-92); the bend starts at y 92
    s += '<rect x="390" y="50" width="40" height="40" rx="2" fill="url(#v2perf)" stroke="#161616" stroke-width="1"></rect>'
    s += '<rect x="390" y="50" width="40" height="40" rx="2" fill="url(#v2heatV)" opacity="0.8"></rect>'
    s += ''.join(f'<rect x="388" y="{y}" width="44" height="4" rx="1.5" fill="url(#v2steel)" stroke="#111" stroke-width="0.6"></rect>' for y in (47, 88))
    s += '<rect x="390" y="30" width="40" height="12" rx="2" fill="url(#v2steel)" stroke="#111" stroke-width="1"></rect><rect x="396" y="24" width="28" height="7" fill="#151514"></rect>'
    s += '<path d="M384 18 H436 L430 12 H390 Z" fill="url(#v2steel)" stroke="#111" stroke-width="0.9"></path>'
    s += '<rect x="397" y="18" width="3" height="10" fill="#2a2b29"></rect><rect x="420" y="18" width="3" height="10" fill="#2a2b29"></rect>'
    return s

def under():
    s = ''
    # accessory gearbox (cast) under the core
    s += '<path d="M216 208 H340 Q348 208 348 216 V246 Q348 254 340 254 H224 Q216 254 216 246 Z" fill="url(#v2cast)" stroke="#141512" stroke-width="1.4"></path>'
    s += ''.join(f'<rect x="{x}" y="210" width="3" height="42" fill="#55574f" opacity="0.7"></rect>' for x in range(222, 340, 9))
    # starter-generator with cooling fins
    s += '<rect x="226" y="214" width="64" height="34" rx="6" fill="url(#v2paintD)" stroke="#111" stroke-width="1.1"></rect>'
    s += ''.join(f'<rect x="{x}" y="213" width="2.6" height="36" fill="#1c1e1a"></rect><rect x="{x+0.4}" y="213" width="0.8" height="36" fill="#8a9080" opacity="0.6"></rect>' for x in range(234, 284, 5))
    s += '<circle cx="232" cy="231" r="13" fill="url(#v2steel)" stroke="#111" stroke-width="1"></circle><circle cx="232" cy="231" r="9" fill="url(#v2mesh)" stroke="#111" stroke-width="0.8"></circle>'
    # junction box + cables to the floor
    s += '<rect x="294" y="216" width="40" height="30" rx="2" fill="url(#v2paint)" stroke="#111" stroke-width="1"></rect>'
    for i, x in enumerate((304, 314, 324)):
        s += f'<path d="M{x} 246 C{x} 254 {x-6+i*4} 258 {x-4+i*5} 262" stroke="#0d0d0c" stroke-width="4" fill="none"></path><path d="M{x} 246 C{x} 254 {x-6+i*4} 258 {x-4+i*5} 262" stroke="#3a3c3b" stroke-width="2.2" fill="none"></path>'
    # oil tank with sight glass
    s += '<rect x="352" y="206" width="30" height="46" rx="5" fill="url(#v2paint)" stroke="#111" stroke-width="1"></rect><rect x="363" y="212" width="8" height="32" rx="2" fill="#0d0d0c"></rect><rect x="364" y="224" width="6" height="19" fill="#b5741c" opacity="0.85"></rect>'
    s += '<rect x="359" y="200" width="16" height="7" rx="2" fill="url(#v2steel)" stroke="#111" stroke-width="0.7"></rect>'
    # fuel control unit + braided line up to the manifold
    s += '<rect x="248" y="204" width="20" height="14" rx="2" fill="url(#v2steel)" stroke="#111" stroke-width="0.8"></rect>'
    s += '<path d="M252 204 C244 180 246 120 250 86" stroke="url(#v2braid)" stroke-width="3" fill="none"></path>'
    return s

def fuel():
    # day tank by the housing: sight tube shows the fuel stack level
    s = '<rect x="0" y="0" width="0" height="0"></rect>'
    return s

def stand():
    # the panel stands on a square-tube pedestal bolted to the skid (top of skid y 262), saddle under the panel
    return ('<rect x="406" y="190" width="7" height="70" fill="url(#v2steel)" stroke="#111" stroke-width="0.8"></rect>'
            '<rect x="407" y="190" width="1.4" height="70" fill="#fff" opacity="0.25"></rect>'
            '<path d="M398 190 H421 L417 196 H402 Z" fill="url(#v2steel)" stroke="#111" stroke-width="0.7"></path>'
            '<rect x="399" y="258" width="21" height="4" rx="0.8" fill="url(#v2steel)" stroke="#111" stroke-width="0.7"></rect>'
            + bolt(402.5, 260, 1.1) + bolt(416.5, 260, 1.1))

def panel():
    s = ''
    s += '<rect x="380" y="152" width="56" height="40" rx="3" fill="#1d201b" stroke="#0d0e0c" stroke-width="1.2"></rect><rect x="382" y="154" width="52" height="36" rx="2" fill="url(#v2paintD)"></rect>' + bolt(385, 157, 1.2) + bolt(431, 157, 1.2) + bolt(385, 187, 1.2) + bolt(431, 187, 1.2)
    s += '<rect x="386" y="158" width="44" height="12" rx="1.5" fill="#070908" stroke="#3c4038" stroke-width="0.8"></rect>'
    s += '<text x="427" y="167.5" font-family="\'Share Tech Mono\',monospace" font-size="9" fill="#5be08a" text-anchor="end">{{nTxt}}</text><text x="389" y="167.5" font-family="\'Share Tech Mono\',monospace" font-size="6" fill="#5be08a" opacity="0.7">N%</text>'
    for i, (lv, gv) in enumerate((('lampB', 'glowB'), ('lampG', 'glowG'), ('lampF', 'glowF'))):
        x = 393 + i * 15
        s += (f'<circle cx="{x}" cy="181" r="7" fill="{{{{{lv}}}}}" opacity="{{{{{gv}}}}}" filter="url(#v2soft)"></circle>'
              f'<circle cx="{x}" cy="181" r="4.6" fill="#191a17"></circle><circle cx="{x}" cy="181" r="3.4" fill="{{{{{lv}}}}}"></circle><circle cx="{x}" cy="181" r="3.4" fill="url(#v2lamp)"></circle>')
    return s

def labels():
    # each text sits on one flat surface, clear of edges (checked at 3x)
    # the scroll covers the housing except its corners (mapped with a point-in-path test): the data plate goes in the
    # bottom-right corner (clear from x 177 at y 218), KEEP CLEAR in the bottom-left strip above the rivet row (y 252)
    plate = ('<rect x="180" y="218" width="30" height="23" rx="1.2" fill="#b9b4a0" stroke="#2a2925" stroke-width="0.7"></rect>'
             '<rect x="181" y="219" width="28" height="1" fill="#fff" opacity="0.35"></rect>'
             + ''.join(f'<circle cx="{x}" cy="{y}" r="0.9" fill="#4d4a40"></circle>' for x in (182.5, 207.5) for y in (220.5, 238.5))
             + stencil(185, 230, 'APU', 9.5, 0, 0.92, '#24231e') + stencil(184.5, 237.5, '1500 KW', 4.2, 0, 0.85, '#24231e'))
    elec = '<rect x="298" y="220" width="12" height="8" fill="#c99a25"></rect><path d="M300 222 l3 -2 l-1 3 l3 -1" stroke="#1d1a10" stroke-width="0.8" fill="none"></path>'
    return (plate + elec + stencil(30, 248, 'KEEP CLEAR', 5.2, 0, 0.65) + stencil(66, 34, 'BLEED SILENCER', 5, 0, 0.6, '#2b2a25'))

WEAR_USED = {'band': '0.4', 'ri': '-2.35', 'st': '1.6', 'ci': '-9', 'g': '0.25', 'n': '0.1', 'soot': '0'}

def wear_filter(w):
    # Wear grows where wear really happens: the edges, seams and bolts of the machine, found by edge-detecting the
    # machine's own render (luminance -> Laplacian). Rust patches = edge band x noise; runs = the rust blurred and
    # shifted downward; paint chips = edge band x sharp noise; grime = dark crevices. The result is clipped to the
    # machine's own alpha, so nothing can reach the air. w: band (edge width), ri (rust threshold), st (run length),
    # ci (chip threshold), g (grime): the level changes coverage and length, not opacity.
    return (f'<filter id="v2wear" filterUnits="userSpaceOnUse" x="0" y="0" width="448" height="300" color-interpolation-filters="sRGB">'
            '<feColorMatrix in="SourceGraphic" type="matrix" values="0 0 0 0 0  0 0 0 0 0  0 0 0 0 0  0.3 0.59 0.11 0 0" result="L"></feColorMatrix>'
            '<feConvolveMatrix in="L" order="3" kernelMatrix="-1 -1 -1 -1 8 -1 -1 -1 -1" preserveAlpha="false" result="E0"></feConvolveMatrix>'
            '<feComponentTransfer in="E0" result="E1"><feFuncA type="linear" slope="3" intercept="-0.45"></feFuncA></feComponentTransfer>'
            f'<feMorphology in="E1" operator="dilate" radius="{w["band"]}" result="E2"></feMorphology>'
            '<feGaussianBlur in="E2" stdDeviation="0.7" result="Band"></feGaussianBlur>'
            '<feTurbulence type="fractalNoise" baseFrequency="0.07" numOctaves="3" seed="11" result="T"></feTurbulence>'
            f'<feComponentTransfer in="T" result="N"><feFuncA type="linear" slope="4" intercept="{w["ri"]}"></feFuncA></feComponentTransfer>'
            '<feComposite in="Band" in2="N" operator="arithmetic" k1="1.1" result="R"></feComposite>'
            f'<feGaussianBlur in="R" stdDeviation="0.35 {w["st"]}" result="S0"></feGaussianBlur><feOffset in="S0" dy="{w["st"]}" result="S1"></feOffset>'
            '<feComponentTransfer in="S1" result="S"><feFuncA type="linear" slope="1.8"></feFuncA></feComponentTransfer>'
            '<feTurbulence type="fractalNoise" baseFrequency="0.35" numOctaves="2" seed="2" result="T3"></feTurbulence>'
            '<feColorMatrix in="T3" type="matrix" values="0.35 0 0 0 0.28  0.14 0 0 0 0.13  0.05 0 0 0 0.05  0 0 0 0 1" result="RT"></feColorMatrix>'
            '<feComposite in="RT" in2="R" operator="in" result="RC0"></feComposite><feComponentTransfer in="RC0" result="RC"><feFuncA type="linear" slope="0.85"></feFuncA></feComponentTransfer>'
            '<feFlood flood-color="#4a2611" flood-opacity="0.6"></feFlood><feComposite in2="S" operator="in" result="SC"></feComposite>'
            '<feGaussianBlur in="E1" stdDeviation="1.3" result="G0"></feGaussianBlur>'
            f'<feFlood flood-color="#0d0c08" flood-opacity="{w["g"]}"></feFlood><feComposite in2="G0" operator="in" result="GC"></feComposite>'
            '<feTurbulence type="fractalNoise" baseFrequency="0.6" numOctaves="1" seed="5" result="T2"></feTurbulence>'
            f'<feComponentTransfer in="T2" result="N2"><feFuncA type="linear" slope="9" intercept="{w["ci"]}"></feFuncA></feComponentTransfer>'
            '<feComposite in="E2" in2="N2" operator="arithmetic" k1="1.5" result="C0"></feComposite>'
            '<feFlood flood-color="#8f8c80"></feFlood><feComposite in2="C0" operator="in" result="CC"></feComposite>'
            '<feMerge result="M"><feMergeNode in="GC"></feMergeNode><feMergeNode in="SC"></feMergeNode><feMergeNode in="CC"></feMergeNode><feMergeNode in="RC"></feMergeNode></feMerge>'
            '<feComposite in="M" in2="SourceAlpha" operator="in"></feComposite></filter>')

def wear_layers(n):
    # the wear over the machine (masked like before: not in the intake throat, the flame port, the panel), plus fine grain
    return ('<use href="#v2body" filter="url(#v2wear)" mask="url(#v2bodyMask)" pointer-events="none"></use>'
            f'<rect x="0" y="0" width="448" height="300" filter="url(#v2grain)" opacity="{n}" mask="url(#v2bodyMask)" pointer-events="none"></rect>')

def grime_layers():
    # grime, rust spots, rust streaks, scratches, only on the machine's own pixels (mask = the body drawn white)
    return ('<g mask="url(#v2bodyMask)" pointer-events="none">'
            '<rect x="0" y="0" width="448" height="300" filter="url(#v2grime)" opacity="0.2"></rect>'
            '<rect x="0" y="0" width="448" height="300" filter="url(#v2rust)" opacity="0.12"></rect>'
            ''
            '<rect x="0" y="0" width="448" height="300" filter="url(#v2scratch)" opacity="0.02"></rect>'
            '<rect x="0" y="0" width="448" height="300" filter="url(#v2grain)" opacity="0.12"></rect>'
            '</g>')

def smoke():
    # light-off smoke (dark) and running heat haze above the stack
    s = '<g opacity="{{smoke}}">' + ''.join(f'<circle class="v2smoke" cx="{410+dx}" cy="10" r="{r}" fill="#3a3a38" style="animation-delay:{d}s"></circle>' for dx, r, d in ((0, 10, 0), (4, 8, .6), (-3, 9, 1.2))) + '</g>'
    s += '<g opacity="{{haze}}">' + ''.join(f'<ellipse class="v2haze" cx="{410+dx}" cy="8" rx="{r}" ry="{r*1.6}" fill="#e8e2d6" opacity="0.18" style="animation-delay:{d}s"></ellipse>' for dx, r, d in ((0, 9, 0), (5, 7, .4), (-4, 8, .8))) + '</g>'
    return s

def drips(streaks=True):
    s = ''
    for x, y, l in () if not streaks else ((40, 80, 22), (160, 80, 30), (243, 116, 18), (243, 200, 14), (321, 120, 26), (112, 232, 20), (176, 210, 16), (60, 252, 8), (398, 114, 22), (300, 222, 12)):
        s += f'<rect x="{x-1.2}" y="{y+2}" width="2.4" height="{l}" fill="url(#v2drip)"></rect><rect x="{x+1.4}" y="{y+3}" width="1.2" height="{l*0.6:.0f}" fill="url(#v2drip)"></rect>'
    # contact shadows: under the core on the housing edge, under the machine on the skid, under the silencer
    s += '<rect x="214" y="208" width="140" height="10" fill="url(#v2ao)" opacity="0.6"></rect>'
    s += '<rect x="22" y="258" width="400" height="6" fill="url(#v2ao)"></rect>'
    s += '<rect x="214" y="84" width="10" height="170" fill="url(#v2ao)" transform="rotate(-90 214 84) translate(-170 0)" opacity="0"></rect>'
    return s

def svg():
    ist, idyn = intake().split('<!--dyn-->')
    body = (housing() + volute() + ist + bleed() + core() + exhaust() + under() + stand())
    machine = ('<g id="v2body">' + mount(60, 248) + mount(180, 248) + mount(260, 248) + mount(380, 248) + body + drips(False) + '</g>' + wear_layers(WEAR_USED['n'])
               + labels())  # text and plates over the wear: rust never covers them
    # re-draw the parts that must stay clean over the grime (glass, lamps, display, glow)
    clean = (idyn + panel()
             + '<circle cx="284" cy="152" r="7" fill="url(#v2glow)" opacity="{{flame}}"></circle><circle cx="281.5" cy="149.5" r="2.2" fill="#fff" opacity="0.35"></circle>'
             + '<ellipse cx="320" cy="156" rx="64" ry="56" fill="url(#v2glow)" opacity="{{hot}}" style="mix-blend-mode:screen"></ellipse>'
             + '<rect x="390" y="30" width="40" height="80" fill="url(#v2glow)" opacity="{{hot}}" style="mix-blend-mode:screen"></rect>')
    return ('<svg viewBox="0 0 448 300">' + defs().replace('</defs>', wear_filter(WEAR_USED) + '</defs>') + skid() + smoke()
            + machine + clean + '</svg>')

if __name__ == '__main__':
    here = os.path.dirname(os.path.abspath(__file__))
    out = svg()
    open(os.path.join(here, 'apu2.svg.txt'), 'w').write(out)
    print(len(out))
