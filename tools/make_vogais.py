"""Gera data/pt-BR/vogais.txt.
uso: make_vogais.py diff.tsv.all saida [diff_depois.tsv]
1ª passada: só regras de terminação. 2ª (com diff_depois): acrescenta
as palavras que ainda divergem como exceções."""
import sys, collections
rows = [l.rstrip("\n").split("\t") for l in open(sys.argv[1], encoding="utf-8")]
import re
def stress_pos(w):
    """índice da vogal tônica pela regra geral (palavra sem acento gráfico)"""
    groups = [m.start() for m in re.finditer(r"[aeiou]+", w.replace("qu", "q_").replace("gu", "g_"))]
    if not groups:
        return -1
    penult = re.search(r"([aeo]|[aeo]s|em|ens|am)$", w) is not None
    g = groups[-2] if penult and len(groups) >= 2 else groups[-1]
    m = re.match(r"[aeiou]+", w[g:])
    seg = m.group(0)
    for i, ch in enumerate(seg):        # dentro do grupo: a vogal e/o
        if ch in "eo":
            return g + i
    return -1
st = collections.defaultdict(lambda: [0, 0])
for w, fr, a, b, *_ in rows:
    if re.search(r"[áéíóúâêôãõà]", w):
        continue
    sp = stress_pos(w)
    if sp < 0 or w[sp] != a.lower():
        continue
    for L in range(2, 7):
        if L > len(w) - 1 or len(w) - L > sp:
            continue
        st[w[-L:]][0 if a in "EO" else 1] += 1
rules = {}
for suf, (o, c) in st.items():
    n = o + c
    if n >= 10 and o / n >= 0.88:
        rules[suf] = "aberta"
# poda: regra que a terminação mais curta já cobre com o mesmo valor
for suf in sorted(rules, key=len, reverse=True):
    for L in range(len(suf) - 1, 1, -1):
        if suf[-L:] in rules:
            del rules[suf]
            break
words = {}
if len(sys.argv) > 3:
    for l in open(sys.argv[3], encoding="utf-8-sig"):
        w, fr, a, b, *_ = l.rstrip("\n").split("\t")
        words[w] = "aberta" if a in "EO" else "fechada"
# correções manuais (eSpeak erra: substantivos com vogal fechada etc.)
words.update({'olho': 'fechada', 'molho': 'fechada', 'troco': 'fechada', 'topo': 'fechada',
              'torre': 'fechada', 'piloto': 'fechada', 'grega': 'aberta'})
with open(sys.argv[2], "w", encoding="utf-8") as f:
    f.write("# Qualidade do E/O tônico sem acento gráfico: aberta (é, ó) ou fechada (ê, ô).\n"
            "# Palavra inteira ou -terminação (que precisa conter a vogal tônica).\n"
            "# A palavra inteira vence; entre terminações vale a mais longa.\n"
            "# Sem regra, a vogal é fechada.\n\n# terminações\n")
    for s in sorted(rules, key=lambda s: s[::-1]):
        f.write(f"-{s}\t{rules[s]}\n")
    if words:
        f.write("\n# palavras\n")
        for w in sorted(words):
            f.write(f"{w}\t{words[w]}\n")
print(f"{len(rules)} terminações, {len(words)} palavras")

