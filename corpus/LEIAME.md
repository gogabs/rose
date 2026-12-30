# Roteiro de gravação de uma voz nova

Material para gravar uma voz humana e treinar com ela uma voz paramétrica e uma voz de difones do Rose.
As frases são originais do projeto e estão em domínio público (CC0).
As gravações **não** vão para o repositório: ficam em `gravacoes/`, que o Git ignora.

## O que ler

- `pt-BR/roteiro-frases.txt`: frases do dia a dia, perguntas, exclamações, listas e o que um leitor de tela fala.
  São 1.922 frases (cerca de 1h40 de fala), em ordem de utilidade: as primeiras 100 já cobrem 88% dos pares de sons e as primeiras 300, 97%. Dá para gravar em várias sessões, sempre seguindo a ordem. Leia com naturalidade.
- `pt-BR/roteiro-difones.txt`: palavras inventadas numa frase fixa ("Diga tapata de novo.").
  Cobrem todo par de sons do português. Leia **sem expressão**, sempre no mesmo tom e ritmo, com o acento
  na sílaba do meio (ou na que tem acento gráfico).

Cada linha tem um identificador, um TAB e o texto. Salve cada frase num arquivo com o identificador como
nome: `f0001.wav`, `d0001.wav`.

`pt-BR/cobertura.txt` mostra a cobertura e a duração estimada. Para refazer os roteiros depois de mexer
nas frases (`pt-BR/frases-*.txt`): `python tools/roteiro.py`.

## Gravador

`python tools/gravador.py` abre uma página no navegador (Chrome ou Edge), servida só no seu computador.
Ela foi feita para o NVDA: anuncia cada frase, grava e para com R ou Espaço, deixa ouvir (O) e
regravar, salva cada frase direto na pasta escolhida com o nome certo e, ao voltar, continua na primeira
frase que falta (F). Avisa quando a gravação saturou ou ficou baixa demais, e mede o ruído da sala.

O microfone é aberto sem nenhum processamento do navegador: sem supressão de ruído, sem cancelamento de
eco, sem ganho automático e sem isolamento de voz, na taxa nativa do aparelho, sem reamostragem. O
arquivo sai em WAV de 24 bits, mono (se o microfone for estéreo, só o primeiro canal). A tecla I diz o
que o navegador de fato entregou.

O Windows também pode processar o som antes do navegador. Em Configurações, Sistema, Som, escolha o
microfone e:
- desligue "Aprimoramentos de áudio" (e "Efeitos de voz" ou "Voice Clarity", se aparecerem);
- em "Formato", escolha a maior qualidade oferecida, por exemplo 24 bits, 48000 Hz;
- ajuste o volume de entrada para que a fala mais forte fique em torno de -12 a -6 dB no pico (o
  gravador anuncia o pico depois de cada frase).

Uma ponte para gravar sem o navegador fica para depois, se for preciso.

## Como gravar

- WAV, 48 kHz, 24 bits (ou 16 bits), mono.
- Sala silenciosa, sem eco, sem ventilador nem ar-condicionado ligados.
- Sempre o mesmo microfone, no mesmo lugar, a cerca de um palmo da boca, com antipop se tiver.
- Voz descansada, velocidade normal. Meio segundo de silêncio antes e depois de cada frase.
- Errou ou tropeçou: regrave a frase inteira.
- Sessões de 45 a 60 minutos, de preferência no mesmo horário do dia. Água por perto.
- Uma hora de fala costuma levar de 2 a 3 horas de sessão, com pausas e regravações.
