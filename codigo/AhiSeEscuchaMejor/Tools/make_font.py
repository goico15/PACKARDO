"""Genera Assets/AsemPixel.ttf: tipografia pixel original de este proyecto. Solo biblioteca estandar."""
import struct, sys
U = 100  # unidades por pixel; mayusculas de 8 px, linea de 12 px
G = {}
def g(chars, art):
    rows = [r.split() for r in art.strip().splitlines()]
    assert len(rows) == 8, chars
    for i, c in enumerate(chars):
        G[c] = [r[i] for r in rows]
        assert len({len(x) for x in G[c]}) == 1, c
g('ABCDEF', '''
.XXXX. XXXXX. .XXXXX XXXXX. XXXXXX XXXXXX
XXXXXX XXXXXX XXXXXX XXXXXX XXXXXX XXXXXX
XX..XX XX..XX XX.... XX..XX XX.... XX....
XX..XX XXXXX. XX.... XX..XX XXXXX. XXXXX.
XXXXXX XXXXXX XX.... XX..XX XXXXX. XXXXX.
XXXXXX XX..XX XX.... XX..XX XX.... XX....
XX..XX XXXXXX XXXXXX XXXXXX XXXXXX XX....
XX..XX XXXXX. .XXXXX XXXXX. XXXXXX XX....''')
g('GHIJKL', '''
.XXXXX XX..XX XXXX ....XX XX..XX XX....
XXXXXX XX..XX .XX. ....XX XX.XXX XX....
XX.... XX..XX .XX. ....XX XXXXX. XX....
XX.XXX XXXXXX .XX. ....XX XXXX.. XX....
XX.XXX XXXXXX .XX. ....XX XXXX.. XX....
XX..XX XX..XX .XX. XX..XX XXXXX. XX....
XXXXXX XX..XX .XX. XXXXXX XX.XXX XXXXXX
.XXXXX XX..XX XXXX .XXXX. XX..XX XXXXXX''')
g('MNOPQR', '''
XX....XX XX...XX .XXXX. XXXXX. .XXXX.. XXXXX.
XXX..XXX XXX..XX XXXXXX XXXXXX XXXXXX. XXXXXX
XXXXXXXX XXXX.XX XX..XX XX..XX XX..XX. XX..XX
XXXXXXXX XXXXXXX XX..XX XX..XX XX..XX. XX..XX
XX.XX.XX XX.XXXX XX..XX XXXXXX XX..XX. XXXXX.
XX....XX XX..XXX XX..XX XXXXX. XX.XXX. XXXXX.
XX....XX XX...XX XXXXXX XX.... XXXXXX. XX.XXX
XX....XX XX...XX .XXXX. XX.... .XXXXXX XX..XX''')
g('STUVWXYZ', '''
.XXXXX XXXXXX XX..XX XX..XX XX....XX XX..XX XX..XX XXXXXX
XXXXXX XXXXXX XX..XX XX..XX XX....XX XX..XX XX..XX XXXXXX
XX.... ..XX.. XX..XX XX..XX XX....XX XXXXXX XX..XX ....XX
XXXXX. ..XX.. XX..XX XX..XX XX.XX.XX .XXXX. XXXXXX ...XXX
.XXXXX ..XX.. XX..XX XX..XX XXXXXXXX .XXXX. .XXXX. ..XXX.
....XX ..XX.. XX..XX XXXXXX XXXXXXXX XXXXXX ..XX.. .XXX..
XXXXXX ..XX.. XXXXXX .XXXX. XXX..XXX XX..XX ..XX.. XXXXXX
XXXXX. ..XX.. .XXXX. ..XX.. XX....XX XX..XX ..XX.. XXXXXX''')
g('0123456789', '''
.XXXX. .XXX. .XXXX. XXXXX. XX..XX XXXXXX .XXXX. XXXXXX .XXXX. .XXXX.
XXXXXX XXXX. XXXXXX XXXXXX XX..XX XXXXXX XXXXX. XXXXXX XXXXXX XXXXXX
XX..XX .XXX. XX..XX ....XX XX..XX XX.... XX.... ....XX XX..XX XX..XX
XX..XX .XXX. ....XX .XXXX. XX..XX XXXXX. XXXXX. ...XX. .XXXX. XXXXXX
XX..XX .XXX. ..XXX. .XXXX. XXXXXX XXXXXX XXXXXX ...XX. XXXXXX .XXXXX
XX..XX .XXX. .XXX.. ....XX XXXXXX ....XX XX..XX ..XX.. XX..XX ....XX
XXXXXX XXXXX XXXXXX XXXXXX ....XX XXXXXX XXXXXX ..XX.. XXXXXX .XXXXX
.XXXX. XXXXX XXXXXX XXXXX. ....XX XXXXX. .XXXX. ..XX.. .XXXX. .XXXX.''')
g('.,:;-+/?!()>%_', '''
.. .. .. .. .... ...... ....XX .XXXX. XX ..XX XX.. XX.... XX...X ......
.. .. .. .. .... ...... ....XX XXXXXX XX .XX. .XX. XXX... XX..XX ......
.. .. XX XX .... ..XX.. ...XX. XX..XX XX XX.. ..XX .XXX.. ...XX. ......
.. .. XX XX XXXX ..XX.. ...XX. ...XXX XX XX.. ..XX ..XXX. ..XX.. ......
.. .. .. .. XXXX XXXXXX ..XX.. ..XXX. XX XX.. ..XX ..XXX. .XX... ......
.. .. .. .. .... XXXXXX ..XX.. ..XX.. .. XX.. ..XX .XXX.. XX..XX ......
XX XX XX XX .... ..XX.. .XX... ...... XX .XX. .XX. XXX... X...XX XXXXXX
XX .X XX .X .... ..XX.. .XX... ..XX.. XX ..XX XX.. XX.... ...... XXXXXX''')
G['\u00b7'] = ['..','..','..','XX','XX','..','..','..']
G['\u2026'] = ['........'] * 6 + ['XX.XX.XX'] * 2
def accent(c, base, mark): G[c] = mark + G[base]
acute = ['...XX.', '..XX..']
for c, b in (('Á','A'),('É','E'),('Ó','O'),('Ú','U')): accent(c, b, acute)
accent('Í', 'I', ['..XX', '.XX.']); accent('Ñ', 'N', ['.XX.XX.', '.......'])

def outline(rows):
    """Contornos exactos de la union de pixeles: sin juntas visibles a escalas fraccionarias."""
    h = len(rows); on = {(x, 7 - (y - (h - 8))) for y, r in enumerate(rows) for x, v in enumerate(r) if v == 'X'}
    edges = {}
    def add(a, b): edges.setdefault(a, []).append(b)
    for x, y in on:  # sentido horario, y hacia arriba
        if (x - 1, y) not in on: add((x, y), (x, y + 1))
        if (x, y + 1) not in on: add((x, y + 1), (x + 1, y + 1))
        if (x + 1, y) not in on: add((x + 1, y + 1), (x + 1, y))
        if (x, y - 1) not in on: add((x + 1, y), (x, y))
    loops = []
    while edges:
        start = next(iter(edges)); p = start; loop = []; d = None
        while True:
            opts = edges[p]
            n = opts[0]
            if len(opts) > 1 and d is not None:  # esquinas que se tocan: girar a la derecha separa los contornos
                n = next((o for o in opts if (o[0]-p[0], o[1]-p[1]) == (d[1], -d[0])), n)
            opts.remove(n)
            if not opts: del edges[p]
            nd = (n[0]-p[0], n[1]-p[1])
            if nd != d: loop.append(p)
            d = nd; p = n
            if p == start: break
        if len(loop) > 2:
            a, b, z = loop[0], loop[1], loop[-1]
            if (a[0]-z[0] == 0 and b[0]-a[0] == 0) or (a[1]-z[1] == 0 and b[1]-a[1] == 0): loop.pop(0)
        loops.append(loop)
    return loops

def glyf(rows):
    loops = outline(rows)
    if not loops: return b'', (0, 0, 0, 0), 0, 0
    pts = [(x * U, y * U) for l in loops for x, y in l]
    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
    box = (min(xs), min(ys), max(xs), max(ys)); ends = []; n = -1
    for l in loops: n += len(l); ends.append(n)
    b = struct.pack('>hhhhh', len(loops), *box) + struct.pack('>%dH' % len(ends), *ends) + struct.pack('>H', 0) + b'\x01' * len(pts)
    px = 0
    for v in xs: b += struct.pack('>h', v - px); px = v
    px = 0
    for v in ys: b += struct.pack('>h', v - px); px = v
    return b + b'\0' * (-len(b) % 4), box, len(pts), len(loops)

for c in 'ABCDEFGHIJKLMNOPQRSTUVWXYZÁÉÍÓÚÑ': G[c.lower()] = G[c]
order = [None, ' '] + sorted(G); G[' '] = ['...'] * 8; notdef = ['XXXXX'] + ['X...X'] * 6 + ['XXXXX']
data, loca, hmtx, maxpts, maxc = b'', [0], b'', 0, 0; boxes = []; advs = []
for c in order:
    rows = notdef if c is None else G[c]
    b, box, n, k = glyf(rows); data += b; loca.append(len(data)); adv = (len(rows[0]) + 1) * U
    hmtx += struct.pack('>Hh', adv, box[0]); boxes.append(box); advs.append(adv); maxpts = max(maxpts, n); maxc = max(maxc, k)
N = len(order); ASC, DESC, UPM = 10 * U, -2 * U, 12 * U
bb = (min(b[0] for b in boxes), min(b[1] for b in boxes), max(b[2] for b in boxes), max(b[3] for b in boxes))
T = {}
T[b'head'] = struct.pack('>IIIIHHqqhhhhHHhhh', 0x10000, 0x10000, 0, 0x5F0F3CF5, 0x000B, UPM, 3800000000, 3800000000, *bb, 0, 8, 2, 1, 0)
T[b'hhea'] = struct.pack('>IhhhHhhhhhhhhhhhH', 0x10000, ASC, DESC, 0, max(advs), 0, 0, bb[2], 1, 0, 0, 0, 0, 0, 0, 0, N)
T[b'maxp'] = struct.pack('>IHHHHHHHHHHHHHH', 0x10000, N, maxpts, maxc, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0)
T[b'hmtx'] = hmtx; T[b'loca'] = struct.pack('>%dI' % len(loca), *loca); T[b'glyf'] = data
codes = sorted((ord(c), i) for i, c in enumerate(order) if c)
seg = [(c, c, (i - c) & 0xFFFF) for c, i in codes] + [(0xFFFF, 0xFFFF, 1)]
s = len(seg); p2 = 1; e = 0
while p2 * 2 <= s: p2 *= 2; e += 1
sub = struct.pack('>HHHH', s * 2, p2 * 2, e, s * 2 - p2 * 2) + struct.pack('>%dH' % s, *[x[1] for x in seg]) + b'\0\0' + struct.pack('>%dH' % s, *[x[0] for x in seg]) + struct.pack('>%dH' % s, *[x[2] for x in seg]) + b'\0\0' * s
sub = struct.pack('>HHH', 4, len(sub) + 6, 0) + sub
T[b'cmap'] = struct.pack('>HHHHI', 0, 1, 3, 1, 12) + sub
names = {1: 'Asem Pixel', 2: 'Regular', 3: 'AsemPixel-1', 4: 'Asem Pixel', 5: 'Version 1.0', 6: 'AsemPixel'}
st, rec = b'', b''
for k, v in names.items(): v = v.encode('utf-16-be'); rec += struct.pack('>HHHHHH', 3, 1, 0x409, k, len(v), len(st)); st += v
T[b'name'] = struct.pack('>HHH', 0, len(names), 6 + len(rec)) + rec + st
T[b'post'] = struct.pack('>IIhhIIIII', 0x30000, 0, -U, U, 0, 0, 0, 0, 0)
T[b'OS/2'] = struct.pack('>HhHHHhhhhhhhhhhh10sIIII4sHHHhhhHHIIhhHHH', 4, sum(advs) // N, 400, 5, 0, 600, 600, 0, 0, 600, 600, 0, 400, U, 300, 0, b'\0' * 10, 1, 0, 0, 0, b'ASEM', 0x40, 32, 0x2026, ASC, DESC, 0, ASC, -DESC, 1, 0, 8 * U, 8 * U, 0, 32, 1)
def csum(b): b += b'\0' * (-len(b) % 4); return sum(struct.unpack('>%dI' % (len(b) // 4), b)) & 0xFFFFFFFF
tags = sorted(T); n = len(tags); p2 = 1; e = 0
while p2 * 2 <= n: p2 *= 2; e += 1
head = struct.pack('>IHHHH', 0x10000, n, p2 * 16, e, n * 16 - p2 * 16); off = 12 + 16 * n; body = b''; where = {}
for t in tags:
    b = T[t]; head += t + struct.pack('>III', csum(b), off + len(body), len(b)); where[t] = off + len(body); body += b + b'\0' * (-len(b) % 4)
font = bytearray(head + body); struct.pack_into('>I', font, where[b'head'] + 8, (0xB1B0AFBA - csum(bytes(font))) & 0xFFFFFFFF)
open(sys.argv[1], 'wb').write(font); print(N, 'glifos,', len(font), 'bytes')
