"""Gravador do roteiro de voz: página acessível (NVDA) servida só no próprio computador.

    python tools/gravador.py [porta]

Monta build/gravador/index.html com os roteiros de corpus/pt-BR embutidos,
serve em http://127.0.0.1:<porta>/ (localhost: o navegador libera microfone e
gravação direta em pasta) e abre o navegador padrão. Use Chrome ou Edge: só
eles gravam os arquivos direto na pasta escolhida. Ctrl+C encerra.

O microfone é pedido sem cancelamento de eco, sem supressão de ruído, sem
controle automático de ganho e sem isolamento de voz, na taxa nativa do
aparelho; o WAV sai em 24 bits, mono, sem reamostragem.
"""
import functools
import http.server
import json
import os
import socketserver
import sys
import webbrowser

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
CORPUS = os.path.join(ROOT, "corpus", "pt-BR")
SAIDA = os.path.join(ROOT, "build", "gravador")
MODELO = os.path.join(os.path.dirname(os.path.abspath(__file__)), "gravador.html")


def roteiro(nome):
    itens = []
    with open(os.path.join(CORPUS, nome), encoding="utf-8") as f:
        for linha in f:
            linha = linha.rstrip("\n")
            if "\t" in linha:
                i, t = linha.split("\t", 1)
                itens.append([i, t])
    return itens


def main():
    nums = [a for a in sys.argv[1:] if a.isdigit()]
    porta = int(nums[0]) if nums else 8765
    dados = {"frases": roteiro("roteiro-frases.txt"), "difones": roteiro("roteiro-difones.txt")}
    with open(MODELO, encoding="utf-8") as f:
        html = f.read().replace("/*ROTEIROS*/null", json.dumps(dados, ensure_ascii=False))
    os.makedirs(SAIDA, exist_ok=True)
    with open(os.path.join(SAIDA, "index.html"), "w", encoding="utf-8") as f:
        f.write(html)
    handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=SAIDA)
    handler.log_message = lambda *a: None
    for p in range(porta, porta + 20):
        try:
            srv = socketserver.TCPServer(("127.0.0.1", p), handler)
            break
        except OSError:
            continue
    else:
        sys.exit("nenhuma porta livre")
    url = f"http://127.0.0.1:{p}/"
    print(f"gravador em {url}  (Ctrl+C encerra)")
    if "--sem-navegador" not in sys.argv:
        webbrowser.open(url)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
