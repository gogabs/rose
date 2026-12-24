#!/usr/bin/env python3
"""
Espectrograma e níveis de um WAV mono 16 bits, sem dependências.

  python tools/spectrogram.py entrada.wav saida.png [arquivo.pho]

Com o .pho, desenha as fronteiras dos fonemas e imprime o nível (dBFS)
de cada um, útil para calibrar a voz.
"""
import cmath
import math
import struct
import sys
import zlib


def read_wav(path):
    with open(path, "rb") as f:
        d = f.read()
    fs = struct.unpack("<I", d[24:28])[0]
    i = 12
    while i < len(d):
        cid, size = d[i:i + 4], struct.unpack("<I", d[i + 4:i + 8])[0]
        if cid == b"data":
            raw = d[i + 8:i + 8 + size]
            return fs, struct.unpack("<%dh" % (len(raw) // 2), raw)
        i += 8 + size
    raise SystemExit("sem bloco data")


def fft(x):
    n = len(x)
    if n == 1:
        return x
    ev, od = fft(x[0::2]), fft(x[1::2])
    out = [0] * n
    for k in range(n // 2):
        t = cmath.exp(-2j * math.pi * k / n) * od[k]
        out[k] = ev[k] + t
        out[k + n // 2] = ev[k] - t
    return out


def write_png(path, w, h, rows):
    def chunk(t, data):
        c = struct.pack(">I", len(data)) + t + data
        return c + struct.pack(">I", zlib.crc32(t + data) & 0xFFFFFFFF)
    raw = b"".join(b"\x00" + bytes(r) for r in rows)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def main():
    wav, png = sys.argv[1], sys.argv[2]
    pho = sys.argv[3] if len(sys.argv) > 3 else None
    fs, x = read_wav(wav)
    N, hop = 512, max(1, fs // 400)  # janela ~23 ms, passo 2,5 ms
    win = [0.5 - 0.5 * math.cos(2 * math.pi * i / (N - 1)) for i in range(N)]
    fmax = 8000
    nb = int(fmax / (fs / N))
    frames = []
    for s in range(0, max(1, len(x) - N), hop):
        seg = [x[s + i] / 32768.0 * win[i] for i in range(N)]
        sp = fft(seg)
        frames.append([20 * math.log10(abs(sp[k]) + 1e-9) for k in range(nb)])
    if not frames:
        raise SystemExit("áudio curto demais")
    top = max(max(f) for f in frames)
    H = nb * 2
    W = len(frames)
    marks = set()
    labels = []
    if pho:
        t = 0.0
        for line in open(pho, encoding="utf-8"):
            p = line.split()
            if len(p) < 2:
                continue
            labels.append((p[0], t, t + float(p[1])))
            t += float(p[1])
            marks.add(int(t / 1000 * fs / hop))
    rows = []
    for yy in range(H):
        k = nb - 1 - yy // 2
        row = []
        for xx in range(W):
            v = frames[xx][k]
            g = int(max(0, min(255, (v - (top - 70)) / 70 * 255)))
            if xx in marks:
                row += [255, 60, 60]
            elif (k * fs / N) % 1000 < fs / N:
                row += [g // 2, g // 2, 120]
            else:
                row += [255 - g, 255 - g, 255 - g]
        rows.append(row)
    write_png(png, W, H, rows)

    peak = max(abs(v) for v in x) / 32768.0
    rms = math.sqrt(sum(v * v for v in x) / len(x)) / 32768.0
    print("fs=%d dur=%.2fs pico=%.1f dBFS rms=%.1f dBFS" % (
        fs, len(x) / fs, 20 * math.log10(peak + 1e-9), 20 * math.log10(rms + 1e-9)))
    if labels:
        out = []
        for name, a, b in labels:
            i0, i1 = int(a / 1000 * fs), int(b / 1000 * fs)
            seg = x[i0:i1]
            if not seg:
                continue
            r = math.sqrt(sum(v * v for v in seg) / len(seg)) / 32768.0
            out.append("%s:%.0f" % (name, 20 * math.log10(r + 1e-9)))
        print(" ".join(out))


if __name__ == "__main__":
    main()
