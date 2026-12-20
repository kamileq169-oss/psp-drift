#!/usr/bin/env python3
"""Buduje zasoby audio gry z nagrań dostarczonych przez autora (v1.4).

Użycie (wszystkie argumenty opcjonalne poza --out; co podasz, to zostanie zbudowane):

  python3 tools/build_assets.py --out audio/ \
      --engine2 "Porsche 911 ... Launch Control.mp4" \
      --horn    "Car Horn Sound Effect ....mp4" \
      --city    "Poznań ... Dźwięki Miasta ....mp4" \
      --music   Muzyka/            # dopisuje nowe utwory do playlist.txt
      --rain    deszcz.wav         # audio/rain.sfr (zastępuje zapasowy deszcz syntezowany)
      --sfx brkon=hamulec.wav --sfx shift=bieg.wav ...   # patrz build_sfx

Co powstaje:
  bank.sfb  (aktualizowany w miejscu – stare wpisy zostają, nowe nadpisują wpisy o tej samej nazwie)
     revp290..revp375  warstwy wysokich obrotów z nagrania Porsche (narastanie obrotów "wyprostowane" do stałej wysokości,
                       pętle bez szwu: okres całkowity + crossfade)
     horn              atak + pętla klaksonu (zakres pętli zapisany w nagłówku wpisu), horn_r – wybrzmienie
     shift0..shift2    stuknięcia skrzyni z nagrania Porsche (część perkusyjna – ton silnika odfiltrowany metodą HPSS)
  amb01.sfr ...        klipy tła miasta (IMA ADPCM stereo) – gra odtwarza je losowo, z crossfade
  musicNN.sfr          nowe utwory (patrz build_music.py)

Własne nagrania możesz podmieniać dalej bez dotykania kodu: patrz README (sekcja "Własne dźwięki").
Wymaga: ffmpeg, numpy, scipy.
"""
import argparse, os, struct, subprocess, sys, tempfile, wave
import numpy as np
from scipy.interpolate import CubicSpline
from scipy.signal import butter, sosfiltfilt, sosfilt, stft, istft
from scipy.ndimage import median_filter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_music

SR = 44100


# ----------------------------------------------------------------------------------------------- wejście / wyjście
def load(path, stereo=False):
    with tempfile.TemporaryDirectory() as td:
        w = os.path.join(td, 'x.wav')
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', path, '-vn', '-ac', '2' if stereo else '1', '-ar', str(SR), w], check=True)
        f = wave.open(w)
        d = np.frombuffer(f.readframes(f.getnframes()), dtype=np.int16).astype(np.float64) / 32768
        return d.reshape(-1, 2) if stereo else d


def save_wav(path, x, stereo=False):
    y = np.clip(np.round(x * 32767), -32768, 32767).astype('<i2')
    w = wave.open(path, 'wb'); w.setnchannels(2 if stereo else 1); w.setsampwidth(2); w.setframerate(SR)
    w.writeframes(y.tobytes()); w.close()


class Bank:
    """bank.sfb: 'SFB1', rate, count, wpisy po 44 B (nazwa[16], offset, klatek, loopStart, loopEnd, 0, f0, gain), potem dane int16"""
    def __init__(self, path):
        self.path = path; self.e = {}; self.order = []
        if os.path.exists(path):
            d = open(path, 'rb').read()
            assert d[:4] == b'SFB1'
            cnt = struct.unpack('<I', d[8:12])[0]
            for i in range(cnt):
                name, off, fr, ls, le, _, f0, g = struct.unpack('<16sIIIIIff', d[12 + i * 44:12 + (i + 1) * 44])
                name = name.split(b'\0')[0].decode()
                self.put(name, np.frombuffer(d[off:off + fr * 2], dtype='<i2').copy(), ls, le, f0, g)

    def put(self, name, data, ls=0, le=0, f0=0.0, gain=1.0):
        if data.dtype != np.int16:
            data = np.clip(np.round(data * 32767), -32768, 32767).astype(np.int16)
        if name not in self.e: self.order.append(name)
        self.e[name] = (data, int(ls), int(le), float(f0), float(gain))

    def drop(self, prefix):
        for n in [n for n in self.order if n.startswith(prefix)]:
            del self.e[n]; self.order.remove(n)

    def save(self):
        n = len(self.order); dirsz = 12 + n * 44; off = dirsz; directory = b''; blobs = b''
        for name in self.order:
            d, ls, le, f0, g = self.e[name]
            directory += struct.pack('<16sIIIIIff', name.encode()[:15], off + len(blobs), len(d), ls, le, 0, f0, g)
            blobs += d.astype('<i2').tobytes()
        with open(self.path, 'wb') as f:
            f.write(b'SFB1' + struct.pack('<II', SR, n) + directory + blobs)
        print('bank.sfb: %d wpisów, %.2f MB' % (n, (dirsz + len(blobs)) / 1e6))


def rms(x): return float(np.sqrt((x ** 2).mean()) + 1e-12)


def xfade_loop(seg, L, X):
    out = seg[:L].copy(); t = (np.arange(X) + 0.5) / X
    out[:X] = seg[:X] * np.sin(t * np.pi / 2) + seg[L:L + X] * np.cos(t * np.pi / 2)
    return out


# ----------------------------------------------------------------------------------------------- silnik (Porsche)
def track_line(x, t0, t1, f_start, f_end, hop=0.005, N=8192):
    """śledzi najsilniejszą linię (rząd zapłonów) w oknie czasu; zwraca (t, f) z interpolacją paraboliczną"""
    win = np.hanning(N); fr = SR / N; ts = np.arange(t0, t1, hop); out = []; prev = None
    for t in ts:
        g = f_start + (f_end - f_start) * (t - t0) / (t1 - t0) if prev is None else prev
        S = np.abs(np.fft.rfft(x[int(t * SR) - N // 2:int(t * SR) + N // 2] * win))
        lo, hi = int(g * 0.95 / fr), int(g * 1.05 / fr) + 1
        k = lo + int(np.argmax(S[lo:hi])); a, b, c = np.log(S[k - 1:k + 2] + 1e-9)
        prev = (k + 0.5 * (a - c) / (a - 2 * b + c)) * fr; out.append(prev)
    f = np.convolve(np.pad(np.array(out), 4, mode='edge'), np.ones(9) / 9, 'valid')
    return ts, f


def build_engine2(x, bank):
    """warstwy wysokich obrotów: narastanie 10.55-12.15 s (253->334 Hz; używam środka zakresu – końcówka jest za krótka na bezszwową pętlę) + przytrzymanie 7.5-8.25 s (375 Hz).
    f0 w banku = częstotliwość linii zapłonów (jak dla V8) – gra miesza warstwy po f0, więc Porsche przejmuje od ~270 Hz."""
    bank.drop('revp')
    ts, f = track_line(x, 10.55, 12.15, 255, 335)
    tg = np.arange(ts[0], ts[-1], 0.0005); fg = np.interp(tg, ts, f)
    phi = np.concatenate([[0], np.cumsum((fg[1:] + fg[:-1]) / 2 * 0.0005)])
    spl = CubicSpline(np.arange(len(x)) / SR, x)
    made = []
    for fc in (290, 312):
        Pn = int(round(SR / fc)); fcq = SR / Pn
        tc0 = float(np.interp(fcq, fg, tg)); phic0 = float(np.interp(tc0, tg, phi)); best = None
        for ncyc in range(max(66, int(0.2 * fcq) // 6 * 6), int(0.5 * fcq) // 6 * 6 + 1, 6):      # wielokrotność cyklu silnika (6 zapłonów)
            for dc in np.arange(-0.14 * fcq, 0.14 * fcq + 0.01, 1.0):
                n = (ncyc + 12) * Pn
                ph = phic0 + dc - ncyc / 2 + np.arange(n) * fcq / SR
                if ph[0] < phi[0] or ph[-1] > phi[-1]: continue
                seg = spl(np.interp(ph, phi, tg)); W = 12 * Pn
                u = seg[:W]; v = seg[ncyc * Pn:ncyc * Pn + W]
                sc = np.dot(u, v) / np.sqrt(np.dot(u, u) * np.dot(v, v) + 1e-12)
                if best is None or sc > best[0]: best = (sc, ncyc, dc, seg)
        if best is None: print('warstwa %d Hz poza zakresem' % fc); continue
        sc, ncyc, dc, seg = best
        loop = xfade_loop(seg, ncyc * Pn, 6 * Pn)
        print('revp%d: f0=%.1f Hz, pętla %.2f s, korelacja szwu %.3f' % (fc, fcq, len(loop) / SR, sc))
        made.append(('revp%d' % fc, loop, fcq))
    # przytrzymanie na limicie (375 Hz): pętla z płaskiego fragmentu
    f0h = float(np.mean(track_line(x, 7.55, 8.2, 375, 375)[1])); P = SR / f0h; best = None
    for a in range(int(7.55 * SR), int(7.85 * SR), 211):
        for ncyc in range(120, 252, 6):
            L = int(round(ncyc * P))
            if a + L + int(6 * P) > int(8.25 * SR): continue
            W = int(12 * P); u = x[a:a + W]; v = x[a + L:a + L + W]
            sc = np.dot(u, v) / np.sqrt(np.dot(u, u) * np.dot(v, v) + 1e-12)
            if best is None or sc > best[0]: best = (sc, a, L)
    sc, a, L = best
    loop = xfade_loop(x[a:a + L + int(6 * P) + 8], L, int(6 * P))
    f_real = round(L / P) * SR / L
    print('revp375: f0=%.1f Hz, pętla %.2f s, korelacja szwu %.3f' % (f_real, L / SR, sc))
    made.append(('revp375', loop, f_real))
    ref = 0.18
    for name, loop, f0 in made:
        bank.put(name, loop, 0, len(loop), f0, ref / rms(loop))


# ----------------------------------------------------------------------------------------------- klakson
def build_horn(x, bank):
    """atak + pętla (zakres pętli w polach ls/le) + osobne wybrzmienie; zgrany z drugim, długim sygnałem z nagrania (1.5-3.1 s)"""
    on = int(1.45 * SR)
    env = np.abs(x[on:on + int(0.2 * SR)]); on += int(np.argmax(env > 0.05)) - 40
    s = on + int(0.30 * SR)                                   # początek pętli (po ustabilizowaniu)
    best = None
    for L in range(int(0.12 * SR), int(0.60 * SR)):
        W = int(0.05 * SR); u = x[s:s + W]; v = x[s + L:s + L + W]
        c = np.dot(u, v) / np.sqrt(np.dot(u, u) * np.dot(v, v) + 1e-12)
        if best is None or c > best[0]: best = (c, L)
    c, L = best
    X = int(0.04 * SR)
    data = x[on:s + L].copy()                                  # atak + jeden okres pętli (ciągły, bez szwu na wejściu w pętlę)
    t = (np.arange(X) + 0.5) / X                               # koniec pętli płynnie wraca do początku (miesza z materiałem sprzed s)
    data[-X:] = data[-X:] * np.cos(t * np.pi / 2) + x[s - X:s] * np.sin(t * np.pi / 2)
    data *= np.minimum(1, np.arange(len(data)) / (0.003 * SR))
    ls = s - on; le = len(data)
    g = 0.30 / rms(data[ls:le])                                # klakson: ~ -10 dBFS RMS, głośność w grze reguluje silnik
    # wybrzmienie: od końca sygnału do zaniku
    r0 = int(2.60 * SR); rel = x[r0:r0 + int(0.50 * SR)].copy()
    rel *= np.minimum(1, np.arange(len(rel)) / (0.004 * SR)) * np.clip((len(rel) - np.arange(len(rel))) / (0.12 * SR), 0, 1)
    print('klakson: atak %.0f ms, pętla %.3f s (korelacja %.3f), wybrzmienie %.2f s' % (ls / SR * 1000, L / SR, c, len(rel) / SR))
    bank.put('horn', data, ls, le, 0, g)
    bank.put('horn_r', rel, 0, 0, 0, g)


# ----------------------------------------------------------------------------------------------- stuknięcia skrzyni
def build_shifts(x, bank):
    """HPSS: z fragmentów zmian biegów zostaje tylko część impulsowa (stuk skrzyni / zębatek), bez tonu silnika"""
    bank.drop('shift')
    f, t, Z = stft(x, SR, nperseg=1024, noverlap=768)
    mag = np.abs(Z)
    H = median_filter(mag, size=(1, 31)); P = median_filter(mag, size=(25, 1))
    mask = P ** 2 / (H ** 2 + P ** 2 + 1e-12)
    _, y = istft(Z * mask, SR, nperseg=1024, noverlap=768)
    y = sosfiltfilt(butter(2, 90, 'high', fs=SR, output='sos'), y)
    out = []
    for a, b in ((8.40, 8.80), (9.30, 9.62), (10.22, 10.52), (12.10, 12.50)):
        seg = np.abs(y[int(a * SR):int(b * SR)]); k = int(np.argmax(np.convolve(seg, np.ones(64) / 64, 'same')))
        out.append((float(seg.max()), int(a * SR) + k))
    out.sort(reverse=True)
    for n, (pk, j) in enumerate(out[:3]):
        s0 = j - int(0.012 * SR); ln = int(0.20 * SR)
        seg = y[s0:s0 + ln].copy()
        seg *= np.minimum(1, np.arange(ln) / (0.002 * SR)) * np.clip((ln - np.arange(ln)) / (0.09 * SR), 0, 1)
        seg *= 0.9 / np.abs(seg).max()
        print('shift%d: %.2f s, szczyt %.3f' % (n, j / SR, pk))
        bank.put('shift%d' % n, seg, 0, 0, 0, 1.0)


# ----------------------------------------------------------------------------------------------- tło miasta
def build_city(path, out, nclips=6):
    st = load(path, stereo=True)
    sos = butter(4, 75, 'high', fs=SR, output='sos')                  # usuń szum wiatru/mikrofonu poniżej 75 Hz
    st = np.stack([sosfilt(sos, st[:, 0]), sosfilt(sos, st[:, 1])], 1)
    m = st.mean(1); n = len(m); hop = SR // 2
    lev = np.array([rms(m[i:i + hop]) for i in range(0, n - hop, hop)])
    # granice klipów w ciszy tła: najcichsze pół sekundy w pobliżu równych punktów podziału
    cuts = [0]
    for k in range(1, nclips):
        c = int(n * k / nclips / hop); lo, hi = max(c - 6, 1), min(c + 6, len(lev) - 1)
        cuts.append((lo + int(np.argmin(lev[lo:hi]))) * hop)
    cuts.append(n)
    for f in os.listdir(out):
        if f.startswith('amb') and f.endswith('.sfr'): os.remove(os.path.join(out, f))
    for i in range(nclips):
        seg = st[cuts[i]:cuts[i + 1]].copy()
        seg *= 0.05 / rms(seg)                                           # wyrównanie poziomu klipów (-26 dBFS RMS)
        seg = np.tanh(seg / 0.45) * 0.45                                 # miękkie ścięcie pojedynczych głośnych zdarzeń
        fade = int(0.01 * SR); seg[:fade] *= np.linspace(0, 1, fade)[:, None]; seg[-fade:] *= np.linspace(1, 0, fade)[:, None]
        with tempfile.TemporaryDirectory() as td:
            w = os.path.join(td, 'c.wav'); save_wav(w, seg, stereo=True)
            dur = build_music.convert(w, os.path.join(out, 'amb%02d.sfr' % (i + 1)), af='aresample=%d' % SR)
        print('amb%02d.sfr  %.1f s' % (i + 1, dur))


def build_rain(path, out):
    """deszcz: jeden plik audio/rain.sfr (gra zapętla go z crossfade 4.5 s, więc nagranie powinno mieć >= 20 s)"""
    st = load(path, stereo=True)
    st = np.stack([sosfilt(butter(2, 60, 'high', fs=SR, output='sos'), st[:, c]) for c in range(2)], 1)
    st *= 0.06 / rms(st); st = np.tanh(st / 0.5) * 0.5
    with tempfile.TemporaryDirectory() as td:
        w = os.path.join(td, 'r.wav'); save_wav(w, st, stereo=True)
        dur = build_music.convert(w, os.path.join(out, 'rain.sfr'), af='aresample=%d' % SR)
    print('rain.sfr  %.1f s' % dur)


SFX_SETS = ('shift', 'brkon', 'brkoff', 'static', 'dtick', 'drattle', 'dsqueak', 'dclank', 'dcreak')


def build_sfx(spec, bank):
    """--sfx zestaw=plik. Zestawy: shift (stuk skrzyni), brkon / brkoff (hamulec: nacisk / zwolnienie), static (szum radia),
    dtick, drattle, dsqueak, dclank, dcreak (uszkodzenia: tykanie silnika, grzechot, pisk, stuk, skrzypienie).
    Kilka plików do jednego zestawu = warianty losowane w grze. Zestaw zastępuje wersję syntezowaną."""
    name, path = spec.split('=', 1)
    assert name in SFX_SETS, 'nieznany zestaw %s (dozwolone: %s)' % (name, ', '.join(SFX_SETS))
    x = load(path)[:int(2.0 * SR)]
    nz = np.nonzero(np.abs(x) > 0.02 * np.abs(x).max())[0]
    if len(nz): x = x[max(nz[0] - int(0.003 * SR), 0):]
    x = x * 0.9 / np.abs(x).max()
    x[-int(0.05 * SR):] *= np.linspace(1, 0, int(0.05 * SR))
    k = 0
    while (name + str(k)) in bank.e: k += 1
    bank.put(name + str(k), x, 0, 0, 0, 1.0); print('%s%d: %.2f s' % (name, k, len(x) / SR))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--out', required=True)
    ap.add_argument('--engine2'); ap.add_argument('--horn'); ap.add_argument('--city'); ap.add_argument('--music'); ap.add_argument('--rain')
    ap.add_argument('--sfx', action='append', default=[], help='zestaw=plik (patrz build_sfx); można podać wiele razy')
    ap.add_argument('--clear-sfx', action='append', default=[], help='usuń wszystkie warianty zestawu przed dodaniem nowych')
    a = ap.parse_args(); os.makedirs(a.out, exist_ok=True)
    bank = Bank(os.path.join(a.out, 'bank.sfb'))
    if a.engine2:
        x = load(a.engine2); build_engine2(x, bank); build_shifts(x, bank)
    if a.horn:
        build_horn(load(a.horn), bank)
    for n in a.clear_sfx: bank.drop(n)
    for sp in a.sfx: build_sfx(sp, bank)
    if a.rain: build_rain(a.rain, a.out)
    if a.engine2 or a.horn or a.sfx or a.clear_sfx: bank.save()
    if a.city: build_city(a.city, a.out)
    if a.music:
        sys.argv = ['build_music.py', a.music, a.out, '--append']; build_music.main()


if __name__ == '__main__':
    main()
