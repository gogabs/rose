"""Teste de inteligibilidade do inglês: página onde você ouve uma frase (sem
ver o texto), escreve o que entendeu e recebe a porcentagem de palavras certas.

    python tools/intelligibility_en.py [--vozes ambar,jade] [--vel 100] [saida.html]

As frases são simples e do dia a dia, escritas para este teste. O resultado
de cada voz aparece no fim e pode ser copiado (para comparar versões).
"""
import base64
import html
import json
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, "build", "rose.exe")
DADOS = os.path.join(ROOT, "data", "pt-BR")

FRASES = [
    "The kitchen light was still on when we got home.",
    "Please send the report to my office before noon.",
    "She bought three red apples at the market.",
    "The train leaves the station at a quarter past eight.",
    "My brother forgot his keys in the car again.",
    "We watched a funny movie about a talking dog.",
    "Turn left at the next corner and park near the bank.",
    "The children played in the garden until it got dark.",
    "Could you open the window? It's too warm in here.",
    "He spilled hot coffee all over his new shirt.",
    "The museum is closed on Mondays and holidays.",
    "I need a new battery for my phone.",
    "Rain is expected later this afternoon.",
    "The cat jumped over the fence and ran away.",
    "Our teacher asked us to read the first chapter.",
    "Where did you leave the blue umbrella?",
    "They painted the old house a bright yellow.",
    "The meeting was moved to Thursday morning.",
    "A cold wind blew through the empty street.",
    "Thank you for helping me move the heavy boxes.",
]


def gerar(voz, vel, texto):
    fd, wav = tempfile.mkstemp(suffix=".wav")
    os.close(fd)
    subprocess.run([EXE, "-d", DADOS, "-L", "en", "-V", voz, "-r", f"{vel}%", "-w", wav, texto], check=True)
    with open(wav, "rb") as f:
        b = f.read()
    os.remove(wav)
    return base64.b64encode(b).decode()


def main():
    args = sys.argv[1:]
    vozes, vel, saida = ["ambar", "jade"], 100, os.path.join(ROOT, "build", "inteligibilidade-en.html")
    while args:
        a = args.pop(0)
        if a == "--vozes":
            vozes = args.pop(0).split(",")
        elif a == "--vel":
            vel = int(args.pop(0))
        else:
            saida = a
    dados = {v: [gerar(v, vel, f) for f in FRASES] for v in vozes}
    ref = [re.findall(r"[a-z']+", f.lower()) for f in FRASES]
    opcoes = "".join(f"<option value='{v}'>{v.capitalize()}</option>" for v in vozes)
    pagina = """<!DOCTYPE html><html lang=pt-BR><head><meta charset=utf-8>
<title>Rose: teste de inteligibilidade do inglês</title>
<style>body{font-family:system-ui,sans-serif;max-width:46em;margin:2em auto;padding:0 1em;line-height:1.5}
.item{border-top:1px solid #ccc;padding:.8em 0}input[type=text]{width:100%;font-size:1.1em;padding:.3em}
button{font-size:1em;padding:.3em .8em;margin:.2em 0}.ok{color:#0a6b0a}.ruim{color:#a30000}</style></head><body>
<h1>Teste de inteligibilidade do inglês</h1>
<p>Escolha a voz, ouça cada frase (pode repetir) e escreva em inglês o que entendeu.
Depois de "Conferir" aparece a frase certa e a porcentagem de palavras que você acertou.
Pontuação e maiúsculas não contam.</p>
<p><label>Voz: <select id=voz>""" + opcoes + """</select></label>
<span id=vel> (velocidade """ + str(vel) + """%)</span></p>
<div id=lista></div>
<h2>Resultado</h2><p id=total aria-live=polite>Nenhuma frase conferida ainda.</p>
<script>
const A = """ + json.dumps(dados) + """;
const REF = """ + json.dumps(ref) + """;
const TXT = """ + json.dumps(FRASES) + """;
const res = {};
function palavras(s){return (s.toLowerCase().match(/[a-z']+/g)||[]);}
/* acertos: maior subsequência comum entre o que foi escrito e a frase */
function lcs(a,b){const m=[];for(let i=0;i<=a.length;i++){m.push(new Array(b.length+1).fill(0));}
for(let i=1;i<=a.length;i++)for(let j=1;j<=b.length;j++)m[i][j]=a[i-1]==b[j-1]?m[i-1][j-1]+1:Math.max(m[i-1][j],m[i][j-1]);
return m[a.length][b.length];}
function total(){const v=document.getElementById('voz').value;const r=res[v]||{};let c=0,n=0,k=0;
for(const i in r){c+=r[i][0];n+=r[i][1];k++;}
document.getElementById('total').textContent=k?`${v}: ${k} de ${TXT.length} frases, ${Math.round(100*c/n)}% das palavras certas (${c} de ${n}).`:'Nenhuma frase conferida ainda com essa voz.';}
function montar(){const v=document.getElementById('voz').value;const L=document.getElementById('lista');L.innerHTML='';
TXT.forEach((t,i)=>{const d=document.createElement('div');d.className='item';
d.innerHTML=`<h3>Frase ${i+1}</h3><button class=p>Ouvir frase ${i+1}</button>
<p><label>O que você ouviu na frase ${i+1}:<br><input type=text></label></p>
<button class=c>Conferir frase ${i+1}</button> <span class=r aria-live=polite></span>`;
const au=new Audio('data:audio/wav;base64,'+A[v][i]);
d.querySelector('.p').onclick=()=>{au.currentTime=0;au.play();};
const inp=d.querySelector('input');
const conf=()=>{const w=palavras(inp.value),c=lcs(w,REF[i]);(res[v]=res[v]||{})[i]=[c,REF[i].length];
const p=Math.round(100*c/REF[i].length);const r=d.querySelector('.r');r.className='r '+(p>=80?'ok':'ruim');
r.textContent=`${p}% certo. A frase era: ${t}`;total();};
d.querySelector('.c').onclick=conf;inp.addEventListener('keydown',e=>{if(e.key==='Enter')conf();});
L.appendChild(d);});total();}
document.getElementById('voz').onchange=montar;montar();
</script></body></html>"""
    with open(saida, "w", encoding="utf-8") as f:
        f.write(pagina)
    print("ok:", saida)


if __name__ == "__main__":
    main()
