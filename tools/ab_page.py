"""Página de comparação A/B entre duas versões do Rose.

    python tools/ab_page.py ANTIGO.exe NOVO.exe saida.html

Gera as mesmas frases com as duas versões em todas as vozes e monta uma
página HTML com os áudios embutidos. No modo cego as versões aparecem como
X e Y em ordem sorteada; "revelar" mostra qual é qual.
"""
import base64
import os
import subprocess
import sys
import tempfile

FRASES = [
    ("Arredondamento", "O susto do sucesso foi suficiente pra tudo mudar."),
    ("Consoantes", "A tia do Pedro trouxe pipoca, bolo de fubá e quindim."),
    ("Entonação", "Será que ela vai voltar amanhã? Acho que sim, mas não tenho certeza."),
    ("Texto corrido", "O arquivo foi salvo na pasta de documentos. Pressione control S para salvar de novo."),
]
VOZES = ["ambar", "jade", "onix", "quartzo"]
VELOCIDADES = [100, 250]


def gerar(exe, voz, vel, texto, dados):
    fd, wav = tempfile.mkstemp(suffix=".wav")
    os.close(fd)
    subprocess.run([exe, "-d", dados, "-V", voz, "-r", f"{vel}%", "-w", wav, texto], check=True)
    with open(wav, "rb") as f:
        b = f.read()
    os.remove(wav)
    return base64.b64encode(b).decode()


def main():
    antigo, novo, saida = sys.argv[1:4]
    dados = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data", "pt-BR")
    linhas = []
    n = 0
    for titulo, texto in FRASES:
        linhas.append(f"<h2>{titulo}</h2><p class=frase>{texto}</p>")
        for vel in VELOCIDADES:
            for voz in VOZES:
                a = gerar(antigo, voz, vel, texto, dados)
                b = gerar(novo, voz, vel, texto, dados)
                linhas.append(
                    f'<div class=par data-a="{a}" data-b="{b}" id=p{n}>'
                    f"<h3>{voz.capitalize()}, {vel}%</h3>"
                    f'<button class=t1></button> <button class=t2></button> '
                    f'<button class=rev aria-label="Revelar qual é qual">revelar</button> <span class=res aria-live=polite></span></div>'
                )
                n += 1
    html = """<!DOCTYPE html><html lang=pt-BR><head><meta charset=utf-8>
<title>Rose: comparação A/B</title>
<style>body{font-family:system-ui,sans-serif;max-width:46em;margin:2em auto;padding:0 1em;line-height:1.5}
.par{margin:.4em 0 1em}button{font-size:1em;padding:.3em .8em;margin-right:.3em}
h3{font-size:1em;margin:.2em 0}.frase{font-style:italic}</style></head><body>
<h1>Rose: comparação A/B</h1>
<p>A = versão anterior, B = versão nova (coarticulação entre vogais, lábios arredondados
antes de u/o, tom reagindo à consoante seguinte, voz mais forte nos picos de tom, jitter e shimmer).</p>
<p><label><input type=checkbox id=cego> Teste cego (X e Y em ordem sorteada; use "revelar" depois de escolher)</label></p>
""" + "\n".join(linhas) + """
<audio id=au></audio>
<script>
const au=document.getElementById('au');
function tocar(b64){au.pause();au.src='data:audio/wav;base64,'+b64;au.play();}
function montar(){
  const cego=document.getElementById('cego').checked;
  document.querySelectorAll('.par').forEach(p=>{
    const troca=cego&&Math.random()<.5;
    p.dataset.troca=troca?'1':'0';
    const t1=p.querySelector('.t1'),t2=p.querySelector('.t2'),r=p.querySelector('.res'),rv=p.querySelector('.rev');
    t1.textContent=cego?'X':'A (anterior)'; t2.textContent=cego?'Y':'B (nova)';
    t1.onclick=()=>tocar(troca?p.dataset.b:p.dataset.a);
    t2.onclick=()=>tocar(troca?p.dataset.a:p.dataset.b);
    rv.hidden=!cego; r.textContent='';
    rv.onclick=()=>{r.textContent=troca?'X = nova, Y = anterior':'X = anterior, Y = nova';};
  });
}
document.getElementById('cego').onchange=montar;montar();
</script></body></html>"""
    with open(saida, "w", encoding="utf-8") as f:
        f.write(html)
    print(f"{saida}: {n} pares")


if __name__ == "__main__":
    main()
