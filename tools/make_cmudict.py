"""Gera data/en-US/cmudict.txt a partir do CMUdict (github.com/cmusphinx/cmudict).

uso: python tools/make_cmudict.py caminho/cmudict.dict caminho/LICENSE

Fica só a primeira pronúncia de cada palavra (as variantes "palavra(2)" saem),
em ARPAbet com os dígitos de tônica (1 primária, 2 secundária, 0 átona);
a g2p do inglês (engine/src/g2p_en.rs) converte para os fonemas do Rose.
"""
import re, sys, os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
src, lic = sys.argv[1], sys.argv[2]
OUT = os.path.join(ROOT, "data", "en-US", "cmudict.txt")
word_ok = re.compile(r"^[a-z][a-z'.\-]*$")
phone_ok = re.compile(r"^[A-Z]{1,2}[012]?$")

seen, rows = set(), []
for line in open(src, encoding="utf-8", errors="replace"):
    line = line.split("#", 1)[0].strip()
    if not line:
        continue
    w, _, ph = line.partition(" ")
    if "(" in w or not word_ok.match(w) or w in seen:
        continue
    ph = ph.split()
    if not ph or not all(phone_ok.match(p) for p in ph):
        continue
    seen.add(w)
    rows.append(f"{w} {' '.join(ph)}")

with open(OUT, "w", encoding="utf-8", newline="\n") as f:
    f.write("# Pronúncias do inglês americano: CMU Pronouncing Dictionary (cmudict),\n")
    f.write("# só a primeira variante de cada palavra. Licença original:\n#\n")
    for l in open(lic, encoding="utf-8"):
        f.write(("# " + l.rstrip()).rstrip() + "\n")
    f.write("#\n")
    for r in rows:
        f.write(r + "\n")
print(f"{len(rows)} palavras -> {OUT}")
