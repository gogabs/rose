"""Separa uma gravação contínua em N falas.
uso: split_rec.py completa.wav pasta_saida N

Fala = trecho com energia perto do pico da gravação e pelo menos 0,6 s
(respirações e cliques ficam de fora). Trechos separados por menos de
150 ms se juntam (oclusivas). Se faltarem falas, o trecho mais longo é
partido na sua maior pausa interna, até dar N.
Grava 01.wav..NN.wav com 150 ms de margem e mostra a duração de cada uma.
"""
import sys, wave, struct, math, os

src, outdir, N = sys.argv[1], sys.argv[2], int(sys.argv[3])
w = wave.open(src)
fs, n = w.getframerate(), w.getnframes()
x = struct.unpack("<%dh" % n, w.readframes(n))
hop = int(fs * 0.010)
env = [10 * math.log10(sum(v * v for v in x[i:i + hop]) / hop + 1) for i in range(0, n - hop, hop)]
s = sorted(env)
floor, peak = s[len(s) // 10], s[int(len(s) * 0.98)]
thr = floor + 0.25 * (peak - floor)
on = [e > thr for e in env]

raw, i = [], 0
while i < len(on):
    j = i
    while j < len(on) and on[j] == on[i]:
        j += 1
    if on[i]:
        raw.append([i, j])
    i = j
merged = []
for a, b in raw:
    if merged and a - merged[-1][1] < 15:
        merged[-1][1] = b
    else:
        merged.append([a, b])
utt = [r for r in merged if r[1] - r[0] >= 60 and max(env[r[0]:r[1]]) > peak - 20]

def inner_gap(a, b):
    """ponto de menor energia (média de 150 ms) entre 30% e 70% do trecho"""
    best, mid = None, None
    for k in range(a + (b - a) * 3 // 10, a + (b - a) * 7 // 10):
        e = sum(env[k - 7:k + 8]) / 15
        if best is None or e < best:
            best, mid = e, k
    return (round(peak - best), mid)

while len(utt) < N:
    longest = max(range(len(utt)), key=lambda q: utt[q][1] - utt[q][0])
    a, b = utt[longest]
    g, mid = inner_gap(a, b)
    if mid is None:
        sys.exit(f"não consegui chegar a {N} falas (tenho {len(utt)})")
    print(f"partindo o trecho {a / 100:.2f}-{b / 100:.2f}s na pausa de {g * 10} ms em {mid / 100:.2f}s")
    utt[longest:longest + 1] = [[a, mid], [mid, b]]
if len(utt) > N:
    sys.exit(f"achei {len(utt)} falas, esperava {N}")

os.makedirs(outdir, exist_ok=True)
pad = 15
for k, (a, b) in enumerate(utt):
    lo_lim = utt[k - 1][1] if k else 0
    hi_lim = utt[k + 1][0] if k + 1 < len(utt) else len(env)
    s0, s1 = max(a - pad, lo_lim), min(b + pad, hi_lim)
    y = x[s0 * hop:s1 * hop]
    o = wave.open(os.path.join(outdir, f"{k + 1:02d}.wav"), "wb")
    o.setnchannels(1); o.setsampwidth(2); o.setframerate(fs)
    o.writeframes(struct.pack("<%dh" % len(y), *y))
    o.close()
    print(f"{k + 1:02d} início {s0 / 100:6.2f}s  dur {(s1 - s0) / 100:4.2f}s")
