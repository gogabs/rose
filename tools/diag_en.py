"""Página de diagnóstico do inglês: descobre se o "estranho" vem das vogais, das
consoantes ou da melodia.

    python tools/diag_en.py [--voz ambar] [saida.html]

1. Vogais: uma palavra por vez (beat, bit, bait...), você escolhe qual ouviu.
2. Consoantes: pares mínimos (pat/bat, thin/sin...), você escolhe qual ouviu.
3. Melodia: a mesma frase com tom reto, normal e exagerado (às cegas).
No fim a página mostra um resumo para copiar e colar na conversa.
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
DADOS = os.path.join(ROOT, "data", "en-US")

VOGAIS = ["beat", "bit", "bait", "bet", "bat", "pot", "boat", "book", "boot", "cut", "bird",
          "bite", "bout", "boy"]
PARES = [("pat", "bat"), ("tip", "dip"), ("cap", "gap"), ("thin", "sin"), ("then", "den"), ("vest", "best"),
         ("ship", "chip"), ("rake", "lake"), ("wet", "yet"), ("sing", "sin"), ("cheap", "jeep"), ("fan", "van"),
         ("right", "light"), ("seat", "sheet")]
FRASES = ["My sister bought a beautiful red dress for the party.",
          "Are you coming to the movies tonight?"]
TONS = [("tom reto", "0"), ("normal", "1"), ("tom exagerado", "1.8")]


def gerar(voz, texto, env_extra=None):
    fd, wav = tempfile.mkstemp(suffix=".wav")
    os.close(fd)
    env = dict(os.environ, **(env_extra or {}))
    subprocess.run([EXE, "-d", DADOS, "-L", "en", "-V", voz, "-w", wav, texto], check=True, env=env)
    with open(wav, "rb") as f:
        b = f.read()
    os.remove(wav)
    return base64.b64encode(b).decode()


def main():
    args = sys.argv[1:]
    voz, saida = "ambar", os.path.join(ROOT, "build", "diagnostico-en.html")
    while args:
        a = args.pop(0)
        if a == "--voz":
            voz = args.pop(0)
        else:
            saida = a
    rnd = random.Random()
    aud = {}
    itens = []
    vs = VOGAIS[:]
    rnd.shuffle(vs)
    for w in vs:
        k = f"v{len(itens)}"
        aud[k] = gerar(voz, w)
        itens.append({"k": k, "sec": "vogais", "certo": w, "ops": VOGAIS})
    ps = PARES[:]
    rnd.shuffle(ps)
    for a, b in ps:
        w = rnd.choice([a, b])
        k = f"c{len(itens)}"
        aud[k] = gerar(voz, w)
        itens.append({"k": k, "sec": "consoantes", "certo": w, "ops": [a, b]})
    mel = []
    for fr in FRASES:
        ordem = TONS[:]
        rnd.shuffle(ordem)
        vers = []
        for nome, kf in ordem:
            k = f"m{len(mel)}_{len(vers)}"
            aud[k] = gerar(voz, fr, {"ROSE_EN_TONE": kf})
            vers.append({"k": k, "nome": nome})
        mel.append({"frase": fr, "vers": vers})

    pagina = """<!DOCTYPE html><html lang=pt-BR><head><meta charset=utf-8>
<title>Rose: diagnóstico do inglês</title>
<style>body{font-family:system-ui,sans-serif;max-width:46em;margin:2em auto;padding:0 1em;line-height:1.5}
button{margin:.15em;padding:.35em .7em;font-size:1em}.item{border-top:1px solid #ccc;padding:.6em 0}
.ok{color:#0a6b2d}.err{color:#a3141c}textarea{width:100%;height:12em}</style></head><body>
<h1>Diagnóstico do inglês</h1>
<p>Três partes. Nas duas primeiras, ouça e escolha a palavra que você ouviu (pode ouvir quantas vezes
quiser). Na terceira, escolha a versão que soa mais natural. No fim, copie o resumo e cole na conversa.</p>
<h2>1. Vogais: qual palavra?</h2><div id=vogais></div>
<h2>2. Consoantes: qual palavra?</h2><div id=consoantes></div>
<h2>3. Melodia: qual soa mais natural?</h2><div id=melodia></div>
<h2>Resumo</h2><p><button id=resumir>Montar o resumo</button></p>
<textarea id=res aria-label="Resumo para copiar" readonly></textarea>
<script>
const AUD=__AUD__, ITENS=__ITENS__, MEL=__MEL__;
const resp={}, mresp={};
let cur=null;
function tocar(k){if(cur){cur.pause();}cur=new Audio('data:audio/wav;base64,'+AUD[k]);cur.play();}
function el(t,a,txt){const e=document.createElement(t);Object.assign(e,a||{});if(txt)e.textContent=txt;return e;}
ITENS.forEach((it,i)=>{
  const d=el('div',{className:'item'});
  d.append(el('span',{},(i+1)+'. '));
  const b=el('button',{},'Ouvir');b.onclick=()=>tocar(it.k);d.append(b,el('br'));
  it.ops.forEach(o=>{const x=el('button',{},o);x.onclick=()=>{resp[it.k]=o;st.textContent='escolhido: '+o;};d.append(x);});
  const st=el('span',{className:'st'});st.setAttribute('aria-live','polite');d.append(' ',st);
  document.getElementById(it.sec).append(d);
});
const L='XYZ';
MEL.forEach((m,i)=>{
  const d=el('div',{className:'item'});
  d.append(el('p',{},m.frase));
  m.vers.forEach((v,j)=>{const b=el('button',{},'Ouvir '+L[j]);b.onclick=()=>tocar(v.k);d.append(b);});
  d.append(el('br'));
  m.vers.forEach((v,j)=>{const b=el('button',{},L[j]+' soa mais natural');b.onclick=()=>{mresp[i]=v.nome;st.textContent='escolhido: '+L[j];};d.append(b);});
  const st=el('span');st.setAttribute('aria-live','polite');d.append(' ',st);
  document.getElementById('melodia').append(d);
});
document.getElementById('resumir').onclick=()=>{
  const out=[];
  for(const sec of ['vogais','consoantes']){
    const its=ITENS.filter(x=>x.sec==sec);let ok=0;const erros=[];
    its.forEach(x=>{const r=resp[x.k];if(r===x.certo)ok++;else erros.push(x.certo+' → '+(r||'sem resposta'));});
    out.push(sec+': '+ok+' de '+its.length+' certas'+(erros.length?'. Trocas: '+erros.join('; '):''));
  }
  MEL.forEach((m,i)=>out.push('melodia "'+m.frase+'": '+(mresp[i]||'sem resposta')));
  const r=document.getElementById('res');r.value=out.join('\\n');r.focus();r.select();
};
</script></body></html>"""
    pagina = (pagina.replace("__AUD__", json.dumps(aud)).replace("__ITENS__", json.dumps(itens))
              .replace("__MEL__", json.dumps(mel)))
    with open(saida, "w", encoding="utf-8") as f:
        f.write(pagina)
    print("ok:", saida, len(itens), "palavras,", len(mel), "frases")


if __name__ == "__main__":
    main()
