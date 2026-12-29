"""Converte os modelos de prosódia do inglês americano do Flite em data/en-US/flite.txt.

    python tools/import_flite.py pasta_do_flite

pasta_do_flite: a raiz do código do Flite (github.com/festvox/flite). Lê de
lang/usenglish:
  us_durz_cart.c/.h     árvore de duração (escore z por fonema)
  us_dur_stats.c        média e desvio de cada fonema
  us_int_accent_cart.*  árvore dos acentos de tom (H*, !H*, L+H*)
  us_int_tone_cart.*    árvore dos tons de fronteira (L-L%, H-H%...)
  us_f0lr.c             regressão linear do F0 (início, meio e fim da sílaba)
  us_gpos.c             classes das palavras gramaticais
  us_phoneset.c         traços dos fonemas
Os modelos foram treinados pela Universidade de Edimburgo (Festival) no Boston
University FM Radio Data Corpus. A licença do Flite (estilo BSD) vai no topo do
arquivo gerado, com a marca da modificação: só o formato mudou (de C para texto).
"""
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")


def lerc(*paths):
    return "\n".join(open(p, encoding="latin-1").read() for p in paths)


def cart(src, nome):
    txt = lerc(os.path.join(src, f"us_{nome}_cart.c"), os.path.join(src, f"us_{nome}_cart.h"))
    vals = {}
    for m in re.finditer(r'DEF_STATIC_CONST_VAL_STRING\((val_\d+),\s*"((?:[^"\\]|\\.)*)"\)', txt):
        vals[m.group(1)] = ("s", m.group(2))
    for m in re.finditer(r'DEF_STATIC_CONST_VAL_FLOAT\((val_\d+),\s*([-\d.eE+]+)\)', txt):
        vals[m.group(1)] = ("f", m.group(2))
    for m in re.finditer(r'DEF_STATIC_CONST_VAL_INT\((val_\d+),\s*(-?\d+)\)', txt):
        vals[m.group(1)] = ("s", m.group(2))
    nos = {m.group(1): int(m.group(2)) for m in re.finditer(r'#define\s+(CTNODE_NO_\d+)\s+(\d+)', txt)}
    corpo = txt[txt.index(f"us_{nome}_cart_nodes[]"):]
    corpo = corpo[:corpo.index("};")]
    nodes = []
    for m in re.finditer(r'\{\s*(\d+),\s*CST_CART_OP_(\w+),\s*(\w+),\s*(?:\(cst_val \*\)&(val_\d+)|0)\s*\}', corpo):
        feat, op, no, val = int(m.group(1)), m.group(2), m.group(3), m.group(4)
        if op == "NONE":
            if val is None:
                break   # sentinela
            nodes.append(("leaf", vals[val]))
        else:
            nodes.append((op, feat, nos[no] if no in nos else int(no), vals[val]))
    ft = re.search(r'us_\w+_feat_table\[\]\s*=\s*\{(.*?)NULL', txt, re.S).group(1)
    feats = re.findall(r'"([^"]+)"', ft)
    return feats, nodes


def escreve_cart(out, nome, feats, nodes):
    out.append(f"cart {nome} {len(feats)} {len(nodes)}")
    for f in feats:
        out.append(f"feat {f}")
    for n in nodes:
        if n[0] == "leaf":
            out.append(f"leaf {n[1][1]}")
        else:
            op, feat, no, (tipo, v) = n
            out.append(f"node {feat} {op} {no} {v if v else '-'}")


def main():
    src = os.path.join(sys.argv[1], "lang", "usenglish")
    lic = open(os.path.join(sys.argv[1], "COPYING"), encoding="latin-1").read()
    lic = lic[lic.index("Language Technologies Institute"):]
    lic = lic[:lic.index("THIS SOFTWARE.") + len("THIS SOFTWARE.")]
    out = [
        "# Modelos de prosódia do inglês americano do Flite (CMU), treinados pela Universidade",
        "# de Edimburgo (Festival) no Boston University FM Radio Data Corpus.",
        "# MODIFICADO: convertido de C para este formato de texto por tools/import_flite.py",
        "# (os valores são os originais). Não edite à mão: rode o conversor.",
        "#",
    ] + ["# " + ln.strip() for ln in lic.splitlines()] + ["#"]

    # traços dos fonemas
    ps = lerc(os.path.join(src, "us_phoneset.c"))
    names = re.findall(r'"([^"]+)"', re.search(r'us_phonenames\[\]\s*=\s*\{(.*?)NULL', ps, re.S).group(1))
    fnames = re.findall(r'"([^"]+)"', re.search(r'us_featnames\[\]\s*=\s*\{(.*?)NULL', ps, re.S).group(1))
    fvals = {int(m.group(1)): m.group(2) for m in re.finditer(r'featval_(\d+),"([^"]*)"', ps)}
    fv = {int(m.group(1)): [int(x) for x in m.group(2).split(",") if x.strip() and int(x) >= 0]
          for m in re.finditer(r'us_fv_(\d+)\[\]\s*=\s*\{([^}]*)\}', ps)}
    out.append("phfeats " + " ".join(fnames))
    for i, nm in enumerate(names):
        out.append("ph " + nm + " " + " ".join(fvals[k] for k in fv[i]))

    # duração média e desvio
    ds = lerc(os.path.join(src, "us_dur_stats.c"))
    for m in re.finditer(r'\{\s*"([^"]+)",\s*([-\d.]+),\s*([-\d.]+)\s*\}', ds):
        out.append(f"dur {m.group(1)} {m.group(2)} {m.group(3)}")

    # classes de palavras gramaticais
    gp = lerc(os.path.join(src, "us_gpos.c"))
    strs = {m.group(1): m.group(2) for m in re.finditer(r'DEF_STATIC_CONST_VAL_STRING\((gpos_\w+),"((?:[^"\\]|\\.)*)"\)', gp)}
    for m in re.finditer(r'gpos_\w+_list\[\]\s*=\s*\{(.*?)0\s*\}', gp, re.S):
        ws = [strs[x] for x in re.findall(r'&(gpos_\w+)', m.group(1))]
        if ws[0] == "punc":
            continue   # pontuação não chega como palavra no Rose
        out.append("gpos " + " ".join(ws))

    # regressão do F0
    lr = lerc(os.path.join(src, "us_f0lr.c"))
    for m in re.finditer(r'\{\s*"([^"]+)",\s*([-\d.]+),\s*([-\d.]+),\s*([-\d.]+),\s*(?:"([^"]*)"|0)\s*\}', lr):
        out.append(f"f0lr {m.group(1)} {m.group(2)} {m.group(3)} {m.group(4)} {m.group(5) or '-'}")

    for nome in ("durz", "int_accent", "int_tone"):
        feats, nodes = cart(src, nome)
        escreve_cart(out, nome, feats, nodes)

    dest = os.path.join(ROOT, "data", "en-US", "flite.txt")
    with open(dest, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")
    print(dest, len(out), "linhas")


if __name__ == "__main__":
    main()
