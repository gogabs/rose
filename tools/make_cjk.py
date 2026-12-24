"""Gera data/pt-BR/cjk.txt a partir de Unihan_Readings.txt (Unicode).

Uma linha por leitura: "m <pinyin> <cps em hex...>" (mandarim, sem tom)
ou "j <on'yomi> <cps...>" (japonês: on'yomi, ou kun'yomi se não houver).
Só o plano básico (U+3400-U+9FFF, U+F900-U+FAFF).
uso: make_cjk.py Unihan_Readings.txt saida.txt
"""
import sys, unicodedata, collections

def plain(s):
    s = s.replace("ü", "v").replace("Ü", "v")
    s = "".join(ch for ch in unicodedata.normalize("NFD", s) if not unicodedata.combining(ch))
    return s.lower().replace("ü", "v")

mand, jon, jkun = {}, {}, {}
for line in open(sys.argv[1], encoding="utf-8"):
    if not line.startswith("U+"):
        continue
    cp, field, val = line.rstrip("\n").split("\t", 2)
    c = int(cp[2:], 16)
    if not (0x3400 <= c <= 0x9FFF or 0xF900 <= c <= 0xFAFF):
        continue
    first = val.split()[0]
    if field == "kMandarin":
        mand[c] = plain(first)
    elif field == "kJapaneseOn":
        jon[c] = first.lower()
    elif field == "kJapaneseKun":
        jkun[c] = first.lower().split("-")[0]

jap = dict(jkun)
jap.update(jon)

def groups(d):
    g = collections.defaultdict(list)
    for c, r in d.items():
        if r.isascii() and r.isalpha():
            g[r].append(c)
    return g

with open(sys.argv[2], "w", encoding="utf-8", newline="\n") as f:
    f.write("# Leituras de ideogramas (Unihan, Unicode Character Database).\n"
            "# Copyright (c) 1991-2025 Unicode, Inc. Licença Unicode v3:\n"
            "# https://www.unicode.org/license.txt\n"
            "# m = mandarim (pinyin sem tom), j = japonês (on'yomi; kun'yomi se faltar)\n")
    for tag, d in (("m", mand), ("j", jap)):
        for r, cs in sorted(groups(d).items()):
            f.write(f"{tag} {r} " + " ".join(f"{c:X}" for c in sorted(cs)) + "\n")
print(f"mandarim {len(mand)}, japonês {len(jap)}")
