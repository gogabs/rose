//! Coreano: hangul direto para fonemas, com as regras de pronúncia do coreano
//! padrão (Seul), em vez de passar pela leitura do português.
//!
//! Cada sílaba vira início + vogal + final (jamo). Entre sílabas valem as
//! regras do coreano: ligação (o final passa para a sílaba seguinte que começa
//! com ㅇ mudo), ㅎ que aspira ou some, os sete finais possíveis, nasalização
//! (국물 [궁물]), ㄹ que vira ㄴ ou dobra (신라 [실라]), tensão depois de final
//! obstruinte (학교 [학꾜]) e palatalização (같이 [가치]).
//!
//! Consoantes: as brandas (ㄱ ㄷ ㅂ ㅈ) têm sopro médio no começo da palavra e
//! ficam sonoras entre sons sonoros; as tensas (ㄲ ㄸ ㅃ ㅉ ㅆ) não têm sopro e
//! têm oclusão longa; as aspiradas (ㅋ ㅌ ㅍ ㅊ) têm sopro forte. Finais de
//! oclusiva não soltam o ar. Vogais próprias: ㅡ [ɯ] e ㅓ [ʌ].

use crate::data::{ph_find, RoseData};
use crate::util::*;

pub fn is_syl(c: u32) -> bool {
    (0xAC00..=0xD7A3).contains(&c)
}

/* consoantes na ordem dos iniciais do Unicode */
const G: u8 = 0;
const GG: u8 = 1;
const N: u8 = 2;
const D: u8 = 3;
const DD: u8 = 4;
const R: u8 = 5;
const M: u8 = 6;
const B: u8 = 7;
const BB: u8 = 8;
const S: u8 = 9;
const SS: u8 = 10;
const NG: u8 = 11; /* ㅇ: mudo no começo, [ŋ] no fim */
const J: u8 = 12;
const JJ: u8 = 13;
const CH: u8 = 14;
const K: u8 = 15;
const T: u8 = 16;
const P: u8 = 17;
const H: u8 = 18;

/* finais (índice T do Unicode) em consoantes */
const FIN: [&[u8]; 28] = [
    &[],
    &[G],
    &[GG],
    &[G, S],
    &[N],
    &[N, J],
    &[N, H],
    &[D],
    &[R],
    &[R, G],
    &[R, M],
    &[R, B],
    &[R, S],
    &[R, T],
    &[R, P],
    &[R, H],
    &[M],
    &[B],
    &[B, S],
    &[S],
    &[SS],
    &[NG],
    &[J],
    &[CH],
    &[K],
    &[T],
    &[P],
    &[H],
];

#[derive(Clone)]
struct Syl {
    on: u8,
    v: u8,
    co: Vec<u8>,
}

fn obstruent(c: u8) -> bool {
    !matches!(c, N | R | M | NG)
}

/// final neutralizado: um dos sete sons [k n t l m p ŋ]
fn neutral(co: &[u8], next_on: Option<u8>) -> Option<u8> {
    match co {
        [] => None,
        [c] => Some(match *c {
            G | GG | K => K,
            D | T | S | SS | J | CH | H => T,
            B | P => P,
            x => x,
        }),
        [R, G] => Some(if next_on == Some(G) { R } else { K }), /* 읽고 [일꼬], 닭 [닥] */
        [R, M] => Some(M),
        [R, P] => Some(P),
        [R, _] => Some(R),
        [B, S] => Some(P),
        [G, S] => Some(K),
        [N, _] => Some(N),
        [a, ..] => Some(*a),
    }
}

fn aspirate(c: u8) -> u8 {
    match c {
        G | GG | K => K,
        D | DD | T | S | SS => T,
        B | BB | P => P,
        J | JJ | CH => CH,
        x => x,
    }
}

fn tense(c: u8) -> u8 {
    match c {
        G => GG,
        D => DD,
        B => BB,
        S => SS,
        J => JJ,
        x => x,
    }
}

/// vogal que começa com i/y ou é ㅣ/ㅟ: ㅅ vira [ɕ] (aqui [ʃ])
fn front_i(v: u8) -> bool {
    matches!(v, 2 | 3 | 6 | 7 | 12 | 16 | 17 | 20)
}

fn push(d: &RoseData, out: &mut PhVec, s: &[u8], alt: &[u8]) {
    let s = if ph_find(d, s) >= 0 { s } else { alt };
    pv_push(out, s, 0);
    let l = out.len() - 1;
    out[l].tag = TAG_KO;
}

fn vowel(d: &RoseData, out: &mut PhVec, v: u8, onset_cons: bool) -> usize {
    let (gl, nu): (&[u8], &[u8]) = match v {
        0 => (b"", b"a"),
        1 => (b"", b"E"),
        2 => (b"j", b"a"),
        3 => (b"j", b"E"),
        4 => (b"", b"V"),
        5 => (b"", b"e"),
        6 => (b"j", b"V"),
        7 => (b"j", b"e"),
        8 => (b"", b"o"),
        9 => (b"w", b"a"),
        10 => (b"w", b"E"),
        11 => (b"w", b"e"),
        12 => (b"j", b"o"),
        13 => (b"", b"u"),
        14 => (b"w", b"V"),
        15 => (b"w", b"e"),
        16 => (b"w", b"i"),
        17 => (b"j", b"u"),
        18 => (b"", b"M"),
        19 => {
            if onset_cons {
                (b"", b"i") /* 희 [히] */
            } else {
                (b"", b"M") /* 의 [ɰi]: ㅡ + i */
            }
        }
        _ => (b"", b"i"),
    };
    if !gl.is_empty() {
        push(d, out, gl, gl);
    }
    push(d, out, nu, if nu == b"M" { b"I" } else if nu == b"V" { b"O" } else { nu });
    let at = out.len() - 1;
    if v == 19 && !onset_cons {
        push(d, out, b"j", b"j");
    }
    at
}

pub fn ko_word(d: &RoseData, word: &[u8], out: &mut PhVec) {
    let cps = utf8_to_cps(word);
    let mut sy: Vec<Syl> = cps
        .iter()
        .filter(|&&c| is_syl(c))
        .map(|&c| {
            let s = (c - 0xAC00) as usize;
            Syl { on: (s / 588) as u8, v: ((s % 588) / 28) as u8, co: FIN[s % 28].to_vec() }
        })
        .collect();
    let n = sy.len();
    if n == 0 {
        return;
    }

    /* ---- regras entre sílabas ---- */
    for i in 0..n.saturating_sub(1) {
        let j = i + 1;
        /* ㅎ final */
        if sy[i].co.last() == Some(&H) {
            let o = sy[j].on;
            sy[i].co.pop();
            match o {
                G | D | J => sy[j].on = aspirate(o), /* 좋다 [조타] */
                S => sy[j].on = SS,                   /* 좋소 [조쏘] */
                N => sy[i].co.push(N),                /* 놓는 [논는] */
                _ => {}                               /* 좋아 [조아]: some */
            }
        }
        /* obstruinte + ㅎ: aspirada (축하 [추카], 맞히다 [마치다]) */
        if sy[j].on == H {
            if let Some(&c) = sy[i].co.last() {
                if obstruent(c) && c != H {
                    sy[i].co.pop();
                    sy[j].on = aspirate(c);
                }
                /* depois de nasal ou ㄹ o ㅎ fica (fala cuidada: 전화, 은행) */
            }
        }
        /* ligação: o final passa para a sílaba que começa com ㅇ mudo */
        if sy[j].on == NG {
            if let Some(&c) = sy[i].co.last() {
                if c != NG {
                    sy[i].co.pop();
                    /* palatalização: 굳이 [구지], 같이 [가치] */
                    sy[j].on = match (c, sy[j].v) {
                        (D, 20) => J,
                        (T, 20) => CH,
                        _ => c,
                    };
                    continue;
                }
            }
        }
        /* final neutralizado e assimilação com o começo seguinte */
        let nx = sy[j].on;
        let mut c = match neutral(&sy[i].co, Some(nx)) {
            Some(c) => c,
            None => continue,
        };
        let mut o = nx;
        if o == R && matches!(c, M | NG | K | P | T) {
            o = N; /* 심리 [심니], 국력 [궁녁] */
        }
        if matches!(c, K | T | P) && matches!(o, N | M) {
            c = match c {
                K => NG,
                T => N,
                _ => M,
            }; /* 국물 [궁물], 밥맛 [밤맛] */
        }
        if c == N && o == R {
            c = R; /* 신라 [실라] */
        }
        if c == R && o == N {
            o = R; /* 설날 [설랄] */
        }
        if matches!(c, K | T | P) || sy[i].co == [R, G] {
            o = tense(o); /* 학교 [학꾜], 국밥 [국빱], 읽고 [일꼬] */
        }
        sy[i].co = vec![c];
        sy[j].on = o;
    }
    if let Some(c) = neutral(&sy[n - 1].co, None) {
        sy[n - 1].co = vec![c];
    }

    /* ---- fonemas ---- */
    let start = out.len();
    let mut voiced_before = false;
    let mut last_vowel = 0;
    for (i, s) in sy.iter().enumerate() {
        let first = i == 0;
        let fi = front_i(s.v);
        let on: &[u8] = match s.on {
            G => {
                if first {
                    b"k_h"
                } else if voiced_before {
                    b"g"
                } else {
                    b"k"
                }
            }
            D => {
                if first {
                    b"t_h"
                } else if voiced_before {
                    b"d"
                } else {
                    b"t"
                }
            }
            B => {
                if first {
                    b"p_h"
                } else if voiced_before {
                    b"b"
                } else {
                    b"p"
                }
            }
            J => {
                if voiced_before && !first {
                    b"dZ"
                } else {
                    b"tS"
                }
            }
            GG => b"k_>",
            DD => b"t_>",
            BB => b"p_>",
            JJ => b"tS_>",
            SS => {
                if fi {
                    b"S"
                } else {
                    b"s_>"
                }
            }
            S => {
                if fi {
                    b"S"
                } else {
                    b"s"
                }
            }
            K => b"k_hh",
            T => b"t_hh",
            P => b"p_hh",
            CH => b"tS_hh",
            H => b"h",
            N => b"n",
            M => b"m",
            R => {
                if i > 0 && sy[i - 1].co.last() == Some(&R) {
                    b"l" /* ㄹㄹ: [l] longo */
                } else {
                    b"r"
                }
            }
            _ => b"",
        };
        if !on.is_empty() {
            let alt: &[u8] = match on {
                b"k_h" | b"k_hh" | b"k_>" => b"k",
                b"t_h" | b"t_hh" | b"t_>" => b"t",
                b"p_h" | b"p_hh" | b"p_>" => b"p",
                b"tS_hh" | b"tS_>" => b"tS",
                b"s_>" => b"s",
                b"h" => b"R",
                x => x,
            };
            push(d, out, on, alt);
        }
        last_vowel = vowel(d, out, s.v, !on.is_empty());
        voiced_before = true;
        if let Some(c) = neutral(&s.co, None) {
            let (ph, alt): (&[u8], &[u8]) = match c {
                K => (b"k_}", b"k"),
                T => (b"t_}", b"t"),
                P => (b"p_}", b"p"),
                N => (b"n", b"n"),
                M => (b"m", b"m"),
                NG => (b"N", b"n"),
                _ => (b"l", b"l"),
            };
            push(d, out, ph, alt);
            voiced_before = !matches!(c, K | T | P);
        }
    }
    /* sem acento de palavra: a frase sobe no fim (Seul); o Rose marca a última sílaba */
    out[last_vowel].stress = 1;
    out[start].wstart = 1;
}
