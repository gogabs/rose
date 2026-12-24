"""Terminações com qualidade de E/O tônico previsível (segundo o eSpeak).
uso: suffixes.py diff.tsv.all [minN] [pureza]"""
import sys, collections
rows = [l.rstrip("\n").split("\t") for l in open(sys.argv[1], encoding="utf-8")]
minn = int(sys.argv[2]) if len(sys.argv) > 2 else 12
pur = float(sys.argv[3]) if len(sys.argv) > 3 else 0.9
st = collections.defaultdict(lambda: [0, 0, 0, 0])  # aberta, fechada, erros nossos, freq
for w, fr, a, b, *_ in rows:
    vow = a.lower()
    for L in range(2, 7):
        if L >= len(w):
            break
        suf = w[-L:]
        if vow not in suf:
            continue
        s = st[suf]
        s[0 if a in "EO" else 1] += 1
        s[2] += a != b
        s[3] += int(fr)
out = []
for suf, (o, c, err, fr) in st.items():
    n = o + c
    if n < minn:
        continue
    p = max(o, c) / n
    if p < pur or err < 3:
        continue
    out.append((err, suf, "aberta" if o > c else "fechada", n, p))
out.sort(reverse=True)
for err, suf, q, n, p in out[:120]:
    print(f"-{suf:8} {q:8} n={n:4} pureza={p:.2f} corrige={err}")
