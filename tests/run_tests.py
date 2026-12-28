"""Bateria de regressão do Rose.

uso:
  python tests/run_tests.py            compara com tests/regressao.tsv
  python tests/run_tests.py --atualizar  regrava o esperado (depois de revisar!)
  python tests/run_tests.py --dll caminho/rose.dll
  python tests/run_tests.py --lang en   inglês (casos-en.txt, regressao-en.tsv)

Para cada caso de tests/casos.txt:
  1. transcrição (fonemas por palavra) igual à de regressao.tsv;
  2. áudio nas 4 vozes e em 3 velocidades: sem erro, com som quando há texto,
     sem pico estourado e sem trecho travado (amostras repetidas).
Sai com código 1 se algo falhar.
"""
import ctypes, os, sys
from ctypes import CFUNCTYPE, POINTER, c_char_p, c_int, c_short, c_size_t, c_void_p

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
args = sys.argv[1:]
LANG = args[args.index("--lang") + 1] if "--lang" in args else "pt"
SUF = "" if LANG == "pt" else "-" + LANG
CASES = os.path.join(ROOT, "tests", f"casos{SUF}.txt")
GOLD = os.path.join(ROOT, "tests", f"regressao{SUF}.tsv")

dllpath = os.path.join(ROOT, "build", "rose.dll")
if "--dll" in args:
    dllpath = args[args.index("--dll") + 1]
update = "--atualizar" in args

WRITE = CFUNCTYPE(None, c_void_p, c_char_p, c_size_t)
AUDIO = CFUNCTYPE(c_int, c_void_p, POINTER(c_short), c_size_t)
# o NVDA ativa o locale do usuário (vírgula decimal): testar nas mesmas condições
if sys.platform == "win32":
    for _crt in ("ucrtbase", "msvcrt"):
        try:
            ctypes.CDLL(_crt).setlocale(0, b"Portuguese_Brazil.1252")
        except OSError:
            pass
dll = ctypes.CDLL(dllpath)
dll.rose_new.restype = c_void_p
dll.rose_new.argtypes = [c_char_p, c_char_p, c_size_t]
dll.rose_text_to_phonemes.argtypes = [c_void_p, c_char_p, WRITE, c_void_p]
dll.rose_synth.argtypes = [c_void_p, c_char_p, AUDIO, c_void_p]
dll.rose_set_voice.argtypes = [c_void_p, c_char_p]
dll.rose_set_rate.argtypes = [c_void_p, c_int]
err = ctypes.create_string_buffer(512)
h = dll.rose_new(os.path.join(ROOT, "data", "pt-BR").encode("mbcs"), err, 512)
if not h:
    sys.exit("rose_new: " + err.value.decode())
dll.rose_set_language.argtypes = [c_void_p, c_char_p]
if dll.rose_set_language(h, LANG.encode()) != 0:
    sys.exit(f"idioma indisponível: {LANG}")


def transcribe(text):
    out = []
    cb = WRITE(lambda u, s, n: out.append(ctypes.string_at(s, n).decode("utf-8")))
    dll.rose_text_to_phonemes(h, text.encode("utf-8"), cb, None)
    parts = []
    for line in "".join(out).splitlines():
        if line.startswith("| "):
            parts.append("|" + line[2:])
        elif "\t" in line:
            w, p = line.split("\t", 1)
            parts.append(f"{w}[{p}]")
    return " ".join(parts)


def audio_check(text):
    st = {"n": 0, "peak": 0, "run": 0, "maxrun": 0, "last": None}

    def cb(u, pcm, n):
        a = ctypes.cast(pcm, POINTER(c_short * n)).contents
        for v in a:
            av = abs(v)
            if av > st["peak"]:
                st["peak"] = av
            if v == st["last"] and av > 2000:
                st["run"] += 1
                st["maxrun"] = max(st["maxrun"], st["run"])
            else:
                st["run"] = 0
            st["last"] = v
        st["n"] += n
        return 0

    r = dll.rose_synth(h, text.encode("utf-8"), AUDIO(cb), None)
    probs = []
    if r != 0:
        probs.append(f"retorno {r}")
    if st["n"] == 0:
        probs.append("sem áudio")
    if st["peak"] >= 32700:
        probs.append(f"pico {st['peak']}")
    if st["maxrun"] > 200:
        probs.append(f"áudio travado ({st['maxrun']} amostras iguais)")
    return probs


cases = []
cat = ""
for line in open(CASES, encoding="utf-8-sig"):
    line = line.rstrip("\n")
    if line.startswith("# "):
        cat = line[2:]
    elif line.strip() and not line.startswith("#"):
        cases.append((cat, line))

gold = {}
if os.path.exists(GOLD) and not update:
    for line in open(GOLD, encoding="utf-8"):
        if "\t" in line and not line.startswith("#"):
            k, v = line.rstrip("\n").split("\t", 1)
            gold[k] = v

fails = 0
rows = []
for cat, text in cases:
    got = transcribe(text)
    rows.append((cat, text, got))
    if update:
        continue
    exp = gold.get(text)
    if exp is None:
        print(f"NOVO  [{cat}] {text}\n      {got}")
        fails += 1
    elif exp != got:
        print(f"MUDOU [{cat}] {text}\n  era {exp}\n  é   {got}")
        fails += 1

audio_fails = 0
for voice in (b"ambar", b"jade", b"onix", b"quartzo"):
    dll.rose_set_voice(h, voice)
    for rate in (100, 250, 500):
        dll.rose_set_rate(h, rate)
        for cat, text in cases:
            p = audio_check(text)
            if p:
                audio_fails += 1
                print(f"ÁUDIO {voice.decode()} {rate}%: {text!r}: {', '.join(p)}")
        dll.rose_set_rate(h, 100)

if update:
    with open(GOLD, "w", encoding="utf-8", newline="\n") as f:
        f.write("# Esperado da bateria (tests/run_tests.py --atualizar). Revise as mudanças antes!\n")
        last = None
        for cat, text, got in rows:
            if cat != last:
                f.write(f"# {cat}\n")
                last = cat
            f.write(f"{text}\t{got}\n")
    print(f"regravado: {len(rows)} casos")
print(f"{len(cases)} casos: {fails} transcrições diferentes, {audio_fails} problemas de áudio "
      f"(4 vozes x 3 velocidades)")
sys.exit(1 if (fails or audio_fails) and not update else 0)
