"""Durações de uma voz medidas na gravação (análise por síntese).

uso: python tools/fit_dur.py gravacoes/voz1 quartzo [--iter 2] [--gerar]

Sintetiza cada frase gravada com a voz, alinha síntese e gravação (DTW sobre
cepstro, como o fit_voice) e mede quanto dura na gravação o trecho de cada
fonema da síntese. A razão gravação/síntese, em mediana por classe (vogal
tônica, pretônica, átona, oclusiva, fricativa, nasal, líquida, R, semivogal),
vira o fator "dur CLASSE" do perfil. O ritmo geral fica com "tempo": os
fatores são relativos (média geométrica 1). O fim de frase (da última tônica
em diante) é medido à parte e vira "dur final".

Mostra também como a velocidade varia ao longo da frase na gravação, para
comparar com a cadência do motor. Sem --gerar só mostra o relatório.
"""
import math
import os
import statistics as st
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import measure_voice as mv  # noqa: E402
import fit_voice as fv      # noqa: E402

DATA, EXE = mv.DATA, mv.EXE
CATS = ["vtonica", "vpretonica", "vatona", "oclusiva", "fricativa", "nasal", "liquida", "rotica", "semivogal"]
STEP, LIM = 0.10, 0.25      # passo máximo por rodada e total (log)


def phone_classes():
    c = {}
    for l in open(os.path.join(DATA, "phonemes.txt"), encoding="utf-8"):
        p = l.split()
        if len(p) >= 2 and not l.startswith("#"):
            c[p[0]] = p[1]
    return c


def category(cls, stressed, pre):
    if cls in ("vowel", "nvowel"):
        return "vtonica" if stressed else "vpretonica" if pre else "vatona"
    return {"stop": "oclusiva", "fricative": "fricativa", "affricate": "fricativa", "nasal": "nasal",
            "liquid": "liquida", "tap": "liquida", "rhotic": "rotica", "glide": "semivogal"}.get(cls)


def analyse(folder, voice, sent, tmp, rec_cache, pcls):
    """devolve {classe: [log razões]}, [log razões do fim de frase], [(posição, log razão)]"""
    meas, fin, pos = {}, [], []
    for k in sorted(sent):
        txt = sent[k].lower()
        wav, pho = os.path.join(tmp, "s.wav"), os.path.join(tmp, "s.pho")
        subprocess.run([EXE, "-V", voice, "-w", wav, txt], check=True)
        subprocess.run([EXE, "-V", voice, "-o", pho, txt], check=True)
        s22 = os.path.join(tmp, "s22.wav")
        mv.resample(wav, s22, fv.FS)
        if k not in rec_cache:
            r22 = os.path.join(tmp, "r%02d.wav" % k)
            mv.resample(os.path.join(folder, "%02d.wav" % k), r22, fv.FS)
            rec_cache[k] = fv.frames(mv.read(r22)[1])
        rcep, rpw = rec_cache[k]
        scep, spw = fv.frames(mv.read(s22)[1])
        a0, a1 = fv.trim(spw)
        b0, b1 = fv.trim(rpw)
        path, _ = fv.dtw(scep[a0:a1], rcep[b0:b1])
        amap = {}
        for i, j in path:
            amap.setdefault(i + a0, []).append(j + b0)

        def rec_t(q):
            """instante (quadros) da gravação que corresponde ao quadro q da síntese"""
            q = max(a0, min(a1 - 1, q))
            js = amap.get(q)
            return st.fmean(js) if js else None

        # palavras e tônicas pelo -x (mesma ordem dos fonemas do .pho, sem pausas)
        xo = subprocess.run([EXE, "-V", voice, "-x", txt], capture_output=True, text=True, encoding="utf-8").stdout
        words = [l.split("\t", 1)[1].split() for l in xo.split("\n") if "\t" in l]
        info = []  # (stressed, pre) por fonema
        for w in words:
            st_idx = [q for q, ph in enumerate(w) if ph.startswith("'")]
            for q, ph in enumerate(w):
                info.append((ph.startswith("'"), bool(st_idx) and q < st_idx[0]))
        segs, t, mi = [], 0.0, 0
        for l in open(pho, encoding="utf-8"):
            p = l.split()
            if len(p) >= 2 and not l.startswith(";"):
                d = float(p[1])
                if p[0] != "_":
                    segs.append((p[0], t, t + d, info[mi] if mi < len(info) else None, mi))
                    mi += 1
                t += d
        if mi != len(info):
            print(f"  frase {k:02d}: fonemas do -x e do .pho não batem, pulada", file=sys.stderr)
            continue
        last_st = max([q for q, s in enumerate(segs) if s[3][0]], default=-1)
        tot = t
        for q, (sym, t0, t1, (stressed, pre), _) in enumerate(segs):
            r0, r1 = rec_t(int(t0 / 10)), rec_t(int(t1 / 10))
            if r0 is None or r1 is None or t1 - t0 < 20:
                continue
            dr = (r1 - r0) * 10
            if dr <= 5:
                continue
            lr = math.log(dr / (t1 - t0))
            if last_st >= 0 and q >= last_st:
                fin.append(lr)
                continue
            c = category(pcls.get(sym), stressed, pre)
            if c:
                meas.setdefault(c, []).append(lr)
            pos.append(((t0 + t1) / 2 / tot, lr))
        print(f"  frase {k:02d}", file=sys.stderr)
    return meas, fin, pos


def read_profile(voice):
    return open(os.path.join(DATA, "voices", voice + ".txt"), encoding="utf-8").read().split("\n")


def cur_factors(lines):
    f = {c: 1.0 for c in CATS + ["final"]}
    for l in lines:
        p = l.split("#")[0].split()
        if len(p) >= 3 and p[0] == "dur" and p[1] in f:
            f[p[1]] = float(p[2])
    return f


def write_profile(voice, lines, f):
    out = [l for l in lines if l.split()[:1] != ["dur"] and "tools/fit_dur.py" not in l]
    while out and not out[-1].strip():
        out.pop()
    out.append("# durações por classe medidas na gravação (tools/fit_dur.py)")
    for c in CATS + ["final"]:
        if abs(f[c] - 1) >= 0.01:
            out.append(f"dur       {c} {f[c]:.2f}")
    open(os.path.join(DATA, "voices", voice + ".txt"), "w", encoding="utf-8", newline="\n").write("\n".join(out) + "\n")


def main():
    folder, voice = sys.argv[1], sys.argv[2]
    it = int(sys.argv[sys.argv.index("--iter") + 1]) if "--iter" in sys.argv else 2
    gerar = "--gerar" in sys.argv
    sent = mv.sentences()
    pcls = phone_classes()
    lines0 = read_profile(voice)
    base = cur_factors(lines0)
    f = dict(base)
    tmp = tempfile.mkdtemp()
    rec_cache = {}
    hist = []
    try:
        for n in range(it + 1):
            write_profile(voice, lines0, f)
            meas, fin, pos = analyse(folder, voice, sent, tmp, rec_cache, pcls)
            allv = [v for lst in meas.values() for v in lst]
            g = st.median(allv)
            err = st.fmean(abs(v - g) for v in allv)
            hist.append((err, dict(f)))
            print(f"rodada {n}: desvio médio das durações {100 * err:.1f}% (ritmo geral {math.exp(-g):.2f}x a síntese)")
            for c in CATS:
                if c in meas:
                    m = st.median(meas[c]) - g
                    print(f"  {c:11s} n={len(meas[c]):3d}  gravação/síntese {math.exp(m):.2f}  (fator atual {f[c]:.2f})")
            if fin:
                mfin = st.median(fin) - g
                print(f"  {'final':11s} n={len(fin):3d}  gravação/síntese {math.exp(mfin):.2f}  (fator atual {f['final']:.2f})")
            # velocidade ao longo da frase (quintos)
            row = []
            for b in range(5):
                v = [lr for x, lr in pos if b / 5 <= x < (b + 1) / 5]
                row.append(f"{math.exp(st.median(v) - g):.2f}" if v else "-")
            print("  duração relativa por trecho da frase (sem o fim): " + " ".join(row))
            if n == it:
                break
            for c in CATS:
                if c in meas and len(meas[c]) >= 5:
                    m = max(-STEP, min(STEP, 0.8 * (st.median(meas[c]) - g)))
                    lf = math.log(f[c]) + m
                    lf = max(math.log(base[c]) - LIM, min(math.log(base[c]) + LIM, lf))
                    f[c] = math.exp(lf)
            if len(fin) >= 5:
                m = max(-STEP, min(STEP, 0.8 * (st.median(fin) - g)))
                f["final"] = math.exp(max(-LIM, min(LIM, math.log(f["final"]) + m)))
            # relativos: média geométrica (pesada pela contagem) igual a 1
            w = {c: len(meas.get(c, [])) for c in CATS}
            tw = sum(w.values()) or 1
            gm = math.exp(sum(w[c] * math.log(f[c]) for c in CATS) / tw)
            for c in CATS:
                f[c] /= gm
        best = min(range(len(hist)), key=lambda q: hist[q][0])
        print("desvio por rodada: " + " ".join(f"{100 * h[0]:.1f}%" for h in hist))
        if gerar and best > 0:
            write_profile(voice, lines0, hist[best][1])
            print(f"perfil regravado (rodada {best}): voices/{voice}.txt")
        else:
            if gerar:
                print("nenhuma rodada melhorou: perfil mantido")
            open(os.path.join(DATA, "voices", voice + ".txt"), "w", encoding="utf-8", newline="\n").write("\n".join(lines0))
    except BaseException:
        open(os.path.join(DATA, "voices", voice + ".txt"), "w", encoding="utf-8", newline="\n").write("\n".join(lines0))
        raise


if __name__ == "__main__":
    main()
