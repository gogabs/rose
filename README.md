# Rose

Sintetizador de voz por formantes para leitores de tela (NVDA, SAPI5, Speech Dispatcher),
pensado para ser leve como o eSpeak NG e soar mais humano. Rose = *Really Open Speech Engine*.

Estado atual:
- **front-end** pronto para testes (texto -> fonemas -> duração e entonação);
- **síntese por formantes** (estilo Klatt) funcionando, sem nenhuma gravação: é a voz atual;
- **driver do NVDA** (complemento `.nvda-addon`), com as vozes Âmbar, Jade, Ônix e Quartzo;
- **inglês americano** (CMUdict, regras de Klatt para o ritmo), nas mesmas quatro vozes, com
  troca automática de idioma no NVDA, no SAPI 5, no Speech Dispatcher e no Android;
- bateria de regressão (`tests/`) para cada mudança de pronúncia ou de som;
- saída `.pho` do MBROLA e roteiro de gravação para um futuro motor de difones.

## Compilar

O motor é escrito em Rust (sem dependências além do crate `libm`). Precisa do
[Rust](https://rustup.rs) estável e, no Windows, do Visual Studio Build Tools (C++), que o
Rust usa para ligar.

Windows:

```powershell
.\build.ps1                 # -> build\rose.exe e build\rose.dll
```

Linux/macOS: `make` (ou `cargo build --release`: `target/release/rose` e `librose.so`).

O workspace tem o crate `rose` (motor; gera `rose.dll`/`librose.so` com a API C de
[include/rose.h](include/rose.h) e a biblioteca estática `rose.lib`/`librose.a`), o
`rose-cli` (programa `rose`) e o `rose-sapi`. Os adaptadores continuam em C e ligam a
biblioteca do motor. Alvos extras, conforme o que for compilar:

```powershell
rustup target add i686-pc-windows-msvc                       # NVDA 32 bits e SAPI 32 bits
rustup target add x86_64-unknown-linux-gnu                   # speechd\build_linux.ps1 (com zig no PATH)
rustup target add aarch64-linux-android armv7-linux-androideabi x86_64-linux-android   # APK
```

## Usar

```powershell
.\build\rose.exe -a "Olá, tudo bem?"                          # fala na hora (Windows)
.\build\rose.exe -w saida.wav -r 200 -f texto.txt             # grava WAV, 2x mais rápido
.\build\rose.exe -x "Paguei R$ 1.234,56 às 10h30."            # fonemas por palavra
.\build\rose.exe "Você quer café?" > saida.pho                # .pho para o MBROLA
```

Opções: `-a` falar, `-w` WAV, `-o` saída .pho, `-f` entrada, `-d` pasta de dados,
`-r` velocidade em %, `-p` tom em Hz, `-v` volume em %, `-l none|some|most|all`,
`-m` mapa de fonemas MBROLA, `-V ambar|jade|onix|quartzo` voz, `-L pt|en` idioma, `-x` depuração.

Também dá para ouvir o front-end com o MBROLA e uma voz br (licença só para uso não comercial):
`rose "Olá" | mbrola br3 - saida.wav`.

## Inglês

Os dados ficam em `data/en-US`, ao lado de `data/pt-BR`: quem abre o Rose com a pasta do
português ganha o inglês junto (`rose_set_language(r, "en")` na API, `-L en` na linha de comando).

```powershell
.\build\rose.exe -L en -a "Hello, how are you today?"
.\build\rose.exe -L en -x "The water costs $5.50."      # fonemas: t batido, aspiração, l escuro
```

- **Pronúncia**: [CMUdict](data/en-US/cmudict.txt) (126 mil palavras, licença BSD, gerado por
  `tools/make_cmudict.py`), [léxico próprio](data/en-US/lexicon.txt) e
  [formas átonas](data/en-US/fraco.txt) das palavras gramaticais (a, the, of, to...). Palavra fora
  do dicionário: derivada de uma que está nele (-s, -ed, -ing, -er, -ly, un-, re-, compostas como
  *screenreader*) ou regras de letra para som (estilo NRL) com tônica por terminação.
- **Ritmo e melodia treinados** (traços 17 e 18): os modelos de prosódia do inglês do
  [Flite](https://github.com/festvox/flite) (CMU, licença estilo BSD), treinados pela Universidade de
  Edimburgo no Boston University Radio Corpus: árvore de duração, acentos de tom, tons de fronteira
  e F0 por sílaba. Só os dados vêm de lá (`data/en-US/flite.txt`, gerado por
  `tools/import_flite.py`); o código que os usa é do Rose (`engine/src/flite.rs`).
- **Emojis** nos dois idiomas: todos os do Unicode (uns 4.300, com tom de pele, famílias,
  profissões, bandeiras e teclas), pelos nomes oficiais do CLDR (`data/*/emoji.txt`, licença
  Unicode v3, gerado por `tools/gen_emoji.py`). Importa no Android, onde o leitor de tela manda
  o emoji cru; o NVDA costuma trocá-lo pelo nome antes.
- **Regras de frase**: t/d batido (*water*, *get it*), p/t/k aspirados no começo de palavra e
  antes de tônica (mas não depois de s: *spin*), l escuro em fim de sílaba, *the* antes de vogal.
- **Normalização** com o mesmo princípio conservador do português: 1999 só vira ano com pista
  (*in 1999*, *since*, mês antes); 10:30 só vira hora com *at*, *from*... ou am/pm; datas com
  barra ficam literais; unidade só logo depois de número e na grafia certa (*5 cm*, *2 GB*);
  siglas soltas são soletradas (*CM*, *MG*), menos as que se leem como palavra (*NASA*).
- **Prosódia**: durações de Klatt (1979), com átonas bem mais curtas (ritmo acentual), vogal
  mais longa antes de consoante sonora e alongamento no fim da frase; um pico de tom em cada
  tônica de palavra de conteúdo, queda no fim da afirmação e da pergunta com *wh-*, subida na
  pergunta de sim ou não.
- **Vozes**: as mesmas quatro, com alvos de formantes do inglês ([klatt.txt](data/en-US/klatt.txt));
  as tabelas da Jade e da Quartzo saem de `tools/derive_en_klatt.py`.

Teste de inteligibilidade: `python tools\intelligibility_en.py` gera
`build\inteligibilidade-en.html`, onde você ouve frases sem ver o texto, escreve o que entendeu
e recebe a porcentagem de palavras certas por voz. `python tools\ab_en_features.py` gera
`build\comparacao-sotaque-en.html`, comparação cega de cada traço do sotaque americano ligado e
desligado (b/d/g sem voz, vogais que deslizam, r, finais, entonação); na linha de comando,
`ROSE_EN_OFF=1,10` desliga traços (números de `EN_*` em `engine/src/data.rs`).

## NVDA

```powershell
.\nvda\build_addon.ps1      # -> build\rose-<versão>.nvda-addon
```

Abra o arquivo gerado com o NVDA rodando para instalar; depois escolha **Rose** em
Preferências > Configurações > Fala. O complemento traz a DLL de 64 bits (NVDA 2026.1 em
diante) e a de 32 bits (anteriores). Velocidade, reforço de velocidade, tom, entonação,
volume e voz seguem os controles do NVDA; a pontuação fica a cargo do próprio NVDA.
O áudio sai frase a frase enquanto é gerado e para na hora ao interromper.

Cada voz aparece também em inglês (**Âmbar (inglês)** etc.). A voz escolhida dá o idioma
principal; com a troca automática de idioma do NVDA ligada, trechos marcados com o outro idioma
(páginas em inglês, documentos com idioma) trocam sozinhos.

Para testar o driver sem o NVDA (módulos falsos, DLL de verdade):
`python nvda\test_driver.py build\addon\synthDrivers`.

## SAPI 5 (Windows)

```powershell
.\sapi\build_sapi.ps1       # -> build\rose-sapi-<versão>.zip
```

Extraia o zip numa pasta fixa e rode `instalar.cmd` (pede administrador). Aparecem as vozes
**Rose Âmbar**, **Rose Jade**, **Rose Ônix** e **Rose Quartzo** em qualquer programa SAPI 5
(Narrador não, que só usa as vozes OneCore), e as mesmas em inglês (**Rose Âmbar (inglês)**...).
Trechos marcados com `<lang langid="409">` no XML do SAPI trocam de idioma. Registra a DLL de 64 e a de 32 bits; não mova a
pasta depois. `desinstalar.cmd` remove. Velocidade, tom, volume, marcadores (bookmarks) e
soletração seguem o SAPI; interromper corta na hora.

## Speech Dispatcher (Linux)

```sh
make && sudo make install   # rose, dados em /usr/local/share/rose, módulo sd_rose
make test-speechd           # testa o protocolo sem o Speech Dispatcher
```

Do Windows, `.\speechd\build_linux.ps1` gera `build\linux\sd_rose` para Linux x86_64 (glibc 2.17 ou mais nova).

O `make install` põe `sd_rose` na pasta de módulos do Speech Dispatcher (pelo `pkg-config`) e
`rose.conf` em `/etc/speech-dispatcher/modules`. Se o seu `speechd.conf` lista os módulos à
mão, acrescente `AddModule "rose" "sd_rose" "rose.conf"`. Depois: `spd-say -o rose "Olá"`, ou
escolha o Rose no Orca. O áudio é tocado pelo próprio Speech Dispatcher; marcas de índice,
soletração, pontuação e os tipos de voz do SSIP (male1 = Âmbar, male2 = Ônix, male3 = Quartzo,
female1 = Jade) funcionam. `SET language=en` (ou as vozes `ambar-en`, `jade-en`...) fala em inglês.

## Android

`android/` é um mecanismo de voz do sistema (Android 5 ou mais novo): depois de instalar
o APK, escolha Rose em Configurações > Acessibilidade > Saída de texto para fala, e o
TalkBack e os outros apps passam a usá-lo. As quatro vozes aparecem para o sistema, em
português e em inglês (en-US); o idioma vem de cada pedido, então o TalkBack lê em inglês os
textos marcados como inglês. O app tem a voz padrão, um ajuste extra de velocidade, a
entonação e um campo de teste.

Para gerar sem Gradle (motor pelo cargo, JNI pelo clang do NDK, Java pelo javac/d8):

```
$env:ANDROID_HOME = 'C:\caminho\do\sdk'   # com platforms;android-35, build-tools e ndk
.\android\build_apk.ps1                   # -> build\rose-<versão>.apk
```

O app procura atualização ao abrir e uma vez por dia (avisa por notificação), baixa o APK
da última release do GitHub e o Android pede a confirmação da instalação.

## Releases

Enviar uma tag `vX.Y.Z` igual à versão de `nvda/addon/manifest.ini` dispara
`.github/workflows/release.yml`: compila, roda os testes e publica a release com o
complemento do NVDA, o pacote SAPI 5 e o APK assinado com a chave de release (segredos
`ANDROID_KEYSTORE_B64` e `ANDROID_KEYSTORE_PASS`). A versão do APK vem do mesmo arquivo; o script do APK falha se faltar algum dado no pacote. Rodando o workflow à mão (Actions > release > Run workflow) ele só compila, testa e guarda os pacotes como artefato.

```
git tag v0.10.0
git push origin v0.10.0
```

## Testes

```powershell
python tests\run_tests.py              # compara com o esperado
python tests\run_tests.py --atualizar  # regrava o esperado, depois de revisar as mudanças
python tests\run_tests.py --lang en    # inglês: tests\casos-en.txt e tests\regressao-en.tsv
```

[tests/casos.txt](tests/casos.txt) tem os casos por categoria; [tests/regressao.tsv](tests/regressao.tsv)
guarda a transcrição esperada de cada um. Além da transcrição, cada caso é sintetizado nas
quatro vozes e em três velocidades, conferindo se há som, se o pico não estoura e se o áudio
não trava. Leva uns 8 segundos.

## Ajustar a voz

Cada voz é um perfil em `data/pt-BR/voices/<nome>.txt` (tom, faixa de entonação,
fração aberta, inclinação, sopro, formantes altos) que aponta para uma tabela de
formantes por fonema: [klatt.txt](data/pt-BR/klatt.txt) para a Âmbar e a Ônix,
[klatt-jade.txt](data/pt-BR/klatt-jade.txt) para a Jade e
[klatt-quartzo.txt](data/pt-BR/klatt-quartzo.txt) para a Quartzo. Tudo editável sem
recompilar; uma voz nova é só um par de arquivos. Para ver o que mudou:

```powershell
.\build\rose.exe -w t.wav "a sacha"; .\build\rose.exe -o t.pho "a sacha"
python tools\spectrogram.py t.wav t.png t.pho   # espectrograma + nível de cada fonema
```

A fonte glotal, os ganhos e as transições ficam em [engine/src/klatt.rs](engine/src/klatt.rs).

Chaves extras do perfil: `rd` (qualidade da fonte LF; 0 = fonte antiga), `f3ref`
(F4/F5 acompanham o F3 a partir daqui), `tempo` (ritmo próprio da voz, multiplica a
velocidade), `micro` (força da subida/descida de tom depois de consoantes), `cadencia`
(variação do ritmo: clíticos mais rápidos, meio de frase longa acelerando, fim de frase
desacelerando aos poucos, pausa maior depois de frase longa; 0 = ritmo uniforme, 1 = padrão)
e `dur CLASSE fator` (duração por classe de fonema: vtonica, vpretonica, vatona, oclusiva,
fricativa, nasal, liquida, rotica, semivogal e final).

### Voz a partir de uma gravação

[docs/GRAVACAO-FORMANTES.md](docs/GRAVACAO-FORMANTES.md) tem o roteiro (38 falas, ~4 min).
`tools/split_rec.py` separa a gravação contínua; `tools/measure_voice.py` mede vogais,
tom, faixa de entonação, ritmo e microentonação, e gera `klatt-<nome>.txt` e
`voices/<nome>.txt`. As nasais e o F3 das vogais posteriores são corrigidos porque o LPC
mede mal; os loci das consoantes são só informativos (o sopro de p/t/k encobre o começo
da vogal).

Depois, `tools/fit_voice.py gravacoes\voz1 quartzo --saida quartzo_ajustada` refina a voz por análise por síntese: sintetiza as 38 frases, alinha com a gravação (DTW) e move os formantes de cada fonema e o espectro das fricativas na direção do que foi gravado, algumas rodadas, com limites por passo e no total. `--saida` grava uma voz nova para comparar de ouvido; `--gerar` substitui a tabela da própria voz. A Quartzo atual é a tabela medida e depois ajustada assim: para refazê-la, rode `measure_voice.py ... quartzo --gerar --tom 0.9` e em seguida `fit_voice.py gravacoes\voz1 quartzo --gerar`.

`tools/fit_dur.py gravacoes\voz1 quartzo --gerar` mede as durações do mesmo jeito: alinha
síntese e gravação, compara quanto dura cada fonema e grava os fatores `dur` do perfil
(relativos: o ritmo geral continua no `tempo`). Mostra também como a velocidade da
gravação varia ao longo da frase.

### Palavras de grafia igual

[data/pt-BR/homografos.txt](data/pt-BR/homografos.txt): vogal tônica de verbo e de nome
(`gosto  O  o`). A palavra anterior decide: "eu gosto" é verbo, "o gosto" é nome.

### Outros alfabetos

[engine/src/translit.rs](engine/src/translit.rs) translitera grego e cirílico para uma grafia que as regras
do português leem bem (Москва → Moskva, Ελλάδα → Elláda). Alfabetos sem transliteração são
anunciados ("texto em árabe") em vez de ficarem em silêncio. Letras latinas de outras línguas
(ñ, ß, ø, ł, š, č...) são convertidas em [engine/src/g2p.rs](engine/src/g2p.rs).

### E/O abertos e fechados

[data/pt-BR/vogais.txt](data/pt-BR/vogais.txt) diz se o E/O tônico sem acento é aberto ou
fechado, por terminação (`-osa aberta`) ou palavra inteira (`pode aberta`). Foi gerado
comparando 50 mil palavras frequentes com a saída do eSpeak NG (usado só como referência;
nenhum arquivo dele entra no projeto), com correções manuais onde ele erra:

```powershell
python tools\cmp_eo.py pt_br_50k.txt build\rose.exe data\pt-BR 50000 diff.tsv   # mede
python tools\make_vogais.py diff.tsv.all data\pt-BR\vogais.txt resid.tsv        # gera
```

Para achar erros de pronúncia em massa, `tools/sweep.py` compara a transcrição de cada palavra de uma lista de frequência com a do eSpeak NG (que também erra: serve só para apontar onde olhar) e agrupa as diferenças por padrão (tônica, consoantes, nasal):

```powershell
python tools\sweep.py pt_br_50k.txt 50000      # resumo na tela, tudo em build\sweep.tsv
```

Se a voz usar nomes de fonemas diferentes, ajuste `data/voices/mbrola-br.map` e passe com `-m`.

## Estrutura

| caminho | o que é |
|---|---|
| `engine/src/engine.rs`, `engine/src/ffi.rs` | o motor (texto -> áudio) e a API C de `include/rose.h` |
| `cli/` | o programa `rose` |
| `engine/src/normalize.rs` | números, datas, horas, moeda, %, ordinais, siglas, abreviações, símbolos |
| `engine/src/g2p.rs` | regras de pronúncia do pt-BR: sílabas, tônica, ditongos, nasais, alofones |
| `engine/src/prosody.rs` | duração e entonação (declarativa, pergunta sim/não e com palavra interrogativa, exclamação, listas, grupos em frases longas) |
| `engine/src/klatt.rs` | regras de transição e sintetizador de formantes |
| `engine/src/normalize_en.rs`, `engine/src/g2p_en.rs`, `engine/src/prosody_en.rs` | o mesmo para o inglês |
| `data/en-US/` | dados do inglês: CMUdict, léxico, formas átonas, abreviações, símbolos, formantes, vozes |
| `data/pt-BR/klatt.txt` | alvos de formantes e amplitudes de cada fonema |
| `data/pt-BR/symbols.txt` | **tabela de símbolos editável**, com níveis de pontuação do NVDA |
| `data/pt-BR/lexicon.txt` | exceções de pronúncia (vogais abertas, x com som de ks...) |
| `data/pt-BR/abbrev.txt` | abreviações e siglas lidas como palavra (USP, ONG) |
| `data/pt-BR/homografos.txt` | vogal tônica de verbo x nome (eu gosto / o gosto) |
| `nvda/` | driver do NVDA e script do complemento |
| `sapi/`, `speechd/`, `android/` | adaptadores (C) para SAPI 5, Speech Dispatcher e Android |
| `tests/` | bateria de regressão |
| `data/pt-BR/phonemes.txt` | inventário de fonemas e durações |
| `tools/gen_corpus.py` | gera o roteiro de gravação dos difones |
| `docs/GRAVACAO.md` | como gravar |

Todos os dados são texto UTF-8: dá para corrigir uma pronúncia ou o nome de um símbolo
sem recompilar.

## Fonemas (SAMPA)

Vogais `a 6 e E i o O u`, nasais `a~ e~ i~ o~ u~`, semivogais `j w j~ w~`,
oclusivas `p b t d k g`, africadas `tS dZ`, fricativas `f v s z S Z`, nasais `m n J`,
laterais `l L`, tepe `r`, erre forte `R`, pausa `_`.

No léxico, `'` marca a vogal tônica: `festa	f 'E s t 6`.

### Timbre além dos formantes (experimental)

`python tools\timbre.py gravacoes\voz1 quartzo` gera três vozes para comparar (nos testes de ouvido a Quartzo original ganhou das três, então nenhuma vem no pacote): `quartzo_eq` (equalização de timbre medida: chave `eq freq dB Q` no perfil), `quartzo_pulso` (pulso glotal médio medido por filtragem inversa: chaves `pulso arquivo` e `pulso_mix`) e `quartzo_real` (ciclos glotais reais da gravação em sequência: `pulso_seq 1`). Os arquivos de pulso são tirados da gravação e ficam fora do Git.
