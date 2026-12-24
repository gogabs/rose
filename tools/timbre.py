"""
Timbre de uma voz a partir da gravação, além dos formantes.

    python tools/timbre.py gravacoes/voz1 quartzo

Gera três vozes para comparar de ouvido, todas a partir da voz base:

  <voz>_eq     equalização de timbre: o espectro médio das partes vozeadas da
               gravação comparado com o da síntese vira filtros de pico (eq)
  <voz>_pulso  pulso glotal médio medido por filtragem inversa (IAIF), misturado
               ao LF (pulso_mix), mais a equalização refeita para essa fonte
  <voz>_real   uma sequência de ciclos glotais reais da gravação, tocados em
               vaivém (pulso_seq 1), com tremores e sopro de verdade, e a
               equalização refeita

Arquivos: voices/<voz>_{eq,pulso,real}.txt, pulso-<voz>.txt, pulso-<voz>-real.txt.
Requer numpy e ffmpeg. As gravações não saem de gravacoes/.
"""
import os, subprocess, sys, tempfile, wave
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import measure_voice as mv  # noqa: E402

FS = 22050
L = 256                      # amostras por ciclo nos arquivos de pulso
EQ_F = [120, 250, 500, 900, 1500, 2300, 3300, 4500, 6000, 8000]
EQ_Q = 1.2
EQ_MAX = [6, 6, 6, 6, 6, 5, 4, 4, 4, 3]   # reforço alto limitado: soa mais forte do que mede
NFFT = 1024
FREQS = np.fft.rfftfreq(NFFT, 1 / FS)


def read(p):
    w = wave.open(p)
    x = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").astype(np.float64) / 32768
    return x


def load_rec(folder, k, tmp):
    dst = os.path.join(tmp, "r%02d.wav" % k)
    if not os.path.exists(dst):
        mv.resample(os.path.join(folder, "%02d.wav" % k), dst, FS)
    return read(dst)


def voicing(x, hop=FS // 100, n=int(FS * 0.03)):
    """por quadro de 10 ms: (início, f0, periodicidade, energia dB)"""
    lmin, lmax = FS // 400, FS // 60
    out = []
    win = np.hanning(n)
    # autocorrelação da própria janela: sem ela o pico de um período fica baixo
    wac = np.fft.irfft(np.abs(np.fft.rfft(win, 2048)) ** 2)[:lmax + 1]
    wac /= wac[0]
    for i in range(0, len(x) - n - lmax, hop):
        fr = x[i:i + n] * win
        e = float(np.dot(fr, fr))
        if e < 1e-9:
            out.append((i, 0, 0, -120))
            continue
        F = np.fft.rfft(fr, 2048)
        ac = np.fft.irfft(np.abs(F) ** 2)[:lmax + 1]
        ac /= ac[0]
        ac = ac / np.maximum(wac, 0.05)
        L0 = lmin + int(np.argmax(ac[lmin:lmax]))
        out.append((i, FS / L0, float(ac[L0]), 10 * np.log10(e)))
    return out


def ltas(x, frames_ok):
    """espectro médio (dB) dos quadros vozeados"""
    acc, cnt = np.zeros(len(FREQS)), 0
    win = np.hanning(NFFT)
    for i in frames_ok:
        fr = x[i:i + NFFT]
        if len(fr) < NFFT:
            continue
        acc += np.abs(np.fft.rfft(fr * win)) ** 2
        cnt += 1
    return acc, cnt


def voiced_frames(x, thr=0.75):
    v = voicing(x)
    if not v:
        return []
    emax = max(e for _, _, _, e in v)
    return [i for i, f0, r, e in v if r > thr and e > emax - 30 and 60 < f0 < 400]


def band_db(spec_db, fc):
    m = (FREQS > fc / 2 ** 0.5) & (FREQS < fc * 2 ** 0.5)
    return float(np.mean(spec_db[m]))


GRID = 60 * 2 ** (np.arange(0, 7.3, 1 / 6))


def peak_db(f, fc, db, q):
    A = 10 ** (db / 40)
    w0 = 2 * np.pi * fc / FS
    al = np.sin(w0) / (2 * q)
    b = np.array([1 + al * A, -2 * np.cos(w0), 1 - al * A])
    a = np.array([1 + al / A, -2 * np.cos(w0), 1 - al / A])
    z = np.exp(-1j * 2 * np.pi * f / FS)
    H = (b[0] + b[1] * z + b[2] * z * z) / (a[0] + a[1] * z + a[2] * z * z)
    return 20 * np.log10(np.abs(H))


# resposta (dB) de cada filtro com +1 dB: matriz do ajuste
RESP = np.stack([peak_db(GRID, fc, 1.0, EQ_Q) for fc in EQ_F], axis=1)


def to_db(acc, cnt):
    s = 10 * np.log10(acc / max(cnt, 1) + 1e-12)
    m = (FREQS > 200) & (FREQS < 5000)
    return s - np.mean(s[m])


# ---------------------------------------------------------------- IAIF

def lpc(x, p):
    r = np.correlate(x, x, "full")[len(x) - 1:len(x) + p]
    if r[0] <= 0:
        return None
    r[0] *= 1.0001
    a, e = np.zeros(p + 1), r[0]
    a[0] = 1
    for i in range(1, p + 1):
        k = -(r[i] + np.dot(a[1:i], r[i - 1:0:-1])) / e
        a[1:i] = a[1:i] + k * a[i - 1:0:-1]
        a[i] = k
        e *= 1 - k * k
    return a


def inv(a, x):
    return np.convolve(x, a)[:len(x)]


def iaif(fr):
    """derivada do fluxo glotal estimada (IAIF de uma passada dupla)"""
    w = np.hanning(len(fr))
    p = FS // 1000 + 4
    g1 = lpc(fr * w, 1)
    y = inv(g1, fr)
    vt = lpc(y * w, p)
    g2 = lpc(inv(vt, fr) * w, 4)
    y2 = inv(g2, fr)
    vt2 = lpc(y2 * w, p)
    if vt2 is None:
        return None
    return inv(vt2, fr)


def cycles_from(x, folder_frames):
    """ciclos (do fechamento ao próximo) de quadros bem periódicos e fortes"""
    out = []    # (ordem no tempo, ciclo reamostrado, amplitude)
    blk, step = int(FS * 0.040), int(FS * 0.020)
    for i, f0 in folder_frames:
        a = i - (blk - step) // 2
        if a < 0 or a + blk > len(x):
            continue
        fr = x[a:a + blk] - np.mean(x[a:a + blk])
        dg = iaif(fr)
        if dg is None:
            continue
        T = FS / f0
        lo, hi = (blk - step) // 2, (blk + step) // 2
        # fechamentos: mínimos espaçados de ~T a partir do mínimo central
        c = lo + int(np.argmin(dg[lo:hi]))
        g = [c]
        for d in (-1, 1):
            q = c
            while True:
                t0 = int(q + d * T - 0.2 * T)
                t1 = int(q + d * T + 0.2 * T)
                if t0 < 1 or t1 >= blk - 1:
                    break
                q = t0 + int(np.argmin(dg[t0:t1]))
                g.append(q)
        g.sort()
        for s, e in zip(g, g[1:]):
            if not (lo <= s < hi):
                continue
            if abs((e - s) - T) > 0.15 * T:
                continue
            cy = dg[s:e + 1]
            cy = np.interp(np.linspace(0, len(cy) - 1, L, endpoint=False), np.arange(len(cy)), cy)
            cy -= np.mean(cy)
            amp = -float(np.min(cy))
            if amp <= 0:
                continue
            out.append((a + s, cy, amp))
    return out


def analyse_pulses(folder, sents, tmp):
    allc = []
    sign = None
    for k in sorted(sents):
        x = load_rec(folder, k, tmp)
        v = voicing(x)
        if not v:
            continue
        emax = max(e for _, _, _, e in v)
        good = [(i, f0) for i, f0, r, e in v if r > 0.85 and e > emax - 20 and 70 < f0 < 300]
        good = good[::2]  # blocos de 20 ms sem sobrepor
        if sign is None and good:
            # polaridade: na derivada do fluxo o pico negativo (fechamento) domina
            mx, mn = [], []
            for i, f0 in good[:40]:
                fr = x[i:i + int(FS * 0.04)]
                if len(fr) < int(FS * 0.04):
                    continue
                dg = iaif(fr - np.mean(fr))
                if dg is not None:
                    mx.append(np.max(dg)); mn.append(-np.min(dg))
            sign = -1.0 if mx and np.median(mx) > np.median(mn) else 1.0
        for t, cy, amp in cycles_from(x * (sign or 1.0), good):
            allc.append((k, t, cy, amp))
    if not allc:
        sys.exit("nenhum ciclo vozeado bom na gravação")
    C = np.array([c / a for _, _, c, a in allc])
    med = np.median(C, axis=0)
    corr = np.array([np.corrcoef(c, med)[0, 1] for c in C])
    ok = corr > 0.8
    print("ciclos: %d, bons: %d (polaridade %s)" % (len(C), int(ok.sum()), "invertida" if sign < 0 else "normal"))

    # pulso médio
    P = np.median(C[ok], axis=0)
    P = np.convolve(np.r_[P[-1:], P, P[:1]], [0.25, 0.5, 0.25], "valid")
    P -= np.mean(P)
    P /= -np.min(P)

    # sequência real: corridas de ciclos bons e consecutivos (mesma frase, sem lacuna)
    runs, cur = [], []
    for j, (k, t, cy, amp) in enumerate(allc):
        if ok[j] and cur and allc[cur[-1]][0] == k and t - allc[cur[-1]][1] < FS * 0.02:
            cur.append(j)
        else:
            if len(cur) >= 8:
                runs.append(cur)
            cur = [j] if ok[j] else []
    if len(cur) >= 8:
        runs.append(cur)
    runs.sort(key=len, reverse=True)
    seq = []
    for r in runs:
        if len(seq) >= 160:
            break
        amps = np.array([allc[j][3] for j in r])
        ref = np.median(amps)
        R = np.array([allc[j][2] / ref for j in r])
        # tira o ruído sem perder a variação lenta: cada ciclo puxado para a
        # média dos vizinhos (+-3) e alisado de leve no tempo
        for q in range(len(R)):
            nb = R[max(0, q - 3):q + 4].mean(axis=0)
            cy = 0.35 * R[q] + 0.65 * nb
            cy = np.convolve(np.r_[cy[-2:], cy, cy[:2]], [0.1, 0.2, 0.4, 0.2, 0.1], "valid")
            seq.append(cy - np.mean(cy))
    print("sequência real: %d ciclos de %d trechos" % (len(seq), min(len(runs), 99)))
    return P, np.array(seq)


def write_pulse(path, cycles, note):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("# %s\n# gerado por tools/timbre.py: derivada do fluxo glotal, ciclo começa no fechamento\n" % note)
        f.write("%d %d\n" % (len(cycles), L))
        for cy in cycles:
            f.write(" ".join("%.4f" % v for v in cy) + "\n")


# ---------------------------------------------------------------- vozes

def write_voice(base_lines, name, extra, eq, gain):
    out = ["# %s: timbre medido por tools/timbre.py (não editar à mão)\n" % name]
    for l in base_lines:
        k = l.split()[0] if l.strip() and not l.startswith("#") else ""
        if k in ("eq", "pulso", "pulso_mix", "pulso_seq") or l.startswith("#"):
            continue
        if k == "gain":
            l = "gain      %.3f\n" % gain
        out.append(l)
    out += [l + "\n" for l in extra]
    out += ["eq        %d  %.1f  %.1f\n" % (f, g, EQ_Q) for f, g in zip(EQ_F, eq) if abs(g) >= 0.2]
    with open(os.path.join(mv.DATA, "voices", name + ".txt"), "w", encoding="utf-8", newline="\n") as f:
        f.writelines(out)


def render_ltas(voice, sents, tmp):
    acc, cnt, rms = np.zeros(len(FREQS)), 0, []
    for k in sorted(sents):
        wav = os.path.join(tmp, "s.wav")
        subprocess.run([mv.EXE, "-V", voice, "-w", wav, sents[k].lower()], check=True)
        x = read(wav)
        fr = voiced_frames(x)
        a, c = ltas(x, fr)
        acc += a; cnt += c
        # volume percebido: frase inteira com ponderação A (o ouvido pesa mais
        # 1-5 kHz, onde a equalização costuma reforçar)
        X = np.fft.rfft(x)
        fa = np.fft.rfftfreq(len(x), 1 / FS)
        f2 = fa ** 2
        ra = (12194 ** 2 * f2 ** 2) / ((f2 + 20.6 ** 2) * np.sqrt((f2 + 107.7 ** 2) * (f2 + 737.9 ** 2)) * (f2 + 12194 ** 2) + 1e-30)
        rms.append(np.sqrt(np.sum(np.abs(X * ra) ** 2)))
    return to_db(acc, cnt), float(np.median(rms)) if rms else 0


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    folder, voice = sys.argv[1], sys.argv[2]
    sents = mv.sentences()
    sents = {k: v for k, v in sents.items() if os.path.exists(os.path.join(folder, "%02d.wav" % k))}
    tmp = tempfile.mkdtemp(prefix="timbre")
    base_path = os.path.join(mv.DATA, "voices", voice + ".txt")
    base = open(base_path, encoding="utf-8").readlines()
    base_gain = next((float(l.split()[1]) for l in base if l.startswith("gain")), 1.0)

    # espectro médio da gravação
    acc, cnt = np.zeros(len(FREQS)), 0
    for k in sorted(sents):
        x = load_rec(folder, k, tmp)
        a, c = ltas(x, voiced_frames(x))
        acc += a; cnt += c
    rec = to_db(acc, cnt)
    _, ref_rms = render_ltas(voice, sents, tmp)

    P, seq = analyse_pulses(folder, sents, tmp)
    write_pulse(os.path.join(mv.DATA, "pulso-%s.txt" % voice), [P], "pulso médio de " + voice)
    write_pulse(os.path.join(mv.DATA, "pulso-%s-real.txt" % voice), seq, "ciclos reais de " + voice)

    # último campo: ajuste de ouvido do volume (dB) depois de igualar a medida
    variants = [
        (voice + "_eq", [], 0.0),
        (voice + "_pulso", ["pulso     pulso-%s.txt" % voice, "pulso_mix 0.7"], -2.5),
        (voice + "_real", ["pulso     pulso-%s-real.txt" % voice, "pulso_mix 1", "pulso_seq 1"], 0.0),
    ]
    for name, extra, trim in variants:
        eq, gain = [0.0] * len(EQ_F), base_gain
        for it in range(4):
            write_voice(base, name, extra, eq, gain)
            syn, rms = render_ltas(name, sents, tmp)
            if rms > 0:
                gain *= ref_rms / rms
            # mínimos quadrados (com freio) sobre a diferença em 1/6 de oitava
            m = (GRID >= 90) & (GRID <= 9000)
            d = np.interp(GRID, FREQS, rec - syn)[m]
            d -= np.mean(d)
            err = np.abs(d)
            A = RESP[m]
            step = np.linalg.solve(A.T @ A + 2.0 * np.eye(len(EQ_F)), A.T @ d)
            eq = [float(np.clip(g + 0.9 * s, -EQ_MAX[j], EQ_MAX[j])) for j, (g, s) in enumerate(zip(eq, step))]
            print("%s rodada %d: erro médio %.1f dB" % (name, it, float(np.mean(err))))
        gain *= 10 ** (trim / 20)
        write_voice(base, name, extra, eq, gain)
        print("  eq:", " ".join("%d:%+.1f" % (f, g) for f, g in zip(EQ_F, eq)))


if __name__ == "__main__":
    main()
