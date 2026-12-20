#!/usr/bin/env python3
"""Podglad modelu z z-buforem (do testow na komputerze).
uzycie: preview.py plik.bin wyjscie.png "eye" "target" [W H fov]"""
import sys, math
import numpy as np
from PIL import Image

def load(fn):
    return np.fromfile(fn, dtype=np.float32).reshape(-1, 6)

def render(a, eye, target, out, W=800, H=450, fov=32, bg=(150, 180, 215), ss=2):
    W2, H2 = W * ss, H * ss
    eye = np.array(eye, float); t = np.array(target, float)
    f = t - eye; f /= np.linalg.norm(f)
    r = np.cross(f, [0, 1, 0]); r /= np.linalg.norm(r); u = np.cross(r, f)
    tri = a.reshape(-1, 3, 6)
    P = tri[:, :, :3].astype(float) - eye
    x = P @ r; y = P @ u; z = P @ f
    sc = (H2 / 2) / math.tan(math.radians(fov) / 2)
    img = np.zeros((H2, W2, 3), float); img[:] = bg
    zb = np.full((H2, W2), 1e9)
    cols = tri[:, 0, 3].copy().view(np.uint32)
    kind = tri[:, 0, 4]
    order = [i for i in range(len(tri)) if kind[i] == 0] + [i for i in range(len(tri)) if kind[i] != 0]
    for i in order:
        if (z[i] < 0.3).any(): continue
        sx = W2 / 2 + x[i] / z[i] * sc; sy = H2 / 2 - y[i] / z[i] * sc
        x0 = max(int(math.floor(sx.min())), 0); x1 = min(int(math.ceil(sx.max())), W2 - 1)
        y0 = max(int(math.floor(sy.min())), 0); y1 = min(int(math.ceil(sy.max())), H2 - 1)
        if x0 > x1 or y0 > y1: continue
        d = (sy[1] - sy[2]) * (sx[0] - sx[2]) + (sx[2] - sx[1]) * (sy[0] - sy[2])
        if abs(d) < 1e-9: continue
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
        l0 = ((sy[1] - sy[2]) * (gx - sx[2]) + (sx[2] - sx[1]) * (gy - sy[2])) / d
        l1 = ((sy[2] - sy[0]) * (gx - sx[2]) + (sx[0] - sx[2]) * (gy - sy[2])) / d
        l2 = 1 - l0 - l1
        m = (l0 >= 0) & (l1 >= 0) & (l2 >= 0)
        if not m.any(): continue
        zi = l0 * z[i][0] + l1 * z[i][1] + l2 * z[i][2]
        c = int(cols[i]); col = np.array([c & 255, (c >> 8) & 255, (c >> 16) & 255], float); al = ((c >> 24) & 255) / 255.0
        sub = zb[y0:y1 + 1, x0:x1 + 1]; im = img[y0:y1 + 1, x0:x1 + 1]
        ok = m & (zi < sub)
        if kind[i] == 0:
            sub[ok] = zi[ok]; im[ok] = col
        else:
            im[ok] = im[ok] * (1 - al) + col * al
    Image.fromarray(np.clip(img, 0, 255).astype(np.uint8)).resize((W, H), Image.LANCZOS).save(out)

if __name__ == "__main__":
    a = load(sys.argv[1]); out = sys.argv[2]
    eye = eval(sys.argv[3]); tg = eval(sys.argv[4])
    extra = [int(v) for v in sys.argv[5:7]] if len(sys.argv) > 6 else []
    fov = float(sys.argv[7]) if len(sys.argv) > 7 else 32
    render(a, eye, tg, out, *(extra if extra else (800, 450)), fov=fov)
