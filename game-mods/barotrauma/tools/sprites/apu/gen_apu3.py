# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Kyr4l
# APU sprite builder: every part in several designs, all in one SVG; the page shows one design per part
# (<g style="display:{{d.<part>_<i>}}">). Paint colours and wear are holes too. Reuses gen_apu2's drawing.
#   python3 gen_apu3.py -> apu3.svg.txt + apu3_parts.json
import json, math, os, re
import gen_apu2 as G
from gen_apu2 import f, bolt, rivet, stencil, mount, CX, CY, RI

def V(part, i, body): return f'<g style="display:{{{{d.{part}_{i}}}}}">{body}</g>'

PARTS = [
    # key, name, options (labels), default
    ('paint', 'Paint', ['Olive', 'Navy grey', 'Rust red', 'Safety yellow', 'Off-white', 'Black'], 0),
    ('wear', 'Wear', ['Clean', 'Used', 'Rusty', 'Wrecked'], 1),
    ('wheel', 'Wheel', ['Centrifugal', 'Axial fan', 'Big fan'], 0),
    ('hub', 'Hub', ['Spiral', 'Plain cone', 'Hazard'], 0),
    ('guard', 'Intake guard', ['Mesh + bars', 'Bars', 'Spider guard', 'None'], 0),
    ('shutter', 'Shutter', ['Slats', 'Iris', 'None'], 0),
    ('volute', 'Scroll housing', ['Cast', 'Painted', 'None'], 0),
    ('top', 'Top', ['Bleed silencer', 'Air filter box', 'Duct to ceiling', 'Nothing'], 0),
    ('hot', 'Hot section', ['Bare, heat-tinted', 'Insulation blanket', 'Louvred cover'], 0),
    ('exhaust', 'Exhaust', ['Stack + shield', 'Short stack', 'Duct to ceiling', 'Out the side'], 0),
    ('under', 'Below', ['Gearbox + generator', 'Enclosed cabinet'], 0),
    ('panel', 'Panel', ['Hanging, digital', 'Hanging, dials', 'On the housing', 'None'], 0),
    ('fuel', 'Fuel', ['Hidden', 'Bottle rack', 'Day tank'], 1),
    ('base', 'Base', ['I-beam skid', 'Rubber feet', 'Plinth'], 0),
    ('ring', 'Hazard ring', ['On', 'Off'], 0),
    ('stencils', 'Stencils', ['On', 'Off'], 0),
    ('signs', 'Warning signs', ['On', 'Off'], 0),
]

PAINTS = [  # top, mid, bottom, dark top, dark bottom
    ('#6f7866', '#58614f', '#3a4135', '#555d4c', '#2e342a'),
    ('#6d7882', '#56616b', '#363f47', '#4f5962', '#2b3238'),
    ('#8a5a48', '#6e4436', '#452a21', '#5e3b2f', '#33201a'),
    ('#c9a640', '#a8872c', '#6c561c', '#8f7326', '#4f3f14'),
    ('#d4cfbf', '#b9b3a2', '#8a8576', '#a39e8e', '#6d695d'),
    ('#4a4d4e', '#36393a', '#1f2122', '#333637', '#18191a'),
]
WEAR = [  # see gen_apu2.wear_filter: edge band width, rust threshold, run length, chip threshold, grime, grain, soot
    {'band': '0.3', 'ri': '-9', 'st': '0.01', 'ci': '-9', 'g': '0.15', 'n': '0.06', 'soot': '0'},
    G.WEAR_USED,
    {'band': '0.8', 'ri': '-2.0', 'st': '3.5', 'ci': '-7.2', 'g': '0.32', 'n': '0.13', 'soot': '0.12'},
    {'band': '1.2', 'ri': '-1.65', 'st': '6', 'ci': '-6.4', 'g': '0.42', 'n': '0.17', 'soot': '0.45'},
]

def defs():
    grade = ('<filter id="v3grade" filterUnits="userSpaceOnUse" x="0" y="0" width="448" height="300" color-interpolation-filters="sRGB">'
             '<feColorMatrix type="saturate" values="{{sh.sat}}"></feColorMatrix><feComponentTransfer>'
             + ''.join(f'<feFunc{c} type="gamma" amplitude="{{{{sh.amp}}}}" exponent="{{{{sh.exp}}}}" offset="0"></feFunc{c}>' for c in 'RGB')
             + '</feComponentTransfer></filter>'
             '<filter id="v3mottle" filterUnits="userSpaceOnUse" x="0" y="0" width="448" height="300"><feTurbulence type="fractalNoise" baseFrequency="0.03 0.05" numOctaves="4" seed="21"></feTurbulence>'
             '<feColorMatrix type="matrix" values="0 0 0 0 0  0 0 0 0 0  0 0 0 0 0  -1.8 0 0 0 1.15"></feColorMatrix></filter>'
             '<linearGradient id="v3top" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff" stop-opacity="0.12"></stop><stop offset="0.4" stop-color="#000" stop-opacity="0"></stop><stop offset="1" stop-color="#000" stop-opacity="0.6"></stop></linearGradient>')
    d = G.defs().replace('</defs>', grade + '</defs>').replace('</defs>', G.wear_filter({k: '{{w.' + k + '}}' for k in ('band', 'ri', 'st', 'ci', 'g')}) + '</defs>')
    d = d.replace('<stop offset="0" stop-color="#6f7866"></stop><stop offset="0.45" stop-color="#58614f"></stop><stop offset="1" stop-color="#3a4135"></stop>',
                  '<stop offset="0" stop-color="{{p.a}}"></stop><stop offset="0.45" stop-color="{{p.b}}"></stop><stop offset="1" stop-color="{{p.c}}"></stop>')
    d = d.replace('<stop offset="0" stop-color="#555d4c"></stop><stop offset="1" stop-color="#2e342a"></stop>',
                  '<stop offset="0" stop-color="{{p.d}}"></stop><stop offset="1" stop-color="{{p.e}}"></stop>')
    d = d.replace('</defs>', '<clipPath id="v3hot"><rect x="247" y="92" width="110" height="128" rx="10"></rect></clipPath>'
                  '<radialGradient id="v3soot" cx="0.5" cy="0.5" r="0.5"><stop offset="0" stop-color="#000" stop-opacity="0.85"></stop><stop offset="1" stop-color="#000" stop-opacity="0"></stop></radialGradient>'
                  '<pattern id="v3quilt" width="12" height="12" patternUnits="userSpaceOnUse"><rect width="12" height="12" fill="#8d8a80"></rect>'
                  '<path d="M0 0 H12 V12" stroke="#5a574e" stroke-width="1" fill="none" stroke-dasharray="2 1.5"></path><circle cx="6" cy="6" r="3.5" fill="#a39f93" opacity="0.6"></circle></pattern>'
                  '<pattern id="v3pleat" width="4" height="10" patternUnits="userSpaceOnUse"><rect width="4" height="10" fill="#c2bba2"></rect><rect width="1.4" height="10" fill="#7d7660"></rect></pattern></defs>')
    return d

# ---------- the intake: static rim, then the moving parts
def intake_static():
    s = f'<circle cx="{CX}" cy="{CY}" r="74" fill="url(#v2lip)" stroke="#111" stroke-width="1.4"></circle>'
    s += ''.join(bolt(CX + 70 * math.cos(math.radians(a)), CY + 70 * math.sin(math.radians(a)), 2) for a in range(0, 360, 24))
    s += f'<circle cx="{CX}" cy="{CY}" r="{RI+3}" fill="#121312"></circle><circle cx="{CX}" cy="{CY}" r="{RI}" fill="url(#v2throat)"></circle>'
    s += f'<circle cx="{CX}" cy="{CY}" r="{RI-4}" fill="none" stroke="#4a4d49" stroke-width="1.2" opacity="0.7"></circle>'
    return s

def wheel_centrifugal():
    b = ''
    for i in range(11):
        a0 = 360 / 11 * i
        main = f'M{f(CX+15)} {f(CY-2)} C{f(CX+30)} {f(CY-6)} {f(CX+44)} {f(CY-18)} {f(CX+56)} {f(CY-26)} L{f(CX+57)} {f(CY-19)} C{f(CX+44)} {f(CY-10)} {f(CX+30)} {f(CY+2)} {f(CX+15)} {f(CY+4)} Z'
        split = f'M{f(CX+30)} {f(CY+8)} C{f(CX+38)} {f(CY+6)} {f(CX+48)} {f(CY+1)} {f(CX+56)} {f(CY-4)} L{f(CX+56)} {f(CY+2)} C{f(CX+48)} {f(CY+7)} {f(CX+38)} {f(CY+11)} {f(CX+30)} {f(CY+12)} Z'
        b += (f'<g transform="rotate({f(a0)} {CX} {CY})"><path d="{main}" fill="url(#v2blade)" stroke="#1b1c1a" stroke-width="0.7"></path>'
              f'<path d="{split}" fill="#7d817b" stroke="#1b1c1a" stroke-width="0.6"></path>'
              f'<path d="M{f(CX+16)} {f(CY-1.2)} C{f(CX+30)} {f(CY-5)} {f(CX+44)} {f(CY-16)} {f(CX+56)} {f(CY-24.5)}" stroke="#f4f4ec" stroke-width="0.7" fill="none" opacity="0.7"></path></g>')
    return b

def wheel_axial():
    # many narrow twisted blades on a drum, like a turbofan's first stage
    b = f'<circle cx="{CX}" cy="{CY}" r="22" fill="#2c2f2c"></circle>'
    for i in range(26):
        a0 = 360 / 26 * i
        b += (f'<g transform="rotate({f(a0)} {CX} {CY})"><path d="M{f(CX+18)} {f(CY-2.5)} L{f(CX+58)} {f(CY-7)} L{f(CX+58)} {f(CY+1.5)} L{f(CX+18)} {f(CY+2.5)} Z" fill="url(#v2blade)" stroke="#1b1c1a" stroke-width="0.5"></path>'
              f'<path d="M{f(CX+19)} {f(CY-2.2)} L{f(CX+57)} {f(CY-6.4)}" stroke="#f4f4ec" stroke-width="0.5" opacity="0.6"></path></g>')
    return b

def wheel_bigfan():
    # five wide scimitar blades
    b = ''
    for i in range(5):
        a0 = 72 * i
        d = f'M{f(CX+12)} {f(CY-8)} C{f(CX+30)} {f(CY-26)} {f(CX+50)} {f(CY-30)} {f(CX+58)} {f(CY-14)} C{f(CX+56)} {f(CY-2)} {f(CX+40)} {f(CY+6)} {f(CX+14)} {f(CY+8)} Z'
        b += (f'<g transform="rotate({a0} {CX} {CY})"><path d="{d}" fill="url(#v2blade)" stroke="#161715" stroke-width="0.9"></path>'
              f'<path d="M{f(CX+14)} {f(CY-7)} C{f(CX+30)} {f(CY-24)} {f(CX+48)} {f(CY-28)} {f(CX+56)} {f(CY-15)}" stroke="#f4f4ec" stroke-width="0.9" fill="none" opacity="0.6"></path>'
              f'<circle cx="{f(CX+40)}" cy="{f(CY-8)}" r="1.4" fill="#2c2e2b"></circle></g>')
    return b

def hubs():
    spiral = ' '.join(('M' if k == 0 else 'L') + f'{f(CX + (1 + k*0.55) * math.cos(k*0.42))} {f(CY + (1 + k*0.55) * math.sin(k*0.42))}' for k in range(26))
    base = f'<circle cx="{CX}" cy="{CY}" r="16" fill="url(#v2hub)" stroke="#161715" stroke-width="1"></circle>'
    h0 = base + (f'<path d="{spiral}" stroke="#f6f5ee" stroke-width="2.4" fill="none" stroke-linecap="round"></path>'
                 f'<path d="{spiral}" stroke="#1b1c1a" stroke-width="0.5" fill="none" opacity="0.6" transform="translate(0.6,0.6)"></path>')
    h1 = base + f'<circle cx="{CX-4}" cy="{CY-4}" r="5" fill="#fff" opacity="0.35"></circle><circle cx="{CX}" cy="{CY}" r="3" fill="#5a5d58"></circle>'
    quarters = ''.join(f'<path d="M{CX} {CY} L{f(CX+15*math.cos(math.radians(a)))} {f(CY+15*math.sin(math.radians(a)))} A15 15 0 0 1 {f(CX+15*math.cos(math.radians(a+90)))} {f(CY+15*math.sin(math.radians(a+90)))} Z" fill="{c}"></path>'
                       for a, c in ((0, '#d9a72a'), (90, '#1d1c18'), (180, '#d9a72a'), (270, '#1d1c18')))
    h2 = base + quarters + f'<circle cx="{CX}" cy="{CY}" r="15" fill="url(#v2lamp)" opacity="0.5"></circle>'
    return V('hub', 0, h0) + V('hub', 1, h1) + V('hub', 2, h2)

def rotor():
    return (f'<g clip-path="url(#v2throatClip)"><g ref="{{{{rotorRef}}}}" transform="rotate(0 {CX} {CY})">'
            f'<g opacity="{{{{blades}}}}">' + V('wheel', 0, wheel_centrifugal()) + V('wheel', 1, wheel_axial()) + V('wheel', 2, wheel_bigfan()) + '</g>'
            + hubs() + '</g>'
            f'<circle cx="{CX}" cy="{CY}" r="{RI-2}" fill="url(#v2blur)" opacity="{{{{blur}}}}"></circle>'
            f'<circle cx="{CX}" cy="{CY}" r="16" fill="url(#v2hub)" opacity="{{{{blur}}}}"></circle></g>')

def shutters():
    slat_h = 2 * RI / 6; slats = ''
    for k in range(6):
        y0 = CY - RI + k * slat_h; yc = y0 + slat_h / 2
        slats += (f'<g transform="translate(0,{f(yc)}) scale(1,{{{{shut}}}}) translate(0,{f(-yc)})">'
                  f'<rect x="{CX-RI}" y="{f(y0)}" width="{2*RI}" height="{f(slat_h+0.6)}" fill="url(#v2paintD)" stroke="#121310" stroke-width="0.7"></rect>'
                  f'<rect x="{CX-RI}" y="{f(y0+0.8)}" width="{2*RI}" height="1.2" fill="#ffffff" opacity="0.18"></rect></g>'
                  f'<rect x="{CX-RI}" y="{f(yc-0.9)}" width="{2*RI}" height="1.8" fill="#2a2c28"></rect>')
    # iris: 8 petals hinged on the rim, swung out by {{irisA}} degrees
    petals = ''
    for k in range(8):
        a = 45 * k; px, py = CX + RI * math.cos(math.radians(a)), CY + RI * math.sin(math.radians(a))
        tip = (CX + 0.5 * math.cos(math.radians(a + 60)), CY + 0.5 * math.sin(math.radians(a + 60)))
        nxt = (CX + (RI + 4) * math.cos(math.radians(a + 70)), CY + (RI + 4) * math.sin(math.radians(a + 70)))
        petals += (f'<g transform="rotate({{{{irisA}}}} {f(px)} {f(py)})"><path d="M{f(px)} {f(py)} L{f(tip[0])} {f(tip[1])} L{f(nxt[0])} {f(nxt[1])} Z" fill="url(#v2paintD)" stroke="#121310" stroke-width="0.8"></path>'
                   f'<path d="M{f(px)} {f(py)} L{f(tip[0])} {f(tip[1])}" stroke="#ffffff" stroke-width="0.8" opacity="0.25"></path></g>')
    return V('shutter', 0, f'<g clip-path="url(#v2throatClip)">{slats}</g>') + V('shutter', 1, f'<g clip-path="url(#v2throatClip)">{petals}</g>') + V('shutter', 2, '')

def guards():
    mesh = f'<circle cx="{CX}" cy="{CY}" r="{RI}" fill="url(#v2mesh)" opacity="0.32"></circle>'
    def bar(x1, y1, x2, y2): return (f'<line x1="{f(x1)}" y1="{f(y1)}" x2="{f(x2)}" y2="{f(y2)}" stroke="#1a1b19" stroke-width="2.2"></line>'
                                     f'<line x1="{f(x1)}" y1="{f(y1-0.8)}" x2="{f(x2)}" y2="{f(y2-0.8)}" stroke="#9b9f94" stroke-width="0.6" opacity="0.7"></line>')
    bars2 = bar(CX-RI+2, CY-30, CX+RI-2, CY-30) + bar(CX-RI+2, CY+30, CX+RI-2, CY+30)
    bars4 = bar(CX-RI+2, CY-30, CX+RI-2, CY-30) + bar(CX-RI+1, CY, CX+RI-1, CY) + bar(CX-RI+2, CY+30, CX+RI-2, CY+30) + bar(CX, CY-RI+1, CX, CY+RI-1)
    spider = ''.join(bar(CX + 10 * math.cos(math.radians(a)), CY + 10 * math.sin(math.radians(a)), CX + (RI - 1) * math.cos(math.radians(a)), CY + (RI - 1) * math.sin(math.radians(a))) for a in range(0, 360, 30))
    spider += ''.join(f'<circle cx="{CX}" cy="{CY}" r="{r}" fill="none" stroke="#1a1b19" stroke-width="1.8"></circle><circle cx="{CX}" cy="{CY-0.7}" r="{r}" fill="none" stroke="#9b9f94" stroke-width="0.5" opacity="0.6"></circle>' for r in (12, 28, 44))
    return V('guard', 0, mesh + bars2) + V('guard', 1, bars4) + V('guard', 2, spider) + V('guard', 3, '')

def intake_dyn():
    return (rotor() + shutters() + guards()
            + f'<circle cx="{CX}" cy="{CY}" r="{RI}" fill="none" stroke="#0e0f0e" stroke-width="2"></circle>'
            + f'<path d="M{CX-52} {CY-40} A66 66 0 0 1 {CX+30} {CY-60}" stroke="#ffffff" stroke-width="3" opacity="0.10" fill="none"></path>')

# ---------- other parts
def volutes():
    v = G.volute()
    painted = v.replace('fill="url(#v2castR)"', 'fill="url(#v2paint)"', 1)
    return V('volute', 0, v) + V('volute', 1, painted) + V('volute', 2, '')

def tops():
    sil = G.bleed()
    cap = ('<rect x="164" y="58" width="38" height="7" rx="1.5" fill="url(#v2steel)" stroke="#121312" stroke-width="0.8"></rect>'
           + ''.join(bolt(x, 61.5, 1.4) for x in (169, 183, 197)))
    filt = (cap.replace('y="58"', 'y="58"') +
            '<rect x="172" y="44" width="22" height="16" fill="url(#v2steel)" stroke="#121312" stroke-width="0.8"></rect>'
            '<rect x="36" y="20" width="150" height="34" rx="3" fill="url(#v2paint)" stroke="#121310" stroke-width="1.2"></rect>'
            '<rect x="44" y="26" width="104" height="22" fill="url(#v3pleat)" stroke="#2b2a24" stroke-width="0.8"></rect>'
            '<rect x="44" y="26" width="104" height="22" fill="url(#v2heatV)" opacity="0.35"></rect>'
            + ''.join(f'<rect x="{x}" y="18" width="6" height="38" rx="1.5" fill="url(#v2steel)" stroke="#111" stroke-width="0.6"></rect>' for x in (40, 150))
            + '<rect x="156" y="30" width="30" height="14" fill="#1c1d1b"></rect>'
            + ''.join(f'<rect x="{x}" y="54" width="8" height="20" fill="#2b2d29" stroke="#0f100f" stroke-width="0.6"></rect>' for x in (60, 120)))
    duct = (cap + '<rect x="168" y="0" width="30" height="58" fill="url(#v2steel)" stroke="#121312" stroke-width="1"></rect>'
            + ''.join(f'<rect x="166" y="{y}" width="34" height="3" rx="1.4" fill="#4c4f4b" stroke="#1b1c1a" stroke-width="0.5"></rect>' for y in range(26, 44, 3))
            + '<rect x="164" y="0" width="38" height="6" fill="url(#v2steel)" stroke="#121312" stroke-width="0.8"></rect>'
            + '<rect x="198" y="40" width="22" height="18" rx="2" fill="url(#v2paintD)" stroke="#121310" stroke-width="0.9"></rect>')
    return V('top', 0, sil) + V('top', 1, filt) + V('top', 2, duct) + V('top', 3, cap)

def hots():
    core = G.core().replace('<path d="M332 120 l7 -12 l7 12 z" fill="#c99a25" stroke="#1d1a10" stroke-width="0.8"></path><text x="339" y="119" font-family="Impact,sans-serif" font-size="8" fill="#1d1a10" text-anchor="middle">!</text>', '')
    blanket = ('<g clip-path="url(#v3hot)"><rect x="247" y="92" width="110" height="128" fill="url(#v3quilt)"></rect>'
               '<rect x="247" y="92" width="110" height="128" fill="url(#v2heatV)" opacity="0.8"></rect></g>'
               '<rect x="247" y="92" width="110" height="128" rx="10" fill="none" stroke="#2a2925" stroke-width="1.4"></rect>'
               + ''.join(f'<rect x="{x}" y="90" width="5" height="132" fill="#3c3a34" stroke="#181713" stroke-width="0.6"></rect><rect x="{x}" y="150" width="5" height="6" fill="#9a968a"></rect>' for x in (262, 300, 336))
               + '<circle cx="284" cy="152" r="11" fill="url(#v2steel)" stroke="#111" stroke-width="1.1"></circle><circle cx="284" cy="152" r="7" fill="#170d06"></circle>')
    louvres = ''.join(f'<rect x="258" y="{y}" width="88" height="3" fill="#1c1e1a"></rect><rect x="258" y="{y+3}" width="88" height="1" fill="#ffffff" opacity="0.15"></rect>' for y in range(108, 210, 8) if not 138 <= y <= 166)
    cover = ('<rect x="247" y="92" width="110" height="128" rx="8" fill="url(#v2paint)" stroke="#121310" stroke-width="1.6"></rect>'
             '<rect x="250" y="95" width="104" height="122" rx="6" fill="none" stroke="#ffffff" stroke-width="0.8" opacity="0.25"></rect>'
             + louvres + ''.join(rivet(x, y) for x in (252, 352) for y in range(100, 216, 14))
             + '<circle cx="284" cy="152" r="11" fill="url(#v2steel)" stroke="#111" stroke-width="1.1"></circle><circle cx="284" cy="152" r="7" fill="#170d06"></circle>')
    return V('hot', 0, core) + V('hot', 1, core + blanket) + V('hot', 2, core + cover)

def exhausts():
    e0 = G.exhaust()
    elbow = '<path d="M360 114 H372 Q394 114 394 92 V60 H426 V92 Q426 146 372 146 V200 H360 Z" fill="url(#v2heat)" stroke="#111" stroke-width="1.3"></path><path d="M360 114 H372 Q394 114 394 92 V60 H426 V92 Q426 146 372 146 V200 H360 Z" fill="url(#v2heatV)" opacity="0.6"></path>'
    e1 = (elbow + '<path d="M390 60 L386 46 H434 L430 60 Z" fill="url(#v2steel)" stroke="#111" stroke-width="1"></path><ellipse cx="410" cy="46.5" rx="22" ry="2.6" fill="#151514"></ellipse>'
          + '<rect x="388" y="88" width="44" height="4" rx="1.5" fill="url(#v2steel)" stroke="#111" stroke-width="0.6"></rect>')
    e2 = (elbow.replace('V60 H426 V92', 'V0 H426 V92') + '<rect x="388" y="0" width="44" height="4" fill="url(#v2steel)" stroke="#111" stroke-width="0.8"></rect>'
          + ''.join(f'<rect x="390" y="{y}" width="40" height="3" rx="1.4" fill="#4c4f4b" stroke="#1b1c1a" stroke-width="0.5"></rect>' for y in range(20, 40, 3))
          + '<rect x="388" y="60" width="44" height="4" rx="1.5" fill="url(#v2steel)" stroke="#111" stroke-width="0.6"></rect>')
    e3 = ('<path d="M360 114 H448 V146 H372 V200 H360 Z" fill="url(#v2heat)" stroke="#111" stroke-width="1.3"></path><path d="M360 114 H448 V146 H372 V200 H360 Z" fill="url(#v2heatV)" opacity="0.6"></path>'
          + ''.join(f'<rect x="{x}" y="110" width="5" height="40" rx="1.5" fill="url(#v2steel)" stroke="#111" stroke-width="0.6"></rect>' for x in (392, 430))
          + '<rect x="404" y="116" width="22" height="28" fill="url(#v2perf)" opacity="0.9"></rect>')
    return V('exhaust', 0, e0) + V('exhaust', 1, e1) + V('exhaust', 2, e2) + V('exhaust', 3, e3)

def unders():
    u0 = G.under().replace("<path d=\"M300 222 l3 -2 l-1 3 l3 -1\" stroke=\"#1d1a10\" stroke-width=\"0.8\" fill=\"none\"></path>", '')
    cab = ('<rect x="216" y="206" width="132" height="48" rx="4" fill="url(#v2paint)" stroke="#121310" stroke-width="1.4"></rect>'
           '<rect x="218" y="208" width="128" height="2" fill="#ffffff" opacity="0.25"></rect>'
           + ''.join(f'<rect x="{x}" y="214" width="3" height="32" fill="#1c1e1a"></rect>' for x in range(226, 290, 6))
           + '<rect x="296" y="212" width="44" height="36" rx="2" fill="none" stroke="#121310" stroke-width="1"></rect><rect x="330" y="226" width="6" height="10" rx="1" fill="url(#v2steel)"></rect>'
           + ''.join(rivet(x, y) for x in (220, 344) for y in (212, 248)))
    oil = '<rect x="352" y="206" width="30" height="46" rx="5" fill="url(#v2paint)" stroke="#111" stroke-width="1"></rect><rect x="363" y="212" width="8" height="32" rx="2" fill="#0d0d0c"></rect><rect x="364" y="224" width="6" height="19" fill="#b5741c" opacity="0.85"></rect><rect x="359" y="200" width="16" height="7" rx="2" fill="url(#v2steel)" stroke="#111" stroke-width="0.7"></rect>'
    cables = ''.join(f'<path d="M{x} 254 C{x} 258 {x-4+i*4} 260 {x-2+i*5} 262" stroke="#0d0d0c" stroke-width="4" fill="none"></path>' for i, x in enumerate((304, 314, 324)))
    return V('under', 0, u0) + V('under', 1, cab + oil + cables)

def lamps3(x0, y0, dx):
    s = ''
    for i, (lv, gv) in enumerate((('lampB', 'glowB'), ('lampG', 'glowG'), ('lampF', 'glowF'))):
        x = x0 + i * dx
        s += (f'<circle cx="{x}" cy="{y0}" r="6" fill="{{{{{lv}}}}}" opacity="{{{{{gv}}}}}" filter="url(#v2soft)"></circle>'
              f'<circle cx="{x}" cy="{y0}" r="4.2" fill="#191a17"></circle><circle cx="{x}" cy="{y0}" r="3.1" fill="{{{{{lv}}}}}"></circle><circle cx="{x}" cy="{y0}" r="3.1" fill="url(#v2lamp)"></circle>')
    return s

def panels():
    p0 = G.panel()
    box = ('<rect x="380" y="152" width="56" height="40" rx="3" fill="#1d201b" stroke="#0d0e0c" stroke-width="1.2"></rect>'
           '<rect x="382" y="154" width="52" height="36" rx="2" fill="url(#v2paintD)"></rect>')
    def dial(cx, cy, label, ang):
        ticks = ''.join(f'<line x1="{f(cx+7*math.cos(math.radians(a)))}" y1="{f(cy+7*math.sin(math.radians(a)))}" x2="{f(cx+8.6*math.cos(math.radians(a)))}" y2="{f(cy+8.6*math.sin(math.radians(a)))}" stroke="#d8d4c2" stroke-width="0.6"></line>' for a in range(135, 406, 34))
        return (f'<circle cx="{cx}" cy="{cy}" r="10.5" fill="url(#v2steel)"></circle><circle cx="{cx}" cy="{cy}" r="9.2" fill="#0d0e0c"></circle>' + ticks
                + f'<path d="M{cx+5.2} {cy+6} A8 8 0 0 0 {cx+8} {cy+1.5}" stroke="#d24a3a" stroke-width="1.4" fill="none"></path>'
                + f'<g transform="rotate({{{{{ang}}}}} {cx} {cy})"><line x1="{cx}" y1="{cy}" x2="{cx-6.5}" y2="{cy}" stroke="#f0ebd8" stroke-width="1.1"></line></g><circle cx="{cx}" cy="{cy}" r="1.3" fill="#888"></circle>'
                + f'<text x="{cx}" y="{cy+6.5}" font-family="\'Share Tech Mono\',monospace" font-size="3.6" fill="#d8d4c2" text-anchor="middle">{label}</text>')
    p1 = box + dial(395, 167, 'N', 'nAng') + dial(421, 167, 'EGT', 'eAng') + lamps3(392, 184, 14)
    # small box in the clear gap right of the scroll's outlet (x 186-212, y 100-120)
    small = ''.join(f'<circle cx="{x}" cy="115.5" r="2.6" fill="{{{{{lv}}}}}" opacity="{{{{{gv}}}}}" filter="url(#v2soft)"></circle>'
                    f'<circle cx="{x}" cy="115.5" r="2" fill="#191a17"></circle><circle cx="{x}" cy="115.5" r="1.5" fill="{{{{{lv}}}}}"></circle>'
                    for x, (lv, gv) in zip((193, 199, 205), (('lampB', 'glowB'), ('lampG', 'glowG'), ('lampF', 'glowF'))))
    on_house = ('<rect x="186" y="100" width="25" height="20" rx="1.5" fill="#1d201b" stroke="#0d0e0c" stroke-width="0.9"></rect>'
                '<rect x="187.5" y="101.5" width="22" height="17" rx="1" fill="url(#v2paintD)"></rect>'
                '<rect x="189" y="103" width="19" height="8" rx="0.8" fill="#070908" stroke="#3c4038" stroke-width="0.5"></rect>'
                '<text x="206.5" y="109.5" font-family="\'Share Tech Mono\',monospace" font-size="6.5" fill="#5be08a" text-anchor="end">{{nTxt}}</text>' + small)
    return V('panel', 0, p0) + V('panel', 1, p1) + V('panel', 2, on_house) + V('panel', 3, '')

def feedline(ex, ey):
    # braided fuel line: fuel control unit inlet (268, 210) -> along the gearbox top -> down the gap between gearbox (348)
    # and oil tank (352) -> under the oil tank -> a fitting on the rack / tank at (ex, ey)
    d = f'M270 210 H340 C347 210 350 212 350 218 V250 C350 256 354 257 360 257 H{ex-8} C{ex-3} 257 {ex-3} {ey+2} {ex} {ey}'
    return (f'<path d="{d}" stroke="#0e0f0d" stroke-width="3.6" fill="none"></path><path d="{d}" stroke="url(#v2braid)" stroke-width="2.6" fill="none"></path>'
            '<rect x="266" y="207" width="6" height="6" rx="1" fill="url(#v2steel)" stroke="#111" stroke-width="0.6"></rect>'
            f'<rect x="{ex-3}" y="{ey-3}" width="6" height="6" rx="1" fill="url(#v2steel)" stroke="#111" stroke-width="0.6"></rect>')

def fuels():
    # the rack and the tank stand on the skid (y 262)
    rack = ('<rect x="388" y="198" width="50" height="64" rx="2" fill="#1b1d1a" stroke="#0d0e0c" stroke-width="1.2"></rect>'
            '<rect x="390" y="255" width="46" height="5" fill="#2b2d29"></rect>'
            '<rect x="391" y="201" width="44" height="52" fill="#262824"></rect>')
    for k in range(6):
        col, row = k % 3, k // 3
        x, y = 395 + col * 13.5, 204 + row * 25
        rack += (f'<g opacity="{{{{fb.b{k}}}}}"><rect x="{x+3}" y="{y}" width="5" height="4" fill="#8a8f93"></rect>'
                 f'<rect x="{x}" y="{y+4}" width="11" height="18" rx="2.5" fill="{{{{fuelCol}}}}"></rect><rect x="{x+2}" y="{y+9}" width="7" height="7" fill="#e6e2d4" opacity="0.7"></rect>'
                 f'<rect x="{x+1}" y="{y+5}" width="2" height="15" fill="#fff" opacity="0.3"></rect></g>')
    rack += (''.join(f'<line x1="391" y1="{y}" x2="435" y2="{y}" stroke="#4b4e48" stroke-width="1.6"></line>' for y in (202, 227, 252))
             + ''.join(f'<line x1="{x}" y1="201" x2="{x}" y2="253" stroke="#4b4e48" stroke-width="1.2"></line>' for x in (391, 435))
             + '<rect x="398" y="244" width="30" height="9" rx="1" fill="#070908"></rect><text x="413" y="251" font-family="\'Share Tech Mono\',monospace" font-size="7" fill="#e6e2d4" text-anchor="middle">{{count}}</text>'
             + feedline(391, 250))
    tank = (''.join(f'<rect x="{x}" y="250" width="7" height="12" fill="url(#v2steel)" stroke="#111" stroke-width="0.6"></rect>' for x in (396, 423))
            + '<rect x="392" y="198" width="42" height="58" rx="10" fill="url(#v2steel)" stroke="#111" stroke-width="1.2"></rect>'
            '<rect x="392" y="198" width="42" height="58" rx="10" fill="url(#v2paint)" opacity="0.75"></rect>'
            '<rect x="420" y="204" width="7" height="46" rx="2" fill="#0d0d0c"></rect>'
            '<rect x="421" y="{{fuelY}}" width="5" height="{{fuelH}}" fill="{{fuelCol}}" opacity="0.9"></rect>'
            '<rect x="402" y="193" width="14" height="6" rx="2" fill="url(#v2steel)" stroke="#111" stroke-width="0.7"></rect>'
            + stencil(396, 226, 'FUEL', 6, -90, 0.75) + feedline(393, 244))
    return V('fuel', 0, '') + V('fuel', 1, rack) + V('fuel', 2, tank)

def bases():
    b0 = G.skid()
    # a steel base rail carries the machine, the rack / tank and the panel pedestal; rubber feet under the rail
    feet = ('<rect x="10" y="262" width="428" height="6" fill="url(#v2steel)" stroke="#111" stroke-width="0.8"></rect>' + ''.join(bolt(x, 265, 1.3) for x in range(24, 432, 34))) + ''.join(f'<rect x="{x-14}" y="268" width="28" height="4" fill="url(#v2steel)" stroke="#111" stroke-width="0.7"></rect><path d="M{x-12} 272 H{x+12} L{x+16} 292 H{x-16} Z" fill="url(#v2rubber)" stroke="#0a0a09" stroke-width="0.7"></path><rect x="{x-18}" y="292" width="36" height="5" rx="1" fill="#1e1e1c"></rect>' for x in (40, 160, 290, 414))
    plinth = ('<rect x="8" y="262" width="432" height="7" fill="url(#v2steel)" stroke="#111" stroke-width="0.9"></rect>' + ''.join(bolt(x, 265.5, 1.6) for x in range(20, 436, 30))
              + '<rect x="12" y="269" width="424" height="29" fill="#6a675e" stroke="#2a2925" stroke-width="1"></rect>'
              + '<rect x="12" y="269" width="424" height="29" fill="#000" filter="url(#v2grime)" opacity="0.5"></rect>'
              + '<rect x="12" y="290" width="424" height="8" fill="url(#v2hz)" opacity="0.8"></rect>')
    return V('base', 0, b0) + V('base', 1, feet) + V('base', 2, plinth)

def decals():
    ring = f'<circle cx="{CX}" cy="{CY}" r="80" fill="none" stroke="url(#v2hz)" stroke-width="5" opacity="0.8"></circle>'
    sten = G.labels().replace('<rect x="298" y="220" width="12" height="8" fill="#c99a25"></rect><path d="M300 222 l3 -2 l-1 3 l3 -1" stroke="#1d1a10" stroke-width="0.8" fill="none"></path>', '').replace(stencil(66, 34, 'BLEED SILENCER', 5, 0, 0.6, '#2b2a25'), '')
    assert 'BLEED' not in sten
    def tri(x, y): return (f'<path d="M{x} {y} l7 -12 l7 12 z" fill="#c99a25" stroke="#1d1a10" stroke-width="0.8"></path>'
                           f'<text x="{x+7}" y="{y-1}" font-family="Impact,sans-serif" font-size="8" fill="#1d1a10" text-anchor="middle">!</text>')
    # the warning triangle sits on a flat spot of each hot-section design: bare flange, between two blanket straps,
    # the solid band of the louvred cover (louvres skip y 136-172) left of the flame port
    signs = (V('hot', 0, tri(332, 120)) + V('hot', 1, tri(314, 120)) + V('hot', 2, tri(258, 159)) +
             '<rect x="298" y="220" width="12" height="8" fill="#c99a25"></rect><path d="M300 222 l3 -2 l-1 3 l3 -1" stroke="#1d1a10" stroke-width="0.8" fill="none"></path>'
             '')
    return ring, sten, signs

def plates():
    # every text, plate and sign sits over the wear layer and outside the edge detection, so rust never covers it
    ring, sten, signs = decals()
    return (V('stencils', 0, sten + V('top', 0, stencil(66, 34, 'BLEED SILENCER', 5, 0, 0.6, '#2b2a25')) + V('top', 1, stencil(62, 53, 'AIR FILTER', 4.2, 0, 0.8, '#2b2a25')))
            + V('hot', 1, '<rect x="310" y="196" width="22" height="12" fill="#c8c2a8" stroke="#3a372e" stroke-width="0.6"></rect>' + stencil(312, 205, 'INSUL', 5, 0, 0.8, '#2b2a25')) + V('hot', 2, '<rect x="300" y="144" width="40" height="16" rx="1.5" fill="#1d1c18"></rect>' + stencil(304, 156, 'HOT', 11, 0, 0.95, '#d9a72a')) + V('signs', 0, signs))

def svg():
    ring, sten, signs = decals()
    body = (G.housing() + V('ring', 0, ring) + volutes() + intake_static() + tops() + hots() + exhausts() + unders()
            + V('panel', 0, G.stand()) + V('panel', 1, G.stand()))
    grime = G.wear_layers('{{w.n}}')
    soot = ('<g opacity="{{w.soot}}" pointer-events="none" mask="url(#v2bodyMask)"><ellipse cx="330" cy="200" rx="50" ry="26" fill="url(#v3soot)"></ellipse>'
            '<ellipse cx="70" cy="230" rx="40" ry="18" fill="url(#v3soot)"></ellipse><path d="M190 120 l6 4 l-3 8 l7 6" stroke="#0b0b0a" stroke-width="1.4" fill="none"></path><path d="M40 190 l10 2 l4 7" stroke="#0b0b0a" stroke-width="1.2" fill="none"></path></g>')
    machine = ('<g id="v2body">' + mount(60, 248) + mount(180, 248) + mount(260, 248) + mount(380, 248) + body
               + G.drips(False) + '</g>' + grime + soot + plates())
    dyn = (intake_dyn() + panels() + fuels()
           + '<circle cx="284" cy="152" r="7" fill="url(#v2glow)" opacity="{{flame}}"></circle><circle cx="281.5" cy="149.5" r="2.2" fill="#fff" opacity="0.35"></circle>'
           + '<ellipse cx="320" cy="156" rx="64" ry="56" fill="url(#v2glow)" opacity="{{hotCore}}" style="mix-blend-mode:screen"></ellipse>'
           + V('exhaust', 0, '<rect x="390" y="30" width="40" height="80" fill="url(#v2glow)" opacity="{{hot}}" style="mix-blend-mode:screen"></rect>')
           + V('exhaust', 1, '<rect x="392" y="50" width="36" height="60" fill="url(#v2glow)" opacity="{{hot}}" style="mix-blend-mode:screen"></rect>')
           + V('exhaust', 3, '<rect x="380" y="116" width="68" height="28" fill="url(#v2glow)" opacity="{{hot}}" style="mix-blend-mode:screen"></rect>'))
    mask = '<filter id="v2white"'
    smoke = G.smoke()
    smoke1 = smoke.replace('cy="10"', 'cy="38"').replace('cy="8"', 'cy="36"')
    # shading (tweakable): mottled dirt and light from the top over the machine, then a grade of the whole sprite
    look = ('<rect x="0" y="0" width="448" height="300" filter="url(#v3mottle)" opacity="{{sh.mot}}" mask="url(#v2bodyMask)" pointer-events="none"></rect>'
            '<rect x="0" y="0" width="448" height="300" fill="url(#v3top)" opacity="{{sh.top}}" mask="url(#v2bodyMask)" pointer-events="none"></rect>')
    out = ('<svg viewBox="0 0 448 300">' + defs() + '<g id="v3all"><g filter="url(#v3grade)" style="--ol:{{sh.ol}}">' + bases()
           + V('exhaust', 0, smoke) + V('exhaust', 1, smoke1) + machine + look + dyn + '</g></g></svg>')
    # outline strokes (a filled shape with a thin dark stroke) get class "ol": their opacity follows the Outlines slider
    def mark(m):
        t = m.group(0)
        sw = re.search(r'stroke-width="([\d.]+)"', t); fl = re.search(r' fill="([^"]+)"', t)
        if 'class=' in t or not sw or not fl or fl.group(1) == 'none' or float(sw.group(1)) > 1.8: return t
        return t.replace(' ', ' class="ol" ', 1)
    out = re.sub(r'<(?:path|rect|circle|ellipse)\b[^>]*stroke="#[0-3][0-9a-f]{2,5}"[^>]*>', mark, out)
    return out

if __name__ == '__main__':
    here = os.path.dirname(os.path.abspath(__file__))
    s = svg()
    open(os.path.join(here, 'apu3.svg.txt'), 'w').write(s)
    json.dump([{'key': k, 'name': n, 'opts': o, 'def': d} for k, n, o, d in PARTS], open(os.path.join(here, 'apu3_parts.json'), 'w'), ensure_ascii=False)
    json.dump({'paints': PAINTS, 'wear': WEAR}, open(os.path.join(here, 'apu3_looks.json'), 'w'))
    holes = sorted(set(re.findall(r'\{\{([\w.]+)\}\}', s)))
    print(len(s), holes)
