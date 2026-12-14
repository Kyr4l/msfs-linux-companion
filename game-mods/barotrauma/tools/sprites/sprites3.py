# Sprites v3: shaded like the vanilla command devices (stained off-white paint, bevels, recessed glass, metal knobs, cables).
MONO="font-family=\"'Share Tech Mono',monospace\""
SANS="font-family=\"'Barlow Condensed',sans-serif\""
def defs(p):
    return f'''<defs>
<linearGradient id="{p}body" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#dcd8cb"></stop><stop offset="0.55" stop-color="#c3bfb1"></stop><stop offset="1" stop-color="#a29e90"></stop></linearGradient>
<linearGradient id="{p}rim" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#1c1d1b"></stop><stop offset="1" stop-color="#5d5d57"></stop></linearGradient>
<linearGradient id="{p}glass" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#050706"></stop><stop offset="0.35" stop-color="#121715"></stop><stop offset="1" stop-color="#1b2220"></stop></linearGradient>
<linearGradient id="{p}refl" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#ffffff" stop-opacity="0.10"></stop><stop offset="0.45" stop-color="#ffffff" stop-opacity="0.02"></stop><stop offset="0.46" stop-color="#ffffff" stop-opacity="0"></stop></linearGradient>
<radialGradient id="{p}knob" cx="0.38" cy="0.32" r="0.75"><stop offset="0" stop-color="#8d908a"></stop><stop offset="0.5" stop-color="#4a4d48"></stop><stop offset="1" stop-color="#1c1e1c"></stop></radialGradient>
<radialGradient id="{p}cap" cx="0.4" cy="0.35" r="0.7"><stop offset="0" stop-color="#6e716b"></stop><stop offset="1" stop-color="#262825"></stop></radialGradient>
<radialGradient id="{p}screw" cx="0.35" cy="0.3" r="0.8"><stop offset="0" stop-color="#bdb9ad"></stop><stop offset="1" stop-color="#55534b"></stop></radialGradient>
<radialGradient id="{p}lens" cx="0.4" cy="0.35" r="0.7"><stop offset="0" stop-color="#ffffff" stop-opacity="0.75"></stop><stop offset="0.25" stop-color="#ffffff" stop-opacity="0.15"></stop><stop offset="1" stop-color="#000000" stop-opacity="0.45"></stop></radialGradient>
<linearGradient id="{p}bezel" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#3a3b37"></stop><stop offset="1" stop-color="#9a978b"></stop></linearGradient>
<linearGradient id="{p}plate" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#8f8b7d"></stop><stop offset="1" stop-color="#b3afa1"></stop></linearGradient>
<pattern id="{p}hz" width="9" height="9" patternUnits="userSpaceOnUse" patternTransform="rotate(45)"><rect width="4.5" height="9" fill="#d9a72a"></rect><rect x="4.5" width="4.5" height="9" fill="#2a2823"></rect></pattern>
<filter id="{p}stain" x="0" y="0" width="100%" height="100%"><feTurbulence type="fractalNoise" baseFrequency="0.045" numOctaves="4" seed="11"></feTurbulence><feColorMatrix type="matrix" values="0 0 0 0 0.36  0 0 0 0 0.33  0 0 0 0 0.27  0 0 0 -2.2 1.25"></feColorMatrix><feComposite in2="SourceGraphic" operator="in"></feComposite></filter>
<filter id="{p}grain" x="0" y="0" width="100%" height="100%"><feTurbulence type="fractalNoise" baseFrequency="0.9" numOctaves="2" seed="3"></feTurbulence><feColorMatrix type="matrix" values="0 0 0 0 0.2  0 0 0 0 0.2  0 0 0 0 0.18  0 0 0 -1.4 0.9"></feColorMatrix><feComposite in2="SourceGraphic" operator="in"></feComposite></filter>
<filter id="{p}drop" x="-10%" y="-10%" width="120%" height="130%"><feDropShadow dx="0" dy="1.6" stdDeviation="1.3" flood-color="#000000" flood-opacity="0.55"></feDropShadow></filter>
<filter id="{p}soft" x="-50%" y="-50%" width="200%" height="200%"><feGaussianBlur stdDeviation="1.1"></feGaussianBlur></filter>
</defs>'''
def shell(p,x,y,w,h,r):
    # body with gradient, stains, grain, bevel highlight and shade, dark outline
    return (f'<g filter="url(#{p}drop)"><rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="url(#{p}body)" stroke="#33322d" stroke-width="1.6"></rect></g>'
            f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="#000" filter="url(#{p}stain)" opacity="0.6"></rect>'
            f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="#000" filter="url(#{p}grain)" opacity="0.18"></rect>'
            f'<path d="M{x+r} {y+1.6} H{x+w-r} M{x+1.6} {y+r} V{y+h-r}" stroke="#f3f0e6" stroke-width="1.2" opacity="0.7" fill="none"></path>'
            f'<path d="M{x+r} {y+h-1.6} H{x+w-r} M{x+w-1.6} {y+r} V{y+h-r}" stroke="#5e5b51" stroke-width="1.4" opacity="0.8" fill="none"></path>')
def screw(p,x,y): return f'<circle cx="{x}" cy="{y+0.6}" r="2.6" fill="#000" opacity="0.35" filter="url(#{p}soft)"></circle><circle cx="{x}" cy="{y}" r="2.2" fill="url(#{p}screw)" stroke="#3c3a34" stroke-width="0.6"></circle><line x1="{x-1.4}" y1="{y-0.8}" x2="{x+1.4}" y2="{y+0.8}" stroke="#3c3a34" stroke-width="0.7"></line>'
def window(p,x,y,w,h):
    return (f'<rect x="{x-3}" y="{y-3}" width="{w+6}" height="{h+6}" rx="3" fill="url(#{p}bezel)"></rect>'
            f'<rect x="{x-1.2}" y="{y-1.2}" width="{w+2.4}" height="{h+2.4}" rx="2" fill="url(#{p}rim)"></rect>'
            f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="1.4" fill="url(#{p}glass)"></rect>')
def glassover(p,x,y,w,h): return f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="1.4" fill="url(#{p}refl)"></rect><rect x="{x}" y="{y}" width="{w}" height="3" fill="#000" opacity="0.35"></rect>'
def knob(p,x,y,r=8.5):
    return (f'<circle cx="{x+0.8}" cy="{y+2}" r="{r+1}" fill="#000" opacity="0.45" filter="url(#{p}soft)"></circle>'
            f'<circle cx="{x}" cy="{y}" r="{r+1.4}" fill="#2a2b28"></circle>'
            f'<circle cx="{x}" cy="{y}" r="{r}" fill="url(#{p}knob)"></circle>'
            f'<circle cx="{x}" cy="{y}" r="{r-0.6}" fill="none" stroke="#151614" stroke-width="1.2" stroke-dasharray="0.9 1.3" opacity="0.8"></circle>'
            f'<circle cx="{x}" cy="{y}" r="{r*0.58}" fill="url(#{p}cap)"></circle>'
            f'<line x1="{x}" y1="{y-r*0.15}" x2="{x}" y2="{y-r+1.2}" stroke="#e8e4d6" stroke-width="1.5" stroke-linecap="round"></line>')
def lamp(p,cx,cy,r,lv,gv):
    return (f'<circle cx="{cx}" cy="{cy}" r="{min(r*2.4,r+7)}" fill="{{{{{lv}}}}}" opacity="{{{{{gv}}}}}" filter="url(#{p}soft)"></circle>'
            f'<circle cx="{cx}" cy="{cy}" r="{r+2.4}" fill="url(#{p}bezel)"></circle><circle cx="{cx}" cy="{cy}" r="{r+1}" fill="#1d1e1b"></circle>'
            f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="{{{{{lv}}}}}"></circle><circle cx="{cx}" cy="{cy}" r="{r}" fill="url(#{p}lens)"></circle>')
def label(p,x,y,w,h,text,anchor='start'):
    tx = x+5 if anchor=='start' else x+w/2
    return (f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="1" fill="url(#{p}plate)" stroke="#4a473f" stroke-width="0.6"></rect>'
            f'<text x="{tx}" y="{y+h-3.2+0.6}" {MONO} font-size="7" fill="#e6e2d4" opacity="0.6" text-anchor="{anchor}">{text}</text>'
            f'<text x="{tx}" y="{y+h-3.2}" {MONO} font-size="7" fill="#26241f" text-anchor="{anchor}">{text}</text>')
def stamp(x,y,text,size=7.5): return f'<text x="{x}" y="{y+0.6}" {MONO} font-size="{size}" fill="#f1eee4" opacity="0.55" text-anchor="middle">{text}</text><text x="{x}" y="{y}" {MONO} font-size="{size}" fill="#3a3832" text-anchor="middle">{text}</text>'
def hazard(p,x,y,w,h):
    return (f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="2" fill="url(#{p}hz)"></rect>'
            f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="2" fill="#000" filter="url(#{p}stain)" opacity="0.5"></rect>'
            f'<rect x="{x}" y="{y}" width="{w}" height="1.4" fill="#000" opacity="0.4"></rect>'
            f'<path d="M{x+30} {y+2} l14 4 M{x+w*0.6} {y+1} l9 6 M{x+w*0.8} {y+3} l12 2" stroke="#e9e3cf" stroke-width="0.7" opacity="0.45"></path>')
def vents(x,y,n,w):
    return ''.join(f'<line x1="{x}" y1="{y+i*3.2}" x2="{x+w}" y2="{y+i*3.2}" stroke="#2f2e29" stroke-width="1.3"></line><line x1="{x}" y1="{y+i*3.2+1.1}" x2="{x+w}" y2="{y+i*3.2+1.1}" stroke="#ece8dc" stroke-width="0.6" opacity="0.6"></line>' for i in range(n))
def cables(x0,y0,n,span,drop):
    s=''
    for i in range(n):
        x=x0+i*span/(max(n-1,1)); d=f'M{x:.1f} {y0} C{x-7:.1f} {y0+drop*0.9} {x+12:.1f} {y0+drop} {x+5+i*2:.1f} {y0+drop+5}'
        s+=(f'<path d="{d}" stroke="#141514" stroke-width="3.6" fill="none" stroke-linecap="round"></path>'
            f'<path d="{d}" stroke="#4b4f50" stroke-width="2.2" fill="none" stroke-linecap="round"></path>'
            f'<path d="{d}" stroke="#9aa0a0" stroke-width="0.7" fill="none" stroke-linecap="round" opacity="0.6" transform="translate(-0.6,-0.4)"></path>')
    return s
def gland(p,x,y,w): return f'<rect x="{x}" y="{y}" width="{w}" height="8" rx="2" fill="#3b3a35" stroke="#1d1d1a" stroke-width="0.8"></rect><rect x="{x+1}" y="{y+1}" width="{w-2}" height="2" rx="1" fill="#77756b" opacity="0.7"></rect>'
def fcu(p,lampv='lamp',glowv='glow',vals=('dSpd','dHdg','dAlt','dVs'),textcol='{{dCol}}'):
    cells=[43,101,159,217]
    labs=''.join(stamp(x,30,l) for x,l in zip(cells,['SPD','HDG','ALT','V/S']))
    txt=''.join(f'<text x="{x}" y="49" {SANS} font-weight="600" font-size="15" fill="{textcol}" text-anchor="middle">{{{{{v}}}}}</text>' for x,v in zip(cells,vals))
    seps=''.join(f'<line x1="{x}" y1="36" x2="{x}" y2="54" stroke="#2a312e" stroke-width="0.8"></line>' for x in (72,130,188))
    return ('<svg viewBox="0 0 260 128">'+defs(p)+cables(108,102,5,44,18)+gland(p,102,98,56)+
            shell(p,4,6,252,96,5)+hazard(p,9,10,242,9)+labs+
            window(p,13,35,234,20)+seps+txt+glassover(p,13,35,234,20)+
            ''.join(knob(p,x,72) for x in cells)+
            label(p,14,85,62,11,'FCU')+vents(96,87,3,60)+lamp(p,238,90,5,lampv,glowv)+
            ''.join(screw(p,x,y) for x,y in [(9,26),(251,26),(9,96),(251,96)])+'</svg>')
def mcdu(p,lampv='lamp',glowv='glow',text='mText'):
    return ('<svg viewBox="0 0 100 152">'+defs(p)+cables(36,120,3,26,20)+gland(p,31,116,38)+
            shell(p,6,6,88,112,6)+hazard(p,10,10,80,9)+
            f'<circle cx="50" cy="44" r="22" fill="#000" opacity="0.18" filter="url(#{p}soft)"></circle>'+lamp(p,50,42,15,lampv,glowv)+
            window(p,15,71,70,15)+f'<text x="50" y="82.6" {SANS} font-weight="600" font-size="10.5" fill="#f0a830" text-anchor="middle">{{{{{text}}}}}</text>'+glassover(p,15,71,70,15)+
            label(p,22,95,56,11,'MCDU','middle')+vents(26,108,2,48)+
            ''.join(screw(p,x,y) for x,y in [(12,24),(88,24),(12,112),(88,112)])+'</svg>')
def remote(p,lampv='rLamp',glowv='rGlow',text='rText'):
    # handheld remote: rugged body, small screen, big rocker, lamp, wrist cord
    return ('<svg viewBox="0 0 70 130">'+defs(p)+
            '<path d="M35 118 C30 126 22 127 18 122 C15 118 20 112 26 114" stroke="#141514" stroke-width="2.6" fill="none"></path><path d="M35 118 C30 126 22 127 18 122 C15 118 20 112 26 114" stroke="#b0632e" stroke-width="1.4" fill="none"></path>'+
            shell(p,10,8,50,110,9)+
            f'<rect x="10" y="88" width="50" height="30" rx="9" fill="#2c2e2b" opacity="0.85"></rect><rect x="10" y="88" width="50" height="30" rx="9" fill="#000" filter="url(#{p}grain)" opacity="0.3"></rect>'
            f'<path d="M14 92 H56" stroke="#5c5f5a" stroke-width="0.8"></path>'+
            ''.join(f'<line x1="{x}" y1="96" x2="{x}" y2="113" stroke="#1a1b19" stroke-width="2"></line>' for x in (20,26,32,38,44,50))+
            f'<rect x="28" y="2" width="14" height="9" rx="2" fill="#3b3a35" stroke="#1d1d1a" stroke-width="0.8"></rect>'+
            window(p,17,18,36,14)+f'<text x="35" y="28.6" {SANS} font-weight="600" font-size="9" fill="#f0a830" text-anchor="middle">{{{{{text}}}}}</text>'+glassover(p,17,18,36,14)+
            f'<rect x="21" y="44" width="28" height="30" rx="5" fill="url(#{p}bezel)"></rect><rect x="23" y="46" width="24" height="26" rx="4" fill="url(#{p}knob)"></rect>'
            f'<line x1="27" y1="59" x2="43" y2="59" stroke="#151614" stroke-width="1"></line>'+stamp(35,54,'ON',6)+stamp(35,69,'OFF',6)+
            lamp(p,35,81,3.2,lampv,glowv)+
            ''.join(screw(p,x,y) for x,y in [(16,14),(54,14)])+'</svg>')
def sized(svg,w,h,label): return svg.replace('<svg ',f'<svg width="{w:.0f}" height="{h:.0f}" role="img" aria-label="{label}" ',1)
def placed(svg,x,y,w,h): return svg.replace('<svg ',f'<svg x="{x:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}" ',1)
def terminal():
    return ('<rect x="18" y="40" width="192" height="104" rx="4" fill="#bdb9ab" stroke="#3a3832" stroke-width="2"></rect>'
          '<rect x="28" y="50" width="112" height="76" rx="2" fill="#1d2321"></rect><rect x="148" y="50" width="52" height="40" rx="2" fill="#1d2321"></rect>'
          '<rect x="34" y="150" width="160" height="24" rx="3" fill="#a8a495" stroke="#3a3832" stroke-width="2"></rect>'
          '<text x="114" y="166" font-family="Inter,sans-serif" font-size="11" fill="#2a2925" text-anchor="middle">nav terminal</text>')
def speaker(p,lampv='sLamp',glowv='sGlow'):
    # wall speaker: shaded box, recessed round grille with holes, cone shadow, small lamp, cable
    holes=''
    import math
    for ring,n in ((0,1),(6,8),(12,14),(18,20),(23,24)):
        for k in range(n):
            a=2*math.pi*k/n; x=45+ring*math.cos(a); y=52+ring*math.sin(a)
            holes+=f'<circle cx="{x:.1f}" cy="{y:.1f}" r="1.7" fill="#0b0c0b"></circle>'
    return ('<svg viewBox="0 0 90 120">'+defs(p)+cables(40,104,2,10,10)+gland(p,35,100,20)+
            shell(p,6,6,78,96,7)+hazard(p,10,10,70,8)+
            f'<circle cx="45" cy="52" r="31" fill="url(#{p}bezel)"></circle><circle cx="45" cy="52" r="29" fill="url(#{p}rim)"></circle>'
            f'<circle cx="45" cy="52" r="27.5" fill="#4b4d48"></circle><circle cx="45" cy="52" r="27.5" fill="url(#{p}knob)" opacity="0.55"></circle>'+holes+
            f'<circle cx="45" cy="52" r="27.5" fill="url(#{p}refl)"></circle>'+
            label(p,12,88,46,9,'LINK SPKR')+lamp(p,72,92,3,lampv,glowv)+
            ''.join(screw(p,x,y) for x,y in [(12,24),(78,24)])+'</svg>')
def mcdu2(p,lines=None,lampv='lamp',glowv='glow',col='#3fe07a'):
    # MCDU Link v2: a real 6-line screen (the game's text display under the glass), line keys, small keypad
    L=lines if lines is not None else [f'{{{{m{i}}}}}' for i in range(1,7)]
    txt=''.join(f'<text x="30" y="{35.5+12*i}" {MONO} font-size="9" fill="{col}" xml:space="preserve">{t}</text>' for i,t in enumerate(L))
    lsk=''.join(f'<rect x="{x}" y="{y}" width="10" height="7" rx="1.5" fill="url(#{p}bezel)" stroke="#2a2925" stroke-width="0.6"></rect>'
                for x in (12,128) for y in (36,54,72))
    keys=''.join(f'<rect x="{20+19*i}" y="{124+10*r}" width="14" height="6.5" rx="1.3" fill="url(#{p}knob)" stroke="#1d1e1b" stroke-width="0.5"></rect>'
                 for r in range(3) for i in range(6))
    return ('<svg viewBox="0 0 150 186">'+defs(p)+cables(58,160,3,30,16)+gland(p,52,156,46)+
            shell(p,6,6,138,152,6)+hazard(p,10,10,130,8)+
            window(p,26,24,98,76)+txt+glassover(p,26,24,98,76)+lsk+
            label(p,14,108,62,11,'MCDU')+lamp(p,128,113,5,lampv,glowv)+keys+
            ''.join(screw(p,x,y) for x,y in [(11,24),(139,24),(11,152),(139,152)])+'</svg>')
def tcas(p,mode='{{tMode}}'):
    # TCAS unit: traffic scope, mode window, TA (amber) and RA (red) lamps
    scope=(f'<circle cx="40" cy="54" r="27" fill="url(#{p}bezel)"></circle><circle cx="40" cy="54" r="25" fill="url(#{p}rim)"></circle>'
           f'<circle cx="40" cy="54" r="23.5" fill="url(#{p}glass)"></circle>'
           f'<circle cx="40" cy="54" r="13" fill="none" stroke="#3fd6e8" stroke-width="0.7" stroke-dasharray="1.5 2.5" opacity="0.8"></circle>'
           f'<path d="M40 49 L44 58 L40 56 L36 58 Z" fill="#f2f2ee"></path>'
           f'<path d="M52 40 l3 3 l-3 3 l-3 -3 Z" fill="#f5a623"></path><path d="M27 66 l2.5 2.5 l-2.5 2.5 l-2.5 -2.5 Z" fill="none" stroke="#3fd6e8" stroke-width="0.9"></path>'
           f'<circle cx="40" cy="54" r="23.5" fill="url(#{p}refl)"></circle>')
    return ('<svg viewBox="0 0 132 112">'+defs(p)+cables(60,94,2,12,10)+gland(p,55,90,24)+
            shell(p,6,6,120,88,5)+hazard(p,10,10,112,8)+scope+
            window(p,76,28,40,14)+f'<text x="96" y="38.8" {SANS} font-weight="600" font-size="10.5" fill="#f0a830" text-anchor="middle">{mode}</text>'+glassover(p,76,28,40,14)+
            lamp(p,86,60,4,'taLamp','taGlow')+lamp(p,107,60,4,'raLamp','raGlow')+stamp(86,76,'TA',6.5)+stamp(107,76,'RA',6.5)+
            label(p,74,80,46,9,'TCAS')+
            ''.join(screw(p,x,y) for x,y in [(11,24),(121,24),(11,88),(121,88)])+'</svg>')
def mbutton(p,x,y,w,h,top,bottom,col):
    # an unlit square push button with its legend (the game lights it): bezel, dark face, coloured letters
    return (f'<rect x="{x-1.5}" y="{y-1.5}" width="{w+3}" height="{h+3}" rx="2.4" fill="url(#{p}bezel)"></rect>'
            f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="1.6" fill="#2a2b28"></rect>'
            f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="1.6" fill="url(#{p}lens)" opacity="0.5"></rect>'
            f'<text x="{x+w/2}" y="{y+h*0.45}" {SANS} font-weight="700" font-size="{h*0.36:.1f}" fill="{col}" opacity="0.75" text-anchor="middle">{top}</text>'
            f'<text x="{x+w/2}" y="{y+h*0.86}" {SANS} font-weight="700" font-size="{h*0.36:.1f}" fill="{col}" opacity="0.75" text-anchor="middle">{bottom}</text>')
def ecam(p):
    # the ECAM (150 x 252): upper screen (E/WD) over the lower one (SD), MASTER WARN / MASTER CAUT by the plate; screens dark
    body=(cables(58,226,3,30,16)+gland(p,52,222,46)+shell(p,6,6,138,218,6)+hazard(p,10,10,130,8)+
          label(p,13,24,54,11,'ECAM')+
          mbutton(p,76,22,30,15,'MASTER','WARN','#ff5a4f')+mbutton(p,110,22,30,15,'MASTER','CAUT','#f5a623')+
          window(p,16,48,118,76)+glassover(p,16,48,118,76)+
          window(p,16,134,118,70)+glassover(p,16,134,118,70)+
          vents(46,210,3,58)+
          ''.join(screw(p,x,y) for x,y in [(11,42),(139,42),(11,218),(139,218)]))
    return '<svg viewBox="0 0 150 252">'+defs(p)+body+'</svg>'
def ecamspeaker(p):
    # the ECAM speaker (112 x 82): a slotted grille and its VOL knob
    slots=''.join(f'<rect x="{18+i*7}" y="27" width="3.2" height="30" rx="1.6" fill="#0b0c0b"></rect>' for i in range(10))
    body=(cables(50,70,2,12,8)+gland(p,45,66,22)+shell(p,6,6,100,62,6)+hazard(p,10,10,92,7)+
          f'<rect x="13" y="22" width="76" height="40" rx="4" fill="url(#{p}bezel)"></rect><rect x="15" y="24" width="72" height="36" rx="3" fill="#2c2e2b"></rect>'
          f'<rect x="15" y="24" width="72" height="36" rx="3" fill="#000" filter="url(#{p}grain)" opacity="0.3"></rect>'+slots+
          knob(p,97,34,5.5)+stamp(97,48,'VOL',5.5)+
          ''.join(screw(p,x,y) for x,y in [(11,64),(101,64)]))
    return '<svg viewBox="0 0 112 82">'+defs(p)+body+'</svg>'
