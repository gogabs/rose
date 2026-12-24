"""Ajuste fino de uma voz pela gravação (análise por síntese).

uso: python tools/fit_voice.py gravacoes/voz1 quartzo [--iter 3] [--gerar]

Sintetiza cada frase gravada (01..38) com a voz, alinha síntese e gravação
quadro a quadro (DTW sobre cepstro) e, para cada fonema da síntese, mede o
trecho correspondente da gravação:
  - vogais orais, semivogais, l, lh, r, nh: F1-F3 por LPC nos dois lados;
    o alvo do fonema anda na direção da gravação (razão mediana);
  - fricativas (s z ch j f v): forma do espectro do ruído em bandas
    (A3..A6) e nível em relação às vogais vizinhas (AF).
Repete algumas vezes, cada vez a partir da síntese nova. Fica de fora o que o
LPC mede mal ou que já foi acertado de ouvido: vogais e consoantes nasais
(não mexe) e o F3 das vogais posteriores. Cada passo anda no máximo 6% (ou
3 dB) e o total no máximo 20% (ou 6 dB) em relação à tabela de partida.

Sem --gerar só mostra o relatório; com --gerar regrava klatt-<voz>.txt.
Com --saida NOME grava uma voz nova (voices/NOME.txt + klatt-NOME.txt) e deixa
a voz de partida como estava, para comparar as duas de ouvido.
"""
import cmath, math, os, statistics as st, subprocess, sys, tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import measure_voice as mv  # noqa: E402

ROOT, DATA, EXE = mv.ROOT, mv.DATA, mv.EXE
FS = 22050          # análise espectral e bandas do ruído
FS_LPC = 11025      # formantes
HOP = FS // 100     # 10 ms
NFFT = 512

FORMANT_SYMS = {"a", "E", "e", "i", "O", "o", "u", "6", "I", "j", "w", "l", "L", "r"}
# vogais plenas: só as tônicas contam (a tabela foi medida em tônicas e já
# foi aprovada de ouvido; as átonas reduzidas puxariam o alvo para o centro)
FULL = {"a", "E", "e", "i", "O", "o", "u"}
# semivogais e consoantes: F3 curto demais para o LPC
NO_F3 = {"j", "w", "l", "L", "r", "I"}
BACK = {"o", "O", "u", "w"}
FRIC = {"s", "z", "S", "Z", "f", "v"}
# bandas do ramo paralelo (Hz): A3 ~ F3, A4 3,4 kHz, A5 4,4 kHz, A6 5,8 kHz
BANDS = [(2200, 3000), (3000, 3900), (3900, 5000), (5000, 7500)]
STEP_F, MAX_F = 0.06, 0.20
STEP_DB, MAX_DB = 2.0, 4.0


# ---- espectro ---------------------------------------------------------------
def fft(a):
    n = len(a)
    j = 0
    a = a[:]
    for i in range(1, n):
        bit = n >> 1
        while j & bit:
            j ^= bit
            bit >>= 1
        j |= bit
        if i < j:
            a[i], a[j] = a[j], a[i]
    m = 2
    while m <= n:
        w = cmath.exp(-2j * math.pi / m)
        for k in range(0, n, m):
            wk = 1
            for q in range(m // 2):
                t = wk * a[k + q + m // 2]
                a[k + q + m // 2] = a[k + q] - t
                a[k + q] += t
                wk *= w
        m <<= 1
    return a


WIN = [0.54 - 0.46 * math.cos(2 * math.pi * k / (NFFT - 1)) for k in range(NFFT)]


def mel(f):
    return 2595 * math.log10(1 + f / 700)


def mel_filters(nb=26, fmin=80, fmax=7600):
    pts = [mel(fmin) + (mel(fmax) - mel(fmin)) * k / (nb + 1) for k in range(nb + 2)]
    hz = [700 * (10 ** (p / 2595) - 1) for p in pts]
    bins = [int(h * NFFT / FS) for h in hz]
    flt = []
    for b in range(1, nb + 1):
        lo, c, hi = bins[b - 1], bins[b], bins[b + 1]
        row = {}
        for k in range(lo, hi + 1):
            if k < c and c > lo:
                row[k] = (k - lo) / (c - lo)
            elif k >= c and hi > c:
                row[k] = (hi - k) / (hi - c)
        flt.append(row)
    return flt


MEL = mel_filters()
DCT = [[math.cos(math.pi * q * (m + 0.5) / len(MEL)) for m in range(len(MEL))] for q in range(1, 13)]


def frames(x):
    """devolve (cepstros, espectros de potência) por quadro de 10 ms"""
    cep, pw = [], []
    for i in range(0, len(x) - NFFT, HOP):
        seg = x[i:i + NFFT]
        sp = fft([complex(seg[k] * WIN[k]) for k in range(NFFT)])
        p = [abs(v) ** 2 for v in sp[:NFFT // 2 + 1]]
        lm = [math.log(sum(p[k] * w for k, w in row.items()) + 1e-10) for row in MEL]
        cep.append([sum(c * l for c, l in zip(d, lm)) for d in DCT])
        pw.append(p)
    if cep:  # tira a média (canal, microfone)
        mean = [st.fmean(c[q] for c in cep) for q in range(12)]
        cep = [[c[q] - mean[q] for q in range(12)] for c in cep]
    return cep, pw


def energy_db(p):
    return 10 * math.log10(sum(p) + 1e-12)


def dtw(a, b):
    """caminho de alinhamento entre as sequências a (síntese) e b (gravação)"""
    n, m = len(a), len(b)
    INF = float("inf")
    D = [[INF] * (m + 1) for _ in range(n + 1)]
    D[0][0] = 0.0
    for i in range(1, n + 1):
        ai = a[i - 1]
        Di, Dp = D[i], D[i - 1]
        # faixa: não deixa o caminho se afastar demais da diagonal
        c = i * m / n
        lo, hi = max(1, int(c - 0.35 * m)), min(m, int(c + 0.35 * m) + 1)
        for j in range(lo, hi + 1):
            bj = b[j - 1]
            d = math.sqrt(sum((ai[q] - bj[q]) ** 2 for q in range(12)))
            Di[j] = d + min(Dp[j - 1], Dp[j], Di[j - 1])
    i, j, path = n, m, []
    while i > 0 and j > 0:
        path.append((i - 1, j - 1))
        opts = [(D[i - 1][j - 1], i - 1, j - 1), (D[i - 1][j], i - 1, j), (D[i][j - 1], i, j - 1)]
        _, i, j = min(opts)
    path.reverse()
    return path, D[n][m] / (n + m)


def trim(pw):
    """quadros com fala (tira silêncio do começo e do fim)"""
    e = [energy_db(p) for p in pw]
    top = max(e) if e else 0
    idx = [k for k, v in enumerate(e) if v > top - 40]
    return (idx[0], idx[-1] + 1) if idx else (0, len(pw))


# ---- tabela -----------------------------------------------------------------
def load_table(name):
    prof = {}
    for l in open(os.path.join(DATA, "voices", name + ".txt"), encoding="utf-8"):
        p = l.split("#")[0].split()
        if len(p) >= 2:
            prof[p[0]] = p[1]
    tname = prof.get("klatt", "klatt.txt")
    lines = open(os.path.join(DATA, tname), encoding="utf-8").read().split("\n")
    rows = {}
    for k, l in enumerate(lines):
        if l.strip() and not l.startswith("#"):
            r = l.split()
            rows[r[0]] = (k, r)
    return tname, lines, rows


def classes():
    c = {}
    for l in open(os.path.join(DATA, "phonemes.txt"), encoding="utf-8"):
        p = l.split()
        if len(p) >= 4 and not l.startswith("#"):
            c[p[0]] = p[1]
    return c


# ---- uma rodada -------------------------------------------------------------
def analyse(folder, voice, sent, tmp, rec_cache):
    meas_f = {}   # símbolo -> lista de (razões F1..F3)
    meas_b = {}   # símbolo -> lista de (difs de banda dB, dif de nível dB)
    costs = []
    for k in sorted(sent):
        txt = sent[k].lower()
        wav, pho = os.path.join(tmp, "s.wav"), os.path.join(tmp, "s.pho")
        subprocess.run([EXE, "-V", voice, "-w", wav, txt], check=True)
        subprocess.run([EXE, "-V", voice, "-o", pho, txt], check=True)
        s22, s11 = os.path.join(tmp, "s22.wav"), os.path.join(tmp, "s11.wav")
        mv.resample(wav, s22, FS)
        mv.resample(wav, s11, FS_LPC)
        if k not in rec_cache:
            src = os.path.join(folder, "%02d.wav" % k)
            r22, r11 = os.path.join(tmp, "r%02d_22.wav" % k), os.path.join(tmp, "r%02d_11.wav" % k)
            mv.resample(src, r22, FS)
            mv.resample(src, r11, FS_LPC)
            x = mv.read(r22)[1]
            cep, pw = frames(x)
            rec_cache[k] = (cep, pw, mv.read(r11)[1])
        rcep, rpw, r11x = rec_cache[k]
        scep, spw = frames(mv.read(s22)[1])
        s11x = mv.read(s11)[1]
        a0, a1 = trim(spw)
        b0, b1 = trim(rpw)
        path, cost = dtw(scep[a0:a1], rcep[b0:b1])
        costs.append(cost)
        amap = {}
        for i, j in path:
            amap.setdefault(i + a0, []).append(j + b0)

        # segmentos da síntese a partir do .pho, com a tônica vinda de -x
        # (mesma ordem de fonemas, sem as pausas)
        xo = subprocess.run([EXE, "-V", voice, "-x", txt], capture_output=True, text=True, encoding="utf-8").stdout
        marks = [p.startswith("'") for l in xo.split("\n") if "\t" in l for p in l.split("\t", 1)[1].split()]
        segs, t, mi = [], 0.0, 0
        for l in open(pho, encoding="utf-8"):
            p = l.split()
            if len(p) >= 2 and not l.startswith(";"):
                d = float(p[1])
                stv = None
                if p[0] != "_":
                    stv = marks[mi] if mi < len(marks) else None
                    mi += 1
                segs.append((p[0], t, t + d, stv))
                t += d
        if mi != len(marks):  # ordens diferentes: não dá para saber a tônica
            segs = [(a, b, c, None) for a, b, c, _ in segs]
        # nível médio das vogais (para comparar o nível das fricativas)
        def vowel_level(pw, fr):
            v = [energy_db(pw[q]) for q in fr if 0 <= q < len(pw)]
            return st.fmean(v) if v else None
        vs_s, vs_r = [], []
        for sym, t0, t1, _ in segs:
            if sym in ("a", "e", "E", "i", "o", "O", "u"):
                q0, q1 = int(t0 / 10), int(t1 / 10)
                for q in range(q0, q1):
                    if q in amap:
                        vs_s.append(q)
                        vs_r.extend(amap[q])
        lv_s, lv_r = vowel_level(spw, vs_s), vowel_level(rpw, vs_r)

        for sym, t0, t1, stv in segs:
            if t1 - t0 < 40:
                continue
            if sym in FULL and not stv:
                continue
            q0, q1 = int(t0 / 10), int(t1 / 10)
            mid = range(q0 + (q1 - q0) // 4, q1 - (q1 - q0) // 4 + 1)
            rj = [j for q in mid for j in amap.get(q, [])]
            if not rj:
                continue
            j0, j1 = min(rj), max(rj) + 1
            if sym in FORMANT_SYMS:
                order = 12
                ms = lambda x, s0, s1: mv.formants(x, FS_LPC, int(s0 * FS_LPC / 100), int(s1 * FS_LPC / 100), order)
                Fs, _, ns = ms(s11x, mid.start, mid.stop)
                Fr, _, nr = ms(r11x, j0, max(j1, j0 + 3))
                if ns and nr and all(Fs[:3]) and all(Fr[:3]):
                    meas_f.setdefault(sym, []).append([math.log(Fr[q] / Fs[q]) for q in range(3)])
            elif sym in FRIC and lv_s is not None and lv_r is not None:
                def bands(pw, fr):
                    tot = [0.0] * len(BANDS)
                    for q in fr:
                        if 0 <= q < len(pw):
                            for b, (lo, hi) in enumerate(BANDS):
                                tot[b] += sum(pw[q][int(lo * NFFT / FS):int(hi * NFFT / FS)])
                    return [10 * math.log10(v + 1e-12) for v in tot], sum(tot)
                bs, ts = bands(spw, list(mid))
                br, tr = bands(rpw, list(range(j0, j1)))
                ns_, nr_ = len(mid), max(1, j1 - j0)
                lvs = 10 * math.log10(ts / ns_ + 1e-12) - lv_s
                lvr = 10 * math.log10(tr / nr_ + 1e-12) - lv_r
                shs = [b - 10 * math.log10(ts + 1e-12) for b in bs]
                shr = [b - 10 * math.log10(tr + 1e-12) for b in br]
                meas_b.setdefault(sym, []).append(([shr[q] - shs[q] for q in range(len(BANDS))], lvr - lvs))
        print(f"  frase {k:02d}: distância {cost:.2f}", file=sys.stderr)
    # erro: formantes (média de |log razão|, em %) e bandas do ruído (dB)
    ef = [abs(v) for lst in meas_f.values() for r in lst for v in r]
    eb = [abs(v) for lst in meas_b.values() for r in lst for v in r[0] + [r[1]]]
    err_f = 100 * st.fmean(ef) if ef else 0
    err_b = st.fmean(eb) if eb else 0
    return meas_f, meas_b, (err_f, err_b, st.fmean(costs))


def main():
    folder, voice = sys.argv[1], sys.argv[2]
    it = int(sys.argv[sys.argv.index("--iter") + 1]) if "--iter" in sys.argv else 3
    gerar = "--gerar" in sys.argv
    saida = sys.argv[sys.argv.index("--saida") + 1] if "--saida" in sys.argv else None
    if saida and not all(c.isalnum() or c == "_" for c in saida):
        sys.exit("--saida: só letras, números e _")
    sent = mv.sentences()
    if os.environ.get("FRASES"):
        sent = {k: sent[k] for k in map(int, os.environ["FRASES"].split(","))}
    tname, lines, rows = load_table(voice)
    orig = {s: [float(v) if v not in ("-",) and v.replace(".", "").replace("-", "").isdigit() else v
                for v in r[1:19]] for s, (_, r) in rows.items()}
    cur = {s: list(v) for s, v in orig.items()}
    path = os.path.join(DATA, tname)
    backup = open(path, encoding="utf-8").read()
    tmp = tempfile.mkdtemp()
    rec_cache = {}

    def write_table():
        out = list(lines)
        for s, (k, r) in rows.items():
            r2 = list(r)
            v = cur[s]
            for q in range(18):
                if isinstance(v[q], float):
                    r2[q + 1] = "%d" % round(v[q])
            out[k] = "  ".join(r2)
        open(path, "w", encoding="utf-8", newline="\n").write("\n".join(out))

    hist, snaps = [], []
    try:
        for n in range(it + 1):
            print(f"rodada {n}...", file=sys.stderr)
            mf, mb, (ef, eb, dist) = analyse(folder, voice, sent, tmp, rec_cache)
            cost = ef + 2 * eb  # 1 dB de banda ~ 2% de formante
            hist.append(cost)
            snaps.append({s: list(v) for s, v in cur.items()})
            print(f"rodada {n}: erro de formantes {ef:.1f}%, bandas {eb:.1f} dB, distância cepstral {dist:.2f}")
            if n == it:
                break
            changed = []
            for s, lst in mf.items():
                if len(lst) < 3 or s not in cur:
                    continue
                for q in range(3):
                    if q == 2 and (s in BACK or s in NO_F3):
                        continue
                    m = st.median(r[q] for r in lst)
                    m = max(-STEP_F, min(STEP_F, 0.8 * m))
                    base = orig[s][q]
                    new = cur[s][q] * math.exp(m)
                    new = max(base * math.exp(-MAX_F), min(base * math.exp(MAX_F), new))
                    # u/w: F1 e F2 só descem (subir aproxima do ô e tira o arredondamento)
                    if s in ("u", "w") and q < 2:
                        new = min(new, base)
                    if abs(new - cur[s][q]) >= 5:
                        changed.append(f"{s} F{q + 1} {cur[s][q]:.0f}->{new:.0f}")
                        cur[s][q] = new
            for s, lst in mb.items():
                if len(lst) < 3 or s not in cur:
                    continue
                for b in range(len(BANDS)):
                    col = 10 + b  # A3..A6 (índice 0 = F1 ... 9 = A2)
                    if cur[s][col] <= 0:
                        continue
                    m = st.median(r[0][b] for r in lst)
                    m = max(-STEP_DB, min(STEP_DB, 0.7 * m))
                    base = orig[s][col]
                    new = max(base - MAX_DB, min(base + MAX_DB, cur[s][col] + m))
                    if abs(new - cur[s][col]) >= 0.5:
                        changed.append(f"{s} A{b + 3} {cur[s][col]:.0f}->{new:.0f}")
                        cur[s][col] = new
                m = st.median(r[1] for r in lst)
                m = max(-STEP_DB, min(STEP_DB, 0.7 * m))
                base = orig[s][8]
                new = max(base - MAX_DB, min(base + MAX_DB, cur[s][8] + m))
                if abs(new - cur[s][8]) >= 0.5:
                    changed.append(f"{s} AF {cur[s][8]:.0f}->{new:.0f}")
                    cur[s][8] = new
            # não deixa as vogais fechadas encostarem nas médias (u virando ô)
            for hi, mid in (("u", "o"), ("i", "e"), ("w", "o")):
                if hi in cur and mid in cur:
                    if cur[hi][0] > cur[mid][0] - 80:
                        cur[hi][0] = cur[mid][0] - 80
                    if hi != "i" and cur[hi][1] > cur[mid][1] - 120:
                        cur[hi][1] = cur[mid][1] - 120
            print("  mudanças: " + (", ".join(changed) or "nenhuma"))
            write_table()
        best = min(range(len(hist)), key=lambda q: hist[q])
        print("erro combinado por rodada: " + " ".join(f"{c:.2f}" for c in hist))
        if saida and best > 0:
            cur.clear()
            cur.update(snaps[best])
            write_table()
            fitted = open(path, encoding="utf-8").read()
            open(path, "w", encoding="utf-8", newline="\n").write(backup)
            hdr = f"# Ajustada por tools/fit_voice.py a partir de {tname} (rodada {best}).\n"
            open(os.path.join(DATA, f"klatt-{saida}.txt"), "w", encoding="utf-8", newline="\n").write(hdr + fitted)
            prof = open(os.path.join(DATA, "voices", voice + ".txt"), encoding="utf-8").read().split("\n")
            prof = [f"klatt     klatt-{saida}.txt" if l.split()[:1] == ["klatt"] else l for l in prof]
            prof.insert(0, f"# {saida}: voz {voice} ajustada pela gravação (tools/fit_voice.py)")
            open(os.path.join(DATA, "voices", saida + ".txt"), "w", encoding="utf-8", newline="\n").write("\n".join(prof))
            print(f"voz nova: voices/{saida}.txt, klatt-{saida}.txt (rodada {best})")
        elif not gerar or best == 0:
            if gerar or saida:
                print("nenhuma rodada melhorou: tabela mantida")
            open(path, "w", encoding="utf-8", newline="\n").write(backup)
        else:
            cur.clear()
            cur.update(snaps[best])
            write_table()
            print(f"tabela regravada (rodada {best}): {path}")
    except BaseException:
        open(path, "w", encoding="utf-8", newline="\n").write(backup)
        raise


if __name__ == "__main__":
    main()
