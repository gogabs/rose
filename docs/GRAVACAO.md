# Como gravar o banco de difones

O roteiro fica em `corpus/pt-BR/roteiro.txt` (gerado por `python tools/gen_corpus.py`).
São cerca de 960 itens curtos, de 2 a 3 segundos cada: algo como 1 hora de gravação
efetiva, que na prática vira 2 ou 3 sessões.

## Como ler cada item

- A sílaba em MAIÚSCULAS é a tônica: `a-KUA-pa` se lê "a-cuá-pa".
- Leia **sempre no mesmo tom**, como quem fala de forma monótona. Nada de entonação
  de pergunta, de fim de frase ou de ênfase. A entonação vem depois, do sintetizador.
- Mantenha a **mesma velocidade e o mesmo volume** do começo ao fim.
- Deixe meio segundo de silêncio antes e depois de cada item.
- Errou? Grave o item de novo, não emende.

Guia de leitura dos sons (a coluna entre colchetes é o fonema exato):

| na leitura | som | exemplo |
|---|---|---|
| ê / é | e fechado / aberto | **ê**le / **é**la |
| ô / ó | o fechado / aberto | **ô**vo / **ó**vo |
| ã ẽ ĩ õ ũ | vogais nasais | l**ã**, t**em**po, s**im**, s**om**, **um** |
| `a` em sílaba depois da tônica | a fraco, `[6]` | cas**a** |
| ss | s (sempre surdo) | **s**apo |
| x | ch | **ch**á |
| j | j | **j**á |
| rr | r forte | **r**ato, ca**rr**o |
| r | r fraco entre vogais | ca**r**o |
| tch / dj | t e d antes de i | **ti**a, **di**a |
| lh / nh | | fi**lh**o, ni**nh**o |

## Equipamento e formato

- Microfone de qualidade razoável (um headset USB bom já serve), sempre **à mesma
  distância da boca**, um palmo, levemente de lado para evitar o sopro.
- Ambiente silencioso, sem eco (quarto com cortinas, roupas e colchão ajuda muito).
  Desligue ventilador e ar-condicionado.
- **WAV, mono, 16 bits, 44,1 ou 48 kHz.** Nada de MP3. O banco final é convertido
  para 16 ou 22 kHz pelas ferramentas.
- Um arquivo por item, com o número do roteiro: `0001.wav`, `0002.wav`, ...
  (Também dá para gravar sessões longas com pausas entre os itens e cortar depois.)

## Consistência entre sessões

- Mesmo microfone, mesma posição, mesmo ganho, mesma hora do dia se der.
- No começo de cada sessão, grave de novo os itens 0001 a 0010 e compare com os da
  sessão anterior: tom e volume precisam bater.
- Pausas a cada 15 ou 20 minutos, água em temperatura ambiente.

## Próximos passos depois da gravação

1. Alinhamento automático dos fonemas (a coluna `fonemas` de `prompts.tsv`) com revisão
   manual dos cortes.
2. Marcação dos ciclos de voz (pitch marks).
3. Empacotamento do banco no formato do fala.
