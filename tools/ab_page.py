"""Página de comparação entre versões do Rose (A/B, A/B/C...).

    python tools/ab_page.py "Nome A=antigo.exe" "Nome B=novo.exe[@pasta_de_dados]" ... saida.html

Gera as mesmas frases com cada versão em todas as vozes e monta uma página
HTML com os áudios embutidos. A pasta de dados é a do repositório, a menos
que venha depois de "@". No modo cego as versões aparecem como X, Y, Z em
ordem sorteada; "revelar" mostra qual é qual.
"""
import base64
import html
import json
import os
import subprocess
import sys
import tempfile

FRASES = [
    ("Fim de frase", "Ontem à noite a gente saiu para jantar, e o restaurante estava lotado."),
    ("Frase longa", "Quando o sistema terminar de copiar os arquivos para a pasta de destino, uma mensagem vai aparecer na tela avisando que está tudo pronto."),
    ("Entonação", "Será que ela vai voltar amanhã? Acho que sim, mas não tenho certeza."),
    ("Texto corrido", "O arquivo foi salvo na pasta de documentos. Pressione control S para salvar de novo."),
]
VOZES = ["ambar", "jade", "onix", "quartzo"]
VELOCIDADES = [100, 250]
DADOS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data", "pt-BR")


def gerar(exe, dados, voz, vel, texto):
    fd, wav = tempfile.mkstemp(suffix=".wav")
    os.close(fd)
    subprocess.run([exe, "-d", dados, "-V", voz, "-r", f"{vel}%", "-w", wav, texto], check=True)
    with open(wav, "rb") as f:
        b = f.read()
    os.remove(wav)
    return base64.b64encode(b).decode()


def main():
    global VOZES
    args = sys.argv[1:]
    if args[:1] == ["--vozes"]:
        VOZES = args[1].split(",")
        args = args[2:]
    *specs, saida = args
    vers = []
    for s in specs:
        nome, alvo = s.split("=", 1)
        exe, _, dados = alvo.partition("@")
        vers.append((nome, exe, dados or DADOS))
    letras = "XYZW"[:len(vers)]
    blocos, n = [], 0
    for titulo, texto in FRASES:
        blocos.append(f"<h2>{html.escape(titulo)}</h2><p class=frase>{html.escape(texto)}</p>")
        for vel in VELOCIDADES:
            for voz in VOZES:
                auds = [gerar(exe, dados, voz, vel, texto) for _, exe, dados in vers]
                botoes = "".join(f'<button class=b data-k="{k}"></button> ' for k in range(len(vers)))
                blocos.append(
                    f"<div class=par data-a='{json.dumps(auds)}'><h3>{voz.capitalize()}, {vel}%</h3>{botoes}"
                    f'<button class=rev>revelar</button> <span class=res aria-live=polite></span></div>')
                n += 1
    nomes = json.dumps([v[0] for v in vers])
    pagina = """<!DOCTYPE html><html lang=pt-BR><head><meta charset=utf-8>
<title>Rose: comparação</title>
<style>body{font-family:system-ui,sans-serif;max-width:46em;margin:2em auto;padding:0 1em;line-height:1.5}
.par{margin:.4em 0 1em}button{font-size:1em;padding:.3em .8em;margin-right:.3em}
h3{font-size:1em;margin:.2em 0}.frase{font-style:italic}</style></head><body>
<h1>Rose: comparação</h1>
<ul>""" + "".join(f"<li><b>{html.escape(v[0])}</b></li>" for v in vers) + """</ul>
<p><label><input type=checkbox id=cego> Teste cego (letras em ordem sorteada; use "revelar" depois de escolher)</label></p>
""" + "\n".join(blocos) + """
<audio id=au></audio>
<script>
const NOMES=""" + nomes + """, LET='""" + letras + """';
const au=document.getElementById('au');
function tocar(b64){au.pause();au.src='data:audio/wav;base64,'+b64;au.play();}
function montar(){
  const cego=document.getElementById('cego').checked;
  document.querySelectorAll('.par').forEach(p=>{
    const auds=JSON.parse(p.dataset.a), ord=auds.map((_,i)=>i);
    if(cego) for(let i=ord.length-1;i>0;i--){const j=Math.floor(Math.random()*(i+1));[ord[i],ord[j]]=[ord[j],ord[i]];}
    p.querySelectorAll('.b').forEach((b,k)=>{
      b.textContent=cego?LET[k]:NOMES[ord[k]];
      b.onclick=()=>tocar(auds[ord[k]]);
    });
    const r=p.querySelector('.res'),rv=p.querySelector('.rev');
    rv.hidden=!cego; r.textContent='';
    rv.onclick=()=>{r.textContent=ord.map((v,k)=>LET[k]+' = '+NOMES[v]).join(', ');};
  });
}
document.getElementById('cego').onchange=montar;montar();
</script></body></html>"""
    with open(saida, "w", encoding="utf-8") as f:
        f.write(pagina)
    print(f"{saida}: {n} grupos, {len(vers)} versões")


if __name__ == "__main__":
    main()
