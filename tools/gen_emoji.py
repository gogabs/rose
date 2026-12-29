"""Gera data/<idioma>/emoji.txt a partir das anotações de emoji do Unicode CLDR.

    python tools/gen_emoji.py pasta_do_cldr

A pasta precisa ter annotations_pt.xml, annotationsDerived_pt.xml,
annotations_en.xml e annotationsDerived_en.xml (de common/annotations e
common/annotationsDerived do repositório unicode-org/cldr). Licença: Unicode
License v3 (livre, com aviso de copyright no arquivo gerado).

Formato de saída: código hexa de cada caractere separado por espaço, TAB, nome
falado. U+FE0F/U+FE0E (seletores de variação) saem da chave: o motor os ignora
ao comparar, e o texto pode vir com ou sem eles.
"""
import os
import re
import sys
import xml.etree.ElementTree as ET

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")

NUM = {
    "pt": "zero um dois três quatro cinco seis sete oito nove dez".split(),
    "en": "zero one two three four five six seven eight nine ten".split(),
}
DIR = {"pt": "pt-BR", "en": "en-US"}
AVISO = (
    "# Nomes falados dos emojis, gerados por tools/gen_emoji.py a partir das anotações\n"
    "# do Unicode CLDR (common/annotations e common/annotationsDerived).\n"
    "# Formato: códigos hexa (sem FE0F/FE0E) TAB nome. Não edite à mão: rode o gerador.\n"
    "#\n"
)


def licenca(src):
    """O aviso da licença Unicode vai junto com os dados, como ela pede."""
    with open(os.path.join(src, "LICENSE"), encoding="utf-8") as f:
        txt = f.read()
    # só o aviso da licença (o resto do arquivo fala do repositório do CLDR)
    fim = txt.find("SPDX-License-Identifier")
    if fim > 0:
        txt = txt[:fim]
    return "".join("# " + ln + "\n" if ln.strip() else "#\n" for ln in txt.strip().splitlines())


def limpa(nome, lang):
    nome = nome.replace("*", " asterisco " if lang == "pt" else " asterisk ")
    nome = nome.replace("#", " cerquilha " if lang == "pt" else " number sign ")
    nome = re.sub(r"\d+", lambda m: " ".join(NUM[lang][int(d)] for d in m.group()) if int(m.group()) > 10
                  else NUM[lang][int(m.group())], nome)
    nome = nome.replace("’", "'")
    nome = re.sub(r"[:,;()\"“”«»!?.]", " ", nome)
    nome = re.sub(r"(?<=\w)-(?=\w)", " ", nome)
    nome = re.sub(r"\s+", " ", nome).strip()
    return nome


def chave(cp):
    return tuple(ord(ch) for ch in cp if ord(ch) not in (0xFE0F, 0xFE0E))


def ler(path):
    out = {}
    for a in ET.parse(path).getroot().iter("annotation"):
        if a.get("type") == "tts" and a.text and "↑↑↑" not in a.text:
            out[a.get("cp")] = a.text.strip()
    return out


def main():
    src = sys.argv[1]
    for lang in ("pt", "en"):
        nomes = {}
        for f in (f"annotations_{lang}.xml", f"annotationsDerived_{lang}.xml"):
            for cp, nm in ler(os.path.join(src, f)).items():
                k = chave(cp)
                # só emoji e símbolos pictográficos: letras, dígitos e pontuação
                # comuns ficam com as regras do motor e com symbols.txt
                if not k or (len(k) == 1 and k[0] < 0x2000):
                    continue
                nm = limpa(nm, lang)
                if nm:
                    nomes[k] = nm
        dest = os.path.join(ROOT, "data", DIR[lang], "emoji.txt")
        with open(dest, "w", encoding="utf-8", newline="\n") as f:
            f.write(AVISO + licenca(src) + "\n")
            for k in sorted(nomes):
                f.write(" ".join(f"{c:X}" for c in k) + "\t" + nomes[k] + "\n")
        print(f"{dest}: {len(nomes)} emojis")


if __name__ == "__main__":
    main()
