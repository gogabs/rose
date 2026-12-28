"""Gera os alvos de formantes do inglês para as vozes que têm tabela própria
no português (Jade: voz feminina; Quartzo: medida na gravação).

uso: python tools/derive_en_klatt.py

Para cada fonema do inglês escolhe um fonema parecido do português e aplica a
mesma diferença que a voz tem para a Âmbar nesse fonema: razão nos formantes,
larguras de banda e loci; diferença em dB nas amplitudes. Escreve
data/en-US/klatt-<voz>.txt.
"""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PT = os.path.join(ROOT, "data", "pt-BR")
EN = os.path.join(ROOT, "data", "en-US")

REF = {
    "_": "_", "i": "i", "I": "i", "e": "e", "E": "E", "{": "a", "A": "a", "O": "O", "o": "o",
    "U": "u", "u": "u", "V": "6", "@": "6", "3": "6", "a": "a", "Y": "j", "W": "w", "R": "l", "j": "j",
    "w": "w", "r": "l", "l": "l", "5": "l", "4": "r", "p": "p", "b": "b", "t": "t", "d": "d",
    "k": "k", "g": "g", "p_h": "p", "t_h": "t", "k_h": "k", "tS": "tS", "dZ": "dZ", "f": "f",
    "v": "v", "T": "f", "D": "v", "s": "s", "z": "z", "S": "S", "Z": "Z", "h": "R", "m": "m",
    "n": "n", "N": "N", "p_}": "p", "t_?": "t", "k_}": "k",
}


def load(path):
    rows, order = {}, []
    for line in open(path, encoding="utf-8-sig"):
        if not line.strip() or line.startswith("#"):
            continue
        t = line.split()
        if len(t) < 20:
            continue
        rows[t[0]] = t[1:20]
        order.append(t[0])
    return rows, order


def num(s):
    return None if s == "-" else float(s)


def fmt(x):
    if x is None:
        return "-"
    return str(int(round(x))) if abs(x - round(x)) < 0.05 else f"{x:.1f}"


base, _ = load(os.path.join(PT, "klatt.txt"))
en, order = load(os.path.join(EN, "klatt.txt"))
for voice in ("jade", "quartzo"):
    vt, _ = load(os.path.join(PT, f"klatt-{voice}.txt"))
    out = [f"# Alvos do inglês para a voz {voice}: gerado por tools/derive_en_klatt.py",
           "# a partir de data/en-US/klatt.txt e da diferença entre a voz e a Âmbar no português.",
           "#sym F1 F2 F3 B1 B2 B3 AV AH AF A2 A3 A4 A5 A6 AB FNZ L2 L3 flags"]
    for sym in order:
        e = en[sym]
        r = REF.get(sym, sym)
        b, v = base.get(r), vt.get(r)
        vals = []
        for k in range(18):
            x = num(e[k])
            if x is None or b is None or v is None:
                vals.append(x)
                continue
            bx, vx = num(b[k]), num(v[k])
            if k < 6 or k >= 16:          # formantes, larguras, loci: razão
                if bx and vx:
                    x = x * vx / bx
            elif k == 15:                 # FNZ: fica
                pass
            else:                         # amplitudes: diferença em dB
                if bx is not None and vx is not None and x > 0:
                    x = max(0.0, x + (vx - bx))
            vals.append(x)
        out.append(" ".join([sym.ljust(4)] + [fmt(x) for x in vals] + [e[18]]))
    with open(os.path.join(EN, f"klatt-{voice}.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")
    print("ok:", voice)
