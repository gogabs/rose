#!/usr/bin/env python3
"""
Gera o roteiro de gravação do banco de difones.

Lê data/<idioma>/phonemes.txt, monta a lista de difones possíveis no
português do Brasil (com regras de fonotática para cortar os que não
existem) e cria logatomas (palavras sem sentido) que cobrem todos eles.
Cada logatoma cobre vários difones; os já cobertos são pulados.

Saída em corpus/<idioma>/:
  difones.txt   todos os difones-alvo
  prompts.tsv   id, fonemas (SAMPA), leitura, difones novos que ele cobre
  roteiro.txt   lista para ler em voz alta

Uso: python tools/gen_corpus.py [--lang pt-BR] [--out corpus]
"""
import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)


def load_phonemes(path):
    phs = {}
    with open(path, encoding="utf-8-sig") as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith("# ") or line == "#":
                continue
            p = line.split()
            if len(p) < 4:
                continue
            phs[p[0]] = {"cls": p[1], "voiced": p[2] == "1"}
    return phs


def classes(phs):
    by = {}
    for s, d in phs.items():
        by.setdefault(d["cls"], []).append(s)
    return by


# ---------------------------------------------------------------- fonotática

def build_targets(phs):
    by = classes(phs)
    oral = [v for v in by.get("vowel", []) if v != "6"]
    nasal = by.get("nvowel", [])
    vowels = oral + ["6"] + nasal
    glides_oral = ["j", "w"]
    glides_nasal = ["j~", "w~"]
    cons = [s for s, d in phs.items()
            if d["cls"] in ("stop", "affricate", "fricative", "nasal", "liquid", "tap", "rhotic")]
    voiceless = {s for s in cons if not phs[s]["voiced"]}

    obstruent_obstruent = {
        ("p", "t"), ("p", "s"), ("p", "n"), ("b", "s"), ("b", "t"), ("b", "d"),
        ("b", "Z"), ("b", "v"), ("b", "m"), ("k", "t"), ("k", "s"), ("k", "S"),
        ("g", "n"), ("g", "m"), ("t", "m"), ("t", "n"), ("d", "v"), ("d", "m"),
        ("d", "Z"), ("f", "t"), ("k", "n"),
    }

    def ok(a, b):
        A = phs[a]["cls"] if a != "_" else "pause"
        B = phs[b]["cls"] if b != "_" else "pause"
        if a == "_" and b == "_":
            return False
        # início de enunciado
        if a == "_":
            return b not in ("r", "L", "J", "6", "j~", "w~", "dZ")
        # fim de enunciado
        if b == "_":
            return A in ("vowel", "nvowel", "glide") or a in ("s", "R", "S")
        # N (nasal velar) só entre vogal nasal e k/g
        if a == "N" or b == "N":
            return (b in ("k", "g")) if a == "N" else (A == "nvowel")
        # africadas só antes de i
        if a in ("tS", "dZ"):
            return b in ("i", "i~", "j")  # j: prédio, pátio
        # tepe: só antes de vogal ou semivogal
        if a == "r":
            return B in ("vowel", "nvowel") or b in glides_oral
        if b == "r":
            return A in ("vowel", "nvowel", "glide") or a in ("p", "b", "t", "d", "k", "g", "f", "v")
        # lh e nh: só entre vogais
        if a in ("L", "J"):
            return B in ("vowel", "nvowel")
        if b in ("L", "J"):
            return A in ("vowel", "nvowel", "glide")
        # semivogais nasais só depois de vogal nasal
        if b in glides_nasal:
            return A == "nvowel"
        if A == "nvowel" and b in glides_oral:
            return False
        # semivogais orais: depois de vogal ou de consoante (k w, l j)
        if B == "glide":
            return A in ("vowel", "nvowel") or A in ("stop", "liquid", "tap", "fricative", "nasal", "rhotic")
        # vogal + qualquer coisa (permitidas acima), consoante + vogal
        if A in ("vowel", "nvowel", "glide"):
            return True
        if B in ("vowel", "nvowel"):
            return True
        # consoante + consoante
        if a == "s":
            return b in voiceless
        if a == "z":
            return b not in voiceless
        if a == "R":
            return True
        if b == "l":
            return a in ("p", "b", "t", "d", "k", "g", "f", "v")
        return (a, b) in obstruent_obstruent

    units = ["_"] + vowels + glides_oral + glides_nasal + cons
    targets = [(a, b) for a in units for b in units if ok(a, b)]
    return targets, set(vowels), set(glides_oral + glides_nasal), set(cons)


# ---------------------------------------------------------------- logatomas

def make_logatome(a, b, vowels, glides, cons):
    """Sequência de fonemas que contém o difone a-b em contexto natural."""
    seq = []
    # contexto à esquerda
    if a != "_":
        if a in vowels:
            seq += ["p", "a", "p"] if a == "6" else ["p"]
        elif a in ("j~", "w~"):
            seq += ["p", "a~"]
        elif a in glides:
            seq += ["p", "a"]
        else:
            seq += ["a"]
        seq.append(a)
    if b != "_":
        seq.append(b)
        # contexto à direita
        if b in vowels:
            seq += ["p", "a"]
        elif b in glides:
            # depois de vogal é ditongo (pai-pa); depois de consoante ou
            # no início, a semivogal abre a sílaba (kua-pa, ia-pa)
            seq += ["p", "a"] if a in vowels or a in glides else ["a", "p", "a"]
        elif b in ("tS", "dZ"):
            seq += ["i"]
        else:
            seq += ["a"]
    # 6 só aparece átono depois da tônica: garante uma sílaba antes
    if seq and seq[0] == "6":
        seq = ["p", "a", "p"] + seq
    return seq


def diphones_of(seq):
    full = ["_"] + seq + ["_"]
    return [(full[i], full[i + 1]) for i in range(len(full) - 1)]


# ---------------------------------------------------------------- leitura

HINT = {
    "a": "a", "6": "a", "e": "ê", "E": "é", "i": "i", "o": "ô", "O": "ó", "u": "u",
    "a~": "ã", "e~": "ẽ", "i~": "ĩ", "o~": "õ", "u~": "ũ",
    "j": "i", "w": "u", "j~": "i", "w~": "o",
    "p": "p", "b": "b", "t": "t", "d": "d", "k": "k", "g": "g",
    "tS": "tch", "dZ": "dj", "f": "f", "v": "v", "s": "ss", "z": "z",
    "S": "x", "Z": "j", "m": "m", "n": "n", "J": "nh", "l": "l", "L": "lh",
    "r": "r", "R": "rr",
}


def syllabify(seq, vowels, glides):
    """Divide em sílabas para a leitura (aproximado)."""
    nuc = [i for i, p in enumerate(seq) if p in vowels]
    if not nuc:
        return [seq]
    cuts = []
    for k in range(len(nuc) - 1):
        p, q = nuc[k], nuc[k + 1]
        while p + 1 < q and seq[p + 1] in glides:
            p += 1
        between = q - p - 1
        if between <= 1:
            cuts.append(p + 1)
        elif seq[q - 1] in ("l", "r") and seq[q - 2] in ("p", "b", "t", "d", "k", "g", "f", "v"):
            cuts.append(q - 2)
        elif seq[q - 1] in glides:
            cuts.append(q - 2)
        else:
            cuts.append(q - 1)
    sylls, s = [], 0
    for c in cuts:
        sylls.append(seq[s:c])
        s = c
    sylls.append(seq[s:])
    return sylls


def reading(seq, target, vowels, glides):
    sylls = syllabify(seq, vowels, glides)
    # tônica: a sílaba do alvo, exceto quando o alvo tem 6 (átono)
    pos = None
    full = ["_"] + seq + ["_"]
    for i in range(len(full) - 1):
        if (full[i], full[i + 1]) == target:
            pos = i if target[1] != "_" else max(0, i - 1)  # índice em seq
            pos = min(pos, len(seq) - 1)
            break
    idx, acc = 0, 0
    for k, sy in enumerate(sylls):
        if pos is not None and acc <= pos < acc + len(sy):
            idx = k
        acc += len(sy)
    # [6] é sempre pós-tônico: a tônica fica antes da primeira sílaba com 6
    first6 = next((k for k, sy in enumerate(sylls) if "6" in sy), None)
    if first6 is not None and first6 > 0:
        idx = min(idx, first6 - 1)
    out = []
    for k, sy in enumerate(sylls):
        txt = "".join(HINT.get(p, p) for p in sy)
        out.append(txt.upper() if k == idx else txt)
    return "-".join(out)


# ---------------------------------------------------------------- main

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lang", default="pt-BR")
    ap.add_argument("--out", default=os.path.join(ROOT, "corpus"))
    args = ap.parse_args()

    phs = load_phonemes(os.path.join(ROOT, "data", args.lang, "phonemes.txt"))
    targets, vowels, glides, cons = build_targets(phs)
    tset = set(targets)

    covered = set()
    prompts = []
    for t in targets:
        if t in covered:
            continue
        seq = make_logatome(t[0], t[1], vowels, glides, cons)
        new = [d for d in diphones_of(seq) if d in tset and d not in covered]
        if t not in new:
            print("aviso: logatoma não cobre", t, seq, file=sys.stderr)
            continue
        covered.update(new)
        prompts.append((seq, t, new))

    outdir = os.path.join(args.out, args.lang)
    os.makedirs(outdir, exist_ok=True)

    with open(os.path.join(outdir, "difones.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("# %d difones-alvo\n" % len(targets))
        for a, b in targets:
            f.write("%s-%s\n" % (a, b))

    with open(os.path.join(outdir, "prompts.tsv"), "w", encoding="utf-8", newline="\n") as f:
        f.write("id\tfonemas\tleitura\tdifones\n")
        for i, (seq, t, new) in enumerate(prompts, 1):
            f.write("%04d\t%s\t%s\t%s\n" % (
                i, " ".join(seq), reading(seq, t, vowels, glides),
                " ".join("%s-%s" % d for d in new)))

    with open(os.path.join(outdir, "roteiro.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("Roteiro de gravação (%s): %d itens\n" % (args.lang, len(prompts)))
        f.write("Sílaba em MAIÚSCULAS = tônica. Leia num tom só, sem entonação de pergunta ou fim de frase.\n")
        f.write("Grave cada item num arquivo próprio: 0001.wav, 0002.wav, ...\n\n")
        for i, (seq, t, new) in enumerate(prompts, 1):
            f.write("%04d   %-22s  [%s]\n" % (i, reading(seq, t, vowels, glides), " ".join(seq)))

    missing = tset - covered
    print("fonemas: %d | difones-alvo: %d | itens para gravar: %d | sem cobertura: %d"
          % (len(phs), len(targets), len(prompts), len(missing)))
    print("saída em", outdir)


if __name__ == "__main__":
    main()
