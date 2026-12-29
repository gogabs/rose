"""Comparação cega dos traços do sotaque americano, um de cada vez.

    python tools/ab_en_features.py [--vozes ambar,jade] [--tracos 3,4,10+11] [saida.html]

Para cada traço (EN_* em engine/src/data.rs) a mesma frase sai duas vezes: com
tudo ligado e com só aquele traço desligado (ROSE_EN_OFF), em ordem sorteada
como X e Y. Você escolhe a que soa mais americana; no fim a página diz, para
cada traço, quantas vezes a versão com ele ganhou.
"""
import base64
import html
import json
import os
import random
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, "build", "rose.exe")
DADOS = os.path.join(ROOT, "data", "pt-BR")

# (número do traço, nome, frases que mostram o traço); "0" = tudo contra nada
TRACOS = [
    ("1", "b, d, g sem voz no começo e no fim", [
        "The big dog dug a deep hole by the gate.",
        "Bob gave the bag to his dad.",
    ]),
    ("2", "vogais que deslizam (man, can, see, two)", [
        "The man can stand in the sand with his hands.",
        "We need two blue cups of tea.",
    ]),
    ("3", "r americano mais marcado", [
        "Her car is parked near the door.",
        "The farmer ran around the river for an hour.",
        "Open the door.",
        "There are four more cards here in the park.",
    ]),
    ("4", "finais: t de glote, nt, sem soltura", [
        "What time did you get that button?",
        "Twenty winters in the mountains, look back at it.",
    ]),
    ("5", "entonação com menos picos", [
        "My sister bought a beautiful red dress for the party on Saturday.",
        "The new library downtown opens early every morning except Sunday.",
    ]),
    ("7", "tr e dr como \"chr\" e \"jr\", r sem voz depois de p e k (tree, dream, pray)", [
        "The children tried to draw a tree.",
        "Please pray for the crew on that train.",
    ]),
    ("9", "fim de frase menos arrastado", [
        "Open the door.",
        "Please close the window and lock the door.",
        "I left my keys in the car.",
        "We walked all the way home with the dog.",
    ]),
    ("10", "r de fim de sílaba mais sutil (door, car, here)", [
        "Open the door.",
        "There are four more cars near the park.",
    ]),
    ("11", "r de começo de sílaba e \"er\" mais sutis (red, around, her)", [
        "The red rose was very bright.",
        "Her brother ran around the river.",
    ]),
    ("10,11", "os dois juntos: r todo mais sutil", [
        "Her car is parked near the door.",
        "The farmer worked hard every morning.",
    ]),
    ("12", "melodia americana (a frase sobe e desce como em inglês)", [
        "My sister bought a beautiful red dress for the party.",
        "Are you coming to the movies tonight?",
        "Where did you leave the keys?",
        "When we got home, the lights were off.",
    ]),
    ("14", "entre os acentos a voz desce um pouco, em vez de ficar reta no alto", [
        "My sister bought a beautiful red dress for the party.",
        "The new library downtown opens early every morning.",
    ]),
    ("15", "fim de frase: vogal curta alonga mais (bit, bet, but)", [
        "I think you should sit.",
        "She put it in the bed.",
    ]),
    ("17", "ritmo treinado em fala americana gravada (duração de cada som)", [
        "My sister bought a beautiful red dress for the party.",
        "The new library downtown opens early every morning except Sunday.",
        "When we got home, the lights were off.",
    ]),
    ("18", "melodia treinada em fala americana gravada (acentos e tom por sílaba)", [
        "My sister bought a beautiful red dress for the party.",
        "Are you coming to the movies tonight?",
        "Where did you leave the keys?",
        "When we got home, the lights were off.",
    ]),
    ("17,18", "ritmo e melodia treinados, juntos", [
        "I can't believe the weather turned so cold this week.",
        "Could you water the plants in the garden for me?",
    ]),
    ("19", "faixa de tom mais larga (a voz sobe e desce mais)", [
        "My sister bought a beautiful red dress for the party.",
        "Are you coming to the movies tonight?",
        "When we got home, the lights were off.",
        "I can't believe the weather turned so cold this week.",
    ]),
    ("1,2,3,4,5,7,9,10,11,12,14,15,17,18,19", "tudo ligado contra tudo desligado", [
        "I can't believe the weather turned so cold this week.",
        "Could you water the plants in the garden for me?",
    ]),
]


def gerar(voz, off, texto):
    fd, wav = tempfile.mkstemp(suffix=".wav")
    os.close(fd)
    env = dict(os.environ, ROSE_EN_OFF=off)
    subprocess.run([EXE, "-d", DADOS, "-L", "en", "-V", voz, "-w", wav, texto], check=True, env=env)
    with open(wav, "rb") as f:
        b = f.read()
    os.remove(wav)
    return base64.b64encode(b).decode()


def main():
    args = sys.argv[1:]
    vozes, saida = ["ambar", "jade"], os.path.join(ROOT, "build", "comparacao-sotaque-en.html")
    so = None
    while args:
        a = args.pop(0)
        if a == "--vozes":
            vozes = args.pop(0).split(",")
        elif a == "--tracos":
            so = args.pop(0).split(",")
        else:
            saida = a
    rnd = random.Random()
    pares, blocos = [], []
    for num, nome, frases in TRACOS:
        if so and num.replace(",", "+") not in so:
            continue
        blocos.append(f"<h2>{html.escape(nome)}</h2>")
        for fr in frases:
            for voz in vozes:
                com = gerar(voz, "", fr)
                sem = gerar(voz, num, fr)
                troca = rnd.random() < 0.5
                k = len(pares)
                pares.append({"t": num, "x": sem if troca else com, "y": com if troca else sem, "com": "y" if troca else "x"})
                blocos.append(
                    f'<div class=par id=p{k}><h3>{html.escape(fr)} ({voz.capitalize()})</h3>'
                    f'<button data-k={k} data-w=x class=ouvir>Ouvir X</button> '
                    f'<button data-k={k} data-w=y class=ouvir>Ouvir Y</button><br>'
                    f'<button data-k={k} data-w=x class=voto>X soa mais americano</button> '
                    f'<button data-k={k} data-w=y class=voto>Y soa mais americano</button> '
                    f'<button data-k={k} data-w=i class=voto>Tanto faz</button> '
                    f'<span class=res aria-live=polite></span></div>')
    nomes = {n: nm for n, nm, _ in TRACOS if not so or n.replace(",", "+") in so}
    pagina = """<!DOCTYPE html><html lang=pt-BR><head><meta charset=utf-8>
<title>Rose: comparação do sotaque americano</title>
<style>body{font-family:system-ui,sans-serif;max-width:46em;margin:2em auto;padding:0 1em;line-height:1.5}
.par{border-top:1px solid #ccc;padding:.6em 0}button{font-size:1em;padding:.3em .7em;margin:.15em 0}</style></head><body>
<h1>Comparação do sotaque americano</h1>
<p>Em cada par, X e Y são a mesma frase: uma com o traço ligado, outra sem ele, em ordem sorteada.
Escolha a que soa mais americana (ou "tanto faz"). O resultado por traço aparece no fim e pode ser copiado.</p>
""" + "".join(blocos) + """
<h2>Resultado</h2><p id=total aria-live=polite>Nenhum voto ainda.</p>
<button id=copiar>Copiar resultado</button>
<script>
const P = """ + json.dumps(pares) + """;
const NOMES = """ + json.dumps(nomes) + """;
const voto = {};
let au = null;
document.querySelectorAll('.ouvir').forEach(b => b.onclick = () => {
  if (au) au.pause();
  au = new Audio('data:audio/wav;base64,' + P[b.dataset.k][b.dataset.w]); au.play();
});
function resumo() {
  const r = {};
  for (const k in voto) { const t = P[k].t; r[t] = r[t] || [0, 0, 0];
    const v = voto[k]; r[t][v === 'i' ? 2 : (v === P[k].com ? 0 : 1)]++; }
  const ls = Object.keys(NOMES).filter(t => r[t]).map(t =>
    `${NOMES[t]}: com o traço ${r[t][0]}, sem ${r[t][1]}, tanto faz ${r[t][2]}`);
  return ls.length ? ls.join('. ') + '.' : 'Nenhum voto ainda.';
}
document.querySelectorAll('.voto').forEach(b => b.onclick = () => {
  const k = b.dataset.k; voto[k] = b.dataset.w;
  const c = P[k].com, w = b.dataset.w;
  document.querySelector('#p' + k + ' .res').textContent =
    w === 'i' ? 'Anotado: tanto faz. (A versão com o traço era a ' + c.toUpperCase() + '.)'
              : 'Anotado: ' + w.toUpperCase() + '. A versão com o traço era a ' + c.toUpperCase() + '.';
  document.getElementById('total').textContent = resumo();
});
document.getElementById('copiar').onclick = () => navigator.clipboard.writeText(resumo());
</script></body></html>"""
    with open(saida, "w", encoding="utf-8") as f:
        f.write(pagina)
    print("ok:", saida, len(pares), "pares")


if __name__ == "__main__":
    main()
