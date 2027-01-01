//! Prosódia simples: duração por fonema e contorno de F0 por frase.
//! Gera segmentos (fonema, duração, pontos de F0), usados tanto pela
//! síntese de formantes quanto pela saída .pho do MBROLA:
//!   fonema duração_ms [posição_% f0_hz]...

use crate::data::*;
use crate::m;
use crate::util::*;

#[derive(Clone, Debug, Default)]
pub struct ProsodyCfg {
    pub rate: f64,
    /// F0 de base (Hz)
    pub pitch: f64,
    /// 1 = faixa normal de entonação; >1 = mais melódica
    pub range: f64,
    /// ritmo próprio da voz: multiplica a velocidade (1 = normal)
    pub tempo: f64,
    /// duração por classe (DUR_*), medida na gravação; 1 = padrão
    pub durk: [f64; 10],
    /// variação de cadência: 0 = ritmo uniforme, 1 = normal
    pub cadence: f64,
}

pub const DUR_VTON: usize = 0;
pub const DUR_VPRE: usize = 1;
pub const DUR_VFIN: usize = 2;
pub const DUR_STOP: usize = 3;
pub const DUR_FRIC: usize = 4;
pub const DUR_NASAL: usize = 5;
pub const DUR_LIQ: usize = 6;
pub const DUR_RHO: usize = 7;
pub const DUR_GLIDE: usize = 8;
pub const DUR_FINAL: usize = 9;
pub const DUR_N: usize = 10;
pub const DUR_NAMES: [&str; DUR_N] = [
    "vtonica", "vpretonica", "vatona", "oclusiva", "fricativa", "nasal", "liquida", "rotica", "semivogal", "final",
];

/// Segmento pronto para síntese: fonema, duração e pontos de F0.
#[derive(Clone, Copy, Default, Debug)]
pub struct Seg {
    pub s: S8,
    /// índice em RoseData.ph, -1 se desconhecido
    pub ph: i32,
    /// ms
    pub dur: f64,
    pub npt: i32,
    /// % da duração
    pub pos: [f32; 3],
    /// Hz
    pub f0: [f32; 3],
    pub stress: u8,
    pub wstart: u8,
}

pub type SegVec = Vec<Seg>;

pub(crate) fn pp<'a>(d: &'a RoseData, s: &[u8]) -> Option<&'a PhDef> {
    let i = ph_find(d, s);
    if i >= 0 {
        Some(&d.ph[i as usize])
    } else {
        None
    }
}

/// Divisor das pausas: acima de 100% encolhem mais rápido que a fala e, de
/// 200% em diante, ficam fixas (ponto final em 90 ms, uns 70 de silêncio; as
/// outras na mesma proporção)
pub(crate) fn pause_div(rate: f64) -> f64 {
    const PISO: f64 = 4.0;
    if rate > 1.0 {
        m::pow(rate, m::log2(PISO)).min(PISO)
    } else {
        rate
    }
}

pub(crate) fn pause_ms(brk: i32) -> i32 {
    match brk {
        BRK_QUOTE => 90,
        BRK_COMMA => 170,
        BRK_SEMI => 260,
        BRK_COLON => 260,
        BRK_PERIOD => 360,
        BRK_QUESTION => 360,
        BRK_EXCLAM => 360,
        BRK_PARA => 550,
        _ => 200,
    }
}

pub(crate) fn pt(g: &mut Seg, pos: f32, f0: f64) {
    if g.npt < 3 {
        g.pos[g.npt as usize] = pos;
        g.f0[g.npt as usize] = f0 as f32;
        g.npt += 1;
    }
}

pub(crate) fn isvow_cls(p: Option<&PhDef>) -> bool {
    matches!(p, Some(p) if p.cls == PC_VOWEL || p.cls == PC_NVOWEL || p.cls == PC_GLIDE)
}

fn is_vow(d: &RoseData, s: &[u8]) -> bool {
    matches!(pp(d, s), Some(p) if p.cls == PC_VOWEL || p.cls == PC_NVOWEL)
}

/// Grupos de entonação: o sujeito longo termina antes do primeiro verbo; frase
/// longa sem pontuação também se divide antes de palavras como "que",
/// "quando", "e", "para" (TAG_CUE), com pelo menos 7 sílabas antes e 5 depois.
fn make_groups(d: &RoseData, pv: &PhVec, grp: &mut [usize]) -> usize {
    let n = pv.len();
    let mut total = 0i32;
    for i in 0..n {
        total += is_vow(d, pv[i].s.b()) as i32;
    }
    let mut verb_at: i64 = -1;
    {
        let mut sy = 0i32;
        for i in 0..n {
            if pv[i].wstart != 0 && (pv[i].tag & TAG_VERB) != 0 {
                if sy >= 5 && total - sy >= 3 {
                    verb_at = i as i64;
                }
                break;
            }
            sy += is_vow(d, pv[i].s.b()) as i32;
        }
    }
    let (mut g, mut since, mut seen) = (0usize, 0i32, 0i32);
    for i in 0..n {
        if i as i64 == verb_at && g == 0 {
            g += 1;
            since = 0;
        } else if pv[i].wstart != 0 && (pv[i].tag & TAG_CUE) != 0 && since >= 7 && total - seen >= 5 {
            g += 1;
            since = 0;
        }
        grp[i] = g;
        if is_vow(d, pv[i].s.b()) {
            since += 1;
            seen += 1;
        }
    }
    g + 1
}

pub fn prosody_phrase(d: &RoseData, pv: &PhVec, brk: i32, cfg: &ProsodyCfg, out: &mut SegVec) {
    if d.lang == LANG_EN {
        crate::prosody_en::prosody_phrase_en(d, pv, brk, cfg, out);
        return;
    }
    let n = pv.len();
    let rate = (if cfg.rate > 0.1 { cfg.rate } else { 1.0 }) * (if cfg.tempo > 0.3 { cfg.tempo } else { 1.0 });
    let b = cfg.pitch;
    let rg = if cfg.range > 0.0 { cfg.range } else { 1.0 };
    let rgf = |m: f64| 1.0 + (m - 1.0) * rg;
    let cv = 1.6 * cfg.cadence * (if cfg.rate > 1.0 { 1.0 / m::sqrt(cfg.rate) } else { 1.0 });
    let mut nsyl = 0i32;
    for i in 0..n {
        nsyl += is_vow(d, pv[i].s.b()) as i32;
    }

    if n > 0 {
        let mut dur = vec![0f64; n];
        let mut grp = vec![0usize; n];
        let ng = make_groups(d, pv, &mut grp);
        let mut gst: Vec<i64> = vec![-1; ng];
        let mut last_st: i64 = -1;
        let mut wh = false;
        for i in 0..n {
            let p = pp(d, pv[i].s.b());
            if matches!(p, Some(p) if p.cls == PC_VOWEL || p.cls == PC_NVOWEL) && pv[i].stress != 0 {
                last_st = i as i64;
                gst[grp[i]] = i as i64;
            }
            if (pv[i].tag & TAG_WH) != 0 {
                wh = true;
            }
        }
        let whq = wh && brk == BRK_QUESTION;
        let mut wsyl = vec![0i32; n];
        let mut wstr = vec![false; n];
        {
            let mut i = 0;
            while i < n {
                let mut j = i + 1;
                let (mut sy, mut sr) = (0i32, false);
                while j < n && pv[j].wstart == 0 {
                    j += 1;
                }
                for q in i..j {
                    if is_vow(d, pv[q].s.b()) {
                        sy += 1;
                    }
                    if pv[q].stress != 0 {
                        sr = true;
                    }
                }
                for q in i..j {
                    wsyl[q] = sy;
                    wstr[q] = sr;
                }
                i = j;
            }
        }
        let mut prev_st: i64 = -1;
        {
            let mut i = last_st - 1;
            while i >= 0 {
                if is_vow(d, pv[i as usize].s.b()) {
                    prev_st = i;
                    break;
                }
                i -= 1;
            }
        }
        let mut vseen = 0i32;

        for i in 0..n {
            let p = pp(d, pv[i].s.b());
            let isv = matches!(p, Some(p) if p.cls == PC_VOWEL || p.cls == PC_NVOWEL);
            let mut x: f64 = match p {
                Some(p) => p.dur as f64,
                None => 70.0,
            };
            let word_end = i + 1 == n || pv[i + 1].wstart != 0;
            let s = pv[i].s;
            /* semivogal depois de consoante (qua, gua, lia) */
            if let Some(pq) = p {
                if pq.cls == PC_GLIDE && i > 0 && pv[i].wstart == 0 {
                    if let Some(pr) = pp(d, pv[i - 1].s.b()) {
                        if pr.cls != PC_VOWEL && pr.cls != PC_NVOWEL && pr.cls != PC_GLIDE {
                            x *= 1.5;
                        }
                    }
                }
            }
            /* erre raspado em fim de sílaba (porta, mar) */
            if s.is(b"R") && pv[i].wstart == 0 {
                let nx = if i + 1 < n { pp(d, pv[i + 1].s.b()) } else { None };
                match nx {
                    None => x *= 0.7,
                    Some(nx) => {
                        if pv[i + 1].wstart != 0 || (nx.cls != PC_VOWEL && nx.cls != PC_NVOWEL) {
                            x *= 0.7;
                        }
                    }
                }
            }
            /* sibilante em fim de sílaba (os, estão, mesmo) */
            if matches!(p, Some(p) if p.cls == PC_FRICATIVE) && strchr(b"szSZ", s.at(0)) && s.at(1) == 0 {
                let nx = if i + 1 < n { pp(d, pv[i + 1].s.b()) } else { None };
                match nx {
                    None => x *= 0.65,
                    Some(nx) => {
                        if pv[i + 1].wstart != 0 || (nx.cls != PC_VOWEL && nx.cls != PC_NVOWEL && nx.cls != PC_GLIDE) {
                            x *= 0.65;
                        }
                    }
                }
            }
            /* -te/-de átono no fim da palavra (quente, verde) */
            if matches!(p, Some(p) if p.cls == PC_AFFRICATE) && i + 1 < n && pv[i + 1].stress == 0 && (i + 2 >= n || pv[i + 2].wstart != 0) {
                x *= 0.8;
            }
            /* vogal nasal seguida do murmúrio nasal inserido */
            if matches!(p, Some(p) if p.cls == PC_NVOWEL) && i + 1 < n && pv[i + 1].wstart == 0 {
                if matches!(pp(d, pv[i + 1].s.b()), Some(nx) if nx.cls == PC_NASAL) {
                    x *= 0.85;
                }
            }
            /* tepe depois de consoante (branco, prato, livro) */
            let ctap = matches!(p, Some(p) if p.cls == PC_TAP) && i > 0 && pv[i].wstart == 0 && !isvow_cls(pp(d, pv[i - 1].s.b()));
            if ctap {
                x *= 1.7;
            }
            /* l depois de consoante (publicação, bloco, claro) */
            let cl = p.is_some() && s.is(b"l") && i > 0 && pv[i].wstart == 0 && !isvow_cls(pp(d, pv[i - 1].s.b()));
            if cl {
                x *= 1.25;
            }
            let mut pre = false;
            if isv && pv[i].stress == 0 {
                let mut j = i + 1;
                while j < n && pv[j].wstart == 0 {
                    if pv[j].stress != 0 {
                        pre = true;
                        break;
                    }
                    j += 1;
                }
            }
            if isv && pv[i].stress != 0 {
                x *= 1.35;
            } else if isv && !word_end {
                if pre {
                    x *= 0.88;
                }
            } else if isv && word_end && (s.is(b"i") || s.is(b"u")) {
                x *= 0.8;
            }
            /* duração por classe medida na gravação da voz (tools/fit_dur.py) */
            if let Some(pq) = p {
                let cat: i32 = if isv {
                    if pv[i].stress != 0 {
                        DUR_VTON as i32
                    } else if pre {
                        DUR_VPRE as i32
                    } else {
                        DUR_VFIN as i32
                    }
                } else {
                    match pq.cls {
                        PC_STOP => DUR_STOP as i32,
                        PC_FRICATIVE | PC_AFFRICATE => DUR_FRIC as i32,
                        PC_NASAL => DUR_NASAL as i32,
                        PC_LIQUID | PC_TAP => DUR_LIQ as i32,
                        PC_RHOTIC => DUR_RHO as i32,
                        PC_GLIDE => DUR_GLIDE as i32,
                        _ => -1,
                    }
                };
                if cat >= 0 {
                    x *= cfg.durk[cat as usize];
                }
            }
            /* cadência */
            if cv > 0.0 && p.is_some() {
                if !wstr[i] {
                    x *= 1.0 - (if isv { 0.12 } else { 0.06 }) * cv;
                }
                if isv && pv[i].stress == 0 && wsyl[i] >= 3 {
                    let k = if wsyl[i] - 2 > 3 { 3 } else { wsyl[i] - 2 };
                    x *= 1.0 - 0.03 * cv * k as f64;
                }
                if nsyl >= 8 && (last_st < 0 || (i as i64) < last_st) {
                    const PX: [f64; 5] = [0.0, 0.3, 0.55, 0.8, 1.0];
                    const PY: [f64; 5] = [0.03, 0.08, 0.0, -0.06, -0.08];
                    let fr = (vseen as f64 + 0.5) / nsyl as f64;
                    let mut a = PY[4];
                    for k in 0..4 {
                        if fr <= PX[k + 1] {
                            a = PY[k] + (PY[k + 1] - PY[k]) * (fr - PX[k]) / (PX[k + 1] - PX[k]);
                            break;
                        }
                    }
                    x *= 1.0 + cv * a;
                }
                if nsyl > 12 {
                    let q = if nsyl - 12 > 12 { 1.0 } else { (nsyl - 12) as f64 / 12.0 };
                    x *= 1.0 - 0.04 * cv * q;
                }
                let mut h: u32 = ((i as u32).wrapping_add(1)).wrapping_mul(2654435761u32)
                    ^ (nsyl as u32).wrapping_mul(40503u32)
                    ^ (s.at(0) as u32).wrapping_mul(97u32);
                h ^= h >> 13;
                h = h.wrapping_mul(0x5bd1e995u32);
                h ^= h >> 15;
                let rnd = (h % 2001) as f64 / 1000.0 - 1.0;
                x *= 1.0 + (if isv { 0.05 } else { 0.03 }) * cv * rnd;
                if i as i64 == prev_st && brk > BRK_QUOTE {
                    x *= 1.0 + 0.06 * cv;
                }
            }
            if isv {
                vseen += 1;
            }
            /* você elabora, aqui imagino */
            if isv && pv[i].wstart != 0 && pv[i].stress == 0 && i > 0 && pv[i - 1].s.b() == s.b() && !(i + 1 < n && pv[i + 1].wstart != 0) {
                x *= 0.45;
            }
            /* para isso, uma escola */
            if isv && word_end && pv[i].stress == 0 && i + 1 < n && isvow_cls(pp(d, pv[i + 1].s.b())) {
                x *= 0.55;
            }
            if last_st >= 0 && i as i64 >= last_st && brk > BRK_QUOTE {
                let mut fl = 1.25;
                if cv > 0.0 {
                    let st = if brk >= BRK_PERIOD { 1.0 } else { 0.6 };
                    let u = if n as i64 - 1 > last_st {
                        (i as i64 - last_st) as f64 / (n as i64 - 1 - last_st) as f64
                    } else {
                        1.0
                    };
                    let fnv = if isv { 1.0 + st * (0.25 + 0.35 * u) } else { 1.0 + st * (0.12 + 0.20 * u) };
                    fl += (if cv > 1.0 { 1.0 } else { cv }) * (fnv - fl);
                }
                x *= fl * cfg.durk[DUR_FINAL];
            }
            if isv && grp[i] < ng - 1 && i as i64 == gst[grp[i]] {
                x *= 1.12;
            }
            let noisy = matches!(p, Some(p) if p.cls == PC_FRICATIVE || p.cls == PC_AFFRICATE || p.cls == PC_RHOTIC);
            x /= if noisy && rate > 1.0 { m::pow(rate, 1.35) } else { rate };
            let mut mn: f64 = if isv {
                28.0
            } else if matches!(p, Some(p) if p.cls == PC_TAP) {
                15.0
            } else {
                20.0
            };
            if rate > 1.0 {
                let sq = m::sqrt(rate);
                mn = if isv {
                    28.0 / sq
                } else if noisy {
                    20.0 / rate
                } else {
                    mn / sq
                };
                if isv && mn < 18.0 {
                    mn = 18.0;
                }
                if mn < 10.0 {
                    mn = 10.0;
                }
            }
            if ctap || cl {
                let lim = 30.0 / m::pow(if rate > 1.0 { rate } else { 1.0 }, 0.25);
                if mn < lim {
                    mn = 30.0 / m::pow(if rate > 1.0 { rate } else { 1.0 }, 0.25);
                }
            }
            if x < mn {
                x = mn;
            }
            dur[i] = x;
        }

        let mut g0 = vec![0f64; ng];
        let mut gt = vec![0f64; ng];
        {
            let mut t = 0f64;
            for i in 0..n {
                if i == 0 || grp[i] != grp[i - 1] {
                    g0[grp[i]] = t;
                }
                gt[grp[i]] += dur[i];
                t += dur[i];
            }
        }

        let mut exc = if brk == BRK_EXCLAM { 1.1 } else { 1.0 };
        let ynq = brk == BRK_QUESTION && !whq;
        if ynq {
            exc = 1.07;
        }
        let mut t = 0f64;
        let mut first_wh_st = true;
        for i in 0..n {
            let p = pp(d, pv[i].s.b());
            let isv = matches!(p, Some(p) if p.cls == PC_VOWEL || p.cls == PC_NVOWEL);
            let mut g = Seg {
                s: pv[i].s,
                ph: ph_find(d, pv[i].s.b()),
                dur: dur[i],
                stress: pv[i].stress,
                wstart: pv[i].wstart,
                ..Default::default()
            };
            if isv {
                let gg_ = grp[i];
                let frac = if gt[gg_] > 0.0 { (t - g0[gg_] + dur[i] / 2.0) / gt[gg_] } else { 0.5 };
                let top = 1.08 - 0.035 * gg_ as f64;
                let span = (if ng > 1 { 0.14 } else { 0.18 }) * (if ynq { 0.35 } else { 1.0 });
                let decl = b * rgf(exc * (top - span * frac));
                let mut f = decl;
                if pv[i].stress != 0 {
                    f *= rgf(1.12);
                }
                if whq && (pv[i].tag & TAG_WH) != 0 && first_wh_st {
                    f *= rgf(1.18);
                    first_wh_st = false;
                }

                let kind = if whq { BRK_PERIOD } else { brk };
                if i as i64 == last_st {
                    match kind {
                        BRK_QUESTION => {
                            pt(&mut g, 10.0, b * rgf(1.0));
                            pt(&mut g, 90.0, b * rgf(1.38));
                        }
                        BRK_EXCLAM => {
                            pt(&mut g, 10.0, b * rgf(1.35));
                            pt(&mut g, 90.0, b * rgf(0.9));
                        }
                        BRK_COMMA => {
                            pt(&mut g, 10.0, decl);
                            pt(&mut g, 90.0, b * rgf(1.08));
                        }
                        BRK_QUOTE => {
                            pt(&mut g, 10.0, f);
                            pt(&mut g, 90.0, f * rgf(1.03));
                        }
                        _ => {
                            pt(&mut g, 10.0, if whq { decl * rgf(1.04) } else { decl });
                            pt(&mut g, 90.0, b * rgf(if whq { 0.84 } else { 0.80 }));
                        }
                    }
                } else if last_st >= 0 && i as i64 > last_st {
                    let gg = match kind {
                        BRK_QUESTION => 1.15,
                        BRK_EXCLAM => 0.8,
                        BRK_COMMA => 1.06,
                        BRK_QUOTE => 1.0,
                        _ => {
                            if whq {
                                0.80
                            } else {
                                0.76
                            }
                        }
                    };
                    pt(&mut g, 50.0, b * rgf(gg));
                } else if gg_ < ng - 1 && i as i64 == gst[gg_] {
                    pt(&mut g, 15.0, f);
                    pt(&mut g, 90.0, f * rgf(1.07));
                } else if pv[i].stress != 0 && (pv[i].tag & TAG_PRECONJ) != 0 {
                    pt(&mut g, 15.0, f);
                    pt(&mut g, 90.0, f * rgf(1.08));
                } else {
                    pt(&mut g, 50.0, f);
                }
            }
            out.push(g);
            t += dur[i];
        }
    }

    let mut pmf = pause_ms(brk) as f64 / pause_div(rate);
    if cv > 0.0 {
        pmf *= 1.0 + 0.3 * cv * ((if nsyl > 20 { 1.0 } else { nsyl as f64 / 20.0 }) - 0.5);
    }
    let mut pm = pmf as i32;
    if pm < 20 {
        pm = 20;
    }
    out.push(Seg { s: S8::new(b"_"), ph: ph_find(d, b"_"), dur: pm as f64, ..Default::default() });
}

pub fn segs_to_pho(d: &RoseData, s: &SegVec, out: &mut Vec<u8>) {
    use std::io::Write;
    for g in s.iter() {
        let name: &[u8] = if g.ph >= 0 { cstr(&d.ph[g.ph as usize].out) } else { g.s.b() };
        out.extend_from_slice(name);
        let _ = write!(out, " {}", (g.dur + 0.5) as i32);
        for k in 0..g.npt as usize {
            let _ = write!(out, " {} {}", g.pos[k] as i32, g.f0[k] as i32);
        }
        out.push(b'\n');
    }
}
