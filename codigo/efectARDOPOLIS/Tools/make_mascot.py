"""Genera Assets/mascot_atlas.png (duende) desde el concepto artistico del kit.
Uso: python make_mascot.py <Concepto_artistico_IA.png> <salida.png>
Solo necesita ffmpeg. Atlas: cuadros de 128x128, 6 columnas por 10 estados."""
import subprocess, sys

F, COLS = 128, 6
SRC, OUT = sys.argv[1], sys.argv[2]
CENTERS = [735, 956, 1183, 1408]          # centro x de cada pose en el concepto
CLEAR = (0, 0, 0, 0)

def pose(cx):
    vf = f"crop=192:192:{cx - 96}:780,scale={F}:{F}:flags=area,format=rgba"
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", SRC, "-vf", vf, "-frames:v", "1", "-f", "rawvideo", "-"],
                         capture_output=True, check=True).stdout
    px = [tuple(raw[i:i + 3]) for i in range(0, len(raw), 4)]
    def key(p):                            # el fondo oscuro pasa a transparente
        m = max(p)
        a = 0 if m < 40 else 255 if m > 110 else int((m - 40) * 255 / 70)
        return CLEAR if a == 0 else (min(255, p[0] * 255 // max(a, 1)), min(255, p[1] * 255 // max(a, 1)), min(255, p[2] * 255 // max(a, 1)), a)
    return [[key(px[y * F + x]) for x in range(F)] for y in range(F)]

def shift(im, dx, dy):
    return [[im[y - dy][x - dx] if 0 <= y - dy < F and 0 <= x - dx < F else CLEAR for x in range(F)] for y in range(F)]
def flip(im): return [row[::-1] for row in im]
def tint(im, c): return [[(p[0] * c[0] // 255, p[1] * c[1] // 255, p[2] * c[2] // 255, p[3]) for p in row] for row in im]
def grey(im): return [[((sum(p[:3]) // 3) * 5 // 9,) * 3 + (p[3],) for p in row] for row in im]
def squash(im, k):                         # k<1 aplasta; los pies quedan en el piso
    return [[im[F - 1 - int((F - 1 - y) / k)][x] if (F - 1 - y) / k < F else CLEAR for x in range(F)] for y in range(F)]
def tear(im, n):                           # tiras corridas
    out = []
    for y, row in enumerate(im):
        d = [0, 7, 0, -9, 0, 4, -5, 0][(y // 9 + n * 3) % 8] if n % 3 else 0
        out.append([row[x - d] if 0 <= x - d < F else CLEAR for x in range(F)])
    return out

smirk, jam, plan, hype = map(pose, CENTERS)
RED, VIOLET = (255, 60, 100), (200, 110, 255)
bob, shake = [0, 0, 1, 2, 2, 1], [(0, 0), (3, -1), (-3, 1), (2, 1), (-2, -1), (1, 0)]
rows = [
    [shift(smirk, 0, d) for d in bob],                                                       # IDLE
    [shift(flip(jam) if i > 2 else jam, 0, [0, -3, -1][i % 3]) for i in range(COLS)],         # PLAYING
    [shift(tint(plan, RED), *s) for s in shake],                                             # DISTORTION
    [shift(flip(smirk), d, 0) for d in [4, 2, 0, -2, -4, 0]],                                # REVERSE
    [shift(hype, 0, d) for d in [0, -2, -4, -4, -2, 0]],                                     # PITCH_UP
    [squash(plan, k) for k in [1, .95, .9, .85, .9, .95]],                                   # PITCH_DOWN
    [tear(tint(jam, VIOLET), i) for i in range(COLS)],                                       # GLITCH
    [shift(tint(hype, RED), *s) for s in shake],                                             # CLIPPING
    [grey(smirk)] * COLS,                                                                    # BYPASS
    [shift(hype, 0, d) for d in [0, -3, 0, -3, 0, 0]],                                       # EXPORT_SUCCESS
]
data = bytes(v for r in rows for y in range(F) for im in r for p in im[y] for v in p)
subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgba", "-s", f"{F * COLS}x{F * len(rows)}",
                "-i", "-", "-frames:v", "1", "-pix_fmt", "rgba", OUT], input=data, check=True)
