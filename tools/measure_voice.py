"""Mede formantes e tom de uma gravação do roteiro docs/GRAVACAO-FORMANTES.md
e gera uma tabela Klatt e um perfil de voz.

uso: measure_voice.py pasta_gravacao nome [--gerar]
  pasta_gravacao  01.wav..38.wav (saída de split_rec.py)
  nome            nome da voz (gera data/pt-BR/klatt-<nome>.txt e voices/<nome>.txt)
Sem --gerar só mostra o relatório. Precisa de ffmpeg e build/rose.exe.

Método:
- tom: autocorrelação a 5512 Hz, quadros de 30 ms a cada 10 ms;
- regiões sonoras: quadros com tom; em "Diga CVca outra vez" (C = p/t/k) a
  2ª região é a vogal tônica e o começo da 3ª é a átona final [6];
- formantes: LPC (autocorrelação + Levinson, raízes por Durand-Kerner) a
  11025 Hz, mediana dos quadros no meio da vogal;
- tom de base e faixa: mediana e espalhamento (p10..p90, em semitons) das
  frases 27-38, comparados com a síntese das mesmas frases pela voz de base.
"""
import sys, os, wave, struct, math, cmath, subprocess, statistics as st, re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATA = os.path.join(ROOT, "data", "pt-BR")
EXE = os.path.join(ROOT, "build", "rose.exe")

ORAL = ["a", "E", "e", "i", "O", "o", "u"]
APPLY_LOCI = False  # veja o comentário em main(): medida de loci ainda não confiável
NASAL = ["a~", "e~", "i~", "o~", "u~"]


def read(p):
    w = wave.open(p)
    fs, n = w.getframerate(), w.getnframes()
    return fs, [v / 32768 for v in struct.unpack("<%dh" % n, w.readframes(n))]


def resample(src, dst, fs):
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", src, "-ac", "1", "-ar", str(fs),
                    "-sample_fmt", "s16", dst], check=True)


def pitch_track(x, fs, fmin=60, fmax=420):
    """F0 por quadro de 10 ms (0 = surdo)"""
    hop, n = fs // 100, int(fs * 0.030)
    lmin, lmax = int(fs / fmax), int(fs / fmin) + 1
    en = []
    for i in range(0, len(x) - n - lmax, hop):
        en.append(sum(v * v for v in x[i:i + n]))
    if not en:
        return []
    emax = max(en)
    out = []
    for q, i in enumerate(range(0, len(x) - n - lmax, hop)):
        if en[q] < emax * 10 ** (-3.5):
            out.append(0)
            continue
        fr = x[i:i + n + lmax]
        e0 = en[q]
        best, bl = 0, 0
        for L in range(lmin, lmax):
            c = 0.0
            for k in range(n):
                c += fr[k] * fr[k + L]
            el = sum(v * v for v in fr[L:L + n])
            r = c / math.sqrt(e0 * el + 1e-12)
            if r > best:
                best, bl = r, L
        if best < 0.5:
            out.append(0)
            continue
        out.append(fs / bl)
    # remove saltos de oitava isolados
    for q in range(1, len(out) - 1):
        a, b, c = out[q - 1], out[q], out[q + 1]
        if a and b and c and abs(math.log2(b / ((a * c) ** 0.5))) > 0.6:
            out[q] = (a * c) ** 0.5
    return out


def regions(f0, maxgap=3, minlen=5):
    reg, q = [], 0
    while q < len(f0):
        if f0[q]:
            s = q
            while q < len(f0) and f0[q]:
                q += 1
            if reg and s - reg[-1][1] <= maxgap:
                reg[-1][1] = q
            else:
                reg.append([s, q])
        else:
            q += 1
    return [r for r in reg if r[1] - r[0] >= minlen]


def lpc(fr, p):
    r = [sum(fr[i] * fr[i + k] for i in range(len(fr) - k)) for k in range(p + 1)]
    if r[0] <= 0:
        return None
    r[0] *= 1.0001
    a, e = [1.0] + [0.0] * p, r[0]
    for i in range(1, p + 1):
        acc = r[i] + sum(a[j] * r[i - j] for j in range(1, i))
        k = -acc / e
        new = a[:]
        for j in range(1, i):
            new[j] = a[j] + k * a[i - j]
        new[i] = k
        a, e = new, e * (1 - k * k)
    return a


def roots(a):
    p = len(a) - 1
    z = [(0.4 + 0.9j) ** k for k in range(p)]
    for _ in range(400):
        md = 0
        for i in range(p):
            v = 0j
            for c in a:
                v = v * z[i] + c
            d = 1
            for j in range(p):
                if j != i:
                    d *= z[i] - z[j]
            if d == 0:
                d = 1e-12
            dz = v / d
            z[i] -= dz
            md = max(md, abs(dz))
        if md < 1e-10:
            break
    return z


def formants(x, fs, a0, a1, order):
    """mediana de F1..F4 e B1..B3 entre as amostras a0..a1"""
    n = int(fs * 0.025)
    pre = math.exp(-2 * math.pi * 50 / fs)
    win = [0.54 - 0.46 * math.cos(2 * math.pi * k / (n - 1)) for k in range(n)]
    tr = [[], [], [], []]
    bw = [[], [], []]
    for c in range(a0, max(a0 + 1, a1 - n), fs // 200):
        seg = x[c:c + n + 1]
        if len(seg) < n + 1:
            break
        fr = [(seg[k + 1] - pre * seg[k]) * win[k] for k in range(n)]
        a = lpc(fr, order)
        if not a:
            continue
        cand = []
        for z in roots(a):
            if z.imag <= 0:
                continue
            f = math.atan2(z.imag, z.real) * fs / (2 * math.pi)
            b = -math.log(abs(z)) * fs / math.pi
            if f > 180 and b < 500 and f < fs / 2 - 150:
                cand.append((f, b))
        cand.sort()
        for k in range(min(4, len(cand))):
            tr[k].append(cand[k][0])
            if k < 3:
                bw[k].append(cand[k][1])
    med = lambda v: st.median(v) if v else 0
    return [med(t) for t in tr], [med(b) for b in bw], len(tr[0])


def spread(f0s):
    v = sorted(12 * math.log2(f / 100) for f in f0s if f)
    if len(v) < 20:
        return 0, 0
    p = lambda q: v[int(q * (len(v) - 1))]
    return 100 * 2 ** (p(0.5) / 12), p(0.9) - p(0.1)


def sentences():
    txt = open(os.path.join(ROOT, "docs", "GRAVACAO-FORMANTES.md"), encoding="utf-8").read()
    return {int(m.group(1)): m.group(2).strip() for m in re.finditer(r"^\| (\d\d) \| (.+?) \|$", txt, re.M)}


def main():
    folder, name = sys.argv[1], sys.argv[2]
    gerar = "--gerar" in sys.argv
    # --tom 0.9: tom de base 10% abaixo do medido (gosto, não medida)
    tom = float(sys.argv[sys.argv.index("--tom") + 1]) if "--tom" in sys.argv else 1.0
    an = os.path.join(folder, "_analise")
    os.makedirs(an, exist_ok=True)
    meas, f0_all, f0_sent, post = {}, [], [], []
    onsets = {}
    files = {}
    for k in range(1, 39):
        src = os.path.join(folder, "%02d.wav" % k)
        a11, a5 = os.path.join(an, "%02d_11k.wav" % k), os.path.join(an, "%02d_5k.wav" % k)
        resample(src, a11, 11025)
        resample(src, a5, 5512)
        files[k] = (read(a11), read(a5))
        f0 = pitch_track(files[k][1][1], 5512)
        f0_all += [f for f in f0 if f]
        if k >= 27:
            f0_sent += [f for f in f0 if f]
        files[k] = files[k] + (f0,)
    mf0 = st.median(f0_all)
    female = mf0 > 165
    order = 10 if female else 12
    print(f"F0 mediano {mf0:.0f} Hz -> voz {'aguda (base jade)' if female else 'grave (base ambar)'} (LPC ordem {order})\n")

    vow = {}
    for k in range(1, 27):
        (fs, x), _, f0 = files[k]
        reg = regions(f0)
        sym = ORAL[(k - 1) % 7] if k <= 21 else NASAL[k - 22]
        desc = " ".join(f"{r[0] / 100:.2f}-{r[1] / 100:.2f}" for r in reg)
        # tônica: 1ª região após uma pausa >= 80 ms (oclusão de p/t/k), depois
        # de pelo menos 250 ms de "Diga" (que às vezes vem partido no g)
        ti, acc = None, 0
        for q in range(1, len(reg)):
            acc += reg[q - 1][1] - reg[q - 1][0]
            if acc >= 25 and reg[q][0] - reg[q - 1][1] >= 8:
                ti = q
                break
        if ti is None or ti + 1 >= len(reg):
            print(f"{k:02d} {sym:3s} não achei a tônica: {desc}")
            continue
        a, b = reg[ti]
        L = b - a
        if k <= 21:
            s0, s1 = a + 0.3 * L, a + 0.7 * L
        else:
            s0, s1 = a + 0.15 * L, a + 0.45 * L
        F, B, nq = formants(x, fs, int(s0 * fs / 100), int(s1 * fs / 100), order)
        vow.setdefault(sym, []).append((F, B))
        if k <= 21:
            # começo da vogal logo depois de p/t/k: loci das consoantes
            Fo, _, _ = formants(x, fs, int(a * fs / 100), int(a * fs / 100 + 0.045 * fs), order)
            onsets.setdefault("ptk"[(k - 1) // 7], []).append((sym, Fo, F))
        tag = ""
        if k <= 21:
            c, d = reg[ti + 1]
            Fp, Bp, _ = formants(x, fs, int((c + 0.08 * (d - c)) * fs / 100), int((c + 0.3 * (d - c)) * fs / 100), order)
            post.append((Fp, Bp))
            tag = f"  átona [6] {Fp[0]:4.0f} {Fp[1]:5.0f}"
        print(f"{k:02d} {sym:3s} vogal {a / 100:.2f}-{b / 100:.2f}s  F1 {F[0]:4.0f}  F2 {F[1]:5.0f}  F3 {F[2]:5.0f}  F4 {F[3]:5.0f}  ({nq} quadros){tag}")
    if post:
        vow["6"] = post

    res = {}
    for s, lst in vow.items():
        res[s] = ([st.median(v[0][i] for v in lst) for i in range(4)],
                  [st.median(v[1][i] for v in lst) for i in range(3)])

    base = "jade" if female else "ambar"
    prof = os.path.join(DATA, "voices", base + ".txt")
    plines = open(prof, encoding="utf-8-sig").read().splitlines()
    pv = {l.split()[0]: l.split()[1] for l in plines if l.strip() and not l.startswith("#")}
    tab = os.path.join(DATA, pv["klatt"])
    tlines = open(tab, encoding="utf-8-sig").read().splitlines()
    rows = {l.split()[0]: l.split() for l in tlines if l.strip() and not l.startswith("#")}

    # vogais posteriores: F3 fraco, o LPC tende a pegar um pico entre F3 e F4
    # (vogal oca). Limita a +5% da tabela. Vale também para a átona [6].
    for s in ("o", "O", "u", "6"):
        if s in res:
            cap = float(rows[s][3]) * 1.05
            if res[s][0][2] > cap:
                print(f"{s}: F3 {res[s][0][2]:.0f} -> {cap:.0f} (limite das posteriores)")
                res[s][0][2] = cap

    # nasais: o LPC mede bem o F1 (que dá o caráter nasal), mal o F3 (picos
    # falsos perto do zero nasal) e às vezes perde o F2.
    #  F1: média entre o medido e a tabela escalada pela razão global de F1
    #      (o F1 nasal depende do acoplamento nasal, não da vogal oral);
    #  F2: medido, se ficar a até 20% do derivado da oral; senão o derivado;
    #  F3: derivado da vogal oral medida (relação oral/nasal da tabela).
    g1 = math.exp(st.median([math.log(res[s][0][0] / float(rows[s][1])) for s in ORAL if s in res]))
    nasal_meas = {}
    for s in NASAL:
        o = s[0]
        if o in res:
            r0, ro = rows[s], rows[o]
            m = res.get(s, ([0, 0, 0, 0], []))[0]
            nasal_meas[s] = m
            der = [float(r0[i + 1]) * res[o][0][i] / float(ro[i + 1]) for i in range(3)]
            t1 = float(r0[1]) * g1
            f1 = (m[0] + t1) / 2 if m[0] and abs(math.log(m[0] / t1)) < 0.3 else t1
            f2 = m[1] if m[1] and abs(math.log(m[1] / der[1])) < 0.2 else der[1]
            res[s] = ([f1, f2, der[2], 0], [])
    for s, F in nasal_meas.items():
        print(f"{s}: medido {F[0]:.0f} {F[1]:.0f} {F[2]:.0f} -> usado {res[s][0][0]:.0f} {res[s][0][1]:.0f} {res[s][0][2]:.0f}")

    print("\nvogal  medido (F1 F2 F3)      tabela atual ({})".format(pv["klatt"]))
    for s in ORAL + ["6"] + NASAL:
        if s in res:
            F = res[s][0]
            r = rows[s]
            print(f"{s:4s}  {F[0]:5.0f} {F[1]:5.0f} {F[2]:5.0f}      {r[1]:>5s} {r[2]:>5s} {r[3]:>5s}")

    # razões globais (oral) para escalar consoantes
    rat = []
    for i in range(3):
        v = [math.log(res[s][0][i] / float(rows[s][i + 1])) for s in ORAL if s in res and res[s][0][i]]
        rat.append(math.exp(st.median(v)) if v else 1.0)
    print("\nrazão medido/tabela (mediana das orais): F1 %.3f  F2 %.3f  F3 %.3f" % tuple(rat))
    # F3 alto nas consoantes deixa os chiados ásperos (A3 fica no F3): limita
    rat[2] = min(rat[2], 1.05)

    # loci medidos: no sintetizador o começo da vogal fica em L + 0,35 (V - L)
    # (engine/src/klatt.rs, onset()); então L = (começo - 0,35 meio) / 0,65, mediana
    # das 7 vogais. Vale para p (lábios) e t (alvéolos); k tem regra própria.
    LAB = ("p", "b", "m", "f", "v")
    ALV = ("t", "d", "n", "s", "z", "l", "r", "tS", "dZ")
    NOISY = ("f", "v", "s", "z", "tS", "dZ")
    place = {}
    print("\nloci (começo da vogal depois da consoante; só informativo):")
    for c, grp in (("p", LAB), ("t", ALV)):
        lst = onsets.get(c, [])
        rr = []
        for i in (1, 2):
            v = [(o[i] - 0.35 * m[i]) / 0.65 for _, o, m in lst if o[i] and m[i]]
            if len(v) < 4:
                rr.append(None)
                continue
            L = st.median(v)
            ref = float(rows[c][16 + i])
            r = L / ref
            ok = 0.85 <= r <= 1.2
            print(f"  {c}: L{i + 1} {L:5.0f} Hz (tabela {ref:.0f}, x{r:.3f}){'' if ok else ' -> fora da faixa, ignorado'}")
            rr.append(r if ok else None)
        # Só informativo: depois de p/t/k o sopro da explosão encobre os
        # primeiros 20 ms da vogal e a medida não é confiável (o p dá ~2200 Hz,
        # onde o esperado é ~900). Para aplicar, gravar Diga BAba/DAda/GAga.
        if APPLY_LOCI:
            for s in grp:
                place[s] = rr
    for c in ("k",):
        for front in (True, False):
            v = [o[1] - m[1] for sym, o, m in onsets.get(c, []) if o[1] and m[1] and (sym in "ieE") == front]
            if v:
                print(f"  k antes de vogal {'anterior' if front else 'posterior'}: F2 começa {st.median(v):+.0f} Hz do meio")

    # tom e faixa, comparando com a síntese das mesmas frases
    sent = sentences()
    syn, tempos = [], []

    def vspan(track):
        v = [i for i, f in enumerate(track) if f]
        return (v[-1] - v[0]) if v else 0

    for k in range(27, 39):
        out = os.path.join(an, "syn%02d.wav" % k)
        subprocess.run([EXE, "-V", base, "-w", out, sent[k]], check=True)
        o5 = out.replace(".wav", "_5k.wav")
        resample(out, o5, 5512)
        tr = pitch_track(read(o5)[1], 5512)
        syn += [f for f in tr if f]
        if vspan(tr):
            tempos.append(vspan(tr) / max(1, vspan(files[k][2])))
    # ritmo: quanto a síntese (voz de base, 100%) é mais lenta que a gravação
    tempo = max(0.8, min(1.3, st.median(tempos))) if tempos else 1.0
    # microentonação: tom no começo da tônica depois de p/t/k x meio dela;
    # o modelo usa +5% (engine/src/klatt.rs)
    jumps = []
    for k in range(1, 22):
        f0 = files[k][2]
        reg = regions(f0)
        ti, acc = None, 0
        for q in range(1, len(reg)):
            acc += reg[q - 1][1] - reg[q - 1][0]
            if acc >= 25 and reg[q][0] - reg[q - 1][1] >= 8:
                ti = q
                break
        if ti is None:
            continue
        a, b = reg[ti]
        on = [f for f in f0[a:a + 3] if f]
        mid = [f for f in f0[a + (b - a) // 3:a + 2 * (b - a) // 3] if f]
        if on and mid:
            jumps.append(st.median(on) / st.median(mid) - 1)
    micro = max(0.5, min(1.6, st.median(jumps) / 0.05)) if jumps else 1.0
    print(f"\nritmo: síntese/gravação {tempo:.3f} -> tempo {tempo:.2f}")
    print(f"tom depois de p/t/k: {100 * st.median(jumps):+.1f}% -> micro {micro:.2f}" if jumps else "micro: sem medida")
    rm, rs = spread(f0_sent)
    sm, ss = spread(syn)
    pitch = float(pv["pitch"]) * rm / sm * tom
    rng = max(0.6, min(1.8, float(pv["range"]) * rs / ss))
    print(f"\nfrases gravadas: F0 mediano {rm:.0f} Hz, faixa p10-p90 {rs:.1f} semitons")
    print(f"síntese ({base}): F0 mediano {sm:.0f} Hz, faixa {ss:.1f} semitons")
    print(f"-> pitch {pitch:.0f}, range {rng:.2f}")

    f3s = [res[s][0][2] for s in ORAL if s in res]
    f4s = [res[s][0][3] for s in ORAL if s in res and res[s][0][3] > res[s][0][2] + 300]
    f3ref = st.mean(f3s)
    f4 = st.median(f4s) if len(f4s) >= 4 else float(pv["f4"])
    f4 = max(f3ref + 600, min(4800 if not female else 5000, f4))
    f5 = min(f4 + 800, 5200 if not female else 5300)
    print(f"f3ref {f3ref:.0f}, f4 {f4:.0f}, f5 {f5:.0f}")

    if not gerar:
        return

    def fmt(r):
        return "  ".join(r)

    derived = {"I": "i", "j": "i", "j~": "i~", "w": "u", "w~": "u~"}
    out = []
    for l in tlines:
        if not l.strip() or l.startswith("#"):
            out.append(l)
            continue
        r = l.split()
        s = r[0]
        if s in res:
            for i in range(3):
                # largura de banda acompanha o formante quando ele sobe
                ratio = res[s][0][i] / float(r[i + 1])
                if ratio > 1 and s not in NASAL:
                    r[i + 4] = "%d" % round(float(r[i + 4]) * ratio)
                r[i + 1] = "%d" % round(res[s][0][i])
        elif s in derived and derived[s] in res:
            src = rows[derived[s]]
            for i in range(3):
                r[i + 1] = "%d" % round(float(r[i + 1]) * res[derived[s]][0][i] / float(src[i + 1]))
        elif s != "_":
            for i in (1, 2):  # F2, F3 e loci
                m = rat[i]
                if s in place and place[s][i - 1]:
                    m = place[s][i - 1]
                    if i == 2 and s in NOISY:
                        m = min(m, 1.05)
                r[i + 1] = "%d" % round(float(r[i + 1]) * m)
                if r[16 + i] != "-":
                    r[16 + i] = "%d" % round(float(r[16 + i]) * m)
        out.append(fmt(r))
    hdr = [f"# Tabela medida de uma gravação ({name}), gerada por tools/measure_voice.py.",
           f"# Vogais: F1-F3 medidos por LPC; consoantes e loci: tabela {pv['klatt']} escalada",
           f"# pelas razões medidas (F2 x{rat[1]:.3f}, F3 x{rat[2]:.3f}). Larguras de banda mantidas.", "#"]
    tname = f"klatt-{name}.txt"
    with open(os.path.join(DATA, tname), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(hdr + out) + "\n")
    newp = [f"# Voz medida de uma gravação ({name}); base: perfil {base}"]
    for l in plines:
        key = l.split()[0] if l.strip() and not l.startswith("#") else None
        val = {"klatt": tname, "pitch": "%d" % round(pitch), "range": "%.2f" % rng,
               "f4": "%d" % round(f4), "f5": "%d" % round(f5), "f3ref": "%d" % round(f3ref)}.get(key)
        if key is None:
            continue
        newp.append(f"{key:9s} {val}" if val else l)
    newp.append(f"tempo     {tempo:.2f}     # ritmo medido na gravação (multiplica a velocidade)")
    newp.append(f"micro     {micro:.2f}     # tom depois de consoantes, medido (1 = padrão)")
    vpath = os.path.join(DATA, "voices", name + ".txt")
    with open(vpath, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(newp) + "\n")

    # ganho: mesmo volume da voz de base (o limitador do sintetizador segura os picos)
    def level(v):
        o = os.path.join(an, "lvl_%s.wav" % v)
        subprocess.run([EXE, "-V", v, "-w", o, LEVEL_TEXT], check=True)
        _, y = read(o)
        return math.sqrt(sum(s * s for s in y) / len(y)), max(abs(s) for s in y)
    rb, _ = level(base)
    g = float(pv["gain"])
    for _ in range(4):
        rn, pk = level(name)
        g *= rb / rn
        txt = open(vpath, encoding="utf-8").read()
        txt = re.sub(r"(?m)^gain .*$", "gain      %.3f" % g, txt)
        open(vpath, "w", encoding="utf-8", newline="\n").write(txt)
    rn, pk = level(name)
    print(f"ganho {g:.3f}: rms {20 * math.log10(rn):.1f} dBFS (base {20 * math.log10(rb):.1f}), pico {20 * math.log10(pk):.1f} dBFS")
    print(f"\ngerados: data/pt-BR/{tname}, data/pt-BR/voices/{name}.txt")


LEVEL_TEXT = ("Olá! Eu sou a voz do Rose. A casa é bela, e a porta é nova. Você quer café? "
              "Os pães estão quentes, e a manteiga está na mesa. Bom dia, tudo bem com você? "
              "Que dia lindo para passear com o cachorro!")


if __name__ == "__main__":
    main()
