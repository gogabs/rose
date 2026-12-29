"""Monta o roteiro de gravação de uma voz nova (português do Brasil).

    python tools/roteiro.py

Lê as frases de corpus/pt-BR/frases-*.txt, transcreve com o próprio Rose
(build/rose.exe -x) e escreve em corpus/pt-BR/:

  roteiro-frases.txt   as frases, ordenadas para que as primeiras já cubram o
                       máximo de pares de sons (difones) e trios (trifones):
                       se a gravação parar no meio, o que foi gravado rende mais
  roteiro-difones.txt  palavras inventadas ("logatomas") dentro de uma frase
                       fixa, escolhidas para cobrir todo par de sons que o
                       português permite: base de uma voz de difones e reforço
                       para o modelo paramétrico
  cobertura.txt        quantos difones as frases cobrem, quais faltam, e a
                       duração estimada de cada parte

Formato dos roteiros: identificador, TAB, texto. O identificador vira o nome
do arquivo de áudio (f0001.wav, d0001.wav).
"""
import glob
import math
import os
import subprocess
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
EXE = os.path.join(ROOT, "build", "rose.exe")
DADOS = os.path.join(ROOT, "data", "pt-BR")
CORPUS = os.path.join(ROOT, "corpus", "pt-BR")
MOLDURA = ("Diga ", " de novo.")
PAUSA = "_"


def transcrever(texto):
    """Lista de (palavra, [fonemas]) e None nas pausas de pontuação."""
    r = subprocess.run([EXE, "-d", DADOS, "-x", texto], capture_output=True, check=True)
    out = []
    for linha in r.stdout.decode("utf-8", "replace").splitlines():
        if not linha.strip():
            continue
        if linha.startswith("|"):
            out.append(None)
            continue
        if "\t" not in linha:
            continue
        w, ph = linha.split("\t", 1)
        out.append((w, [p.lstrip("'") for p in ph.split()]))
    return out


def fones_frase(texto):
    """Sequência de fonemas da frase, com pausa no começo, no fim e na pontuação."""
    seq = [PAUSA]
    for item in transcrever(texto):
        if item is None:
            if seq[-1] != PAUSA:
                seq.append(PAUSA)
        else:
            seq.extend(item[1])
    if seq[-1] != PAUSA:
        seq.append(PAUSA)
    return seq


def pares(seq):
    return {(a, b) for a, b in zip(seq, seq[1:]) if not (a == PAUSA and b == PAUSA)}


def trios(seq):
    return set(zip(seq, seq[1:], seq[2:]))


# ---- logatomas ----

ATAQUES = ["", "p", "b", "t", "d", "c", "g", "f", "v", "ç", "z", "ch", "j", "m", "n", "nh", "l", "lh", "r", "rr",
           "pr", "br", "tr", "dr", "cr", "gr", "fr", "vr", "pl", "bl", "cl", "gl", "fl"]
VOGAIS = ["a", "ê", "é", "i", "ô", "ó", "u"]
CODAS = ["", "s", "r", "l", "n", "i", "u"]


def soletra(ataque, vogal):
    frente = vogal[0] in "eêéií"
    if ataque == "c" and frente:
        ataque = "qu"
    elif ataque == "g" and frente:
        ataque = "gu"
    elif ataque == "ç" and frente:
        ataque = "ss"
    elif ataque in ("cr", "gr", "cl", "gl", "pr", "br"):
        pass
    return ataque + vogal


def coda(vogal, c, seguinte):
    if c == "n":
        return vogal + ("m" if seguinte[:1] in ("p", "b") else "n")
    if c in ("i", "u"):
        if vogal in ("i", "u") and c == vogal[0]:
            return None
        return vogal + c
    return vogal + c


def candidatos():
    vistos = set()
    for a in ATAQUES:
        for v in VOGAIS:
            for c in CODAS:
                s = coda(soletra(a, v), c, "t")
                if s:
                    vistos.add("ta" + s + "ta")
    for v in VOGAIS:
        for c in ("s", "r", "l", "n", "i", "u"):
            for a in ATAQUES:
                if a in ("", "rr", "nh", "lh"):
                    continue
                s = coda("t" + v, c, a)
                if s:
                    vistos.add(s + soletra(a, "a"))
    for v1 in ["a", "e", "i", "o", "u"]:
        for v2 in ["á", "é", "í", "ó", "ú", "ê", "ô"]:
            vistos.add("t" + v1 + v2 + "ta")
    for a in ATAQUES:
        if a in ("rr",):
            continue
        for v in VOGAIS:
            vistos.add(soletra(a, v) + "ta")
            for fim in ("a", "e", "o"):
                vistos.add("ta" + soletra(a, fim))
    return sorted(vistos)


def transcrever_lote(palavras, lote=250):
    res = {}
    for i in range(0, len(palavras), lote):
        parte = palavras[i:i + lote]
        itens = [x for x in transcrever(", ".join(parte)) if x is not None]
        for w, ph in itens:
            res[w] = ph
    return res


def main():
    if not os.path.exists(EXE):
        sys.exit("compile antes: .\\build.ps1")
    frases = []
    for arq in sorted(glob.glob(os.path.join(CORPUS, "frases-*.txt"))):
        with open(arq, encoding="utf-8") as f:
            for linha in f:
                linha = linha.strip()
                if linha and not linha.startswith("#"):
                    frases.append(linha)
    # frases: ordem gulosa por difones e trifones novos (por raiz do tamanho)
    info = [(t, fones_frase(t)) for t in frases]
    di_tot, tri_tot = set(), set()
    for _, s in info:
        di_tot |= pares(s)
        tri_tot |= trios(s)
    ordem, di, tri = [], set(), set()
    resto = list(range(len(info)))
    while resto:
        def ganho(i):
            s = info[i][1]
            return (4 * len(pares(s) - di) + len(trios(s) - tri)) / math.sqrt(len(s))
        j = max(resto, key=ganho)
        resto.remove(j)
        ordem.append(j)
        di |= pares(info[j][1])
        tri |= trios(info[j][1])

    # logatomas: cobertura gulosa dos difones internos
    cands = candidatos()
    trans = transcrever_lote(cands)
    cobre = {}
    for w in cands:
        ph = trans.get(w)
        if ph:
            cobre[w] = pares(ph)
    alvo = set().union(*cobre.values())
    logs, feito = [], set()
    while True:
        w = max(cobre, key=lambda x: (len(cobre[x] - feito), -len(x)))
        novo = cobre[w] - feito
        if not novo:
            break
        logs.append(w)
        feito |= novo

    def escreve(nome, pref, textos):
        with open(os.path.join(CORPUS, nome), "w", encoding="utf-8", newline="\n") as f:
            for k, t in enumerate(textos, 1):
                f.write(f"{pref}{k:04d}\t{t}\n")

    escreve("roteiro-frases.txt", "f", [info[j][0] for j in ordem])
    escreve("roteiro-difones.txt", "d", [MOLDURA[0] + w + MOLDURA[1] for w in logs])

    # duração estimada: ~85 ms por fonema, 250 ms por pausa interna, 1,5 s de folga por item
    def dur(seq):
        return sum(0.25 if p == PAUSA else 0.085 for p in seq[1:-1])
    fala_f = sum(dur(s) for _, s in info)
    fala_d = sum(dur(fones_frase(MOLDURA[0] + w + MOLDURA[1])) for w in logs[:40]) / max(1, min(40, len(logs))) * len(logs)
    todos = alvo | di_tot
    faltam = sorted(todos - di_tot)
    rel = [
        f"frases: {len(info)}, fala estimada {fala_f / 60:.0f} min",
        f"logatomas: {len(logs)}, fala estimada {fala_d / 60:.0f} min",
        f"difones possíveis (frases + logatomas): {len(todos)}",
        f"cobertos pelas frases: {len(di_tot)} ({100 * len(di_tot) / len(todos):.0f}%)",
        f"trifones nas frases: {len(tri_tot)}",
        "",
        "cobertura das frases na ordem do roteiro (difones):",
    ]
    di = set()
    for k, j in enumerate(ordem, 1):
        di |= pares(info[j][1])
        if k in (50, 100, 200, 300, 400, 500) or k == len(ordem):
            rel.append(f"  primeiras {k}: {len(di)} ({100 * len(di) / len(todos):.0f}%)")
    rel += ["", f"difones que só os logatomas cobrem ({len(faltam)}):",
            "  " + " ".join(a + "-" + b for a, b in faltam)]
    with open(os.path.join(CORPUS, "cobertura.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(rel) + "\n")
    print("\n".join(rel[:13]))


if __name__ == "__main__":
    main()
