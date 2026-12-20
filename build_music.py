#!/usr/bin/env python3
"""Konwersja utworów (mp4/mp3/wav/ogg...) do formatu strumieniowego gry (.sfr = IMA ADPCM stereo 44.1 kHz).

Użycie:  python3 tools/build_music.py <folder_z_muzyką> <folder_wyjściowy audio/> [--append]
  --append  dopisuje utwory do istniejącej playlisty (pomija utwory o tym samym tytule), nie rusza starych plików .sfr
Wymaga zainstalowanego ffmpeg. Tworzy audio/musicNN.sfr oraz audio/playlist.txt (nazwa|tytuł).
Głośność każdego utworu jest wyrównana (loudnorm), żeby playlista nie skakała głośnością.
"""
import os, re, struct, subprocess, sys, tempfile

RATE = 44100
BLOCK = 2048
EXT = ('.mp4', '.mp3', '.wav', '.ogg', '.flac', '.m4a', '.webm', '.opus', '.aac')


def clean_title(fn):
    t = os.path.splitext(fn)[0]
    t = re.sub(r'#U([0-9A-Fa-f]{4})', lambda m: chr(int(m.group(1), 16)), t)     # nazwy z archiwów Windows (#U0144 -> ń)
    t = re.sub(r'\((official|oficjalny)[^)]*\)', '', t, flags=re.I)
    t = re.sub(r'\[[^\]]*\]', '', t)
    return re.sub(r'\s+', ' ', t).strip(' -')


def convert(src, dst, af='loudnorm=I=-16:TP=-1.5:LRA=11,aresample=%d' % RATE):
    """Dowolny plik audio/wideo -> .sfr (IMA ADPCM stereo). af = łańcuch filtrów ffmpeg (domyślnie wyrównanie głośności)."""
    with tempfile.TemporaryDirectory() as td:
        wav = os.path.join(td, 'o.wav')
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', src, '-vn',
                        '-af', af,
                        '-ar', str(RATE), '-ac', '2', '-c:a', 'adpcm_ima_wav',
                        '-block_size', str(BLOCK), wav], check=True)
        d = open(wav, 'rb').read()
    pos = 12; fmt = None; data = None; frames = None
    while pos + 8 <= len(d):
        cid = d[pos:pos + 4]; sz = struct.unpack('<I', d[pos + 4:pos + 8])[0]
        body = d[pos + 8:pos + 8 + sz]
        if cid == b'fmt ':
            fmt = struct.unpack('<HHIIHH', body[:16]); spb = struct.unpack('<H', body[18:20])[0]
        elif cid == b'fact':
            frames = struct.unpack('<I', body[:4])[0]
        elif cid == b'data':
            data = body
        pos += 8 + sz + (sz & 1)
    assert fmt and data and fmt[0] == 0x11 and fmt[1] == 2 and fmt[4] == BLOCK, fmt
    nblocks = len(data) // BLOCK
    data = data[:nblocks * BLOCK]
    frames = min(frames or nblocks * spb, nblocks * spb)
    with open(dst, 'wb') as f:
        # nagłówek 32 B: magic, rate, kanały, blockAlign, próbek/blok, klatek, liczba bloków, rezerwa
        f.write(b'SFRM' + struct.pack('<IHHIIII', RATE, 2, BLOCK, spb, frames, nblocks, 0) + b'\0' * 4)
        f.write(data)
    return frames / RATE


def norm_key(t):
    return re.sub(r'[^0-9a-ząćęłńóśźż]+', '', t.lower())


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    append = '--append' in sys.argv
    if len(args) < 2:
        print(__doc__); sys.exit(1)
    src, out = args[0], args[1]
    os.makedirs(out, exist_ok=True)
    files = sorted(f for f in os.listdir(src) if f.lower().endswith(EXT))
    lines = []; first = 1
    if append and os.path.exists(os.path.join(out, 'playlist.txt')):
        lines = [l.strip() for l in open(os.path.join(out, 'playlist.txt'), encoding='utf-8') if '|' in l]
        first = len(lines) + 1
    have = set(norm_key(l.split('|', 1)[1]) for l in lines)
    i = first
    for fn in files:
        title = clean_title(fn)
        if norm_key(title) in have:
            print('pomijam (już jest na playliście): %s' % title); continue
        name = 'music%02d.sfr' % i
        dur = convert(os.path.join(src, fn), os.path.join(out, name))
        lines.append('%s|%s' % (name, title)); have.add(norm_key(title)); i += 1
        print('%s  %5.1fs  %s' % (name, dur, title))
    with open(os.path.join(out, 'playlist.txt'), 'w', encoding='utf-8') as f:
        f.write('\n'.join(lines) + '\n')


if __name__ == '__main__':
    main()
