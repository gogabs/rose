//! Síntese por formantes no estilo Klatt.
//!
//! 1. Regras: segmentos (fonema, duração, F0) -> quadros de parâmetros a
//!    cada 2,5 ms. Formantes seguem alvos por fonema com transições guiadas
//!    por loci (onde a consoante "puxa" F2/F3 da vogal vizinha).
//! 2. Sintetizador: fonte glotal LF com inclinação espectral, vibrato lento
//!    (flutter) e aspiração modulada; ramo em cascata (polo/zero nasal +
//!    F1..F5) para sons vozeados e ramo em paralelo (F2..F6 + bypass) para
//!    fricção e explosões.
//!
//! A ordem das contas e a mistura de float/double seguem o C original ao pé
//! da letra: é o que faz o áudio sair igual amostra por amostra.

use crate::data::*;
use crate::m;
use crate::prosody::SegVec;
use std::f64::consts::PI;
use std::sync::OnceLock;

const FR_MS: f64 = 2.5;
const BURST_MS: f64 = 6.0;
const VOT_MS: f64 = 14.0;
const TAP_MS: f64 = 14.0;

const G_VOICE: f64 = 1.0;
const G_ASP: f64 = 0.35;
const G_CASC: f64 = 0.25;
const G_PAR: f64 = 0.095;

#[derive(Clone, Debug, Default)]
pub struct KlattCfg {
    pub fs: i32,
    pub volume: f64,
    /// velocidade (1 = normal), copiada do ProsodyCfg
    pub rate: f64,
    pub oq: f64,
    pub micro: f64,
    pub rd: f64,
    pub tilt: f64,
    pub breath: f64,
    pub flutter: f64,
    pub rough: f64,
    pub vqvar: f64,
    /// fração da fricativa (s, x, f, R...) em que o ruído cresce no começo e some
    /// no fim (0 = liga e desliga de uma vez)
    pub fricramp: f64,
    /// dB a menos na explosão das oclusivas (todas) e só antes de vogal átona final
    pub burstdb: f64,
    pub burstfin: f64,
    pub bwscale: f64,
    pub fscale: f64,
    pub gain: f64,
    pub f4: f64,
    pub b4: f64,
    pub f5: f64,
    pub b5: f64,
    pub f3ref: f64,
    pub p4: f64,
    pub p5: f64,
    pub p6: f64,
    pub neq: i32,
    pub eq_f: [f64; 12],
    pub eq_g: [f64; 12],
    pub eq_q: [f64; 12],
    pub src_mix: f64,
    pub src_seq: i32,
}

/* ------------------------------------------------------------ filtros */

#[derive(Clone, Copy, Default)]
struct Rsn {
    a: f64,
    b: f64,
    c: f64,
    z1: f64,
    z2: f64,
}

fn rsn_set(r: &mut Rsn, mut f: f64, mut bw: f64, fs: f64) {
    if f > fs * 0.45 {
        f = fs * 0.45;
    }
    if bw < 20.0 {
        bw = 20.0;
    }
    let t = 1.0 / fs;
    r.c = -m::exp(-2.0 * PI * bw * t);
    r.b = 2.0 * m::exp(-PI * bw * t) * m::cos(2.0 * PI * f * t);
    r.a = 1.0 - r.b - r.c;
}

fn rsn_set_peak(r: &mut Rsn, f: f64, bw: f64, fs: f64) {
    rsn_set(r, f, bw, fs);
    let w = 2.0 * PI * (if f > fs * 0.45 { fs * 0.45 } else { f }) / fs;
    let re = 1.0 - r.b * m::cos(w) - r.c * m::cos(2.0 * w);
    let im = r.b * m::sin(w) + r.c * m::sin(2.0 * w);
    r.a = m::sqrt(re * re + im * im);
}

#[inline(always)]
fn rsn_run(r: &mut Rsn, x: f64) -> f64 {
    let y = r.a * x + r.b * r.z1 + r.c * r.z2;
    r.z2 = r.z1;
    r.z1 = y;
    y
}

#[inline(always)]
fn anti_run(r: &mut Rsn, x: f64) -> f64 {
    let y = (x - r.b * r.z1 - r.c * r.z2) / r.a;
    r.z2 = r.z1;
    r.z1 = x;
    y
}

/* ------------------------------------------------------------ quadros */

#[derive(Clone, Copy, Default)]
struct Kfr {
    f0: f32,
    av: f32,
    ah: f32,
    af: f32,
    ab: f32,
    a: [f32; 5],
    f: [f32; 3],
    b: [f32; 3],
    fnz: f32,
    rd: f32,
    mf: f32,
    lip: f32,
    burst: u8,
}

/* ------------------------------------------------------------ fonte LF */

const LF_RD0: f64 = 0.3;
const LF_RDS: f64 = 0.05;
const LF_NRD: usize = 49;
const LF_LEN: usize = 1024;
const LF_GAIN: f64 = 1.0;

struct LfTab {
    tab: Vec<[f32; LF_LEN + 1]>,
    te: [f32; LF_NRD],
}

fn lf_build() -> LfTab {
    let mut tab = vec![[0f32; LF_LEN + 1]; LF_NRD];
    let mut tev = [0f32; LF_NRD];
    for r in 0..LF_NRD {
        let rd = LF_RD0 + LF_RDS * r as f64;
        let rap = (-1.0 + 4.8 * rd) / 100.0;
        let rkp = (22.4 + 11.8 * rd) / 100.0;
        let rgp = rkp * (0.5 + 1.2 * rkp) / (0.44 * rd - 4.0 * rap * (0.5 + 1.2 * rkp));
        let tp = 1.0 / (2.0 * rgp);
        let mut te = tp * (1.0 + rkp);
        let ta = rap;
        if te > 0.95 {
            te = 0.95;
        }
        let wg = PI / tp;
        let mut eps = 1.0 / ta;
        for _ in 0..60 {
            eps = (1.0 - m::exp(-eps * (1.0 - te))) / ta;
        }
        let ret = -(1.0 / (eps * ta)) * ((1.0 - m::exp(-eps * (1.0 - te))) / eps - (1.0 - te) * m::exp(-eps * (1.0 - te)));
        let (mut lo, mut hi, mut a) = (-50.0f64, 400.0f64, 0.0f64);
        for _ in 0..50 {
            a = 0.5 * (lo + hi);
            let e0 = -1.0 / (m::exp(a * te) * m::sin(wg * te));
            let mut s = 0.0f64;
            let ns = 1000;
            for k in 0..ns {
                let t = te * (k as f64 + 0.5) / ns as f64;
                s += e0 * m::exp(a * t) * m::sin(wg * t);
            }
            s *= te / ns as f64;
            if s + ret > 0.0 {
                lo = a;
            } else {
                hi = a;
            }
        }
        let e0 = -1.0 / (m::exp(a * te) * m::sin(wg * te));
        for k in 0..=LF_LEN {
            let t = k as f64 / LF_LEN as f64;
            let v = if t <= te {
                e0 * m::exp(a * t) * m::sin(wg * t)
            } else {
                -(1.0 / (eps * ta)) * (m::exp(-eps * (t - te)) - m::exp(-eps * (1.0 - te)))
            };
            tab[r][k] = v as f32;
        }
        tev[r] = te as f32;
    }
    LfTab { tab, te: tev }
}

fn lf() -> &'static LfTab {
    static LF: OnceLock<LfTab> = OnceLock::new();
    LF.get_or_init(lf_build)
}

/// amostra do ciclo na fase ph (0..1) com qualidade rd
#[inline(always)]
fn lf_sample(l: &LfTab, rd: f64, ph: f64) -> f64 {
    let mut x = (rd - LF_RD0) / LF_RDS;
    if x < 0.0 {
        x = 0.0;
    }
    if x > LF_NRD as f64 - 1.001 {
        x = LF_NRD as f64 - 1.001;
    }
    let r = x as i32 as usize;
    let fr = x - r as f64;
    let p = ph * LF_LEN as f64;
    let mut k = p as i32;
    if k >= LF_LEN as i32 {
        k = LF_LEN as i32 - 1;
    }
    let k = k as usize;
    let fk = p - k as f64;
    let t0 = &l.tab[r];
    let t1 = &l.tab[r + 1];
    let a = t0[k] as f64 + (t0[k + 1] - t0[k]) as f64 * fk;
    let b = t1[k] as f64 + (t1[k + 1] - t1[k]) as f64 * fk;
    a + (b - a) * fr
}

fn lf_open(l: &LfTab, rd: f64) -> f64 {
    let mut x = (rd - LF_RD0) / LF_RDS;
    if x < 0.0 {
        x = 0.0;
    }
    if x > (LF_NRD - 1) as f64 {
        x = (LF_NRD - 1) as f64;
    }
    l.te[(x + 0.5) as i32 as usize] as f64
}

fn lin(db: f32) -> f32 {
    if db <= 0.0 {
        0.0
    } else {
        m::powf(10.0f32, (db - 60.0f32) / 20.0f32)
    }
}

fn is_vowelish(c: i32) -> bool {
    c == PC_VOWEL || c == PC_NVOWEL || c == PC_GLIDE
}

fn has_locus(c: i32, k: &KTarget) -> bool {
    if k.transp {
        return false;
    }
    c == PC_STOP || c == PC_AFFRICATE || c == PC_FRICATIVE || c == PC_NASAL || c == PC_LIQUID || c == PC_TAP
}

fn trans_ms(c: i32) -> f64 {
    match c {
        PC_STOP => 45.0,
        PC_AFFRICATE => 40.0,
        PC_FRICATIVE => 35.0,
        PC_NASAL => 35.0,
        PC_LIQUID => 40.0,
        PC_TAP => 30.0,
        PC_GLIDE => 50.0,
        PC_RHOTIC => 25.0,
        PC_VOWEL | PC_NVOWEL => 40.0,
        _ => 0.0,
    }
}

struct Rules<'a> {
    d: &'a RoseData,
    s: &'a SegVec,
    n: usize,
    tg: Vec<KTarget>,
    cls: Vec<i32>,
    voiced: Vec<i32>,
    t0: Vec<f64>,
    tin: Vec<f64>,
    tout: Vec<f64>,
    noise_cut: f64,
    rd_base: f64,
    vqvar: f64,
    fricramp: f64,
    burstdb: f64,
    burstfin: f64,
    micro: f64,
    lip: Vec<f32>,
    off: Option<Vec<[[f32; 3]; 3]>>,
}

impl<'a> Rules<'a> {
    fn seg_is(&self, i: i64, s: &[u8]) -> bool {
        i >= 0 && (i as usize) < self.n && self.s[i as usize].s.is(s)
    }
    fn sv(&self, i: usize) -> &crate::prosody::Seg {
        &self.s[i]
    }
}

/* ---- inglês americano: vogais que deslizam e r retroflexo ---- */

fn en_offsets(r: &mut Rules) {
    let d = r.d;
    let glide = d.en_on(EN_GLIDE);
    let rho = d.en_on(EN_RHOTIC);
    let n = r.n;
    for i in 0..n {
        let s = r.s[i].s;
        let c = r.cls[i];
        if c != PC_VOWEL {
            continue;
        }
        let w: f32 = if r.s[i].stress != 0 { 1.0 } else { 0.5 };
        let mut o = r.off.as_ref().unwrap()[i];
        if glide {
            let (mut s1, mut s2, mut e1, mut e2) = (0f32, 0f32, 0f32, 0f32);
            let nasal_next = i + 1 < n && r.cls[i + 1] == PC_NASAL;
            if s.is(b"i") {
                s1 = 30.0;
                s2 = -150.0;
                e2 = 40.0;
            } else if s.is(b"I") {
                e1 = 30.0;
                e2 = -120.0;
            } else if s.is(b"E") {
                e1 = -20.0;
                e2 = -150.0;
            } else if s.is(b"{") {
                if nasal_next {
                    s1 = -170.0;
                    s2 = 280.0;
                    e1 = 10.0;
                    e2 = -150.0;
                } else {
                    s1 = -50.0;
                    s2 = 90.0;
                    e2 = -120.0;
                }
            } else if s.is(b"O") {
                e1 = -40.0;
                e2 = 60.0;
            } else if s.is(b"U") {
                e2 = 120.0;
            } else if s.is(b"u") {
                s1 = 20.0;
                s2 = 300.0;
                e2 = -80.0;
            }
            o[0][0] = s1 * w;
            o[0][1] = s2 * w;
            o[1][0] = e1 * w;
            o[1][1] = e2 * w;
        }
        let ii = i as i64;
        if rho
            && (r.seg_is(ii + 1, b"R")
                || (r.seg_is(ii + 1, b"r") && !(i + 2 < n && is_vowelish(r.cls[i + 2]) && r.s[i + 1].wstart == 0)))
        {
            let sf: f32 = if d.en_on(EN_RSOFT_END) { 0.45 } else { 1.0 };
            o[2][1] = sf * 0.25f32 * (1250.0f32 - r.tg[i].f[1]);
            o[2][2] = sf * 0.4f32 * (1650.0f32 - r.tg[i].f[2]);
        }
        r.off.as_mut().unwrap()[i] = o;
    }
    if rho {
        for i in 0..n {
            let s = r.s[i].s;
            let soft = d.en_on(EN_RSOFT);
            let t = &mut r.tg[i];
            if s.is(b"r") {
                t.f[2] = if soft { 1550.0 } else { 1350.0 };
                t.f[1] = if soft { 1150.0 } else { 1050.0 };
                if t.l3 > 0.0 {
                    t.l3 = if soft { 1600.0 } else { 1400.0 };
                }
            } else if s.is(b"3") {
                t.f[2] = if soft { 1680.0 } else { 1500.0 };
            } else if s.is(b"R") && d.en_on(EN_RSOFT_END) {
                t.f[0] = 480.0;
                t.f[1] = 1350.0;
                t.f[2] = 1850.0;
                t.av -= 2.0;
            }
        }
    }
}

/// sonoras do inglês: quase sem voz na oclusão no começo (depois de pausa ou
/// surda) e perdendo a voz no fim (antes de pausa ou surda)
fn en_voicing(r: &Rules, i: usize, u: f64, span: f64, fric: bool) -> f32 {
    if !r.d.en_on(EN_DEVOICE) || r.voiced[i] == 0 {
        return 1.0;
    }
    let pre = i == 0 || r.cls[i - 1] == PC_PAUSE || r.voiced[i - 1] == 0;
    let post = i + 1 >= r.n || r.cls[i + 1] == PC_PAUSE || r.voiced[i + 1] == 0;
    let mut x = if span > 0.0 { u / span } else { 1.0 };
    if x > 1.0 {
        x = 1.0;
    }
    let (mut g, mut h) = (1.0f64, 1.0f64);
    if pre {
        g = if fric {
            0.4 + 0.6 * (if x < 0.5 { x / 0.5 } else { 1.0 })
        } else if x > 0.85 {
            (x - 0.85) / 0.15
        } else {
            0.0
        };
    }
    if post {
        h = if fric {
            if x < 0.3 {
                1.0
            } else if x > 0.8 {
                0.15
            } else {
                1.0 - 0.85 * (x - 0.3) / 0.5
            }
        } else if x < 0.35 {
            1.0
        } else if x > 0.75 {
            0.0
        } else {
            (0.75 - x) / 0.4
        };
    }
    (if g < h { g } else { h }) as f32
}

/// valor de F1/F2/F3 na fronteira consoante->vogal
fn onset(c: &KTarget, ccls: i32, v: &KTarget, k: usize) -> f32 {
    if k == 0 {
        if ccls == PC_NASAL || ccls == PC_LIQUID || ccls == PC_TAP {
            return 0.5f32 * (c.f[0] + v.f[0]);
        }
        return if c.f[0] < v.f[0] { c.f[0] } else { v.f[0] };
    }
    let l = if k == 1 { c.l2 } else { c.l3 };
    if l <= 0.0 {
        return 0.5f32 * (c.f[k] + v.f[k]);
    }
    let kf: f32 = if ccls == PC_STOP {
        0.35
    } else if ccls == PC_AFFRICATE || ccls == PC_FRICATIVE {
        0.55
    } else {
        0.6
    };
    l + kf * (v.f[k] - l)
}

fn bnd_f(r: &Rules, a: usize, k: usize) -> f32 {
    let b = a + 1;
    if r.cls[a] == PC_PAUSE {
        return r.tg[b].f[k];
    }
    if r.cls[b] == PC_PAUSE {
        return r.tg[a].f[k];
    }
    let la = has_locus(r.cls[a], &r.tg[a]);
    let lb = has_locus(r.cls[b], &r.tg[b]);
    if k > 0 && la && !lb && r.s[a].s.is(b"J") {
        return r.tg[a].f[k] + 0.2f32 * (r.tg[b].f[k] - r.tg[a].f[k]);
    }
    if k > 0 && !la && lb && r.s[b].s.is(b"J") {
        return r.tg[b].f[k] + 0.2f32 * (r.tg[a].f[k] - r.tg[b].f[k]);
    }
    if la && !lb {
        return onset(&r.tg[a], r.cls[a], &r.tg[b], k);
    }
    if !la && lb {
        return onset(&r.tg[b], r.cls[b], &r.tg[a], k);
    }
    0.5f32 * (r.tg[a].f[k] + r.tg[b].f[k])
}

fn track(r: &Rules, i: usize, u: f64, target: f32, bl: f32, br: f32) -> f32 {
    let dur = r.s[i].dur;
    if r.tin[i] > 0.0 && u < r.tin[i] {
        let x = u / r.tin[i];
        return bl + ((target - bl) as f64 * (1.0 - (1.0 - x) * (1.0 - x))) as f32;
    }
    if r.tout[i] > 0.0 && u > dur - r.tout[i] {
        let x = (u - (dur - r.tout[i])) / r.tout[i];
        return target + ((br - target) as f64 * x * x) as f32;
    }
    target
}

fn first_char_in(s: &crate::util::S8, set: &[u8]) -> bool {
    crate::util::strchr(set, s.at(0))
}

fn prepare(r: &mut Rules) {
    let n = r.n;
    let d = r.d;
    let mut t = 0f64;
    for i in 0..n {
        let g = r.s[i];
        r.t0[i] = t;
        t += g.dur;
        r.cls[i] = if g.ph >= 0 { d.ph[g.ph as usize].cls } else { PC_PAUSE };
        r.voiced[i] = if g.ph >= 0 { d.ph[g.ph as usize].voiced } else { 0 };
        if g.ph >= 0 && d.kt[g.ph as usize].ok {
            r.tg[i] = d.kt[g.ph as usize];
        } else {
            let mut k = KTarget::default();
            k.f = [500.0, 1500.0, 2500.0];
            k.b = [80.0, 100.0, 150.0];
            k.fnz = 270.0;
            r.tg[i] = k;
            if r.cls[i] != PC_PAUSE {
                r.cls[i] = PC_PAUSE;
            }
        }
    }

    /* átona antes da tônica (pretônica): vogal um pouco mais central */
    {
        let c6 = ph_find(d, b"6");
        if c6 >= 0 && d.kt[c6 as usize].ok {
            let cc = d.kt[c6 as usize];
            for i in 0..n {
                let ps = r.s[i].s;
                if r.cls[i] != PC_VOWEL || r.s[i].stress != 0 || ps.at(1) != 0 || !first_char_in(&ps, b"aeEoO") {
                    continue;
                }
                let mut pre = false;
                let mut j = i + 1;
                while j < n && r.s[j].wstart == 0 {
                    if r.s[j].stress != 0 {
                        pre = true;
                        break;
                    }
                    j += 1;
                }
                if !pre {
                    continue;
                }
                let t = &mut r.tg[i];
                t.f[0] += 0.15f32 * (cc.f[0] - t.f[0]);
                t.f[1] += 0.15f32 * (cc.f[1] + 150.0f32 - t.f[1]);
            }
        }
    }

    /* formantes transparentes e loci velares olham a vogal vizinha */
    for i in 0..n {
        let k = r.tg[i];
        if !k.transp && !k.velar {
            continue;
        }
        let v: i64 = if i + 1 < n && is_vowelish(r.cls[i + 1]) {
            (i + 1) as i64
        } else if i > 0 && is_vowelish(r.cls[i - 1]) {
            (i - 1) as i64
        } else if i + 2 < n && is_vowelish(r.cls[i + 2]) {
            (i + 2) as i64
        } else {
            -1
        };
        if v < 0 {
            continue;
        }
        let vv = r.tg[v as usize];
        let k = &mut r.tg[i];
        if k.transp {
            for j in 0..3 {
                k.f[j] = vv.f[j];
                k.b[j] = vv.b[j] * 1.5f32;
            }
        }
        if k.velar {
            let f2 = vv.f[1];
            let mut l2 = f2 + 350.0f32;
            if l2 < 1100.0 {
                l2 = 1100.0;
            }
            if l2 > 2900.0 {
                l2 = 2900.0;
            }
            k.l2 = l2;
            k.l3 = if f2 > 1700.0 { l2 + 300.0f32 } else { 2300.0 };
            k.f[1] = l2;
            k.f[2] = k.l3;
        }
    }

    if d.lang == LANG_EN {
        en_offsets(r);
    }

    /* coarticulação entre vogais através da consoante (Öhman) e lábios */
    for i in 0..n {
        let ps = r.s[i].s;
        let c = r.cls[i];
        if is_vowelish(c) {
            r.lip[i] = if first_char_in(&ps, b"uoOwUW") { 1.0 } else { 0.0 };
            continue;
        }
        if c == PC_PAUSE {
            continue;
        }
        let mut nv: i64 = -1;
        let mut pv: i64 = -1;
        if i + 1 < n && is_vowelish(r.cls[i + 1]) {
            nv = (i + 1) as i64;
        } else if i + 2 < n && (r.cls[i + 1] == PC_TAP || r.cls[i + 1] == PC_LIQUID) && is_vowelish(r.cls[i + 2]) {
            nv = (i + 2) as i64;
        }
        if i > 0 && is_vowelish(r.cls[i - 1]) {
            pv = (i - 1) as i64;
        }
        let rnd_n: f32 = if nv >= 0 && first_char_in(&r.s[nv as usize].s, b"uoOwUW") { 1.0 } else { 0.0 };
        let rnd_p: f32 = if pv >= 0 && first_char_in(&r.s[pv as usize].s, b"uoOwUW") { 0.5 } else { 0.0 };
        let mut lp = if rnd_n > rnd_p { rnd_n } else { rnd_p };
        if d.en_on(EN_RHOTIC) && ps.is(b"r") && nv == (i + 1) as i64 {
            let want: f32 = if d.en_on(EN_RSOFT) { 0.4 } else { 0.8 };
            if lp < want {
                lp = want;
            }
        }
        r.lip[i] = lp;
        if r.tg[i].transp || ps.is(b"J") {
            continue;
        }
        if r.tg[i].l2 > 0.0 && !r.tg[i].velar && (nv >= 0 || pv >= 0) {
            let vf: f32 = if nv >= 0 && pv >= 0 {
                0.5f32 * (r.tg[nv as usize].f[1] + r.tg[pv as usize].f[1])
            } else {
                r.tg[if nv >= 0 { nv as usize } else { pv as usize }].f[1]
            };
            let k = &mut r.tg[i];
            k.l2 += 0.12f32 * (vf - k.l2);
        }
        let k = &mut r.tg[i];
        if lp > 0.0 {
            if k.l2 > 0.0 {
                k.l2 *= 1.0f32 - 0.10f32 * lp;
            }
            if k.l3 > 0.0 {
                k.l3 *= 1.0f32 - 0.05f32 * lp;
            }
            k.f[1] *= 1.0f32 - 0.08f32 * lp;
            k.f[2] *= 1.0f32 - 0.05f32 * lp;
        }
    }

    /* pausas copiam os filtros do vizinho */
    for i in (0..n).rev() {
        if r.cls[i] != PC_PAUSE {
            continue;
        }
        let src: i64 = if i > 0 && r.cls[i - 1] != PC_PAUSE {
            (i - 1) as i64
        } else if i + 1 < n {
            (i + 1) as i64
        } else {
            -1
        };
        if src < 0 {
            continue;
        }
        let s = r.tg[src as usize];
        let t = &mut r.tg[i];
        for j in 0..3 {
            t.f[j] = s.f[j];
            t.b[j] = s.b[j];
        }
        t.fnz = s.fnz;
    }

    for i in 0..n {
        let dur = r.s[i].dur;
        let c = r.cls[i];
        let pc = if i > 0 { r.cls[i - 1] } else { PC_PAUSE };
        let nc = if i + 1 < n { r.cls[i + 1] } else { PC_PAUSE };
        let (mut a, mut b);
        if c == PC_VOWEL || c == PC_NVOWEL {
            a = trans_ms(pc);
            b = trans_ms(nc);
            if i > 0 && r.s[i - 1].s.is(b"L") {
                a = 18.0;
            }
            if i + 1 < n && r.s[i + 1].s.is(b"L") {
                b = 18.0;
            }
            if i > 0 && r.s[i - 1].s.is(b"J") {
                a = 65.0;
            }
            if i + 1 < n && r.s[i + 1].s.is(b"J") {
                b = 50.0;
            }
            if d.en_on(EN_RHOTIC) {
                if i > 0 && r.s[i - 1].s.is(b"r") {
                    a = if d.en_on(EN_RSOFT) { 45.0 } else { 65.0 };
                }
                if i + 1 < n && r.s[i + 1].s.is(b"r") {
                    b = 80.0;
                }
                if i + 1 < n && r.s[i + 1].s.is(b"R") {
                    b = dur * 0.6;
                }
            }
        } else if c == PC_GLIDE && r.s[i].s.is(b"R") {
            a = dur * 0.7;
            b = dur * 0.2;
        } else if c == PC_GLIDE {
            a = dur * 0.35;
            b = a;
        } else if r.tg[i].transp {
            a = dur / 2.0;
            b = a;
        } else if c == PC_PAUSE {
            a = 0.0;
            b = 0.0;
        } else {
            a = if dur / 3.0 < 12.0 { dur / 3.0 } else { 12.0 };
            b = a;
        }
        if a + b > dur * 0.95 {
            let sc = dur * 0.95 / (a + b);
            a *= sc;
            b *= sc;
        }
        r.tin[i] = a;
        r.tout[i] = b;
    }
}

struct Amps {
    av: f32,
    ah: f32,
    af: f32,
    ab: f32,
    a: [f32; 5],
    burst: bool,
}

/// amplitudes (dB) no instante u dentro do segmento i
fn amps(r: &Rules, i: usize, u: f64) -> Amps {
    let k = &r.tg[i];
    let dur = r.s[i].dur;
    let c = r.cls[i];
    let mut o = Amps { av: 0.0, ah: 0.0, af: 0.0, ab: 0.0, a: [0.0; 5], burst: false };
    let ss = r.s[i].s;
    let voiced = r.voiced[i] != 0;

    match c {
        PC_PAUSE => o,
        PC_STOP => {
            let mut bu = BURST_MS;
            let mut vot = if voiced { 0.0 } else { VOT_MS };
            match ss.at(0) {
                b'p' => {
                    bu = 5.0;
                    vot = 12.0;
                }
                b'b' => {
                    bu = 5.0;
                    vot = 0.0;
                }
                b't' => {
                    bu = 11.0;
                    vot = 16.0;
                }
                b'd' => {
                    bu = 8.0;
                    vot = 0.0;
                }
                b'k' => {
                    bu = 18.0;
                    vot = 26.0;
                }
                b'g' => {
                    bu = 14.0;
                    vot = 0.0;
                }
                _ => {}
            }
            let mut lim = 0.6;
            /* coreano: _hh aspirada forte (ㅋ ㅌ ㅍ), _> tensa (ㄲ ㄸ ㅃ), sem sopro */
            if ss.at(1) == b'_' && ss.at(2) == b'h' && ss.at(3) == b'h' {
                bu *= 0.8;
                vot = match ss.at(0) {
                    b'p' => 82.0,
                    b't' => 88.0,
                    _ => 95.0,
                };
                lim = 0.8;
            } else if ss.at(1) == b'_' && ss.at(2) == b'>' {
                bu *= 0.7;
                vot = 6.0;
                lim = 0.25;
            } else if ss.at(1) == b'_' && ss.at(2) == b'h' {
                match ss.at(0) {
                    b'p' => {
                        bu = 6.0;
                        vot = 48.0;
                    }
                    b't' => {
                        bu = 11.0;
                        vot = 55.0;
                    }
                    b'k' => {
                        bu = 16.0;
                        vot = 62.0;
                    }
                    _ => {}
                }
                lim = 0.75;
            }
            if ss.at(1) == b'_' && (ss.at(2) == b'}' || ss.at(2) == b'?') {
                return o;
            }
            if bu + vot > dur * lim {
                let sc = dur * lim / (bu + vot);
                bu *= sc;
                vot *= sc;
            }
            let rel = dur - bu - vot;
            let vg = en_voicing(r, i, u, rel, false);
            if u < rel {
                o.av = if voiced { k.av + (if vg < 1.0 { 20.0f32 * m::log10f(vg + 1e-3f32) } else { 0.0 }) } else { 0.0 };
            } else if u < rel + bu {
                let mut dec = (6.0 * (u - rel) / bu) as f32 + r.burstdb as f32;
                /* antes de vogal átona final (pon-TA, cer-TO) a vogal sai fraca e
                   a explosão inteira soa como estalo */
                if r.burstfin > 0.0 && i + 1 < r.n && (r.cls[i + 1] == PC_VOWEL || r.cls[i + 1] == PC_NVOWEL) && r.s[i + 1].stress == 0 {
                    let mut j = i + 2;
                    let mut fin = true;
                    while j < r.n && r.s[j].wstart == 0 {
                        if r.cls[j] == PC_VOWEL || r.cls[j] == PC_NVOWEL {
                            fin = false;
                        }
                        j += 1;
                    }
                    if fin {
                        dec += r.burstfin as f32;
                    }
                }
                o.av = if voiced && vg > 0.5f32 { k.av } else { 0.0 };
                o.af = k.af - dec;
                o.ab = if k.ab > 0.0 { k.ab - dec } else { 0.0 };
                o.a = k.a;
                let ext = dec - (6.0 * (u - rel) / bu) as f32;
                for a in o.a.iter_mut() {
                    if *a > 0.0 {
                        *a -= ext;
                    }
                }
                o.burst = true;
            } else {
                o.ah = k.ah;
            }
            o
        }
        PC_TAP => {
            let cc = if dur < TAP_MS * 1.6 { dur * 0.6 } else { TAP_MS };
            let a0 = (dur - cc) / 2.0;
            let contact = u >= a0 && u < a0 + cc;
            o.av = if contact { k.av } else { 54.0 };
            if u >= a0 + cc && u < a0 + cc + 4.0 {
                o.af = 46.0;
                o.a[2] = 52.0;
                o.a[3] = 50.0;
                o.burst = true;
            }
            o
        }
        PC_AFFRICATE => {
            /* coreano: ㅉ (tS_>) fecha mais e solta curto; ㅊ (tS_hh) termina em sopro */
            let tense_a = ss.at(2) == b'_' && ss.at(3) == b'>';
            let asp_a = ss.at(2) == b'_' && ss.at(3) == b'h';
            let clo = dur * if tense_a { 0.62 } else { 0.45 };
            if asp_a && u > dur * 0.72 {
                o.ah = 56.0;
                return o;
            }
            if u < clo {
                o.av = if voiced && en_voicing(r, i, u, clo, false) > 0.5f32 { k.av - 14.0f32 } else { 0.0 };
                return o;
            }
            let x = (u - clo) / (dur - clo);
            o.av = if voiced { k.av - 3.0f32 } else { 0.0 };
            o.ab = k.ab;
            o.a = k.a;
            if u < clo + 5.0 {
                o.af = k.af + (if voiced { 6.0f32 } else { 1.0f32 });
                if voiced {
                    o.a[3] += 4.0;
                    o.a[4] += 6.0;
                } else {
                    o.a[3] += 2.0;
                    o.a[4] += 3.0;
                }
                o.burst = true;
            } else {
                o.af = k.af - (10.0 * x) as f32;
            }
            o
        }
        _ => {
            o.av = k.av;
            o.ah = k.ah;
            o.af = k.af;
            o.ab = k.ab;
            o.a = k.a;
            if c == PC_LIQUID && i > 0 && r.d.en_on(EN_TRDR) && ss.is(b"r") {
                let pp = r.s[i - 1].s;
                if pp.is(b"p_h") || pp.is(b"k_h") || pp.is(b"t_h") || pp.is(b"tS") {
                    if u < dur * 0.55 {
                        o.av = 0.0;
                        o.ah = 52.0;
                    }
                }
            }
            /* o ruído cresce e some aos poucos (até 15 dB abaixo nas bordas),
               em vez de ligar e desligar junto com a vogal; em começo de palavra
               ou depois de pausa/oclusiva o ataque fica inteiro (rampa só na saída) */
            if r.fricramp > 0.0 && (c == PC_FRICATIVE || c == PC_RHOTIC) {
                let rp = r.fricramp * dur;
                let ataque = r.s[i].wstart != 0
                    || i == 0
                    || r.s[i].s.at(0) == b'f'
                    || r.s[i].s.at(0) == b'v'
                    || matches!(r.cls[i - 1], PC_PAUSE | PC_STOP | PC_AFFRICATE | PC_FRICATIVE);
                let wi = if ataque { 1.0 } else { u / rp };
                let w = wi.min((dur - u) / rp).clamp(0.0, 1.0);
                let mut att = (15.0 * (1.0 - w) * (1.0 - w)) as f32;
                /* F e V: reforço de até 3 dB nos primeiros 25%, para o ataque
                   aparecer sem subir o volume do resto da consoante */
                let p0 = r.s[i].s.at(0);
                if (p0 == b'f' || p0 == b'v') && u < 0.25 * dur {
                    att -= (3.0 * (1.0 - u / (0.25 * dur))) as f32;
                }
                if o.af > 0.0 {
                    o.af -= att;
                }
                if o.ah > 0.0 {
                    o.ah -= att;
                }
                if o.ab > 0.0 {
                    o.ab -= att;
                }
            }
            if c == PC_FRICATIVE && voiced {
                let vg = en_voicing(r, i, u, dur, true);
                if vg < 1.0 {
                    o.av += 20.0f32 * m::log10f(vg + 1e-3f32);
                    o.af += 3.0f32 * (1.0f32 - vg);
                }
            }
            if (c == PC_VOWEL || c == PC_GLIDE) && i + 1 < r.n && r.s[i + 1].s.is(b"t_?") && u > dur - 30.0 {
                let x = (u - (dur - 30.0)) / 30.0;
                o.av -= (5.0 * x) as f32;
            }
            if (c == PC_VOWEL || c == PC_NVOWEL) && i + 1 < r.n && r.cls[i + 1] == PC_PAUSE && r.s[i + 1].dur >= 150.0 && u > dur * 0.6 {
                let x = (u - dur * 0.6) / (dur * 0.4);
                o.av -= (6.0 * x) as f32;
                if (o.ah as f64) < 46.0 * x {
                    o.ah = (46.0 * x) as f32;
                }
            }
            o
        }
    }
}

fn smooth3(v: &mut [f32], keep: Option<&[bool]>) {
    let n = v.len();
    if n < 3 {
        return;
    }
    let mut prev = v[0];
    for i in 1..n - 1 {
        let cur = v[i];
        if keep.map_or(true, |k| !k[i]) {
            v[i] = 0.25f32 * prev + 0.5f32 * cur + 0.25f32 * v[i + 1];
        }
        prev = cur;
    }
}

fn sm<G, S>(fr: &mut [Kfr], passes: usize, keep: Option<&[bool]>, get: G, set: S)
where
    G: Fn(&Kfr) -> f32,
    S: Fn(&mut Kfr, f32),
{
    let mut tmp: Vec<f32> = fr.iter().map(&get).collect();
    for _ in 0..passes {
        smooth3(&mut tmp, keep);
    }
    for (f, v) in fr.iter_mut().zip(tmp) {
        set(f, v);
    }
}

fn build_frames(r: &Rules, fs: f64, nn: i32) -> Vec<Kfr> {
    let n = r.n;
    let total = r.t0[n - 1] + r.s[n - 1].dur;
    let fr_ms = 1000.0 * nn as f64 / fs;
    let nf = (total / fr_ms) as i32 as usize + 1;
    let mut fr = vec![Kfr::default(); nf];

    /* pontos de F0 absolutos */
    let mut pt_t: Vec<f64> = Vec::new();
    let mut pt_f: Vec<f64> = Vec::new();
    for i in 0..n {
        let g = &r.s[i];
        for k in 0..g.npt as usize {
            pt_t.push(r.t0[i] + g.dur * g.pos[k] as f64 / 100.0);
            pt_f.push(g.f0[k] as f64);
        }
    }
    let np = pt_t.len();

    let mut ph0 = vec![0f64; n];
    let mut ph1 = vec![0f64; n];
    let mut tail = vec![0f64; n];
    {
        let mut i = 0;
        while i < n {
            let mut j = i;
            while j < n && !(r.cls[j] == PC_PAUSE && r.s[j].dur >= 100.0) {
                j += 1;
            }
            let a = r.t0[i];
            let b = if j < n { r.t0[j] } else { total };
            let mut tl = -1.0;
            if j < n && r.s[j].dur >= 150.0 {
                let mut q = j as i64 - 1;
                while q >= i as i64 {
                    let qu = q as usize;
                    if (r.cls[qu] == PC_VOWEL || r.cls[qu] == PC_NVOWEL) && r.s[qu].stress != 0 {
                        tl = r.t0[qu] + 0.5 * r.s[qu].dur;
                        break;
                    }
                    q -= 1;
                }
            }
            let mut q = i;
            while q <= j && q < n {
                ph0[q] = a;
                ph1[q] = b;
                tail[q] = tl;
                q += 1;
            }
            i = j + 1;
        }
    }

    let (mut si, mut pi) = (0usize, 0usize);
    for f in 0..nf {
        let t = f as f64 * fr_ms;
        while si + 1 < n && t >= r.t0[si + 1] {
            si += 1;
        }
        let u = t - r.t0[si];
        let q = &mut fr[f];
        let sg = r.sv(si);

        for k in 0..3 {
            let bl = if si > 0 { bnd_f(r, si - 1, k) } else { r.tg[si].f[k] };
            let br = if si + 1 < n { bnd_f(r, si, k) } else { r.tg[si].f[k] };
            let mut tgt = r.tg[si].f[k];
            if let Some(off) = &r.off {
                let x = if sg.dur > 0.0 { u / sg.dur } else { 0.0 };
                let o = &off[si];
                tgt += (o[0][k] as f64 * (1.0 - x) + o[1][k] as f64 * x + o[2][k] as f64 * x * x) as f32;
            }
            q.f[k] = track(r, si, u, tgt, bl, br);
            let bbl = if si > 0 { 0.5f32 * (r.tg[si - 1].b[k] + r.tg[si].b[k]) } else { r.tg[si].b[k] };
            let bbr = if si + 1 < n { 0.5f32 * (r.tg[si + 1].b[k] + r.tg[si].b[k]) } else { r.tg[si].b[k] };
            q.b[k] = track(r, si, u, r.tg[si].b[k], bbl, bbr);
        }
        {
            let zl = if si > 0 { 0.5f32 * (r.tg[si - 1].fnz + r.tg[si].fnz) } else { r.tg[si].fnz };
            let zr = if si + 1 < n { 0.5f32 * (r.tg[si + 1].fnz + r.tg[si].fnz) } else { r.tg[si].fnz };
            q.fnz = track(r, si, u, r.tg[si].fnz, zl, zr);
            if r.cls[si] == PC_NVOWEL {
                let mut x = u / (0.6 * sg.dur);
                if x > 1.0 {
                    x = 1.0;
                }
                q.fnz = 270.0f32 + (q.fnz - 270.0f32) * (0.3 + 0.7 * x) as f32;
            }
        }

        {
            let tt = t / 1000.0;
            q.f[0] *= (1.0 + 0.012 * m::sin(2.0 * PI * 4.3 * tt + 0.7)) as f32;
            q.f[1] *= (1.0 + 0.010 * m::sin(2.0 * PI * 5.1 * tt + 2.1)) as f32;
            q.f[2] *= (1.0 + 0.008 * m::sin(2.0 * PI * 6.7 * tt + 4.0)) as f32;
        }

        let am = amps(r, si, u);
        let (mut av, mut ah, mut af, mut ab, aa, burst) = (am.av, am.ah, am.af, am.ab, am.a, am.burst);
        {
            let c = r.cls[si];
            let ps = sg.s;
            let isv = c == PC_VOWEL || c == PC_NVOWEL;
            if isv && av > 0.0 {
                let mut final_unstr = sg.stress == 0;
                let mut j = si + 1;
                while j < n && r.s[j].wstart == 0 && final_unstr {
                    if r.cls[j] == PC_VOWEL || r.cls[j] == PC_NVOWEL {
                        final_unstr = false;
                    }
                    j += 1;
                }
                if sg.stress != 0 {
                    av += 2.0f32;
                } else if final_unstr {
                    av -= 2.5f32;
                }
            }
            let mut mf = 1.0f64;
            if isv {
                let p0 = ps.at(0);
                if p0 == b'i' || p0 == b'u' || p0 == b'I' {
                    mf *= 1.03;
                } else if p0 == b'a' || p0 == b'6' {
                    mf *= 0.985;
                }
                if si > 0 {
                    let pc = r.cls[si - 1];
                    let w = if u < 40.0 { 1.0 - u / 40.0 } else { 0.0 };
                    let obs = pc == PC_STOP || pc == PC_FRICATIVE || pc == PC_AFFRICATE;
                    if obs && r.voiced[si - 1] == 0 {
                        mf *= 1.0 + 0.05 * r.micro * w;
                    } else if obs && r.voiced[si - 1] != 0 {
                        mf *= 1.0 - 0.05 * r.micro * w;
                    } else if pc == PC_NASAL {
                        mf *= 1.0 - 0.03 * r.micro * w;
                    }
                }
                if si + 1 < n {
                    let nc = r.cls[si + 1];
                    let du = sg.dur;
                    let w = if u > du - 30.0 { (u - (du - 30.0)) / 30.0 } else { 0.0 };
                    let obs = nc == PC_STOP || nc == PC_FRICATIVE || nc == PC_AFFRICATE;
                    if obs && r.voiced[si + 1] == 0 {
                        mf *= 1.0 + 0.02 * r.micro * w;
                    } else if obs && r.voiced[si + 1] != 0 {
                        mf *= 1.0 - 0.02 * r.micro * w;
                    }
                }
            } else if c != PC_GLIDE && c != PC_PAUSE && r.voiced[si] != 0 {
                mf *= 1.0 - 0.05 * r.micro;
            }
            q.mf = mf as f32;
            q.lip = r.lip[si];
        }
        if av > 0.0 && ph1[si] - ph0[si] > 500.0 {
            let x = (t - ph0[si]) / (ph1[si] - ph0[si]);
            av -= (3.0 * x) as f32;
        }
        let mut tx = 0.0f64;
        if tail[si] >= 0.0 && t > tail[si] && ph1[si] > tail[si] {
            tx = (t - tail[si]) / (ph1[si] - tail[si]);
            if tx > 1.0 {
                tx = 1.0;
            }
            if av > 0.0 {
                av -= (1.5 * tx) as f32;
                let asp = av - 32.0f32 + (5.0 * tx) as f32;
                if asp > ah {
                    ah = asp;
                }
            }
        }
        let gattack = (r.cls[si] == PC_VOWEL || r.cls[si] == PC_NVOWEL)
            && si > 0
            && r.cls[si - 1] == PC_PAUSE
            && r.s[si - 1].dur >= 100.0
            && u < 22.0;
        if gattack {
            q.mf *= (0.86 + 0.14 * u / 22.0) as f32;
        }
        if r.noise_cut > 0.0 {
            let c = r.cls[si];
            if c == PC_FRICATIVE || c == PC_AFFRICATE || c == PC_RHOTIC {
                let cut = r.noise_cut as f32;
                if af > 0.0 {
                    af -= cut;
                }
                if ab > 0.0 {
                    ab -= cut;
                }
                if ah > 0.0 {
                    ah -= cut;
                }
            }
        }
        q.av = lin(av);
        q.ah = lin(ah);
        q.af = lin(af);
        q.ab = lin(ab);
        for j in 0..5 {
            q.a[j] = lin(aa[j]);
        }
        q.burst = burst as u8;

        if r.rd_base > 0.0 {
            let mut rd = r.rd_base;
            let c = r.cls[si];
            let dur = sg.dur;
            let vq = r.vqvar;
            if (c == PC_VOWEL || c == PC_NVOWEL) && sg.stress != 0 {
                rd -= 0.15 * vq;
            } else if c == PC_VOWEL || c == PC_NVOWEL {
                let mut fin = true;
                let mut j = si + 1;
                while j < n && r.s[j].wstart == 0 && fin {
                    if r.cls[j] == PC_VOWEL || r.cls[j] == PC_NVOWEL {
                        fin = false;
                    }
                    j += 1;
                }
                rd += (if fin { 0.15 } else { 0.05 }) * vq;
            }
            if ph1[si] - ph0[si] > 500.0 {
                rd += 0.15 * vq * (t - ph0[si]) / (ph1[si] - ph0[si]);
            }
            if c != PC_VOWEL && c != PC_NVOWEL && c != PC_GLIDE && c != PC_PAUSE && r.voiced[si] != 0 {
                rd += 0.15;
            }
            if (c == PC_VOWEL || c == PC_NVOWEL || c == PC_GLIDE)
                && si + 1 < n
                && r.cls[si + 1] == PC_PAUSE
                && r.s[si + 1].dur >= 150.0
                && u > dur * 0.5
            {
                rd += 1.0 * (u - dur * 0.5) / (dur * 0.5);
            }
            if gattack {
                rd -= 0.35 * (1.0 - u / 22.0);
            } else if si > 0 && r.cls[si - 1] == PC_PAUSE && r.s[si - 1].dur >= 100.0 && u < 40.0 {
                rd += 0.3 * (1.0 - u / 40.0);
            }
            rd += 0.15 * tx;
            let h: u32 = (si as u32).wrapping_mul(2654435761u32);
            rd += (((h >> 16) % 1000) as f64 / 1000.0 - 0.5) * 0.12;
            q.rd = rd as f32;
        }

        if np == 0 {
            q.f0 = 110.0;
        } else {
            while pi + 1 < np && t >= pt_t[pi + 1] {
                pi += 1;
            }
            if t <= pt_t[0] {
                q.f0 = pt_f[0] as f32;
            } else if pi + 1 >= np {
                q.f0 = pt_f[np - 1] as f32;
            } else {
                let x = (t - pt_t[pi]) / (pt_t[pi + 1] - pt_t[pi]);
                q.f0 = (pt_f[pi] + x * (pt_f[pi + 1] - pt_f[pi])) as f32;
            }
        }
    }

    /* suaviza amplitudes (sem borrar as explosões) */
    let keep: Vec<bool> = (0..nf)
        .map(|f| fr[f].burst != 0 || (f > 0 && fr[f - 1].burst != 0) || (f + 1 < nf && fr[f + 1].burst != 0))
        .collect();
    sm(&mut fr, 1, None, |q| q.av, |q, v| q.av = v);
    sm(&mut fr, 2, None, |q| q.mf, |q, v| q.mf = v);
    sm(&mut fr, 6, None, |q| q.lip, |q, v| q.lip = v);
    {
        let mut sf = 0f64;
        let mut cnt = 0i32;
        for q in fr.iter() {
            if q.av > 0.0 {
                sf += m::log(q.f0 as f64);
                cnt += 1;
            }
        }
        if cnt != 0 && r.vqvar > 0.0 {
            let rf = m::exp(sf / cnt as f64);
            for q in fr.iter_mut() {
                if q.av > 0.0 {
                    q.av *= m::pow(q.f0 as f64 / rf, 0.6 * r.vqvar) as f32;
                    if r.rd_base > 0.0 {
                        let mut dr = -0.3 * r.vqvar * m::log2(q.f0 as f64 / rf);
                        if dr > 0.25 {
                            dr = 0.25;
                        }
                        if dr < -0.25 {
                            dr = -0.25;
                        }
                        q.rd += dr as f32;
                    }
                }
            }
        }
    }
    sm(&mut fr, 3, None, |q| q.rd, |q, v| q.rd = v);
    for q in fr.iter_mut() {
        q.f0 *= q.mf;
    }
    let kp = Some(&keep[..]);
    sm(&mut fr, 2, kp, |q| q.ah, |q, v| q.ah = v);
    sm(&mut fr, 1, kp, |q| q.af, |q, v| q.af = v);
    sm(&mut fr, 1, kp, |q| q.ab, |q, v| q.ab = v);
    for j in 0..5 {
        sm(&mut fr, 1, kp, |q| q.a[j], |q, v| q.a[j] = v);
    }
    fr
}

/* ------------------------------------------------------------ síntese */

#[derive(Clone, Copy, Default)]
struct Bq {
    b0: f64,
    b1: f64,
    b2: f64,
    a1: f64,
    a2: f64,
    x1: f64,
    x2: f64,
    y1: f64,
    y2: f64,
}

fn bq_peak(mut fc: f64, db: f64, mut q: f64, fs: f64) -> Bq {
    if fc > fs * 0.45 {
        fc = fs * 0.45;
    }
    if q < 0.2 {
        q = 0.2;
    }
    let a = m::pow(10.0, db / 40.0);
    let w = 2.0 * PI * fc / fs;
    let al = m::sin(w) / (2.0 * q);
    let a0 = 1.0 + al / a;
    Bq {
        b0: (1.0 + al * a) / a0,
        b1: -2.0 * m::cos(w) / a0,
        b2: (1.0 - al * a) / a0,
        a1: -2.0 * m::cos(w) / a0,
        a2: (1.0 - al / a) / a0,
        ..Default::default()
    }
}

#[inline(always)]
fn bq_run(f: &mut Bq, x: f64) -> f64 {
    let y = f.b0 * x + f.b1 * f.x1 + f.b2 * f.x2 - f.a1 * f.y1 - f.a2 * f.y2;
    f.x2 = f.x1;
    f.x1 = x;
    f.y2 = f.y1;
    f.y1 = y;
    y
}

#[derive(Default)]
struct KSynth {
    np: Rsn,
    nz: Rsn,
    c: [Rsn; 5],
    p: [Rsn; 5],
    pos: f64,
    t0: f64,
    te: f64,
    rd: f64,
    tilt_z: f64,
    asp_z: f64,
    fric_z: f64,
    fric_y: f64,
    hp_x: f64,
    hp_y: f64,
    time: f64,
    shim: f64,
    seed: u32,
}

#[inline(always)]
fn rnd(s: &mut KSynth) -> f64 {
    s.seed = s.seed.wrapping_mul(1664525).wrapping_add(1013904223);
    (s.seed >> 8) as f64 * (1.0 / 16777216.0)
}

#[inline(always)]
fn gauss(s: &mut KSynth) -> f64 {
    let a = rnd(s);
    let b = rnd(s);
    let c = rnd(s);
    let d = rnd(s);
    (a + b + c + d - 2.0) * 1.732
}

#[inline(always)]
fn softclip(o: f64) -> f64 {
    if o > 0.9 {
        0.9 + 0.1 * m::tanh((o - 0.9) * 10.0)
    } else if o < -0.9 {
        -0.9 + 0.1 * m::tanh((o + 0.9) * 10.0)
    } else {
        o
    }
}

/// Sintetiza os segmentos. `out` recebe blocos de amostras e devolve true
/// para interromper. Devolve 1 se foi interrompido.
pub fn klatt_render(d: &RoseData, s: &SegVec, cfg: &KlattCfg, out: &mut dyn FnMut(&[i16]) -> bool) -> i32 {
    if s.is_empty() {
        return 0;
    }
    let fs: f64 = if cfg.fs > 0 { cfg.fs as f64 } else { 22050.0 };
    let nn = (fs * FR_MS / 1000.0 + 0.5) as i32;
    let n = s.len();

    let mut r = Rules {
        d,
        s,
        n,
        tg: vec![KTarget::default(); n],
        cls: vec![0; n],
        voiced: vec![0; n],
        t0: vec![0.0; n],
        tin: vec![0.0; n],
        tout: vec![0.0; n],
        noise_cut: 0.0,
        rd_base: cfg.rd,
        vqvar: cfg.vqvar,
        fricramp: cfg.fricramp,
        burstdb: cfg.burstdb,
        burstfin: cfg.burstfin,
        micro: if cfg.micro > 0.0 { cfg.micro } else { 1.0 },
        lip: vec![0.0; n],
        off: if d.lang == LANG_EN { Some(vec![[[0f32; 3]; 3]; n]) } else { None },
    };
    let lft = if cfg.rd > 0.0 { Some(lf()) } else { None };
    r.noise_cut = if cfg.rate > 1.0 { 4.0 * m::log2(cfg.rate) } else { 0.0 };
    if r.noise_cut > 9.0 {
        r.noise_cut = 9.0;
    }
    prepare(&mut r);
    let fr = build_frames(&r, fs, nn);
    let nf = fr.len();

    let mut k = KSynth { seed: 12345, ..Default::default() };
    k.t0 = fs / 110.0;
    k.te = cfg.oq * k.t0;
    k.rd = cfg.rd;
    k.pos = k.t0;
    k.shim = 1.0;

    const BUFN: usize = 2048;
    let mut buf = [0i16; BUFN];
    let mut nb = 0usize;
    let mut aborted = false;
    let vol = cfg.volume * 2.5;
    const LA: usize = 64;
    let mut dl = [0f64; LA];
    let mut dpos = 0usize;
    let mut dfill = 0usize;
    let mut lg = 1.0f64;
    const LTH: f64 = 0.85;
    let lrel = 1.0 - 1.0 / (0.08 * fs);
    let fsc = if cfg.fscale > 0.5 { cfg.fscale } else { 1.0 };
    let f3ref = if cfg.f3ref > 0.0 { cfg.f3ref } else { 2500.0 };
    let breath = if cfg.breath > 0.0 { m::pow(10.0, (cfg.breath - 60.0) / 20.0) } else { 0.0 };
    let mut prev = fr[0];
    let neq = if cfg.neq > 12 { 12 } else { cfg.neq.max(0) } as usize;
    let mut eq: Vec<Bq> = (0..neq).map(|i| bq_peak(cfg.eq_f[i], cfg.eq_g[i], cfg.eq_q[i], fs)).collect();
    let src: Option<&[f32]> = d.src.as_deref();
    let sn = d.src_n;
    let sl = d.src_len as usize;
    let smix = if src.is_some() && cfg.src_mix > 0.0 {
        if cfg.src_mix > 1.0 {
            1.0
        } else {
            cfg.src_mix
        }
    } else {
        0.0
    };
    let mut ci: i32 = 0;
    let mut cdir: i32 = 1;

    'frames: for f in 0..nf {
        let q = fr[f];
        rsn_set(&mut k.np, 270.0, 100.0, fs);
        rsn_set(&mut k.nz, q.fnz as f64, 100.0, fs);
        rsn_set(&mut k.c[0], q.f[0] as f64 * fsc, q.b[0] as f64 * cfg.bwscale, fs);
        rsn_set(&mut k.c[1], q.f[1] as f64 * fsc, q.b[1] as f64 * cfg.bwscale, fs);
        rsn_set(&mut k.c[2], q.f[2] as f64 * fsc, q.b[2] as f64 * cfg.bwscale, fs);
        {
            let f3 = q.f[2] as f64 * fsc;
            let d3 = f3 - f3ref;
            let mut f4 = cfg.f4 + 0.5 * d3;
            let mut f5 = cfg.f5 + 0.3 * d3;
            if f4 < f3 + 350.0 {
                f4 = f3 + 350.0;
            }
            if f5 < f4 + 400.0 {
                f5 = f4 + 400.0;
            }
            if f5 > fs / 2.0 - 600.0 {
                f5 = fs / 2.0 - 600.0;
            }
            if f4 > f5 - 300.0 {
                f4 = f5 - 300.0;
            }
            rsn_set(&mut k.c[3], f4, cfg.b4, fs);
            rsn_set(&mut k.c[4], f5, cfg.b5, fs);
        }
        rsn_set_peak(&mut k.p[0], q.f[1] as f64 * fsc, 200.0, fs);
        rsn_set_peak(&mut k.p[1], q.f[2] as f64 * fsc, 300.0, fs);
        {
            let lf = 1.0 - 0.07 * q.lip as f64;
            rsn_set_peak(&mut k.p[2], cfg.p4 * lf, 400.0, fs);
            rsn_set_peak(&mut k.p[3], cfg.p5 * lf, 500.0, fs);
            rsn_set_peak(&mut k.p[4], cfg.p6 * lf, 800.0, fs);
        }

        for j in 0..nn {
            let x = j as f64 / nn as f64;
            let av = prev.av as f64 + (q.av - prev.av) as f64 * x;
            let ah = prev.ah as f64 + (q.ah - prev.ah) as f64 * x;
            let af = prev.af as f64 + (q.af - prev.af) as f64 * x;
            let ab = prev.ab as f64 + (q.ab - prev.ab) as f64 * x;
            let mut aa = [0f64; 5];
            for mm in 0..5 {
                aa[mm] = prev.a[mm] as f64 + (q.a[mm] - prev.a[mm]) as f64 * x;
            }

            if k.pos >= k.t0 {
                k.pos -= k.t0;
                let mut f0 = prev.f0 as f64 + (q.f0 - prev.f0) as f64 * x;
                let tt = k.time;
                let fl = (m::sin(2.0 * PI * 12.7 * tt) + m::sin(2.0 * PI * 7.1 * tt) + m::sin(2.0 * PI * 4.7 * tt)) / 3.0;
                let g1 = gauss(&mut k);
                f0 *= 1.0 + cfg.flutter * fl + 0.003 * cfg.rough * g1;
                let g2 = gauss(&mut k);
                k.shim = 1.0 + 0.03 * cfg.rough * g2;
                if f0 < 40.0 {
                    f0 = 40.0;
                }
                k.t0 = fs / f0;
                k.te = cfg.oq * k.t0;
                if cfg.rd > 0.0 {
                    k.rd = prev.rd as f64 + (q.rd - prev.rd) as f64 * x;
                    k.te = lf_open(lft.unwrap(), k.rd) * k.t0;
                }
                if smix > 0.0 && cfg.src_seq != 0 && sn > 1 {
                    ci += cdir;
                    if ci >= sn {
                        ci = sn - 2;
                        cdir = -1;
                    }
                    if ci < 0 {
                        ci = 1;
                        cdir = 1;
                    }
                }
            }
            let mut g = 0.0f64;
            if cfg.rd > 0.0 {
                g = LF_GAIN * lf_sample(lft.unwrap(), k.rd, k.pos / k.t0);
            } else if k.pos < k.te {
                let tau = k.pos / k.te;
                g = 2.0 * tau - 3.0 * tau * tau;
            }
            if smix > 0.0 {
                let src = src.unwrap();
                let mut ph = (k.pos - k.te) / k.t0;
                ph -= m::floor(ph);
                let pp = ph * sl as f64;
                let mut i0 = pp as i32 as usize;
                if i0 >= sl {
                    i0 = sl - 1;
                }
                let fk = pp - i0 as f64;
                let cy = &src[ci as usize * sl..];
                let tv = cy[i0] as f64 + (cy[(i0 + 1) % sl] - cy[i0]) as f64 * fk;
                g = smix * tv + (1.0 - smix) * g;
            }
            g *= k.shim;
            k.pos += 1.0;
            k.time += 1.0 / fs;
            k.tilt_z = (1.0 - cfg.tilt) * g + cfg.tilt * k.tilt_z;

            let nse = gauss(&mut k);
            k.asp_z = nse + 0.6 * k.asp_z;
            let mut asp = k.asp_z * 0.4;
            if av > 0.001 && k.pos > k.te {
                asp *= 0.5;
            }

            let cin = G_VOICE * k.tilt_z * av + G_ASP * asp * (ah + breath * av);
            let mut y = rsn_run(&mut k.np, cin);
            y = anti_run(&mut k.nz, y);
            for mm in (0..5).rev() {
                y = rsn_run(&mut k.c[mm], y);
            }

            let frv = nse * af;
            let fd = frv - k.fric_z + 0.87 * k.fric_y;
            k.fric_z = frv;
            k.fric_y = fd;
            let r0 = rsn_run(&mut k.p[0], fd);
            let r1 = rsn_run(&mut k.p[1], fd);
            let r2 = rsn_run(&mut k.p[2], fd);
            let r3 = rsn_run(&mut k.p[3], fd);
            let r4 = rsn_run(&mut k.p[4], fd);
            let par = aa[0] * r0 - aa[1] * r1 + aa[2] * r2 - aa[3] * r3 + aa[4] * r4 + ab * fd * 0.5;

            for e in eq.iter_mut() {
                y = bq_run(e, y);
            }
            let o_ = G_CASC * cfg.gain * y + G_PAR * par;
            let hp = o_ - k.hp_x + 0.995 * k.hp_y;
            k.hp_x = o_;
            k.hp_y = hp;
            let inp = hp * vol;
            let mut pk = inp.abs();
            for mm in 0..LA {
                if dl[mm].abs() > pk {
                    pk = dl[mm].abs();
                }
            }
            let tg = if pk > LTH { LTH / pk } else { 1.0 };
            if tg < lg {
                lg += (tg - lg) * (4.0 / LA as f64);
            } else {
                lg = tg + (lg - tg) * lrel;
            }
            let o = dl[dpos] * lg;
            dl[dpos] = inp;
            dpos = (dpos + 1) % LA;
            if dfill < LA {
                dfill += 1;
                continue;
            }
            let o = softclip(o);
            buf[nb] = (o * 32767.0) as i16;
            nb += 1;
            if nb == BUFN {
                if out(&buf[..nb]) {
                    aborted = true;
                    break 'frames;
                }
                nb = 0;
            }
        }
        prev = q;
    }
    /* esvazia o atraso do limitador */
    let mut mm = 0;
    while mm < dfill && !aborted {
        let o = dl[(dpos + mm) % LA] * lg;
        lg = 1.0 + (lg - 1.0) * lrel;
        let o = softclip(o);
        buf[nb] = (o * 32767.0) as i16;
        nb += 1;
        if nb == BUFN {
            if out(&buf[..nb]) {
                aborted = true;
            }
            nb = 0;
        }
        mm += 1;
    }
    if !aborted && nb > 0 {
        aborted = out(&buf[..nb]);
    }
    if aborted {
        1
    } else {
        0
    }
}
