"""Varredura de pronúncia: compara a transcrição do Rose com a do eSpeak NG
(só como referência; ele também erra) e agrupa as diferenças por padrão.

uso: python tools/sweep.py lista_freq.txt [N] [saida.tsv]

lista_freq.txt: "palavra frequência" por linha (ex.: pt_br_50k.txt).
Compara, de forma grosseira e por isso robusta às convenções de cada um:
  - tônica: quantas vogais antes da tônica;
  - consoantes: esqueleto (r/R, s/z, ch/j, lh, nh, ks...);
  - nasalidade da vogal tônica.
Escreve um resumo por padrão (mais frequentes primeiro) e, em saida.tsv,
todas as diferenças: padrão, palavra, frequência, eSpeak, Rose.
Cache do eSpeak em build/espeak_cache.json.
"""
import collections, json, os, re, shutil, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, "build", "rose.exe")
DATA = os.path.join(ROOT, "data", "pt-BR")
CACHE = os.path.join(ROOT, "build", "espeak_cache.json")

freq = sys.argv[1]
N = int(sys.argv[2]) if len(sys.argv) > 2 else 50000
out = sys.argv[3] if len(sys.argv) > 3 else os.path.join(ROOT, "build", "sweep.tsv")
ok = re.compile(r"^[a-záéíóúâêôãõàçü]{2,}$")
words, freqs = [], {}
for line in open(freq, encoding="utf-8-sig"):
    p = line.split()
    if len(p) == 2 and ok.match(p[0]) and p[0] not in freqs:
        words.append(p[0])
        freqs[p[0]] = int(p[1])
    if len(words) >= N:
        break

ESPEAK = shutil.which("espeak-ng") or r"C:\Program Files\eSpeak NG\espeak-ng.exe"
cache = json.load(open(CACHE, encoding="utf-8")) if os.path.exists(CACHE) else {}


def one(w):
    r = subprocess.run([ESPEAK, "-q", "-v", "pt-br", "-x", w], capture_output=True, text=True, encoding="utf-8")
    return " ".join(r.stdout.split())


miss = [w for w in words if w not in cache]
if miss:
    print(f"eSpeak: {len(miss)} palavras novas...", file=sys.stderr)
    with ThreadPoolExecutor(16) as ex:
        for w, r in zip(miss, ex.map(one, miss)):
            cache[w] = r
    os.makedirs(os.path.dirname(CACHE), exist_ok=True)
    json.dump(cache, open(CACHE, "w", encoding="utf-8"), ensure_ascii=False)

tmp = tempfile.mkdtemp()
ff = os.path.join(tmp, "f.txt")
open(ff, "w", encoding="utf-8").write("\n\n".join(words))
ours = {}
for l in subprocess.run([EXE, "-d", DATA, "-x", "-f", ff], capture_output=True, text=True,
                        encoding="utf-8").stdout.split("\n"):
    if "\t" in l:
        w, ph = l.split("\t", 1)
        ours.setdefault(w, ph)
shutil.rmtree(tmp, ignore_errors=True)

# ---- eSpeak -> forma grosseira ----------------------------------------------
E_VOW = set("aeiouEO&yU@")


def es_parse(s):
    """devolve (vogais antes da tônica, esqueleto de consoantes, tônica nasal)"""
    s = s.replace("@-", "").replace(",", "").replace(";", "").replace("-", "")
    s = s.split(" ")[0]
    cons, nv, st, stn = [], 0, None, False
    i, prev_v = 0, False
    while i < len(s):
        c = s[i]
        if c == "'":
            st = nv
            i += 1
            continue
        two = s[i:i + 2]
        if two in ("tS", "dZ", "n^", "lj"):
            cons.append({"tS": "tS", "dZ": "dZ", "n^": "J", "lj": "L"}[two])
            i += 2
            prev_v = False
            continue
        if c in E_VOW:
            # I/U depois de vogal = semivogal (eI, oI, aU)
            if c in "IU" and prev_v:
                i += 1
                continue
            if c == "@":
                i += 1
                continue
            if st == nv and s[i + 1:i + 2] in ("~", "N") or (st == nv and i + 1 < len(s) and s[i + 1] == "~"):
                stn = True
            nv += 1
            prev_v = True
            i += 1
            continue
        if c == "I" and prev_v:
            i += 1
            continue
        if c == "~":
            if st == nv - 1:
                stn = True
            i += 1
            continue
        if c == "N":
            if st == nv - 1:
                stn = True
            i += 1
            prev_v = False
            continue
        m = {"x": "R", "r": "R", "*": "r", "R": "r", "w": None, "j": None}.get(c, c)
        if m and m.isalpha():
            cons.append(m)
        prev_v = False
        i += 1
    return st, " ".join(cons), stn


# ---- Rose -> forma grosseira -------------------------------------------------
R_VOW = {"a", "e", "E", "i", "o", "O", "u", "6", "a~", "e~", "i~", "o~", "u~", "6~"}


def our_parse(s):
    ph = s.split()
    cons, nv, st, stn = [], 0, None, False
    for k, p in enumerate(ph):
        stress = p.startswith("'")
        q = p.lstrip("'")
        if q == "I":  # vogal de apoio: o eSpeak não marca
            continue
        if q in R_VOW:
            if stress:
                st = nv
                stn = q.endswith("~")
            nv += 1
            continue
        if q in ("j", "w", "j~", "w~"):
            continue
        prev = ph[k - 1].lstrip("'") if k else ""
        nxt = ph[k + 1].lstrip("'") if k + 1 < len(ph) else ""
        # murmúrio nasal inserido depois de vogal nasal: o eSpeak escreve N
        if q in ("m", "n", "N") and prev.endswith("~") and (not nxt or nxt not in R_VOW):
            continue
        cons.append(q)
    return st, " ".join(cons), stn


groups = collections.defaultdict(list)
for w in words:
    e, o = cache.get(w), ours.get(w)
    if not e or not o:
        continue
    es, ec, en = es_parse(e)
    os_, oc, on = our_parse(o)
    if es is not None and os_ is not None and es != os_:
        groups[f"tônica: eSpeak na vogal {es + 1}, Rose na {os_ + 1}"].append((w, e, o))
    if ec != oc:
        a, b = ec.split(), oc.split()
        sm = collections.Counter(a) - collections.Counter(b)
        sb = collections.Counter(b) - collections.Counter(a)
        key = "consoante: eSpeak %s / Rose %s" % (" ".join(sorted(sm.elements())) or "-", " ".join(sorted(sb.elements())) or "-")
        groups[key].append((w, e, o))
    if es is not None and es == os_ and en != on:
        groups["tônica nasal: eSpeak %s, Rose %s" % ("sim" if en else "não", "sim" if on else "não")].append((w, e, o))

order = sorted(groups.items(), key=lambda kv: -sum(freqs[w] for w, _, _ in kv[1]))
with open(out, "w", encoding="utf-8") as f:
    for key, lst in order:
        for w, e, o in lst:
            f.write(f"{key}\t{w}\t{freqs[w]}\t{e}\t{o}\n")
total = sum(len(v) for v in groups.values())
print(f"{len(words)} palavras, {total} diferenças em {len(groups)} padrões -> {out}")
for key, lst in order[:int(os.environ.get("TOP", "60"))]:
    ex = ", ".join(w for w, _, _ in lst[:8])
    print(f"{len(lst):5d}  {key}  |  {ex}")
