//! Grafema -> fonema para português do Brasil.
//!
//! 1. léxico de exceções (lexicon.txt)
//! 2. unidades: vogais, consoantes e dígrafos (ch, lh, nh, qu, gu)
//! 3. ditongos decrescentes e nasais (ai, ei, ou, ão, õe...)
//! 4. divisão silábica e sílaba tônica (acento gráfico ou regra)
//! 5. letra -> fonema conforme posição na sílaba e tonicidade
//!
//! Fonemas em SAMPA (veja data/pt-BR/phonemes.txt).

use crate::data::*;
use crate::util::*;

/// Erre em fim de sílaba: "R" (carioca/geral) ou "r" (tepe).
const CODA_R: &[u8] = b"R";

const A_NONE: i32 = 0;
const A_ACUTE: i32 = 1;
const A_CIRC: i32 = 2;
const A_TILDE: i32 = 3;
const A_GRAVE: i32 = 4;
const A_DIAER: i32 = 5;

const DG_CH: u32 = 0x110000;
const DG_LH: u32 = 0x110001;
const DG_NH: u32 = 0x110002;
const DG_QK: u32 = 0x110003;
const DG_QKW: u32 = 0x110004;
const DG_GG: u32 = 0x110005;
const DG_GGW: u32 = 0x110006;
const DG_TCH: u32 = 0x110007;
const DG_DJ: u32 = 0x110008;

const U_V: i32 = 0;
const U_C: i32 = 1;

const R_ONSET: i32 = 0;
const R_NUC: i32 = 1;
const R_GLIDE: i32 = 2;
const R_CODA: i32 = 3;

#[derive(Clone, Copy, Default)]
struct Unit {
    typ: i32,
    c: u32,
    acc: i32,
    role: i32,
    syl: i32,
    absorbed: bool,
    /// índice do caractere na palavra
    pos: usize,
}

const fn ch(c: u8) -> u32 {
    c as u32
}

/// vogais.txt: palavra inteira ou "-terminação" -> "aberta"/"fechada".
/// Retorna 1 aberta, 0 fechada, -1 sem regra.
fn vowel_quality(d: &RoseData, word: &[u8], cps: &[u32], vpos: usize) -> i32 {
    if d.vq.is_empty() {
        return -1;
    }
    let n = cps.len() as i64;
    let mut v = kv_find(&d.vq, word);
    if v.is_none() {
        let mut l = n - 1;
        while l >= 1 && v.is_none() {
            if n - l > vpos as i64 {
                break; /* terminação não alcança a tônica */
            }
            let mut key: Vec<u8> = vec![b'-'];
            let mut i = (n - l) as usize;
            while i < n as usize && key.len() < 128 - 5 {
                utf8_encode(cps[i], &mut key);
                i += 1;
            }
            v = kv_find(&d.vq, &key);
            l -= 1;
        }
    }
    match v {
        None => -1,
        Some(v) => {
            if v.first() == Some(&b'a') {
                1
            } else {
                0
            }
        }
    }
}

fn strip_acc(c: u32) -> (u32, i32) {
    match c {
        0xE1 => (ch(b'a'), A_ACUTE),
        0xE0 => (ch(b'a'), A_GRAVE),
        0xE2 => (ch(b'a'), A_CIRC),
        0xE3 => (ch(b'a'), A_TILDE),
        0xE4 => (ch(b'a'), A_DIAER),
        0xE9 => (ch(b'e'), A_ACUTE),
        0xE8 => (ch(b'e'), A_GRAVE),
        0xEA => (ch(b'e'), A_CIRC),
        0xEB => (ch(b'e'), A_DIAER),
        0xED => (ch(b'i'), A_ACUTE),
        0xEC => (ch(b'i'), A_GRAVE),
        0xEE => (ch(b'i'), A_CIRC),
        0xEF => (ch(b'i'), A_DIAER),
        0xF3 => (ch(b'o'), A_ACUTE),
        0xF2 => (ch(b'o'), A_GRAVE),
        0xF4 => (ch(b'o'), A_CIRC),
        0xF5 => (ch(b'o'), A_TILDE),
        0xF6 => (ch(b'o'), A_DIAER),
        0xFA => (ch(b'u'), A_ACUTE),
        0xF9 => (ch(b'u'), A_GRAVE),
        0xFB => (ch(b'u'), A_CIRC),
        0xFC => (ch(b'u'), A_DIAER),
        0xFD => (ch(b'i'), A_ACUTE),
        0xFF => (ch(b'i'), A_NONE),
        0x79 => (ch(b'i'), A_NONE),
        0xF1 => (ch(b'n'), A_NONE),
        _ => (c, A_NONE),
    }
}

/// Letras latinas de outras línguas -> grafia que as regras do português
/// leem de forma próxima (ß -> ss).
fn fold_foreign(c: &[u32]) -> Vec<u32> {
    let mut o: Vec<u32> = Vec::with_capacity(c.len() * 3 + 1);
    let put = |o: &mut Vec<u32>, s: &[u8]| o.extend(s.iter().map(|&b| b as u32));
    for &x in c {
        match x {
            0xF1 | 0x148 => put(&mut o, b"nh"),
            0xDF => put(&mut o, b"ss"),
            0xF8 => o.push(0xF4),
            0xE6 | 0x153 => o.push(0xE9),
            0xE5 | 0x101 | 0x103 | 0x105 => o.push(ch(b'a')),
            0x113 | 0x115 | 0x117 | 0x119 | 0x11B => o.push(ch(b'e')),
            0x12B | 0x12D | 0x12F | 0x131 => o.push(ch(b'i')),
            0x14D | 0x14F => o.push(ch(b'o')),
            0x151 => o.push(0xF4),
            0x16B | 0x16D | 0x16F | 0x171 | 0x173 => o.push(ch(b'u')),
            0x142 => o.push(ch(b'l')),
            0x111 | 0xF0 => o.push(ch(b'd')),
            0xFE => o.push(ch(b't')),
            0x161 | 0x15B | 0x15F => put(&mut o, b"ch"),
            0x219 => o.push(ch(b's')),
            0x17E => o.push(ch(b'j')),
            0x17A | 0x17C => o.push(ch(b'z')),
            0x10D | 0x107 => put(&mut o, b"tch"),
            0x163 | 0x21B | 0x165 => o.push(ch(b't')),
            0x144 => o.push(ch(b'n')),
            0x159 => o.push(ch(b'r')),
            0x11F => o.push(ch(b'g')),
            0x10F => o.push(ch(b'd')),
            0x13E | 0x13A => o.push(ch(b'l')),
            0x155 => o.push(ch(b'r')),
            _ => o.push(x),
        }
    }
    o
}

fn is_vowel(c: u32) -> bool {
    c == ch(b'a') || c == ch(b'e') || c == ch(b'i') || c == ch(b'o') || c == ch(b'u')
}

fn is_cons(u: &Unit, c: u32) -> bool {
    u.typ == U_C && u.c == c
}

fn front_vowel(u: &[Unit], k: usize) -> bool {
    k < u.len() && u[k].typ == U_V && (u[k].c == ch(b'e') || u[k].c == ch(b'i'))
}

/// c/ç que soa como [s]
fn soft_c(u: &[Unit], k: usize) -> bool {
    if k >= u.len() || u[k].typ != U_C {
        return false;
    }
    if u[k].c == 0xE7 {
        return true;
    }
    u[k].c == ch(b'c') && front_vowel(u, k + 1)
}

fn onset_cluster(a: &Unit, b: &Unit) -> bool {
    if a.typ != U_C || b.typ != U_C {
        return false;
    }
    if a.c >= 128 || !strchr(b"pbtdcgfvk", a.c as u8) {
        return false;
    }
    b.c == ch(b'l') || b.c == ch(b'r')
}

/// x em famílias de palavras que o léxico não cobre. Devolve 1 = ks, 2 = s,
/// 3 = z, 0 = regra geral (ch).
fn x_class(u: &[Unit], k: usize) -> i32 {
    let nu = u.len();
    let b = |i: usize| (u[i].c & 0xFF) as u8;
    let p1 = if k >= 1 { b(k - 1) } else { 0 };
    let p2 = if k >= 2 { b(k - 2) } else { 0 };
    let p3 = if k >= 3 { b(k - 3) } else { 0 };
    let n1 = if k + 1 < nu { b(k + 1) } else { 0 };
    let n2 = if k + 2 < nu { b(k + 2) } else { 0 };
    let p4 = if k >= 4 { b(k - 4) } else { 0 };
    if p1 == b'e' && p2 == b'n' && p3 == b'i' && k == 3 {
        return 3; /* inex */
    }
    if p1 == b'e' && p2 == b'o' && p3 == b'c' && k == 3 {
        return 3; /* coex */
    }
    if p1 == b'o' && p2 == b'r' && p3 == b'p' {
        return 2; /* próxim, aproxim */
    }
    if p1 == b'u' && p2 == b'o' && p3 == b'r' && p4 == b't' && n1 == b'e' {
        return 2; /* trouxe (trouxa é ch) */
    }
    if p1 == b'a' && p2 == b'm' && n1 == b'i' && n2 == b'm' {
        return 2; /* máxim, maximizar */
    }
    if p1 == b'u' && p2 == b'a' && k == 2 && n1 == b'i' && n2 == b'l' {
        return 2; /* auxil */
    }
    if p1 == b'a' && p2 == b't' && p3 == b'n' && p4 == b'i' {
        return 2; /* sintaxe */
    }
    if p1 == b'a' && p2 == b'l' && p3 == b'a' && p4 == b'g' {
        return 1; /* galáxia */
    }
    if p1 == b'u' && p2 == b'l' && p3 == b'f' {
        return 1; /* fluxo, influxo */
    }
    if p1 == b'e' && p2 == b's' && n1 == b'u' {
        return 1; /* homossexual, bissexual */
    }
    if p1 == b'r' && p2 == b'a' && p3 == b'm' {
        return 1; /* marxista */
    }
    if p1 == b'o' && p2 == b'b' && k == 2 {
        return 1; /* boxeador */
    }
    if p1 == b'e' && p2 == b'l' && (p3 == b'f' || p3 == b'p') {
        return 1; /* flex, plex */
    }
    if p1 == b'e' && p2 == b'n' && k >= 3 {
        return 1; /* anex, conex */
    }
    if p1 == b'e' && p2 == b'n' && k == 2 {
        return 1; /* nexo */
    }
    if p1 == b'i' && p2 == b'f' {
        return 1; /* fix */
    }
    if p1 == b'e' && p2 == b's' && k == 2 {
        return 1; /* sexo, sexual */
    }
    if p1 == b'o' && (p2 == b't' || p2 == b'd') {
        return 1; /* tox, dox */
    }
    if p1 == b'o' && k == 1 && n1 == b'i' && (n2 == b'd' || n2 == b'g') {
        return 1; /* oxidar, oxigênio */
    }
    if p1 == b'a' && k == 1 && n1 == b'i' && n2 == b'l' {
        return 1; /* axila */
    }
    if p1 == b'a' && p2 == b't' && k == 2 && n1 == b'i' {
        return 1; /* táxi, taxista */
    }
    if p1 == b'e' && p2 == b'l' && k == 2 && n1 == b'i' {
        return 1; /* léxico */
    }
    0
}

fn push_lex(v: &[u8], out: &mut PhVec) {
    let v = cstr(v);
    let mut p = 0;
    let n = v.len();
    while p < n {
        while p < n && v[p] == b' ' {
            p += 1;
        }
        if p >= n {
            break;
        }
        let mut st = 0;
        if v[p] == b'\'' {
            st = 1;
            p += 1;
        }
        let a = p;
        while p < n && v[p] != b' ' && p - a < 7 {
            p += 1;
        }
        let tok = &v[a..p];
        while p < n && v[p] != b' ' {
            p += 1;
        }
        if !tok.is_empty() {
            pv_push(out, tok, st);
        }
    }
}

fn find_sub(h: &[u8], n: &[u8]) -> Option<usize> {
    if n.is_empty() {
        return Some(0);
    }
    h.windows(n.len()).position(|w| w == n)
}

pub fn g2p_word(d: &RoseData, word: &[u8], out: &mut PhVec) {
    let start = out.len();
    /* estrangeiras.txt: download, site, Google; plural pela forma do singular (sites, games) */
    let est = kv_find(&d.est, word).map(|v| (v, false)).or_else(|| {
        if word.len() > 2 && word[word.len() - 1] == b's' {
            kv_find(&d.est, &word[..word.len() - 1]).map(|v| (v, true))
        } else {
            None
        }
    });
    if let Some((lx, plural)) = est {
        push_lex(lx, out);
        if plural {
            pv_push(out, b"s", 0);
        }
        for x in &mut out[start..] {
            x.tag |= TAG_LIT;
        }
        if out.len() > start {
            out[start].wstart = 1;
        }
        return;
    }
    if let Some(lx) = kv_find(&d.lex, word) {
        push_lex(lx, out);
        if out.len() > start {
            out[start].wstart = 1;
        }
        return;
    }

    let cps = fold_foreign(&utf8_to_cps(word));
    let n = cps.len();
    let mut u: Vec<Unit> = Vec::with_capacity(n + 1);

    /* palavras que perderam o trema na reforma: o u soa (sequência, tranquilo) */
    let mut asc: Vec<u8> = Vec::new();
    for i in 0..n {
        if asc.len() >= 63 {
            break;
        }
        let (b, _) = strip_acc(cps[i]);
        asc.push(if b < 128 { b as u8 } else { b'?' });
    }
    let asc = cstr(&asc).to_vec();
    const KW: [&str; 16] = [
        "sequen", "frequen", "eloquen", "delinquen", "cinquen", "quinquen", "tranquil", "aguent", "unguent", "linguist",
        "pinguim", "sagui", "equestr", "sequel", "arguir", "arguic",
    ];
    let mut kw_at: i64 = -1;
    for q in KW.iter() {
        if kw_at >= 0 {
            break;
        }
        if let Some(hit) = find_sub(&asc, q.as_bytes()) {
            let rest = &asc[hit..];
            let uq = find_sub(rest, b"qu");
            let ug = find_sub(rest, b"gu");
            let x = match (uq, ug) {
                (Some(a), None) => Some(a),
                (Some(a), Some(b)) if a < b => Some(a),
                (_, g) => g,
            };
            if let Some(x) = x {
                kw_at = (hit + x) as i64;
            }
        }
    }

    /* ---- 2. unidades ---- */
    let mut last_base: u32 = 0;
    let mut prev_base: u32 = 0;
    let mut prev2_base: u32 = 0;
    let mut i = 0usize;
    while i < n {
        let (c, acc) = strip_acc(cps[i]);
        if c != ch(b'h') || i == 0 {
            prev2_base = prev_base;
            prev_base = last_base;
            last_base = c;
        }
        if cps[i] == ch(b'y') && i + 1 < n {
            /* Yasmin, Yuri, Maya */
            let (nx1, _) = strip_acc(cps[i + 1]);
            if is_vowel(nx1) && cps[i + 1] != ch(b'y') {
                u.push(Unit { typ: U_C, c: ch(b'y'), ..Default::default() });
                i += 1;
                continue;
            }
        }
        if is_vowel(c) {
            u.push(Unit { typ: U_V, c, acc, role: R_NUC, pos: i, ..Default::default() });
            i += 1;
            continue;
        }
        let (next, nacc) = if i + 1 < n { strip_acc(cps[i + 1]) } else { (0, A_NONE) };
        /* grafias estrangeiras */
        if c == ch(b'c') && (next == ch(b'k') || next == ch(b'q')) {
            i += 1;
            continue; /* click, Jacques */
        }
        if c == ch(b'p') && next == ch(b'h') {
            /* Phillip, Sophia */
            u.push(Unit { typ: U_C, c: ch(b'f'), ..Default::default() });
            i += 2;
            continue;
        }
        if c == ch(b's') && next == ch(b'c') && i + 2 < n && cps[i + 2] == ch(b'h') {
            i += 1;
            continue; /* Schmidt */
        }
        /* sh inglês: show, flash, sushi (não em des-/trans- + h: desidratar não tem h) */
        if c == ch(b's') && next == ch(b'h') && !asc.starts_with(b"desh") && !asc.starts_with(b"transh") {
            u.push(Unit { typ: U_C, c: DG_CH, ..Default::default() });
            i += 2;
            continue;
        }
        if c == next && c < 128 && strchr(b"bdfgklmnptvz", c as u8) {
            i += 1;
            continue; /* Kelly, Müller */
        }
        /* tchau, tcheco, Djalma, Djokovic: uma africada só */
        if c == ch(b't') && next == ch(b'c') && i + 2 < n && cps[i + 2] == ch(b'h') {
            u.push(Unit { typ: U_C, c: DG_TCH, ..Default::default() });
            i += 3;
            continue;
        }
        if c == ch(b'd') && next == ch(b'j') {
            u.push(Unit { typ: U_C, c: DG_DJ, ..Default::default() });
            i += 2;
            continue;
        }
        if (c == ch(b'c') || c == ch(b'l') || c == ch(b'n')) && next == ch(b'h') {
            let dc = if c == ch(b'c') {
                DG_CH
            } else if c == ch(b'l') {
                DG_LH
            } else {
                DG_NH
            };
            u.push(Unit { typ: U_C, c: dc, ..Default::default() });
            i += 2;
            continue;
        }
        if c == ch(b'h') {
            i += 1;
            continue; /* h mudo */
        }
        if (c == ch(b'q') || c == ch(b'g')) && next == ch(b'u') && i + 2 < n {
            let (v2, _) = strip_acc(cps[i + 2]);
            if is_vowel(v2) && nacc != A_ACUTE {
                let diaer = nacc == A_DIAER || i as i64 == kw_at;
                let front = v2 == ch(b'e') || v2 == ch(b'i');
                let dc = if c == ch(b'q') {
                    if front && !diaer {
                        DG_QK
                    } else {
                        DG_QKW
                    }
                } else if front && !diaer {
                    DG_GG
                } else {
                    DG_GGW
                };
                u.push(Unit { typ: U_C, c: dc, ..Default::default() });
                i += 2;
                continue;
            }
        }
        u.push(Unit { typ: U_C, c, acc, ..Default::default() });
        i += 1;
    }
    let nu = u.len();

    /* ---- 3. ditongos (da direita para a esquerda) ---- */
    let mut k = nu as i64 - 1;
    while k >= 1 {
        let kk = k as usize;
        k -= 1;
        let (a, b) = (u[kk - 1], u[kk]);
        if a.typ != U_V || b.typ != U_V {
            continue;
        }
        if a.role != R_NUC || b.role != R_NUC {
            continue;
        }
        if kk + 1 < nu && u[kk + 1].typ == U_V && u[kk + 1].role == R_GLIDE {
            continue;
        }
        if b.acc != A_NONE {
            continue;
        }
        if a.acc == A_TILDE
            && ((a.c == ch(b'a') && (b.c == ch(b'o') || b.c == ch(b'e'))) || (a.c == ch(b'o') && b.c == ch(b'e')))
        {
            u[kk].role = R_GLIDE;
            continue;
        }
        if (b.c == ch(b'i') || b.c == ch(b'u')) && a.c != b.c {
            /* hiatos: ra-i-nha, ca-ir, ju-iz, ru-im, ra-ul, sa-in-do */
            if kk + 1 < nu && is_cons(&u[kk + 1], DG_NH) {
                continue;
            }
            if kk + 1 < nu
                && u[kk + 1].typ == U_C
                && u[kk + 1].c < 128
                && strchr(b"lmnrz", u[kk + 1].c as u8)
                && (kk + 2 >= nu || u[kk + 2].typ == U_C)
                && !(u[kk + 1].c == ch(b'r') && kk + 2 < nu && is_cons(&u[kk + 2], ch(b'r')))
            {
                continue; /* bairro: rr não fecha a sílaba */
            }
            u[kk].role = R_GLIDE;
        }
    }

    /* ---- 4. sílabas ---- */
    let mut nuc: Vec<usize> = Vec::new();
    for k in 0..nu {
        if u[k].typ == U_V && u[k].role == R_NUC {
            u[k].syl = nuc.len() as i32;
            nuc.push(k);
        }
    }
    let ns = nuc.len();
    if ns == 0 {
        return;
    }

    for k in 1..nu {
        if u[k].typ == U_V && u[k].role == R_GLIDE {
            u[k].syl = u[k - 1].syl;
        }
    }
    for k in 0..nuc[0] {
        u[k].role = R_ONSET;
        u[k].syl = 0;
    }

    for s in 0..ns {
        let mut p = nuc[s];
        while p + 1 < nu && u[p + 1].typ == U_V && u[p + 1].role == R_GLIDE {
            p += 1;
        }
        if s + 1 == ns {
            for k in p + 1..nu {
                u[k].role = R_CODA;
                u[k].syl = s as i32;
            }
            break;
        }
        let q = nuc[s + 1];
        let m = q as i64 - p as i64 - 1;
        if m <= 0 {
            continue;
        }
        let mut split = q - 1;
        if m >= 2 && onset_cluster(&u[q - 2], &u[q - 1]) {
            split = q - 2;
        }
        for k in p + 1..split {
            u[k].role = R_CODA;
            u[k].syl = s as i32;
        }
        for k in split..q {
            u[k].role = R_ONSET;
            u[k].syl = s as i32 + 1;
        }
    }

    /* tônica */
    let mut st: i32 = -1;
    for k in 0..nu {
        if u[k].typ == U_V && (u[k].acc == A_ACUTE || u[k].acc == A_CIRC) {
            st = u[k].syl;
        }
    }
    if st < 0 {
        for k in 0..nu {
            if u[k].typ == U_V && u[k].acc == A_TILDE {
                st = u[k].syl;
                break;
            }
        }
    }
    let ns_i = ns as i32;
    if st < 0 {
        let (l1, l2, l3) = (last_base, prev_base, prev2_base);
        let ia = |x: u32, c: u8| x == ch(c);
        let mut penult = false;
        if ia(l1, b'a') || ia(l1, b'e') || ia(l1, b'o') {
            penult = true;
        } else if ia(l1, b's') && (ia(l2, b'a') || ia(l2, b'e') || ia(l2, b'o')) {
            penult = true;
        } else if ia(l1, b'm') && (ia(l2, b'e') || ia(l2, b'a')) {
            penult = true;
        } else if ia(l1, b's') && ia(l2, b'n') && ia(l3, b'e') {
            penult = true;
        }
        st = if penult && ns >= 2 { ns_i - 2 } else { ns_i - 1 };
    }
    /* diminutivo de palavra acentuada: mãezinha, irmãozinho, cafezinho -> zi */
    if n >= 7 && ns >= 3 {
        let mut e = n;
        if cps[e - 1] == ch(b's') {
            e -= 1;
        }
        if e >= 6
            && (cps[e - 1] == ch(b'o') || cps[e - 1] == ch(b'a'))
            && cps[e - 2] == ch(b'h')
            && cps[e - 3] == ch(b'n')
            && cps[e - 4] == ch(b'i')
            && cps[e - 5] == ch(b'z')
        {
            st = ns_i - 2;
        }
    }

    /* ---- 5. fonemas ---- */
    let mut last_nasal = false;
    for k in 0..nu {
        let uk = u[k];
        let nx: Option<Unit> = if k + 1 < nu { Some(u[k + 1]) } else { None };
        let pv: Option<Unit> = if k > 0 { Some(u[k - 1]) } else { None };
        let stressed = uk.syl == st;

        if uk.typ == U_V && uk.role == R_NUC {
            let v = uk.c;
            let mut nas = uk.acc == A_TILDE;
            let mut j = k + 1;
            while j < nu && u[j].typ == U_V && u[j].role == R_GLIDE {
                j += 1;
            }
            let mut coda_nas: i64 = -1;
            if j < nu && u[j].typ == U_C && u[j].role == R_CODA && (u[j].c == ch(b'm') || u[j].c == ch(b'n')) {
                nas = true;
                coda_nas = j as i64;
                u[j].absorbed = true;
            }
            if !nas {
                if let Some(nx) = nx {
                    if nx.typ == U_C && nx.role == R_ONSET {
                        if nx.c == DG_NH {
                            nas = true;
                        }
                        /* cama, tema; número, único, tímido (í/ú agudos também) */
                        else if stressed
                            && (uk.acc != A_ACUTE || v == ch(b'i') || v == ch(b'u'))
                            && (nx.c == ch(b'm') || nx.c == ch(b'n'))
                        {
                            nas = true;
                        }
                    }
                }
            }
            let final_syl = uk.syl == ns_i - 1;
            let posttonic = uk.syl > st;
            /* vogal no fim da palavra, ou só com -s depois: leite, cidades, bolo
               (não em líder, nível, Vítor, bíceps) */
            let word_final = k + 1 == nu || (k + 2 == nu && is_cons(&u[k + 1], ch(b's')));

            /* janela, escola: -ela/-ola tônicos costumam ser abertos */
            let mut open_heur = false;
            if stressed
                && uk.acc == A_NONE
                && (v == ch(b'e') || v == ch(b'o'))
                && uk.syl == ns_i - 2
                && k + 2 < nu
                && is_cons(&u[k + 1], ch(b'l'))
                && u[k + 2].typ == U_V
                && u[k + 2].c == ch(b'a')
                && (k + 3 == nu || (k + 4 == nu && is_cons(&u[k + 3], ch(b's'))))
            {
                open_heur = true;
            }
            /* papel, hotel, sol, farol: -el/-ol tônico final é aberto */
            if stressed && uk.acc == A_NONE && (v == ch(b'e') || v == ch(b'o')) && final_syl && k + 2 == nu && is_cons(&u[k + 1], ch(b'l')) {
                open_heur = true;
            }
            /* tabela de vogais (palavra ou terminação) tem a palavra final */
            if stressed && uk.acc == A_NONE && (v == ch(b'e') || v == ch(b'o')) {
                let q = vowel_quality(d, word, &cps, uk.pos);
                if q >= 0 {
                    open_heur = q != 0;
                }
            }

            /* família, série, área, mágoa: átona pós-tônica + vogal final vira semivogal */
            if !nas && posttonic && uk.acc == A_NONE {
                if let Some(nx) = nx {
                    if nx.typ == U_V && nx.role == R_NUC && nx.syl == ns_i - 1 {
                        let front = v == ch(b'i') || v == ch(b'e');
                        pv_push(out, if front { b"j" } else { b"w" }, 0);
                        last_nasal = false;
                        continue;
                    }
                }
            }

            /* também, alguém, armazém: m/n em coda nasaliza mesmo com acento agudo */
            if coda_nas >= 0 && (v == ch(b'e') || v == ch(b'o')) {
                pv_push(out, if v == ch(b'e') { b"e~" } else { b"o~" }, stressed as i32);
                if v == ch(b'e') && final_syl && j == k + 1 {
                    pv_push(out, b"j~", 0);
                }
                /* bom, som, marrom: [õʊ̃], como o [ẽɪ̃] de bem */
                if v == ch(b'o') && final_syl && j == k + 1 {
                    pv_push(out, b"w~", 0);
                }
                last_nasal = true;
                continue;
            }
            let mut ph: &[u8] = b"a";
            if v == ch(b'a') {
                ph = if nas {
                    b"a~"
                } else if posttonic {
                    b"6"
                } else {
                    b"a"
                };
            } else if v == ch(b'e') {
                ph = if uk.acc == A_ACUTE {
                    b"E"
                } else if nas {
                    b"e~"
                } else if uk.acc == A_CIRC {
                    b"e"
                } else if !stressed && final_syl && word_final {
                    b"i"
                } else if !stressed
                    && k == 0
                    && nx.map_or(false, |nx| nx.typ == U_C && nx.role == R_CODA && (nx.c == ch(b's') || nx.c == ch(b'x')))
                {
                    b"i"
                }
                /* exame, exemplo, existir: ex- átono inicial soa iz- */
                else if !stressed && k == 0 && nx.map_or(false, |nx| nx.typ == U_C && nx.c == ch(b'x')) {
                    b"i"
                } else if open_heur {
                    b"E"
                } else {
                    b"e"
                };
            } else if v == ch(b'o') {
                ph = if uk.acc == A_ACUTE {
                    b"O"
                } else if nas {
                    b"o~"
                } else if uk.acc == A_CIRC {
                    b"o"
                } else if !stressed && final_syl && word_final {
                    b"u"
                } else if open_heur {
                    b"O"
                } else {
                    b"o"
                };
            } else if v == ch(b'i') {
                ph = if nas { b"i~" } else { b"i" };
            } else if v == ch(b'u') {
                ph = if nas { b"u~" } else { b"u" };
            }
            pv_push(out, ph, stressed as i32);

            /* -em/-ens -> [ẽj̃], -am -> [ɐ̃w̃] */
            if nas && final_syl && coda_nas >= 0 && uk.acc != A_TILDE && j == k + 1 {
                if v == ch(b'e') {
                    pv_push(out, b"j~", 0);
                } else if v == ch(b'a') && u[coda_nas as usize].c == ch(b'm') {
                    pv_push(out, b"w~", 0);
                }
            }
            last_nasal = nas;
            continue;
        }

        if uk.typ == U_V {
            /* semivogal */
            let front = uk.c == ch(b'i') || uk.c == ch(b'e');
            pv_push(
                out,
                if front {
                    if last_nasal {
                        b"j~"
                    } else {
                        b"j"
                    }
                } else if last_nasal {
                    b"w~"
                } else {
                    b"w"
                },
                0,
            );
            continue;
        }

        /* consoantes */
        let coda = uk.role == R_CODA;
        let c = uk.c;
        match c {
            DG_CH => pv_push(out, b"S", 0),
            DG_TCH => pv_push(out, b"tS", 0),
            DG_DJ => pv_push(out, b"dZ", 0),
            DG_LH => pv_push(out, b"L", 0),
            DG_NH => pv_push(out, b"J", 0),
            DG_QK => pv_push(out, b"k", 0),
            DG_GG => pv_push(out, b"g", 0),
            DG_QKW => {
                pv_push(out, b"k", 0);
                pv_push(out, b"w", 0);
            }
            DG_GGW => {
                pv_push(out, b"g", 0);
                pv_push(out, b"w", 0);
            }
            0x62 => pv_push(out, b"b", 0),
            0x64 => pv_push(out, b"d", 0),
            0x66 => pv_push(out, b"f", 0),
            0x6B => pv_push(out, b"k", 0),
            0x70 => pv_push(out, b"p", 0),
            0x74 => pv_push(out, b"t", 0),
            0x76 => pv_push(out, b"v", 0),
            0x71 => pv_push(out, b"k", 0),
            0x6A => pv_push(out, b"Z", 0),
            0x77 => pv_push(out, b"w", 0),
            0x79 => pv_push(out, b"j", 0), /* y antes de vogal: Yasmin, Yuri */
            0xE7 => pv_push(out, b"s", 0),
            0x63 => pv_push(out, if !coda && front_vowel(&u, k + 1) { b"s" } else { b"k" }, 0),
            0x67 => pv_push(out, if front_vowel(&u, k + 1) { b"Z" } else { b"g" }, 0),
            0x6C => pv_push(out, if coda { b"w" } else { b"l" }, 0),
            0x6D | 0x6E => {
                if !coda && !u[k].absorbed {
                    pv_push(out, if c == ch(b'm') { b"m" } else { b"n" }, 0);
                }
            }
            0x72 => {
                if coda {
                    if !nx.map_or(false, |nx| is_cons(&nx, ch(b'r'))) {
                        pv_push(out, CODA_R, 0);
                    }
                } else if k == 0 {
                    pv_push(out, b"R", 0);
                } else {
                    let pv = pv.unwrap();
                    if pv.typ == U_C && pv.role == R_CODA {
                        pv_push(out, b"R", 0);
                    } else {
                        pv_push(out, b"r", 0);
                    }
                }
            }
            0x73 => {
                if coda {
                    if !nx.map_or(false, |nx| is_cons(&nx, ch(b's')) || soft_c(&u, k + 1)) {
                        pv_push(out, b"s", 0);
                    }
                } else if k >= 4 && u[k - 1].c == ch(b'n') && u[k - 2].c == ch(b'a') && u[k - 3].c == ch(b'r') && u[k - 4].c == ch(b't') {
                    pv_push(out, b"z", 0); /* trans- + vogal: trânsito, transeunte, transação */
                } else if k == 0 || pv.unwrap().typ == U_C {
                    pv_push(out, b"s", 0);
                } else {
                    pv_push(out, b"z", 0);
                }
            }
            0x78 => {
                if k == 0 {
                    pv_push(out, b"S", 0);
                } else if coda {
                    if k == nu - 1 {
                        pv_push(out, b"k", 0);
                        pv_push(out, b"s", 0);
                    } else if !soft_c(&u, k + 1) {
                        pv_push(out, b"s", 0);
                    }
                } else {
                    let pv = pv.unwrap();
                    if x_class(&u, k) == 2 {
                        pv_push(out, b"s", 0);
                    } else if x_class(&u, k) == 3 {
                        pv_push(out, b"z", 0);
                    } else if pv.typ == U_V && pv.role == R_GLIDE {
                        pv_push(out, b"S", 0);
                    } else if pv.typ == U_C && pv.c == ch(b'n') {
                        pv_push(out, b"S", 0);
                    } else if k == 1 && u[0].typ == U_V && u[0].c == ch(b'e') {
                        pv_push(out, b"z", 0);
                    } else if x_class(&u, k) == 1 {
                        pv_push(out, b"k", 0);
                        pv_push(out, b"s", 0);
                    } else {
                        pv_push(out, b"S", 0);
                    }
                }
            }
            0x7A => pv_push(out, if coda { b"s" } else { b"z" }, 0),
            _ => {}
        }
    }

    if out.len() > start {
        out[start].wstart = 1;
    }
}

/* Regras que olham além da palavra: palatalização e vozeamento do s. */
fn voiced_cons(d: &RoseData, s: &[u8]) -> bool {
    let i = ph_find(d, s);
    if i < 0 {
        return false;
    }
    let p = &d.ph[i as usize];
    if p.cls == PC_VOWEL || p.cls == PC_NVOWEL || p.cls == PC_GLIDE || p.cls == PC_PAUSE {
        return false;
    }
    p.voiced != 0 || p.cls == PC_RHOTIC
}

fn vowelish(d: &RoseData, s: &[u8]) -> bool {
    let i = ph_find(d, s);
    i >= 0 && (d.ph[i as usize].cls == PC_VOWEL || d.ph[i as usize].cls == PC_NVOWEL)
}

fn ph_cls(d: &RoseData, s: &[u8]) -> i32 {
    let i = ph_find(d, s);
    if i >= 0 {
        d.ph[i as usize].cls
    } else {
        -1
    }
}

fn copy_ph(o: &mut PhVec, x: &Ph) {
    pv_push(o, x.s.b(), x.stress as i32);
    let l = o.len() - 1;
    o[l].wstart = x.wstart;
    o[l].tag = x.tag;
}

/// Vogal nasal antes de oclusiva ganha um murmúrio nasal do mesmo ponto
/// de articulação: tempo [tẽmpu], conta [kõntɐ], cinco [sĩŋku].
fn nasal_coda(d: &RoseData, p: &mut PhVec) {
    if ph_find(d, b"N") < 0 {
        return;
    }
    let mut o: PhVec = Vec::with_capacity(p.len() + 8);
    let n = p.len();
    for i in 0..n {
        copy_ph(&mut o, &p[i]);
        if ph_cls(d, p[i].s.b()) != PC_NVOWEL {
            continue;
        }
        /* "um", "algum", "jardim", "sim" no fim da palavra: murmúrio velar curto; também em uns, alguns, comuns */
        let sfin = i + 1 < n
            && p[i + 1].wstart == 0
            && strchr(b"szS", p[i + 1].s.at(0))
            && p[i + 1].s.at(1) == 0
            && (i + 2 >= n || p[i + 2].wstart != 0);
        if (p[i].s.is(b"u~") || p[i].s.is(b"i~")) && (i + 1 >= n || p[i + 1].wstart != 0 || sfin) {
            let nc = if i + 1 < n && !sfin { ph_cls(d, p[i + 1].s.b()) } else { -1 };
            if nc != PC_VOWEL && nc != PC_NVOWEL && nc != PC_GLIDE && nc != PC_STOP && nc != PC_AFFRICATE && nc != PC_NASAL {
                pv_push(&mut o, b"N", 0);
                let l = o.len() - 1;
                o[l].tag = p[i].tag & !TAG_CUE;
                continue;
            }
        }
        if i + 1 >= n {
            continue;
        }
        let nx = p[i + 1].s.b();
        let c = ph_cls(d, nx);
        if c != PC_STOP && c != PC_AFFRICATE {
            continue;
        }
        let m: &[u8] = if nx == b"p" || nx == b"b" {
            b"m"
        } else if nx == b"k" || nx == b"g" {
            b"N"
        } else {
            b"n"
        };
        pv_push(&mut o, m, 0);
        let l = o.len() - 1;
        o[l].tag = p[i].tag & !TAG_CUE;
    }
    *p = o;
}

/// Vogal de apoio: o brasileiro não junta oclusiva (ou f/v) com outra
/// consoante, nem termina palavra nela.
fn epenthesis(d: &RoseData, p: &mut PhVec) {
    if ph_find(d, b"I") < 0 {
        return;
    }
    let mut o: PhVec = Vec::with_capacity(p.len() + 8);
    let n = p.len();
    for i in 0..n {
        copy_ph(&mut o, &p[i]);
        let a = p[i].s.b();
        let ca = ph_cls(d, a);
        let stopish = ca == PC_STOP || a == b"f" || a == b"v";
        if !stopish {
            continue;
        }
        let word_end = i + 1 >= n || p[i + 1].wstart != 0;
        let mut need = false;
        if word_end {
            need = ca == PC_STOP && p[i].wstart == 0;
        } else {
            let b = p[i + 1].s.b();
            let cb = ph_cls(d, b);
            if cb == PC_STOP || cb == PC_AFFRICATE || cb == PC_FRICATIVE || cb == PC_NASAL {
                need = true;
            } else if cb == PC_LIQUID && b == b"l" && (a == b"t" || a == b"d") {
                need = true; /* atleta, Atlântico */
            }
        }
        if need {
            pv_push(&mut o, b"I", 0);
            let l = o.len() - 1;
            o[l].tag = p[i].tag & !TAG_CUE;
        }
    }
    *p = o;
}

/// Junção de vogais entre palavras (dentro da mesma frase).
fn sandhi(d: &RoseData, p: &mut PhVec) {
    let mut o: PhVec = Vec::with_capacity(p.len());
    let n = p.len();
    for i in 0..n {
        let mut a = p[i];
        let last = i + 1 < n && p[i + 1].wstart != 0;
        if last && a.stress == 0 {
            let b = p[i + 1].s.b();
            let bv = vowelish(d, b);
            let b0 = b.first().copied().unwrap_or(0);
            /* palavra seguinte de uma vogal só (e, o): esse e aquele fica claro */
            let nx1 = i + 2 >= n || p[i + 2].wstart != 0;
            if bv && (a.s.is(b"i") || a.s.is(b"I")) {
                if b0 == b'i' {
                    if a.wstart == 0 && !nx1 {
                        continue; /* esse e aquele: fica */
                    }
                } else {
                    a.s.set(b"j");
                }
            } else if bv && a.s.is(b"u") {
                if b0 == b'u' {
                    if a.wstart == 0 && !nx1 {
                        continue;
                    }
                } else {
                    a.s.set(b"w");
                }
            }
        }
        copy_ph(&mut o, &a);
    }
    *p = o;
}

/// Hiato com e/o átono dentro da palavra: teatro [tʃiˈatɾu], voar [vuˈaʁ].
fn hiatus(d: &RoseData, p: &mut PhVec) {
    let n = p.len();
    let mut i = 0;
    while i + 1 < n {
        let b = p[i + 1];
        if p[i].stress != 0 || b.wstart != 0 || !vowelish(d, b.s.b()) {
            i += 1;
            continue;
        }
        /* conteúdo, reúne: antes de ú/í tônico o e fica e */
        if b.stress != 0 && (b.s.at(0) == b'u' || b.s.at(0) == b'i') {
            i += 1;
            continue;
        }
        if p[i].s.is(b"e") {
            p[i].s.set(b"i");
        } else if p[i].s.is(b"o") {
            p[i].s.set(b"u");
        }
        i += 1;
    }
}

/* Palavras de grafia igual cuja vogal tônica muda com a classe (homografos.txt). */
const VERB_CUES: &[&str] = &[
    "eu", "não", "me", "te", "se", "lhe", "nos", "já", "ainda", "nunca", "sempre", "também", "só", "que", "quando",
    "se", "para",
];
const NOUN_CUES: &[&str] = &[
    "o", "a", "os", "as", "um", "uma", "uns", "umas", "meu", "minha", "teu", "tua", "seu", "sua", "nosso", "nossa",
    "este", "esta", "esse", "essa", "aquele", "aquela", "do", "da", "no", "na", "pelo", "pela", "ao", "à", "num",
    "numa", "bom", "boa", "mau", "novo", "nova", "outro", "outra", "mesmo", "cada", "qualquer", "sem", "com", "de",
    "bem", "mais", "muito", "pouco", "maior", "melhor", "pior", "primeiro", "último",
];

pub fn g2p_word_ctx(d: &RoseData, word: &[u8], prev: Option<&[u8]>, out: &mut PhVec) {
    /* hangul: U+AC00..U+D7A3 começa com EA..ED em UTF-8 */
    if word.len() >= 3 && (0xEA..=0xED).contains(&word[0]) && utf8_to_cps(word).first().map_or(false, |&c| crate::ko::is_syl(c)) {
        crate::ko::ko_word(d, word, out);
        return;
    }
    if d.lang == LANG_EN {
        crate::g2p_en::g2p_en_word(d, word, out);
        return;
    }
    let start = out.len();
    g2p_word(d, word, out);
    let prev = match prev {
        Some(p) if !p.is_empty() && !d.hg.is_empty() => p,
        _ => return,
    };
    let v = match kv_find(&d.hg, word) {
        Some(v) => v,
        None => return,
    };
    let verb = in_list(Some(prev), VERB_CUES);
    let noun = in_list(Some(prev), NOUN_CUES);
    if verb == noun {
        return;
    }
    let mut sc = Scan::new(v);
    let (vq, nq) = match (sc.s(7), sc.s(7)) {
        (Some(a), Some(b)) => (a, b),
        _ => return,
    };
    let q = if verb { vq } else { nq };
    for i in start..out.len() {
        let x = &mut out[i];
        if x.stress != 0 && strchr(b"eEoO", x.s.at(0)) && x.s.at(1) == 0 {
            x.s.set(q);
            break;
        }
    }
}

pub fn g2p_postlex(d: &RoseData, p: &mut PhVec) {
    /* trechos em coreano (TAG_KO) ficam como ko.rs fez, e as estrangeiras (TAG_LIT) como a
       tabela diz; o resto passa pelas regras */
    const LIT: u8 = TAG_KO | TAG_LIT;
    if p.iter().any(|x| x.tag & LIT != 0) {
        let mut o: PhVec = Vec::with_capacity(p.len() + 8);
        let mut i = 0;
        while i < p.len() {
            let ko = p[i].tag & LIT != 0;
            let mut j = i;
            while j < p.len() && (p[j].tag & LIT != 0) == ko {
                j += 1;
            }
            let mut seg: PhVec = p[i..j].to_vec();
            if !ko {
                g2p_postlex(d, &mut seg);
            }
            o.extend(seg);
            i = j;
        }
        *p = o;
        return;
    }
    if d.lang == LANG_EN {
        crate::g2p_en::g2p_en_postlex(d, p);
        return;
    }
    nasal_coda(d, p);
    hiatus(d, p);
    epenthesis(d, p);
    let n = p.len();
    let mut i = 0;
    while i + 1 < n {
        let b = p[i + 1];
        /* tia, tinta, e também prédio/pátio, onde o i átono virou semivogal */
        if b.wstart == 0 && (b.s.is(b"i") || b.s.is(b"i~") || b.s.is(b"j") || b.s.is(b"I")) {
            if p[i].s.is(b"t") {
                p[i].s.set(b"tS");
            } else if p[i].s.is(b"d") {
                p[i].s.set(b"dZ");
            }
        }
        /* "quer amar": erre de fim de palavra antes de vogal vira tepe */
        if p[i].s.is(b"R") && b.wstart != 0 && vowelish(d, b.s.b()) {
            p[i].s.set(b"r");
        }
        if p[i].s.is(b"s") {
            if voiced_cons(d, b.s.b()) {
                p[i].s.set(b"z");
            } else if b.wstart != 0 && vowelish(d, b.s.b()) {
                p[i].s.set(b"z");
            }
        }
        i += 1;
    }
    sandhi(d, p);
}
