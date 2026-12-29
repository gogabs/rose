"""Compara duas builds do Rose (a antiga em C e a nova em Rust) amostra por amostra.

uso:
  python tools/compara_c_rust.py --c caminho/rose_c.dll --rust build/rose.dll

Para cada caso de tests/casos.txt, tests/casos-en.txt e tests/frases.txt:
  - transcrição (rose_text_to_phonemes) e .pho (rose_text_to_pho) iguais byte a byte;
  - áudio nas 4 vozes x 3 velocidades (e alguns ajustes de tom, inflexão e
    volume) comparado amostra por amostra: tamanho, maior diferença e RMS.
Sai com código 1 se algo não for idêntico. --sem-locale: não ativa o locale
pt-BR (o flite_en.c em C lia flite.txt com atof, que depende do locale).
"""
import ctypes, math, os, shutil, sys, tempfile
from ctypes import CFUNCTYPE, POINTER, c_char_p, c_int, c_short, c_size_t, c_void_p

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
args = sys.argv[1:]


def arg(name):
    if name not in args:
        sys.exit(__doc__)
    return args[args.index(name) + 1]


WRITE = CFUNCTYPE(None, c_void_p, c_char_p, c_size_t)
AUDIO = CFUNCTYPE(c_int, c_void_p, POINTER(c_short), c_size_t)
# locale do usuário (vírgula decimal), como o NVDA; --sem-locale fica no "C"
if sys.platform == "win32" and "--sem-locale" not in args:
    for _crt in ("ucrtbase", "msvcrt"):
        try:
            ctypes.CDLL(_crt).setlocale(0, b"Portuguese_Brazil.1252")
        except OSError:
            pass

tmp = tempfile.mkdtemp(prefix="rose-cmp-")


class Rose:
    def __init__(self, path, tag):
        # cópia com nome próprio: duas DLLs "rose.dll" no mesmo processo se confundem
        p = os.path.join(tmp, f"rose_{tag}{os.path.splitext(path)[1]}")
        shutil.copy(path, p)
        d = self.d = ctypes.CDLL(p)
        d.rose_new.restype = c_void_p
        d.rose_new.argtypes = [c_char_p, c_char_p, c_size_t]
        for fn in ("rose_text_to_phonemes", "rose_text_to_pho"):
            getattr(d, fn).argtypes = [c_void_p, c_char_p, WRITE, c_void_p]
        d.rose_synth.argtypes = [c_void_p, c_char_p, AUDIO, c_void_p]
        for fn in ("rose_set_voice", "rose_set_language"):
            getattr(d, fn).argtypes = [c_void_p, c_char_p]
        for fn in ("rose_set_rate", "rose_set_pitch_scale", "rose_set_inflection", "rose_set_volume",
                   "rose_set_punct_level", "rose_set_pitch"):
            getattr(d, fn).argtypes = [c_void_p, c_int]
        err = ctypes.create_string_buffer(512)
        self.h = d.rose_new(os.path.join(ROOT, "data", "pt-BR").encode("mbcs"), err, 512)
        if not self.h:
            sys.exit(f"{tag}: rose_new: {err.value.decode(errors='replace')}")

    def text(self, fn, s):
        out = []
        cb = WRITE(lambda u, p, n: out.append(ctypes.string_at(p, n)))
        getattr(self.d, fn)(self.h, s.encode("utf-8"), cb, None)
        return b"".join(out)

    def synth(self, s):
        out = []

        def cb(u, pcm, n):
            out.append(ctypes.string_at(pcm, n * 2))
            return 0

        r = self.d.rose_synth(self.h, s.encode("utf-8"), AUDIO(cb), None)
        b = b"".join(out)
        return r, memoryview(b).cast("h") if b else memoryview(b"").cast("h")

    def __getattr__(self, name):
        f = getattr(self.d, "rose_" + name)
        return lambda *a: f(self.h, *a)


A = Rose(arg("--c"), "c")
B = Rose(arg("--rust"), "rust")


def cases(fname):
    out = []
    p = os.path.join(ROOT, "tests", fname)
    if not os.path.exists(p):
        return out
    for line in open(p, encoding="utf-8-sig"):
        line = line.rstrip("\n")
        if line.strip() and not line.startswith("#"):
            out.append(line)
    return out


stats = {"textos": 0, "texto_dif": 0, "audios": 0, "audio_dif": 0, "amostras": 0, "maxabs": 0, "sq": 0.0,
         "tam_dif": 0}


def cmp_audio(label, s):
    ra, xa = A.synth(s)
    rb, xb = B.synth(s)
    stats["audios"] += 1
    if ra != rb or len(xa) != len(xb):
        stats["audio_dif"] += 1
        stats["tam_dif"] += 1
        print(f"ÁUDIO {label}: retorno {ra}/{rb}, {len(xa)}/{len(xb)} amostras: {s!r}")
        return
    if xa.tobytes() == xb.tobytes():
        stats["amostras"] += len(xa)
        return
    m = 0
    sq = 0.0
    for a, b in zip(xa, xb):
        d = a - b
        if d:
            sq += d * d
            if abs(d) > m:
                m = abs(d)
    stats["audio_dif"] += 1
    stats["amostras"] += len(xa)
    stats["sq"] += sq
    stats["maxabs"] = max(stats["maxabs"], m)
    print(f"ÁUDIO {label}: maior diferença {m}, RMS {math.sqrt(sq / max(1, len(xa))):.4f}: {s!r}")


for lang, files in (("pt", ["casos.txt", "frases.txt"]), ("en", ["casos-en.txt"])):
    for o in (A, B):
        o.set_language(lang.encode())
        o.set_rate(100)
    texts = [t for f in files for t in cases(f)]
    for level in (1, 3):
        for o in (A, B):
            o.set_punct_level(level)
        for t in texts:
            for fn in ("rose_text_to_phonemes", "rose_text_to_pho"):
                stats["textos"] += 1
                if A.text(fn, t) != B.text(fn, t):
                    stats["texto_dif"] += 1
                    print(f"TEXTO {lang} {fn} nível {level}: {t!r}")
    for o in (A, B):
        o.set_punct_level(1)
    for voice in (b"ambar", b"jade", b"onix", b"quartzo"):
        for o in (A, B):
            o.set_voice(voice)
        for rate in (100, 250, 500):
            for o in (A, B):
                o.set_rate(rate)
            for t in texts:
                cmp_audio(f"{lang} {voice.decode()} {rate}%", t)
        for o in (A, B):
            o.set_rate(100)
    # tom, inflexão e volume (leitores de tela mexem nisso)
    for ps, inf, vol in ((50, 0, 30), (180, 250, 200), (100, 100, 100)):
        for o in (A, B):
            o.set_pitch_scale(ps)
            o.set_inflection(inf)
            o.set_volume(vol)
        for t in texts[:40]:
            cmp_audio(f"{lang} tom {ps}% inflexão {inf}% volume {vol}%", t)
    for o in (A, B):
        o.set_voice(b"ambar")

# troca de voz e volta (tests/troca_voz.py) nas duas builds
seq = []
for o in (A, B):
    o.set_language(b"pt")
    r = []
    for v in (b"quartzo", b"jade", b"quartzo"):
        o.set_voice(v)
        r.append(o.synth("A casa é bela, e a porta é nova.")[1].tobytes())
    seq.append(r)
stats["audios"] += 3
if seq[0] != seq[1]:
    stats["audio_dif"] += 1
    print("ÁUDIO troca de voz: diferente")

rms = math.sqrt(stats["sq"] / max(1, stats["amostras"]))
print(f"{stats['textos']} textos: {stats['texto_dif']} diferentes; "
      f"{stats['audios']} áudios ({stats['amostras']} amostras): {stats['audio_dif']} diferentes, "
      f"{stats['tam_dif']} com tamanho diferente, maior diferença {stats['maxabs']}, RMS geral {rms:.5f}")
sys.exit(1 if stats["texto_dif"] or stats["audio_dif"] else 0)
