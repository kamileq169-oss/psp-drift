#!/usr/bin/env python3
"""Buduje audio/bank.sfb: próbki silnika V8 (warstwy RPM), strzały z wydechu i pętlę pisku opon.

Użycie:  python3 tools/build_bank.py <nagranie_V8.(mp4|wav)> <nagranie_pisku.(mp4|wav)> <audio/>

Nagranie V8 powinno zawierać stabilny bieg jałowy, a potem narastanie obrotów (i najlepiej strzały z wydechu).
Skrypt sam mierzy wysokość dźwięku (f0), "prostuje" narastanie obrotów do stałej wysokości (warstwy),
robi bezszwowe pętle (okres całkowity w próbkach + crossfade) i wycina strzały.
Wymaga: ffmpeg, numpy, scipy.
"""
import os, struct, subprocess, sys, tempfile, wave
import numpy as np
from scipy.interpolate import CubicSpline
from scipy.signal import butter, sosfiltfilt

SR = 44100


def load(path):
    with tempfile.TemporaryDirectory() as td:
        w = os.path.join(td, 'x.wav')
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', path, '-vn', '-ac', '1', '-ar', str(SR), w], check=True)
        f = wave.open(w)
        return np.frombuffer(f.readframes(f.getnframes()), dtype=np.int16).astype(np.float64) / 32768


def xfade_loop(seg, L, X):
    """seg ma >= L+X próbek; zwraca pętlę L próbek, której koniec płynnie wraca do początku."""
    out = seg[:L].copy()
    t = (np.arange(X) + 0.5) / X
    wi, wo = np.sin(t * np.pi / 2), np.cos(t * np.pi / 2)       # równa moc
    out[:X] = seg[:X] * wi + seg[L:L + X] * wo
    return out


def best_lag(x, a, nominal, win=4096, span=6):
    """dopasowuje długość pętli (w próbkach) tak, by x[a:a+win] ~ x[a+L:a+L+win]"""
    best = None
    for L in range(int(nominal) - span, int(nominal) + span + 1):
        u = x[a:a + win]; v = x[a + L:a + L + win]
        c = np.dot(u, v) / np.sqrt(np.dot(u, u) * np.dot(v, v) + 1e-12)
        if best is None or c > best[0]:
            best = (c, L)
    return best


def measure_f0(loop, guess):
    """f0 z autokorelacji pętli powtórzonej 3x (bez efektu brzegów), z interpolacją paraboliczną"""
    z = np.tile(loop - loop.mean(), 3); n = len(z)
    F = np.fft.rfft(z, 2 * n)
    ac = np.fft.irfft(np.abs(F) ** 2)[:n]; ac /= ac[0]
    lo, hi = int(SR / guess * 0.85), int(SR / guess * 1.18)
    k = lo + int(np.argmax(ac[lo:hi]))
    a, b, c = ac[k - 1], ac[k], ac[k + 1]
    d = 0.5 * (a - c) / (a - 2 * b + c)
    return SR / (k + d), ac[k]


def comb_f0(x):
    """f0(t) w czasie narastania obrotów – grzebień harmonicznych, ciągłość od biegu jałowego."""
    N = 8192; win = np.hanning(N); step = SR / N
    def comb(S, f):
        s = 0.0
        for k in range(1, 9):
            fk = f * k
            if fk > 3000: break
            i = int(round(fk / step)); s += np.log(S[max(i - 1, 0):i + 2].max() + 1e-9) / (1 + 0.15 * k)
        return s
    res = []; prev = 63.6; t = 7.3
    while t < 10.1:
        c = int(t * SR); S = np.abs(np.fft.rfft(x[c - N // 2:c + N // 2] * win))
        cands = np.arange(prev * 0.92, prev * 1.25, 0.5)
        prev = cands[int(np.argmax([comb(S, f) for f in cands]))]
        res.append((t, prev)); t += 0.05
    r = np.array(res)
    f = np.maximum.accumulate(r[:, 1])                     # monotonicznie rosnące
    k = np.ones(5) / 5; fs = np.convolve(np.pad(f, 2, mode='edge'), k, mode='valid')
    return r[:, 0], np.maximum.accumulate(fs)


entries = []     # (name, data int16, loopStart, loopEnd, f0, gain)


def add(name, data, ls, le, f0, gain=1.0):
    d = np.clip(np.round(data * 32767), -32768, 32767).astype(np.int16)
    entries.append((name, d, ls, le, float(f0), float(gain)))


def main():
    if len(sys.argv) < 4:
        print(__doc__); sys.exit(1)
    v8, skid, out = sys.argv[1], sys.argv[2], sys.argv[3]
    os.makedirs(out, exist_ok=True)
    x = load(v8)
    globals()['x'] = x

    # ---------------- bieg jałowy: bezszwowa pętla ~2 s ----------------
    f0n, _ = measure_f0(x[SR:7 * SR], 63.6)
    P = SR / f0n
    k = 96
    def corr(a, L, win=8192):
        u = x[a:a + win]; v = x[a + L:a + L + win]
        return np.dot(u, v) / np.sqrt(np.dot(u, u) * np.dot(v, v) + 1e-12)
    best = (0, 0, 0)
    for a0 in range(int(1.0 * SR), int(3.5 * SR), 997):
        for L0 in range(int(k * P) - int(P), int(k * P) + int(P)):
            cc = corr(a0, L0)
            if cc > best[0]: best = (cc, a0, L0)
    c, a, L = best
    X = int(2 * P)
    idle = xfade_loop(x[a:a + L + X + 8], L, X)
    f_idle = k * SR / L
    rms = np.sqrt((idle ** 2).mean())
    print('idle: L=%d (%.2fs) f0=%.2f Hz seam corr=%.4f rms=%.3f' % (L, L / SR, f_idle, c, rms))
    add('idle', idle, 0, L, f_idle, 0.18 / rms)

    # ---------------- idle przesunięty w górę (89 Hz) – wypełnia lukę przed warstwami z narastania ----------------
    ratio = 1.40
    t_out = np.arange(int(L / ratio)) * ratio
    ext = np.concatenate([idle, idle])                      # pętla zapętlona dwukrotnie do interpolacji
    cs = CubicSpline(np.arange(len(ext)), ext)
    up = cs(t_out)
    Lu = len(up)
    # okres po przesunięciu nie jest całkowity, więc dopasuj długość pętli i zrób crossfade
    P2 = P / ratio; k2 = int(Lu / P2); Lu2 = int(round(k2 * P2))
    up_ext = cs(np.arange(Lu2 + X) * ratio)
    up_loop = xfade_loop(up_ext, Lu2, X)
    f_up = k2 * SR / Lu2
    rms = np.sqrt((up_loop ** 2).mean())
    print('idle*1.4: L=%d f0=%.2f' % (Lu2, f_up))
    add('idle_hi', up_loop, 0, Lu2, f_up, 0.18 / rms)

    # ---------------- warstwy z narastania obrotów ----------------
    tt, ff = comb_f0(x)
    tg = np.arange(tt[0], tt[-1], 0.0005); fg = np.interp(tg, tt, ff)
    phi = np.concatenate([[0], np.cumsum((fg[1:] + fg[:-1]) / 2 * 0.0005)])   # faza w cyklach
    spl = CubicSpline(np.arange(len(x)) / SR, x)
    layers = [118, 140, 166, 195, 228, 255]
    for fc in layers:
        Pn = int(round(SR / fc)); fcq = SR / Pn
        tc0 = float(np.interp(fcq, fg, tg)); phic0 = float(np.interp(tc0, tg, phi))
        best = None
        for ncyc in range(max(16, int(0.22 * fcq)) // 2 * 2, int(0.50 * fcq) // 2 * 2 + 1, 2):
            for dc in np.arange(-0.16 * fcq, 0.16 * fcq + 0.01, 1.0):
                n = ncyc * Pn + 4 * Pn + 2 * Pn
                ph = phic0 + dc - ncyc / 2 + np.arange(n) * fcq / SR
                if ph[0] < phi[0] or ph[-1] > phi[-1]: continue
                seg = spl(np.interp(ph, phi, tg))
                W = 3 * Pn; u = seg[:W]; v = seg[ncyc * Pn:ncyc * Pn + W]
                sc = np.dot(u, v) / np.sqrt(np.dot(u, u) * np.dot(v, v) + 1e-12)
                if best is None or sc > best[0]: best = (sc, ncyc, dc, seg)
        if best is None:
            print('warstwa %d Hz poza zakresem – pomijam' % fc); continue
        sc, ncyc, dc, seg = best
        loop = xfade_loop(seg, ncyc * Pn, 2 * Pn)
        tc = tc0
        rms = np.sqrt((loop ** 2).mean())
        print('layer %.1f Hz: tc=%.2fs loop=%d (%.2fs) seam corr=%.3f rms=%.3f' % (fcq, tc, len(loop), len(loop) / SR, sc, rms))
        fm, acm = measure_f0(loop, fcq)
        print('   zmierzone f0 %.1f Hz (nominalne %.1f), ac=%.2f' % (fm, fcq, acm))
        add('rev%d' % fc, loop, 0, len(loop), fm if acm >= 0.3 else fcq, 0.18 / rms)

    # ---------------- strzały z wydechu ----------------
    hp = sosfiltfilt(butter(4, 250, 'high', fs=SR, output='sos'), x)
    env = np.abs(hp); k5 = int(0.004 * SR); env = np.convolve(env, np.ones(k5) / k5, 'same')
    lo, hi = int(10.9 * SR), int(14.0 * SR); pops = []
    i = lo
    while i < hi:
        w = env[i:i + int(0.15 * SR)]
        if len(w) and w.max() > 0.05:
            j = i + int(np.argmax(w)); pops.append(j); i = j + int(0.25 * SR)
        else:
            i += int(0.02 * SR)
    pops = pops[:6]
    print('strzały:', [round(p / SR, 2) for p in pops])
    for n, j in enumerate(pops):
        s = j - int(0.004 * SR); length = int(0.30 * SR)
        seg = x[s:s + length].copy()
        seg *= np.minimum(1, np.arange(length) / (0.002 * SR))                       # 2 ms wejścia
        seg *= np.clip((length - np.arange(length)) / (0.10 * SR), 0, 1)             # 100 ms wyciszenie
        pk = abs(seg).max()
        add('pop%d' % n, seg / pk * 0.9, 0, 0, 0, 1.0)

    # ---------------- pisk opon ----------------
    y = load(skid)
    a = int(3.0 * SR); Lk = int(2.0 * SR); Xk = int(0.35 * SR)
    seg = y[a:a + Lk + Xk]
    sk = xfade_loop(seg, Lk, Xk)
    rms = np.sqrt((sk ** 2).mean())
    print('skid loop %.2fs rms %.3f' % (Lk / SR, rms))
    add('skid', sk, 0, Lk, 0, 0.12 / rms)

    # ---------------- zapis ----------------
    hdr = b'SFB1' + struct.pack('<II', SR, len(entries))
    dirsz = 4 + 8 + len(entries) * 44
    off = dirsz; directory = b''; blobs = b''
    for name, d, ls, le, f0, g in entries:
        directory += struct.pack('<16sIIIIIff', name.encode()[:15], off + len(blobs), len(d), ls, le, 0, f0, g)
        blobs += d.astype('<i2').tobytes()
    with open(os.path.join(out, 'bank.sfb'), 'wb') as f:
        f.write(hdr + directory + blobs)
    print('bank.sfb: %d wpisów, %.2f MB' % (len(entries), (dirsz + len(blobs)) / 1e6))


if __name__ == '__main__':
    main()
