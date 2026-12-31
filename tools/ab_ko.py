"""Compara a leitura antiga do coreano (romanizada e lida pelo português) com a
nova (ko.rs, regras do coreano), às cegas.

    python tools/ab_ko.py [--voz ambar] [saida.html]
"""
import base64
import html
import json
import os
import random
import subprocess
import sys
import tempfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
EXE = os.path.join(ROOT, "build", "rose.exe")
DADOS = os.path.join(ROOT, "data", "pt-BR")

ITENS = [
    ("간, 강, 감", "final n, ng e m (gan, gang, gam)"),
    ("달, 딸, 탈", "d brando, tenso e aspirado (dal, ttal, tal)"),
    ("불, 뿔, 풀", "b brando, tenso e aspirado (bul, ppul, pul)"),
    ("자다, 짜다, 차다", "j brando, tenso e aspirado (jada, jjada, chada)"),
    ("어, 오, 으, 우", "vogais eo, o, eu, u"),
    ("ㅇ, ㅏ, ㄱ, ㅋ, ㄲ", "letras soltas pelo nome"),
    ("안녕하세요", "olá"),
    ("감사합니다", "obrigado (gamsahamnida)"),
    ("한국어", "língua coreana (hangugeo)"),
    ("사랑해요", "eu te amo"),
    ("국물, 학교, 같이", "nasalização, tensão e palatalização (gungmul, hakkyo, gachi)"),
    ("대한민국", "Coreia do Sul (daehanminguk)"),
    ("저는 한국어를 조금 할 수 있어요.", "eu sei falar um pouco de coreano"),
    ("오늘 날씨가 정말 좋네요.", "o tempo está ótimo hoje"),
]


def gerar(voz, texto, antigo):
    fd, wav = tempfile.mkstemp(suffix=".wav")
    os.close(fd)
    env = dict(os.environ)
    env.pop("ROSE_KO_ANTIGO", None)
    if antigo:
        env["ROSE_KO_ANTIGO"] = "1"
    subprocess.run([EXE, "-d", DADOS, "-V", voz, "-w", wav, texto], check=True, env=env)
    with open(wav, "rb") as f:
        b = f.read()
    os.remove(wav)
    return base64.b64encode(b).decode()


def main():
    args = sys.argv[1:]
    voz, saida = "ambar", os.path.join(ROOT, "build", "comparacao-coreano.html")
    while args:
        a = args.pop(0)
        if a == "--voz":
            voz = args.pop(0)
        else:
            saida = a
    rnd = random.Random()
    pares = []
    for texto, desc in ITENS:
        v = [("antiga", gerar(voz, texto, True)), ("nova", gerar(voz, texto, False))]
        rnd.shuffle(v)
        pares.append({"texto": texto, "desc": desc, "x": v[0][1], "y": v[1][1], "qx": v[0][0], "qy": v[1][0]})
    pagina = """<!DOCTYPE html><html lang=pt-BR><head><meta charset=utf-8>
<title>Rose: coreano, leitura antiga e nova</title>
<style>body{font-family:system-ui,sans-serif;max-width:46em;margin:2em auto;padding:0 1em;line-height:1.5}
button{margin:.15em;padding:.35em .7em;font-size:1em}.item{border-top:1px solid #ccc;padding:.6em 0}
textarea{width:100%;height:10em}</style></head><body>
<h1>Coreano: leitura antiga e nova</h1>
<p>Em cada item, X e Y são a leitura antiga (romanizada, lida como português) e a nova (regras do coreano),
em ordem sorteada. Escolha a que soa mais como coreano. No fim, monte o resumo e cole na conversa.</p>
<div id=itens></div>
<h2>Resumo</h2><p><button id=resumir>Montar o resumo</button></p>
<textarea id=res aria-label="Resumo para copiar" readonly></textarea>
<script>
const P=__P__, R={};let cur=null;
function tocar(b){if(cur)cur.pause();cur=new Audio('data:audio/wav;base64,'+b);cur.play();}
function el(t,txt){const e=document.createElement(t);if(txt)e.textContent=txt;return e;}
P.forEach((p,i)=>{const d=el('div');d.className='item';
 const h=el('h2',(i+1)+'. '+p.texto);h.lang='ko';d.append(h,el('p',p.desc));
 [['X',p.x],['Y',p.y]].forEach(([n,a])=>{const b=el('button','Ouvir '+n);b.onclick=()=>tocar(a);d.append(b);});
 d.append(el('br'));const st=el('span');st.setAttribute('aria-live','polite');
 [['X','x'],['Y','y'],['Tanto faz','t']].forEach(([n,k])=>{const b=el('button',k=='t'?n:n+' soa mais coreano');
  b.onclick=()=>{R[i]=k;st.textContent='escolhido: '+n;};d.append(b);});
 d.append(' ',st);document.getElementById('itens').append(d);});
document.getElementById('resumir').onclick=()=>{let nova=0,antiga=0,tf=0;const linhas=[];
 P.forEach((p,i)=>{const r=R[i];let q=r=='x'?p.qx:r=='y'?p.qy:r=='t'?'tanto faz':'sem resposta';
  if(q=='nova')nova++;else if(q=='antiga')antiga++;else if(q=='tanto faz')tf++;linhas.push(p.texto+': '+q);});
 const t=document.getElementById('res');t.value='nova '+nova+', antiga '+antiga+', tanto faz '+tf+'\\n'+linhas.join('\\n');t.focus();t.select();};
</script></body></html>"""
    with open(saida, "w", encoding="utf-8") as f:
        f.write(pagina.replace("__P__", json.dumps(pares)))
    print("ok:", saida, len(pares), "itens")


if __name__ == "__main__":
    main()
