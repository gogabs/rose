"""Compara, às cegas, ajustes nas tabelas de formantes (klatt*.txt) do pt-BR.

    python tools/ab_klatt.py [--vozes ambar,jade,onix,quartzo] [saida.html]

Cada variante é uma lista de mudanças relativas por fonema, aplicada a todas as
tabelas (klatt.txt, klatt-jade.txt, klatt-quartzo.txt) numa cópia da pasta de
dados. A página compara cada variante com o Rose atual, frase por frase, com
X e Y sorteados; o resumo diz quantas vezes cada variante ganhou.
"""
import base64
import json
import os
import random
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
EXE = os.path.join(ROOT, "build", "rose.exe")
DADOS = os.path.join(ROOT, "data", "pt-BR")
COLS = ["sym", "F1", "F2", "F3", "B1", "B2", "B3", "AV", "AH", "AF", "A2", "A3", "A4", "A5", "A6", "AB", "FNZ", "L2", "L3", "flags"]

FRIC = [
    (["R", "h"], {"AH": -6, "AF": -6, "A2": -6, "A3": -6}),
    (["s", "z", "s_>"], {"AF": -5, "A5": -4, "A6": -5}),
    (["S", "Z"], {"AF": -5, "A3": -4, "A4": -4, "A5": -4}),
    (["f", "v"], {"AF": -4, "A6": -4, "AB": -4}),
]
ABERTAS = [
    (["u", "u~", "w", "w~"], {"F1": 1.10, "F2": 1.18, "F3": 1.04, "B2": 1.15}),
    (["o", "o~"], {"F1": 1.06, "F2": 1.10, "B2": 1.10}),
    (["O"], {"F1": 1.04, "F2": 1.08}),
    (["M"], {"F2": 1.05}),
]
VARIANTES = {
    "fricativas mais suaves (R, S, X, F menos ruidosos)": FRIC,
    "vogais de trás mais abertas (u, o, ó)": ABERTAS,
    "as duas mudanças juntas": FRIC + ABERTAS,
}
FRASES = [
    "O carro do Rafael rodou na estrada de terra.",
    "Os sapatos e as saias estão secando no sol.",
    "Chegou a chuva e o chão ficou cheio de folhas.",
    "O urubu voou sobre o rio Uruguai.",
    "Hoje o povo todo foi ao forró do Jorge.",
    "오늘 날씨가 정말 좋네요.",
]


def aplica(pasta, mudancas):
    for nome in os.listdir(pasta):
        if not (nome.startswith("klatt") and nome.endswith(".txt")):
            continue
        p = os.path.join(pasta, nome)
        linhas = open(p, encoding="utf-8").read().split("\n")
        for i, l in enumerate(linhas):
            t = l.split()
            if not t or l.startswith("#") or len(t) < 20:
                continue
            for syms, mod in mudancas:
                if t[0] in syms:
                    for k, v in mod.items():
                        c = COLS.index(k)
                        x = float(t[c])
                        if k.startswith("F") or k.startswith("B"):
                            x *= v
                        elif x > 0:
                            x = max(0.0, x + v)
                        t[c] = f"{x:.0f}" if k[0] in "FB" else f"{x:g}"
            linhas[i] = "  ".join(t)
        open(p, "w", encoding="utf-8", newline="\n").write("\n".join(linhas))


def gerar(dados, voz, texto):
    fd, wav = tempfile.mkstemp(suffix=".wav")
    os.close(fd)
    subprocess.run([EXE, "-d", dados, "-V", voz, "-w", wav, texto], check=True)
    b = open(wav, "rb").read()
    os.remove(wav)
    return base64.b64encode(b).decode()


def main():
    args = sys.argv[1:]
    vozes, saida = ["ambar", "jade", "quartzo"], os.path.join(ROOT, "build", "comparacao-klatt.html")
    while args:
        a = args.pop(0)
        if a == "--vozes":
            vozes = args.pop(0).split(",")
        else:
            saida = a
    tmp = tempfile.mkdtemp()
    pastas = {}
    for k, (nome, mud) in enumerate(VARIANTES.items()):
        p = os.path.join(tmp, f"v{k}")
        shutil.copytree(DADOS, p)
        aplica(p, mud)
        pastas[nome] = p
    rnd = random.Random()
    pares = []
    for nome, p in pastas.items():
        for i, fr in enumerate(FRASES):
            voz = vozes[i % len(vozes)]
            v = [("atual", gerar(DADOS, voz, fr)), ("variante", gerar(p, voz, fr))]
            rnd.shuffle(v)
            pares.append({"var": nome, "frase": fr, "voz": voz, "x": v[0][1], "y": v[1][1], "qx": v[0][0], "qy": v[1][0]})
    shutil.rmtree(tmp, ignore_errors=True)
    pagina = """<!DOCTYPE html><html lang=pt-BR><head><meta charset=utf-8>
<title>Rose: fricativas e vogais de trás</title>
<style>body{font-family:system-ui,sans-serif;max-width:46em;margin:2em auto;padding:0 1em;line-height:1.5}
button{margin:.15em;padding:.35em .7em;font-size:1em}.item{border-top:1px solid #ccc;padding:.6em 0}
textarea{width:100%;height:12em}</style></head><body>
<h1>Fricativas e vogais de trás</h1>
<p>Três mudanças, cada uma comparada com o Rose atual em várias frases e vozes. X e Y saem em ordem
sorteada. Escolha a que soa melhor. No fim, monte o resumo e cole na conversa.</p>
<div id=itens></div>
<h2>Resumo</h2><p><button id=resumir>Montar o resumo</button></p>
<textarea id=res aria-label="Resumo para copiar" readonly></textarea>
<script>
const P=__P__, R={};let cur=null,sec=null;
function tocar(b){if(cur)cur.pause();cur=new Audio('data:audio/wav;base64,'+b);cur.play();}
function el(t,txt){const e=document.createElement(t);if(txt)e.textContent=txt;return e;}
const box=document.getElementById('itens');let n=0;
P.forEach((p,i)=>{if(p.var!==sec){sec=p.var;n=0;box.append(el('h2',p.var));}
 const d=el('div');d.className='item';n++;d.append(el('p',n+'. '+p.frase+' (voz '+p.voz+')'));
 [['X',p.x],['Y',p.y]].forEach(([nm,a])=>{const b=el('button','Ouvir '+nm);b.onclick=()=>tocar(a);d.append(b);});
 d.append(el('br'));const st=el('span');st.setAttribute('aria-live','polite');
 [['X','x'],['Y','y'],['Tanto faz','t']].forEach(([nm,k])=>{const b=el('button',k=='t'?nm:nm+' soa melhor');
  b.onclick=()=>{R[i]=k;st.textContent='escolhido: '+nm;};d.append(b);});
 d.append(' ',st);box.append(d);});
document.getElementById('resumir').onclick=()=>{const c={};
 P.forEach((p,i)=>{c[p.var]=c[p.var]||{mud:0,atual:0,tf:0};const r=R[i];const q=r=='x'?p.qx:r=='y'?p.qy:r=='t'?'tf':null;
  if(q=='variante')c[p.var].mud++;else if(q=='atual')c[p.var].atual++;else if(q=='tf')c[p.var].tf++;});
 const t=document.getElementById('res');t.value=Object.entries(c).map(([k,v])=>k+': com a mudança '+v.mud+', atual '+v.atual+', tanto faz '+v.tf).join('\\n');t.focus();t.select();};
</script></body></html>"""
    open(saida, "w", encoding="utf-8").write(pagina.replace("__P__", json.dumps(pares)))
    print("ok:", saida, len(pares), "pares")


if __name__ == "__main__":
    main()
