# Gravação para medir formantes

São 38 falas curtas, umas 4 minutos de gravação no total. Delas sai uma tabela de
formantes medida na voz de quem gravou (vogais, transições e nasais), no lugar
dos valores médios de livro que a voz usa hoje.

Se for gravar mais de uma pessoa (por exemplo uma voz aguda e uma
grave), cada uma grava a lista inteira numa pasta própria.

## Como gravar

- **Arquivo:** WAV, mono, 16 bits, 22050 ou 44100 Hz. Um arquivo por fala, com o
  número da lista: `01.wav`, `02.wav`... `38.wav`.
- **Lugar:** quarto silencioso, sem ventilador ou ar ligado. Cortinas, roupas e
  tapetes ajudam a tirar o eco.
- **Microfone:** a 20 ou 30 cm da boca, sempre na mesma posição, um pouco ao lado
  da boca para o sopro do "p" não bater nele.
- **Voz:** natural, no tom e volume de uma conversa, sem caprichar nem cochichar.
  Mesmo ritmo do começo ao fim.
- **Silêncio:** meio segundo antes e depois de cada fala.
- Errou? Grave de novo por cima. Não precisa ficar perfeito, só natural.

Nas falas 01 a 21, a sílaba em MAIÚSCULAS é a tônica. Fale como uma palavra
normal: "Diga PApa outra vez".

## Lista

### Vogais orais (a sílaba tônica é a medida)

| nº | fala |
|---|---|
| 01 | Diga PApa outra vez. |
| 02 | Diga PÉpa outra vez. |
| 03 | Diga PÊpa outra vez. |
| 04 | Diga PIpa outra vez. |
| 05 | Diga PÓpa outra vez. |
| 06 | Diga PÔpa outra vez. |
| 07 | Diga PUpa outra vez. |
| 08 | Diga TAta outra vez. |
| 09 | Diga TÉta outra vez. |
| 10 | Diga TÊta outra vez. |
| 11 | Diga TIta outra vez. |
| 12 | Diga TÓta outra vez. |
| 13 | Diga TÔta outra vez. |
| 14 | Diga TUta outra vez. |
| 15 | Diga CAca outra vez. |
| 16 | Diga QUÉca outra vez. |
| 17 | Diga QUÊca outra vez. |
| 18 | Diga QUIca outra vez. |
| 19 | Diga CÓca outra vez. |
| 20 | Diga CÔca outra vez. |
| 21 | Diga CUca outra vez. |

### Vogais nasais

| nº | fala |
|---|---|
| 22 | Diga tampa outra vez. |
| 23 | Diga tempo outra vez. |
| 24 | Diga tinta outra vez. |
| 25 | Diga tonta outra vez. |
| 26 | Diga tunda outra vez. |

### Frases (consoantes, transições e melodia)

| nº | fala |
|---|---|
| 27 | O gato bebeu o leite da vizinha. |
| 28 | A filha do fazendeiro chegou cedo ao moinho. |
| 29 | Você já viu o jogo de ontem à noite? |
| 30 | Ninguém sabe onde fica a rua das laranjeiras. |
| 31 | O carro vermelho parou perto da praça. |
| 32 | Meu irmão trouxe um queijo enorme da fazenda. |
| 33 | Que dia lindo para passear com o cachorro! |
| 34 | A lhama e o galo dormem no mesmo celeiro. |
| 35 | Zé, me passa o sal e a pimenta, por favor. |
| 36 | Três pratos de trigo para três tigres tristes. |
| 37 | Quanto custa essa bicicleta azul? |
| 38 | Amanhã eu volto, se Deus quiser. |

## Depois

Também dá pra gravar tudo num arquivo só, uma fala atrás da outra, na ordem,
com uma pausa entre elas. Os comandos:

```
ffmpeg -i gravacao.flac -ac 1 -ar 22050 -sample_fmt s16 gravacoes\nome\completa.wav
python tools\split_rec.py gravacoes\nome\completa.wav gravacoes\nome 38
python tools\measure_voice.py gravacoes\nome nome --gerar
```

Para deixar a voz mais grave ou aguda que a gravação, acrescente `--tom 0.9` (10% abaixo) ou `--tom 1.1`; a voz Quartzo (`quartzo`) usa `--tom 0.9`.

O `split_rec.py` separa as 38 falas pelos silêncios. O `measure_voice.py` sem
`--gerar` só mostra o relatório das medidas. O script de medição vai:

1. Localizar cada vogal e as transições pelo próprio sinal (sem marcar nada à mão).
2. Medir F1, F2, F3 e as larguras de banda no meio de cada vogal, com LPC.
3. Medir os loci das consoantes nas transições das frases.
4. Gerar uma tabela nova (`klatt-<nome>.txt`) e um perfil de voz com o tom e a
   faixa de entonação de quem gravou.

As gravações ficam com você e não são publicadas. Só os números medidos entram
no projeto, e mesmo isso só se você quiser.
