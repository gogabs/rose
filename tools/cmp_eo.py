"""Compara a qualidade do E/O tônico entre o eSpeak NG e o Rose.
uso: cmp_eo.py lista_freq rose.exe datadir N saida.tsv
"""
import re, subprocess, sys, tempfile, os

freq, exe, data, N, out = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4]), sys.argv[5]
SKIP = int(sys.argv[6]) if len(sys.argv) > 6 else 0
ok = re.compile(r"^[a-záéíóúâêôãõàçü]{3,}$")
words, freqs = [], {}
for line in open(freq, encoding="utf-8-sig"):
    p = line.split()
    if len(p) == 2 and ok.match(p[0]):
        words.append(p[0]); freqs[p[0]] = int(p[1])
    if len(words) >= N:
        break

tmp = tempfile.mkdtemp()
from concurrent.futures import ThreadPoolExecutor
import shutil
ESPEAK = shutil.which("espeak-ng")
def one(w):
    r = subprocess.run([ESPEAK, "-q", "-v", "pt-br", "-x", w],
                       capture_output=True, text=True, encoding="utf-8")
    return " ".join(r.stdout.split())
import json
cache_f = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'espeak_cache.json')
cache = json.load(open(cache_f, encoding='utf-8')) if os.path.exists(cache_f) else {}
miss = [w for w in words if w not in cache]
with ThreadPoolExecutor(16) as ex:
    for w, r in zip(miss, ex.map(one, miss)):
        cache[w] = r
if miss:
    json.dump(cache, open(cache_f, 'w', encoding='utf-8'), ensure_ascii=False)
es = [cache[w] for w in words]

ff = os.path.join(tmp, "f.txt")
with open(ff, "w", encoding="utf-8") as f:
    f.write("\n\n".join(words))  # parágrafos separados
fl = subprocess.run([exe, "-d", data, "-x", "-f", ff], capture_output=True,
                    text=True, encoding="utf-8").stdout.split("\n")
ours = {}
for l in fl:
    if "\t" in l:
        w, ph = l.split("\t", 1)
        ours.setdefault(w, ph)

def es_vowel(s):
    i = s.find("'")
    if i < 0:
        return None
    m = re.match(r"[^aeiouEO&]*([aeiouEO&])", s[i + 1:])
    return m.group(1) if m else None

def our_vowel(s):
    m = re.search(r"'(\S+)", s)
    return m.group(1).rstrip("~") if m and not m.group(1).endswith("~") else None

rows, allrows, agree, total = [], [], 0, 0
for w, e in list(zip(words, es))[SKIP:]:
    o = ours.get(w)
    if not o:
        continue
    a, b = es_vowel(e), our_vowel(o)
    if a is None or b is None:
        continue
    if a.lower() in "eo" and b.lower() in "eo" and a.lower() == b.lower():
        total += 1
        if a == b:
            agree += 1
        allrows.append((w, freqs[w], a, b, e, o))
        if a != b:
            rows.append((w, freqs[w], a, b, e, o))
with open(out, "w", encoding="utf-8") as f:
    for r in rows:
        f.write("\t".join(map(str, r)) + "\n")
with open(out + '.all', 'w', encoding='utf-8') as f:
    for r in allrows:
        f.write('\t'.join(map(str, r)) + '\n')
print(f"comparadas {total}, iguais {agree} ({100*agree/max(total,1):.1f}%), diferentes {len(rows)}")
