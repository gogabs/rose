//! Prosódia do inglês americano.
//!
//! Duração: regras de Klatt (1979). Cada fonema tem duração inerente e
//! mínima (phonemes.txt); fatores multiplicam a parte acima da mínima:
//! DUR = (INH - MIN) * PRCNT + MIN.
//!
//! Entonação: declinação com um pico em cada tônica de palavra de conteúdo
//! (H*), e o acento nuclear (última tônica) decide o fim.

use crate::data::*;
use crate::m;
use crate::prosody::*;
use crate::util::*;

fn isvow(p: Option<&PhDef>) -> bool {
    matches!(p, Some(p) if p.cls == PC_VOWEL || p.cls == PC_NVOWEL)
}

fn pause_ms_en(brk: i32) -> i32 {
    match brk {
        BRK_QUOTE => 90,
        BRK_COMMA => 180,
        BRK_SEMI => 260,
        BRK_COLON => 260,
        BRK_PERIOD => 380,
        BRK_QUESTION => 380,
        BRK_EXCLAM => 380,
        BRK_PARA => 560,
        _ => 200,
    }
}

pub fn prosody_phrase_en(d: &RoseData, pv: &PhVec, brk: i32, cfg: &ProsodyCfg, out: &mut SegVec) {
    let n = pv.len();
    let rate = (if cfg.rate > 0.1 { cfg.rate } else { 1.0 }) * (if cfg.tempo > 0.3 { cfg.tempo } else { 1.0 });
    let b = cfg.pitch;
    let rg = if cfg.range > 0.0 { cfg.range } else { 1.0 };
    let rgf = |m: f64| 1.0 + (m - 1.0) * rg;
    let fin_phrase = brk > BRK_QUOTE; /* frase termina em pausa de verdade */

    if n > 0 {
        let ph: Vec<Option<&PhDef>> = (0..n).map(|i| pp(d, pv[i].s.b())).collect();
        let mut wbeg = vec![0usize; n];
        let mut wend = vec![0usize; n];
        let mut sylst = vec![0i32; n];
        let mut wsyl = vec![0i32; n];
        let mut wcont = vec![false; n];
        let mut dur = vec![0f64; n];

        {
            let mut i = 0;
            while i < n {
                let mut j = i + 1;
                while j < n && pv[j].wstart == 0 {
                    j += 1;
                }
                let (mut sy, mut ct) = (0i32, false);
                for q in i..j {
                    if isvow(ph[q]) {
                        sy += 1;
                    }
                    if pv[q].stress == 1 {
                        ct = true;
                    }
                }
                for q in i..j {
                    wbeg[q] = i;
                    wend[q] = j;
                    wsyl[q] = sy;
                    wcont[q] = ct;
                }
                i = j;
            }
        }
        for i in 0..n {
            if isvow(ph[i]) {
                sylst[i] = pv[i].stress as i32;
                continue;
            }
            let mut s: i32 = -1;
            for q in i + 1..wend[i] {
                if isvow(ph[q]) {
                    s = pv[q].stress as i32;
                    break;
                }
            }
            if s < 0 {
                let mut q = i as i64 - 1;
                while q >= wbeg[i] as i64 {
                    if isvow(ph[q as usize]) {
                        s = pv[q as usize].stress as i32;
                        break;
                    }
                    q -= 1;
                }
            }
            sylst[i] = if s < 0 { 0 } else { s };
        }
        let (mut last_v, mut last_st): (i64, i64) = (-1, -1);
        let mut wh = false;
        for i in 0..n {
            if isvow(ph[i]) {
                last_v = i as i64;
            }
            if isvow(ph[i]) && pv[i].stress == 1 {
                last_st = i as i64;
            }
            if (pv[i].tag & TAG_WH) != 0 {
                wh = true;
            }
        }
        if last_st < 0 {
            last_st = last_v;
        }

        for i in 0..n {
            let p = match ph[i] {
                None => {
                    dur[i] = 60.0;
                    continue;
                }
                Some(p) => p,
            };
            let ii = i as i64;
            let inh = p.dur as f64;
            let mut mn: f64 = if p.dmin > 0 { p.dmin as f64 } else { p.dur as f64 * 0.5 };
            let mut pc = 1.0f64;
            let v = isvow(Some(p));
            let st = if v { pv[i].stress as i32 } else { sylst[i] };
            let mut in_final_syl = fin_phrase && last_v >= 0 && ii >= last_v;
            if !v && fin_phrase && last_v >= 0 && ii > last_v {
                in_final_syl = true;
            }
            let nx = if i + 1 < n { ph[i + 1] } else { None };
            let pr = if i > 0 { ph[i - 1] } else { None };
            let mut word_final_syl = true;
            for q in i + 1..wend[i] {
                if isvow(ph[q]) {
                    word_final_syl = false;
                    break;
                }
            }

            if v || (p.cls == PC_GLIDE && i > 0 && isvow(pr) && pv[i].wstart == 0) {
                let k = if v { i } else { i - 1 };
                let kst = pv[k].stress;
                let fin = d.en_on(EN_FINLEN);
                if in_final_syl || (!v && fin_phrase && k as i64 == last_v) {
                    pc *= if fin { 1.04 } else { 1.3 };
                } else {
                    pc *= 0.6;
                }
                if !word_final_syl {
                    pc *= 0.85;
                }
                if wsyl[i] > 1 {
                    pc *= 0.8;
                }
                if kst == 0 {
                    pc *= 0.5;
                    mn *= 0.5;
                } else if kst == 2 {
                    pc *= 0.8;
                }
                if v {
                    let mut q = i + 1;
                    if q < n && matches!(ph[q], Some(c) if c.cls == PC_GLIDE) && pv[q].wstart == 0 {
                        q += 1;
                    }
                    let c = if q < n && pv[q].wstart == 0 { ph[q] } else { None };
                    let mut f = 1.0f64;
                    if let Some(c) = c {
                        if c.cls == PC_STOP && c.voiced == 0 {
                            f = 0.7;
                        } else if c.cls == PC_STOP && c.voiced != 0 {
                            f = 1.2;
                        } else if c.cls == PC_FRICATIVE && c.voiced != 0 {
                            f = 1.6;
                        } else if c.cls == PC_FRICATIVE || c.cls == PC_AFFRICATE {
                            f = if c.voiced != 0 { 1.2 } else { 0.8 };
                        } else if c.cls == PC_NASAL {
                            f = 0.85;
                        }
                    } else if word_final_syl && (q >= n || pv[q].wstart != 0) {
                        f = 1.2;
                    }
                    if !in_final_syl {
                        f = 1.0 + (f - 1.0) * 0.5;
                    } else if fin {
                        f = 1.0 + (f - 1.0) * 0.4;
                    }
                    pc *= f;
                    if isvow(nx) {
                        pc *= 1.2;
                    }
                    if i + 1 < n && pv[i + 1].wstart == 0 && pv[i + 1].s.is(b"R") {
                        pc *= if fin { 0.6 } else { 0.75 };
                    }
                    let s = pv[i].s;
                    if d.en_on(EN_FINLAX)
                        && in_final_syl
                        && kst != 0
                        && (s.is(b"I") || s.is(b"E") || s.is(b"{") || s.is(b"V") || s.is(b"U"))
                    {
                        pc *= 1.2;
                    }
                }
                if !wcont[i] {
                    pc *= 0.85;
                }
                if !v && d.en_on(EN_RSOFT_END) && pv[i].s.is(b"R") {
                    pc *= 0.7;
                }
            } else {
                if pv[i].wstart == 0 {
                    pc *= 0.85;
                }
                if st == 0 {
                    pc *= 0.7;
                }
                let cn = matches!(nx, Some(x) if !isvow(Some(x)) && x.cls != PC_GLIDE && x.cls != PC_PAUSE)
                    && !(i + 1 < n && pv[i + 1].wstart != 0);
                let cp = matches!(pr, Some(x) if !isvow(Some(x)) && x.cls != PC_GLIDE && x.cls != PC_PAUSE) && pv[i].wstart == 0;
                if cn && cp {
                    pc *= 0.5;
                } else if cn || cp {
                    pc *= 0.7;
                }
                if in_final_syl && (p.cls == PC_NASAL || p.cls == PC_LIQUID) {
                    pc *= if d.en_on(EN_FINLEN) { 1.05 } else { 1.4 };
                }
                if !wcont[i] {
                    pc *= 0.9;
                }
            }
            let mut x = (inh - mn) * pc + mn;
            if x < mn * 0.5 {
                x = mn * 0.5;
            }
            {
                let cat: i32 = if v {
                    if pv[i].stress != 0 {
                        DUR_VTON as i32
                    } else {
                        DUR_VFIN as i32
                    }
                } else {
                    match p.cls {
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
                if in_final_syl {
                    x *= cfg.durk[DUR_FINAL];
                }
            }
            let noisy = p.cls == PC_FRICATIVE || p.cls == PC_AFFRICATE || p.cls == PC_RHOTIC;
            x /= if noisy && rate > 1.0 { m::pow(rate, 1.35) } else { rate };
            let mut fl: f64 = if v {
                25.0
            } else if p.cls == PC_TAP {
                14.0
            } else {
                18.0
            };
            if rate > 1.0 {
                let sq = m::sqrt(rate);
                fl = if v {
                    25.0 / sq
                } else if noisy {
                    18.0 / rate
                } else {
                    fl / sq
                };
                if v && fl < 16.0 {
                    fl = 16.0;
                }
                if fl < 9.0 {
                    fl = 9.0;
                }
            }
            if x < fl {
                x = fl;
            }
            dur[i] = x;
        }

        /* modelos do Flite (flite.rs): duração por som e F0 por sílaba,
           treinados em fala americana gravada */
        let fldur = d.en_on(EN_FLDUR) && d.fl.is_some();
        let flf0 = d.en_on(EN_FLF0) && d.fl.is_some();
        let mut fl: Option<crate::flite::FlitePhrase> = None;
        if fldur || flf0 {
            let r = crate::flite::flite_phrase(d.fl.as_deref(), pv, brk, brk == BRK_QUESTION && !wh, b, b * 0.16 * rg);
            if fldur {
                let fdur = &r.dur;
                let mut i = 0;
                while i < n {
                    if pv[i].s.b() == b"4" {
                        /* t batido: o Flite não tem; fica o do Rose */
                        i += 1;
                        continue;
                    }
                    if fdur[i] < -1.0 && i + 1 < n {
                        /* ditongo: total do par, dividido como o Rose dividia */
                        let tot = -fdur[i] / rate;
                        let a = dur[i] / (dur[i] + dur[i + 1]);
                        dur[i] = tot * a;
                        dur[i + 1] = tot * (1.0 - a);
                        i += 1;
                    } else if fdur[i] > 0.0 {
                        dur[i] = fdur[i] / rate;
                    }
                    if dur[i] < 12.0 {
                        dur[i] = 12.0;
                    }
                    i += 1;
                }
            }
            fl = Some(r);
        }

        /* grupos de entonação */
        let mut grp = vec![0usize; n];
        let mut ng = 1usize;
        {
            let (mut total, mut since, mut seen) = (0i32, 0i32, 0i32);
            for i in 0..n {
                total += isvow(ph[i]) as i32;
            }
            for i in 0..n {
                if pv[i].wstart != 0 && (pv[i].tag & TAG_CUE) != 0 && since >= 8 && total - seen >= 5 {
                    ng += 1;
                    since = 0;
                }
                grp[i] = ng - 1;
                if isvow(ph[i]) {
                    since += 1;
                    seen += 1;
                }
            }
        }
        let mut gst: Vec<i64> = vec![-1; ng];
        let mut g0 = vec![0f64; ng];
        let mut gt = vec![0f64; ng];
        {
            let mut t = 0f64;
            for i in 0..n {
                if isvow(ph[i]) && pv[i].stress == 1 {
                    gst[grp[i]] = i as i64;
                }
                if i == 0 || grp[i] != grp[i - 1] {
                    g0[grp[i]] = t;
                }
                gt[grp[i]] += dur[i];
                t += dur[i];
            }
        }

        let inton = d.en_on(EN_INTON);
        let mut acc = vec![false; n];
        {
            let mut since = 99i32;
            let mut g: i64 = -1;
            for i in 0..n {
                if !isvow(ph[i]) {
                    continue;
                }
                if grp[i] as i64 != g {
                    g = grp[i] as i64;
                    since = 99;
                }
                let mut cand = pv[i].stress == 1 && wcont[i] && i as i64 != last_st;
                if cand && inton && last_st > i as i64 && grp[last_st as usize] as i64 == g {
                    let mut left = 0;
                    for j in i + 1..last_st as usize {
                        left += isvow(ph[j]) as i32;
                    }
                    if left < 2 && since != 99 {
                        cand = false;
                    }
                }
                if cand && (!inton || since >= 3) {
                    acc[i] = true;
                    since = 0;
                } else {
                    since += 1;
                }
            }
        }

        let whq = wh && brk == BRK_QUESTION;
        let ynq = brk == BRK_QUESTION && !whq;

        let tune = d.en_on(EN_TUNE) && brk != BRK_NONE && brk != BRK_QUOTE;
        let mut fa: Vec<i64> = vec![-1; ng];
        let mut pidx = vec![0i32; n];
        let mut npost = 0i32;
        for i in 0..n {
            if acc[i] && fa[grp[i]] < 0 {
                fa[grp[i]] = i as i64;
            }
            if last_st >= 0 && i as i64 > last_st && isvow(ph[i]) {
                pidx[i] = npost;
                npost += 1;
            }
        }

        /* ROSE_EN_TONE (só para a página de diagnóstico): 0 = tom reto, 2 = dobro */
        let mut tonek = match std::env::var_os("ROSE_EN_TONE") {
            Some(v) if !v.is_empty() => crate::flite::c_atof(v.to_string_lossy().as_bytes()),
            _ => -1.0,
        };
        /* EN_WIDE: o inglês americano varia o tom bem mais que o português */
        if d.en_on(EN_WIDE) {
            tonek = (if tonek >= 0.0 { tonek } else { 1.0 }) * 1.6;
        }
        let mut t = 0f64;
        let mut lastpk = 0f64;
        let mut nacc = 0i32;
        for i in 0..n {
            let p = ph[i];
            let ii = i as i64;
            let mut g = Seg {
                s: pv[i].s,
                ph: ph_find(d, pv[i].s.b()),
                dur: dur[i],
                stress: (pv[i].stress == 1) as u8,
                wstart: pv[i].wstart,
                ..Default::default()
            };
            if flf0 {
                let r = fl.as_ref().unwrap();
                for k in 0..r.npt[i] as usize {
                    pt(&mut g, r.pos[i][k], r.hz[i][k] as f64);
                }
            } else if isvow(p) {
                let gg_ = grp[i];
                let frac = if gt[gg_] > 0.0 { (t - g0[gg_] + dur[i] / 2.0) / gt[gg_] } else { 0.5 };
                let top = 1.06 - 0.03 * gg_ as f64;
                let span = (if ng > 1 { 0.14 } else { 0.18 }) * (if ynq { 0.4 } else { 1.0 }) * (if inton { 1.3 } else { 1.0 });
                let decl = b * rgf((if ynq { 1.04 } else { 1.0 }) * (top - span * frac));
                let st = pv[i].stress;
                let k = if whq { BRK_PERIOD } else { brk };
                let grp_end = gg_ < ng - 1 && ii == gst[gg_];
                if tune && ii == last_st {
                    let post = npost > 0;
                    match k {
                        BRK_QUESTION => {
                            if post {
                                pt(&mut g, 20.0, decl * rgf(0.92));
                                pt(&mut g, 85.0, decl * rgf(0.95));
                            } else {
                                pt(&mut g, 30.0, decl * rgf(0.92));
                                pt(&mut g, 95.0, b * rgf(1.38));
                            }
                        }
                        BRK_COMMA | BRK_SEMI | BRK_COLON => {
                            if post {
                                pt(&mut g, 15.0, decl * rgf(1.06));
                                pt(&mut g, 55.0, decl * rgf(1.18));
                            } else {
                                pt(&mut g, 35.0, decl * rgf(1.18));
                                pt(&mut g, 70.0, decl * rgf(0.95));
                                pt(&mut g, 95.0, decl * rgf(1.05));
                            }
                        }
                        _ => {
                            let pk = if k == BRK_EXCLAM {
                                1.34
                            } else if whq {
                                1.28
                            } else {
                                1.24
                            };
                            if post {
                                pt(&mut g, 15.0, decl * rgf(1.10));
                                pt(&mut g, 55.0, decl * rgf(pk));
                            } else {
                                pt(&mut g, 10.0, decl * rgf(1.10));
                                pt(&mut g, 40.0, decl * rgf(pk));
                                pt(&mut g, 95.0, b * rgf(0.74));
                            }
                        }
                    }
                } else if tune && last_st >= 0 && ii > last_st {
                    let lastp = pidx[i] == npost - 1;
                    match k {
                        BRK_QUESTION => {
                            pt(&mut g, 70.0, b * rgf(1.0 + 0.42 * (pidx[i] + 1) as f64 / npost as f64));
                        }
                        BRK_COMMA | BRK_SEMI | BRK_COLON => {
                            if lastp {
                                pt(&mut g, 30.0, decl * rgf(0.94));
                                pt(&mut g, 90.0, decl * rgf(1.06));
                            } else {
                                pt(&mut g, 50.0, decl * rgf(0.95));
                            }
                        }
                        _ => {
                            pt(&mut g, 60.0, b * rgf(if lastp { 0.72 } else { 0.80 }));
                        }
                    }
                } else if tune && !acc[i] && !grp_end && fa[gg_] >= 0 && ii > fa[gg_] {
                    if d.en_on(EN_HEADSTEP) && lastpk > 0.0 {
                        pt(&mut g, 50.0, lastpk * (if st == 2 { 0.98 } else { 0.95 }));
                    }
                } else if tune && !acc[i] && !grp_end {
                    pt(&mut g, 50.0, decl * rgf(0.94));
                } else if ii == last_st {
                    match k {
                        BRK_QUESTION => {
                            pt(&mut g, 10.0, decl * rgf(0.94));
                            pt(&mut g, 90.0, b * rgf(1.30));
                        }
                        BRK_EXCLAM => {
                            pt(&mut g, 10.0, b * rgf(1.32));
                            pt(&mut g, 85.0, b * rgf(0.86));
                        }
                        BRK_COMMA | BRK_SEMI | BRK_COLON => {
                            pt(&mut g, 10.0, decl * rgf(1.08));
                            pt(&mut g, 90.0, decl * rgf(1.04));
                        }
                        BRK_QUOTE => {
                            pt(&mut g, 10.0, decl * rgf(1.1));
                            pt(&mut g, 90.0, decl * rgf(1.04));
                        }
                        BRK_NONE => {
                            pt(&mut g, 20.0, decl * rgf(1.12));
                            pt(&mut g, 90.0, decl * rgf(0.98));
                        }
                        _ => {
                            pt(&mut g, 15.0, decl * rgf(if whq { 1.2 } else { 1.14 }));
                            pt(&mut g, 85.0, b * rgf(0.80));
                        }
                    }
                } else if last_st >= 0 && ii > last_st {
                    let gg = match k {
                        BRK_QUESTION => 1.42,
                        BRK_EXCLAM => 0.80,
                        BRK_COMMA | BRK_SEMI | BRK_COLON => 1.12,
                        BRK_QUOTE | BRK_NONE => 0.98,
                        _ => 0.76,
                    };
                    pt(&mut g, 60.0, if brk == BRK_NONE || brk == BRK_QUOTE { decl * rgf(gg) } else { b * rgf(gg) });
                } else if grp_end {
                    pt(&mut g, 15.0, decl * rgf(1.1));
                    pt(&mut g, 90.0, decl * rgf(1.12));
                } else if acc[i] {
                    if inton {
                        let mut a = 1.22 * m::pow(0.95, nacc as f64);
                        if a < 1.08 {
                            a = 1.08;
                        }
                        pt(&mut g, 20.0, decl * rgf(1.0 + 0.4 * (a - 1.0)));
                        pt(&mut g, 85.0, decl * rgf(a));
                        lastpk = decl * rgf(a);
                    } else {
                        let a = if nacc == 0 { 1.2 } else { 1.13 };
                        pt(&mut g, 25.0, decl * rgf(a));
                        pt(&mut g, 80.0, decl * rgf(a - 0.04));
                    }
                    nacc += 1;
                } else if st == 1 && wcont[i] {
                    pt(&mut g, 50.0, decl * rgf(1.01));
                } else if st == 2 {
                    pt(&mut g, 50.0, decl * rgf(1.03));
                } else {
                    pt(&mut g, 50.0, decl * rgf(0.97));
                }
            }
            if tonek >= 0.0 {
                /* diagnóstico: escala o desvio do tom (0 = tom reto) */
                for k in 0..g.npt as usize {
                    let mut f = b + (g.f0[k] as f64 - b) * tonek;
                    if f < b * 0.62 {
                        f = b * 0.62; /* sem afundar abaixo da voz */
                    }
                    g.f0[k] = f as f32;
                }
            }
            out.push(g);
            t += dur[i];
        }
    }

    let mut nsyl = 0i32;
    for i in 0..n {
        nsyl += isvow(pp(d, pv[i].s.b())) as i32;
    }
    let mut pm = pause_ms_en(brk) as f64 / crate::prosody::pause_div(rate);
    pm *= 1.0 + 0.3 * ((if nsyl > 20 { 1.0 } else { nsyl as f64 / 20.0 }) - 0.5);
    if pm < 20.0 {
        pm = 20.0;
    }
    out.push(Seg { s: S8::new(b"_"), ph: ph_find(d, b"_"), dur: (pm as i32) as f64, ..Default::default() });
}
