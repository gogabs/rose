//! Grafema -> fonema do inglês americano.
//!
//! 1. léxico próprio (lexicon.txt) e formas átonas (fraco.txt), em ARPAbet
//! 2. CMUdict (cmudict.txt): ~126 mil palavras, ARPAbet com tônica
//! 3. palavra derivada de uma do dicionário: -s, -es, -ed, -ing, -er, -ly...,
//!    ou composta de duas (screen + reader)
//! 4. regras de letra para som no estilo NRL (Elovitz et al., 1976), com
//!    tônica por terminação e peso silábico, e redução das átonas
//!
//! Depois, regras de frase (g2p_en_postlex): t/d batido (water), oclusivas
//! aspiradas (pin x spin), l escuro (feel), "the" antes de vogal.

use crate::data::*;
use crate::util::*;

/* ---------------------------------------------------------------- ARPAbet */

const AMAP: &[(&str, &str, Option<&str>)] = &[
    ("AA", "A", None),
    ("AE", "{", None),
    ("AH", "V", None),
    ("AO", "O", None),
    ("AW", "a", Some("W")),
    ("AY", "a", Some("Y")),
    ("EH", "E", None),
    ("ER", "3", None),
    ("EY", "e", Some("Y")),
    ("IH", "I", None),
    ("IY", "i", None),
    ("OW", "o", Some("W")),
    ("OY", "O", Some("Y")),
    ("UH", "U", None),
    ("UW", "u", None),
    ("B", "b", None),
    ("CH", "tS", None),
    ("D", "d", None),
    ("DH", "D", None),
    ("F", "f", None),
    ("G", "g", None),
    ("HH", "h", None),
    ("JH", "dZ", None),
    ("K", "k", None),
    ("L", "l", None),
    ("M", "m", None),
    ("N", "n", None),
    ("NG", "N", None),
    ("P", "p", None),
    ("R", "r", None),
    ("S", "s", None),
    ("SH", "S", None),
    ("T", "t", None),
    ("TH", "T", None),
    ("V", "v", None),
    ("W", "w", None),
    ("Y", "j", None),
    ("Z", "z", None),
    ("ZH", "Z", None),
];

/// "HH AH0 L OW1" -> h @ l 'o W. Devolve quantos fonemas entraram.
fn push_arpa(v: &[u8], out: &mut PhVec) -> usize {
    let v = cstr(v);
    let n0 = out.len();
    let mut p = 0;
    let len = v.len();
    while p < len {
        while p < len && v[p] == b' ' {
            p += 1;
        }
        if p >= len {
            break;
        }
        let a0 = p;
        while p < len && v[p] != b' ' && p - a0 < 7 {
            p += 1;
        }
        let mut t: &[u8] = &v[a0..p];
        while p < len && v[p] != b' ' {
            p += 1;
        }
        let mut st: i32 = -1;
        if let Some(&l) = t.last() {
            if (b'0'..=b'2').contains(&l) {
                st = (l - b'0') as i32;
                t = &t[..t.len() - 1];
            }
        }
        for (arpa, a, b) in AMAP.iter() {
            if t != arpa.as_bytes() {
                continue;
            }
            let mut a = a.as_bytes();
            if st == 0 && t == b"AH" {
                a = b"@"; /* átono: schwa */
            }
            pv_push(out, a, if st > 0 { st } else { 0 });
            if let Some(b) = b {
                pv_push(out, b.as_bytes(), 0);
            }
            break;
        }
    }
    out.len() - n0
}

/* ---------------------------------------------------------------- utilidades */

fn is_vow_sym(s: &[u8]) -> bool {
    s.len() == 1 && strchr(b"iIeE{AOoUuV@3a", s[0])
}

fn is_vletter(c: u8) -> bool {
    c == b'a' || c == b'e' || c == b'i' || c == b'o' || c == b'u'
}

fn voiceless_sym(s: &[u8]) -> bool {
    s == b"p" || s == b"t" || s == b"k" || s == b"f" || s == b"T"
}

fn sibilant_sym(s: &[u8]) -> bool {
    s == b"s" || s == b"z" || s == b"S" || s == b"Z" || s == b"tS" || s == b"dZ"
}

/// palavra em minúsculas, só a-z e apóstrofo (acentos caem: café -> cafe)
fn fold_ascii(w: &[u8], max: usize) -> Vec<u8> {
    let c = utf8_to_cps(cstr(w));
    let mut o = Vec::new();
    for &cc in c.iter() {
        if o.len() >= max - 1 {
            break;
        }
        let x = uc_lower(cc);
        let ch: u8 = if (b'a' as u32..=b'z' as u32).contains(&x) {
            x as u8
        } else if x == b'\'' as u32 || x == 0x2019 {
            b'\''
        } else if (0xE0..=0xE5).contains(&x) {
            b'a'
        } else if x == 0xE7 {
            b'c'
        } else if (0xE8..=0xEB).contains(&x) {
            b'e'
        } else if (0xEC..=0xEF).contains(&x) {
            b'i'
        } else if x == 0xF1 {
            b'n'
        } else if (0xF2..=0xF6).contains(&x) || x == 0xF8 {
            b'o'
        } else if (0xF9..=0xFC).contains(&x) {
            b'u'
        } else if x == 0xFD || x == 0xFF {
            b'y'
        } else {
            0
        };
        if ch != 0 {
            o.push(ch);
        }
    }
    o
}

fn lookup<'a>(d: &'a RoseData, w: &[u8]) -> Option<&'a [u8]> {
    kv_find(&d.lex, w).or_else(|| kv_find(&d.dict, w))
}

/* ---------------------------------------------------------------- derivadas */

fn last_sym(p: &PhVec, from: usize) -> S8 {
    if p.len() > from {
        p[p.len() - 1].s
    } else {
        S8::default()
    }
}

/// base + sufixo; base pode ganhar "e" (liked -> like) ou perder consoante
/// dobrada (running -> run). Devolve true se achou.
fn with_base(d: &RoseData, w: &[u8], cut: usize, out: &mut PhVec) -> bool {
    let n = w.len() as i64 - cut as i64;
    if !(2..=60).contains(&n) {
        return false;
    }
    let n = n as usize;
    let mut b: Vec<u8> = w[..n].to_vec();
    let mut v = lookup(d, &b);
    if v.is_none() && n >= 3 && b[n - 1] == b[n - 2] && !is_vletter(b[n - 1]) {
        v = lookup(d, &b[..n - 1]);
    }
    if v.is_none() {
        b.push(b'e');
        v = lookup(d, &b);
        b.truncate(n);
    }
    if v.is_none() && n >= 2 && b[n - 1] == b'i' {
        /* happily, cried */
        b[n - 1] = b'y';
        v = lookup(d, &b);
    }
    match v {
        None => false,
        Some(v) => {
            push_arpa(v, out);
            true
        }
    }
}

fn push_s_suffix(out: &mut PhVec, l: &S8) {
    if sibilant_sym(l.b()) {
        pv_push(out, b"I", 0);
        pv_push(out, b"z", 0);
    } else {
        pv_push(out, if voiceless_sym(l.b()) { b"s" } else { b"z" }, 0);
    }
}

const SUF: &[(&str, &str)] = &[
    ("ings", "IH0 NG Z"),
    ("ing", "IH0 NG"),
    ("ers", "ER0 Z"),
    ("er", "ER0"),
    ("est", "AH0 S T"),
    ("ly", "L IY0"),
    ("ness", "N AH0 S"),
    ("ments", "M AH0 N T S"),
    ("ment", "M AH0 N T"),
    ("ful", "F AH0 L"),
    ("less", "L AH0 S"),
    ("able", "AH0 B AH0 L"),
    ("ity", "AH0 T IY0"),
    ("ism", "IH0 Z AH0 M"),
    ("ist", "IH0 S T"),
    ("ists", "IH0 S T S"),
    ("ize", "AY2 Z"),
    ("ized", "AY2 Z D"),
    ("izes", "AY2 Z IH0 Z"),
];

const PRE: &[(&str, &str)] = &[
    ("un", "AH0 N"),
    ("re", "R IY2"),
    ("non", "N AA2 N"),
    ("over", "OW2 V ER0"),
    ("pre", "P R IY2"),
    ("mis", "M IH0 S"),
    ("dis", "D IH0 S"),
    ("multi", "M AH2 L T IY0"),
];

fn derived(d: &RoseData, w: &[u8], out: &mut PhVec) -> bool {
    let n = w.len();
    let n0 = out.len();
    /* posse: john's, james' */
    if n > 2 && w[n - 2] == b'\'' && w[n - 1] == b's' {
        if n - 2 >= 64 {
            return false;
        }
        let v = match lookup(d, &w[..n - 2]) {
            Some(v) => v,
            None => return false,
        };
        push_arpa(v, out);
        let l = last_sym(out, n0);
        push_s_suffix(out, &l);
        return true;
    }
    if n > 1 && w[n - 1] == b'\'' {
        if n - 1 >= 64 {
            return false;
        }
        let v = match lookup(d, &w[..n - 1]) {
            Some(v) => v,
            None => return false,
        };
        push_arpa(v, out);
        return true;
    }
    for (suf, arpa) in SUF.iter() {
        let sl = suf.len();
        if n as i64 - sl as i64 >= 3 && w.ends_with(suf.as_bytes()) && with_base(d, w, sl, out) {
            push_arpa(arpa.as_bytes(), out);
            return true;
        }
    }
    if n > 3 && w.ends_with(b"ed") && with_base(d, w, 2, out) {
        let l = last_sym(out, n0);
        let l = l.b();
        if l == b"t" || l == b"d" {
            pv_push(out, b"I", 0);
            pv_push(out, b"d", 0);
        } else {
            pv_push(out, if voiceless_sym(l) || l == b"s" || l == b"S" || l == b"tS" { b"t" } else { b"d" }, 0);
        }
        return true;
    }
    if n > 3 && w.ends_with(b"es") && with_base(d, w, 2, out) && sibilant_sym(last_sym(out, n0).b()) {
        pv_push(out, b"I", 0);
        pv_push(out, b"z", 0);
        return true;
    }
    out.truncate(n0);
    if n > 2 && w[n - 1] == b's' && w[n - 2] != b's' && with_base(d, w, 1, out) {
        let l = last_sym(out, n0);
        push_s_suffix(out, &l);
        return true;
    }
    out.truncate(n0);
    /* prefixos comuns */
    for (pre, arpa) in PRE.iter() {
        let pl = pre.len();
        if n as i64 - pl as i64 >= 4 && w.starts_with(pre.as_bytes()) {
            if let Some(v) = lookup(d, &w[pl..]) {
                push_arpa(arpa.as_bytes(), out);
                push_arpa(v, out);
                return true;
            }
        }
    }
    /* composta: duas palavras do dicionário, a primeira com a tônica principal */
    if n >= 6 && n < 64 {
        let mut i = n - 3;
        while i >= 3 {
            let va = lookup(d, &w[..i]);
            let vb = if va.is_some() { lookup(d, &w[i..]) } else { None };
            if let (Some(va), Some(vb)) = (va, vb) {
                push_arpa(va, out);
                let m = out.len();
                push_arpa(vb, out);
                for q in m..out.len() {
                    if out[q].stress == 1 {
                        out[q].stress = 2;
                    }
                }
                return true;
            }
            i -= 1;
        }
    }
    out.truncate(n0);
    false
}

/* ---------------------------------------------------------------- regras NRL */

/// Contextos: ' ' fronteira, '#' uma ou mais vogais, ':' zero ou mais
/// consoantes, '^' uma consoante, '.' consoante sonora, '+' e/i/y,
/// '%' sufixo (er, e, es, ed, ing, ely), '&' sibilante, '@' consoante que
/// muda o u (t s r d l z n j th ch sh). Primeira regra que casa vence.
#[rustfmt::skip]
const RULES: &[(&str, &str, &str, &str)] = &[
    /* a */
    ("", "a", " ", "@"), (" ", "are", " ", "A r"), (" ", "ar", "o", "@ r"), ("", "ar", "#", "E r"),
    ("^", "as", "#", "e Y s"), ("", "a", "wa", "@"), ("", "aw", "", "O"), (" :", "any", "", "E n i"),
    ("", "a", "^+#", "e Y"), ("#:", "ally", "", "@ l i"), (" ", "al", "#", "@ l"), ("", "again", "", "@ g E n"),
    ("#:", "ag", "e", "I dZ"), ("", "a", "^+:#", "{"), (" :", "a", "^+ ", "e Y"), ("", "a", "^%", "e Y"),
    (" ", "arr", "", "@ r"), ("", "arr", "", "{ r"), (" :", "ar", " ", "A r"), ("", "ar", " ", "3"),
    ("", "ar", "", "A r"), ("", "air", "", "E r"), ("", "ai", "", "e Y"), ("", "ay", "", "e Y"),
    ("", "au", "", "O"), ("#:", "al", " ", "@ l"), ("#:", "als", " ", "@ l z"), ("", "alk", "", "O k"),
    ("", "al", "^", "O l"), (" :", "able", "", "e Y b @ l"), ("", "able", "", "@ b @ l"), ("", "ang", "+", "e Y n dZ"),
    ("", "a", "", "{"),
    /* b */
    (" ", "be", "^#", "b I"), ("", "being", "", "b i I N"), (" ", "both", " ", "b o W T"), (" ", "bus", "#", "b I z"),
    ("", "buil", "", "b I l"), ("", "bb", "", "b"), ("", "b", "", "b"),
    /* c */
    (" ", "ch", "^", "k"), ("^e", "ch", "", "k"), ("", "ch", "", "tS"), (" s", "ci", "#", "s a Y"),
    ("", "ci", "a", "S"), ("", "ci", "o", "S"), ("", "ci", "en", "S"), ("", "c", "+", "s"),
    ("", "ck", "", "k"), ("", "com", "%", "k V m"), ("", "cc", "+", "k s"), ("", "cc", "", "k"), ("", "c", "", "k"),
    /* d */
    ("#:", "ded", " ", "d I d"), (".e", "d", " ", "d"), ("#^:e", "d", " ", "t"), (" ", "de", "^#", "d I"),
    (" ", "do", " ", "d u"), (" ", "does", "", "d V z"), (" ", "doing", "", "d u I N"), (" ", "dow", "", "d a W"),
    ("", "du", "a", "dZ u"), ("", "dd", "", "d"), ("", "dg", "e", "dZ"), ("", "d", "", "d"),
    /* e */
    ("#:", "e", " ", ""), ("'^:", "e", " ", ""), (" :", "e", " ", "i"), ("#", "ed", " ", "d"),
    ("#:", "e", "d ", ""), ("", "ev", "er", "E v"), ("", "e", "^%", "i"), ("", "eri", "#", "i r i"),
    ("", "eri", "", "E r I"), ("#:", "er", "#", "3"), ("", "er", "#", "E r"), ("", "er", "", "3"),
    (" ", "even", "", "i v E n"), ("#:", "e", "w", ""), ("@", "ew", "", "u"), ("", "ew", "", "j u"),
    ("", "e", "o", "i"), ("#:&", "es", " ", "I z"), ("#:", "e", "s ", ""), ("#:", "ely", " ", "l i"),
    ("#:", "ement", "", "m E n t"), ("", "eful", "", "f U l"), ("", "ee", "", "i"), ("", "earn", "", "3 n"),
    (" ", "ear", "^", "3"), ("", "ead", "", "E d"), ("#:", "ea", " ", "i @"), ("", "ea", "su", "E"),
    ("", "ea", "", "i"), ("", "eigh", "", "e Y"), ("", "ei", "", "i"), (" ", "eye", "", "a Y"),
    ("", "ey", "", "i"), ("", "eu", "", "j u"), ("", "e", "", "E"),
    /* f */
    ("", "ful", "", "f U l"), ("", "ff", "", "f"), ("", "f", "", "f"),
    /* g */
    ("", "giv", "", "g I v"), (" ", "g", "i^", "g"), ("", "ge", "t", "g E"), ("su", "gges", "", "g dZ E s"),
    ("", "gg", "", "g"), (" b#", "g", "", "g"), ("", "g", "+", "dZ"), ("", "great", "", "g r e Y t"),
    ("#", "gh", "", ""), (" ", "gn", "", "n"), ("", "g", "", "g"),
    /* h */
    (" ", "hav", "", "h { v"), (" ", "here", "", "h i r"), (" ", "hour", "", "a W 3"), ("", "how", "", "h a W"),
    ("", "h", "#", "h"), ("", "h", "", ""),
    /* i */
    (" ", "in", "", "I n"), (" ", "i", " ", "a Y"), ("", "in", "d", "a Y n"), ("", "ier", "", "i 3"),
    ("#:r", "ied", "", "i d"), ("", "ied", " ", "a Y d"), ("", "ien", "", "i E n"), ("", "ie", "t", "a Y E"),
    (" :", "i", "%", "a Y"), ("", "i", "%", "i"), ("", "ie", "", "i"), ("", "i", "^+:#", "I"),
    ("", "ir", "#", "a Y r"), ("", "iz", "%", "a Y z"), ("", "is", "%", "a Y z"), ("", "i", "d%", "a Y"),
    ("+^", "i", "^+", "I"), ("", "i", "t%", "a Y"), ("#^:", "i", "^+", "I"), ("", "i", "^+", "a Y"),
    ("", "ir", "", "3"), ("", "igh", "", "a Y"), ("", "ild", "", "a Y l d"), ("", "ign", " ", "a Y n"),
    ("", "ign", "^", "a Y n"), ("", "ign", "%", "a Y n"), ("", "ique", "", "i k"), ("", "i", "", "I"),
    /* j k */
    ("", "j", "", "dZ"), (" ", "k", "n", ""), ("", "kk", "", "k"), ("", "k", "", "k"),
    /* l */
    ("", "lo", "c#", "l o W"), ("l", "l", "", ""), ("#^:", "l", "%", "@ l"), ("", "lead", "", "l i d"), ("", "l", "", "l"),
    /* m */
    ("", "mov", "", "m u v"), ("", "mm", "", "m"), ("", "m", "", "m"),
    /* n */
    ("e", "ng", "+", "n dZ"), ("", "ng", "r", "N g"), ("", "ng", "#", "N g"), ("", "ngl", "%", "N g @ l"),
    ("", "ng", "", "N"), ("", "nk", "", "N k"), (" ", "now", " ", "n a W"), ("", "nn", "", "n"), ("", "n", "", "n"),
    /* o */
    ("", "of", " ", "@ v"), ("", "orough", "", "3 o W"), ("#:", "or", " ", "3"), ("#:", "ors", " ", "3 z"),
    ("", "or", "", "O r"), (" ", "one", "", "w V n"), ("", "ow", "", "o W"), (" ", "over", "", "o W v 3"),
    ("", "ov", "", "V v"), ("", "o", "^%", "o W"), ("", "o", "^en", "o W"), ("", "o", "^i#", "o W"),
    ("", "ol", "d", "o W l"), ("", "ought", "", "O t"), ("", "ough", "", "V f"), (" ", "ou", "", "a W"),
    ("h", "ou", "s#", "a W"), ("", "ous", "", "@ s"), ("", "our", "", "O r"), ("", "ould", "", "U d"),
    ("^", "ou", "^l", "V"), ("", "oup", "", "u p"), ("", "ou", "", "a W"), ("", "oy", "", "O Y"),
    ("", "oing", "", "o W I N"), ("", "oi", "", "O Y"), ("", "oor", "", "O r"), ("", "ook", "", "U k"),
    ("", "ood", "", "U d"), ("", "oo", "", "u"), ("", "o", "e", "o W"), ("", "o", " ", "o W"),
    ("", "oa", "", "o W"), (" ", "only", "", "o W n l i"), (" ", "once", "", "w V n s"), ("", "on't", "", "o W n t"),
    ("c", "o", "n", "A"), ("", "o", "ng", "O"), (" :^", "o", "n", "V"), ("i", "on", "", "@ n"),
    ("#:", "on", " ", "@ n"), ("#^", "on", "", "@ n"), ("", "o", "st ", "o W"), ("", "of", "^", "O f"),
    ("", "other", "", "V D 3"), ("", "oss", " ", "O s"), ("#:^", "om", "", "V m"), ("", "o", "", "A"),
    /* p q r */
    ("", "ph", "", "f"), ("", "peop", "", "p i p"), ("", "pow", "", "p a W"), ("", "put", " ", "p U t"),
    ("", "pp", "", "p"), ("", "p", "", "p"),
    ("", "quar", "", "k w O r"), ("", "qu", "", "k w"), ("", "q", "", "k"),
    (" ", "re", "^#", "r i"), ("", "rr", "", "r"), ("", "rh", "", "r"), ("", "r", "", "r"),
    /* s */
    ("", "sh", "", "S"), ("#", "sion", "", "Z @ n"), ("", "some", "", "s V m"), ("#", "sur", "#", "Z 3"),
    ("", "sur", "#", "S 3"), ("#", "su", "#", "Z u"), ("#", "ssu", "#", "S u"), ("#", "sed", " ", "z d"),
    ("#", "s", "#", "z"), ("", "said", "", "s E d"), ("^", "sion", "", "S @ n"), ("", "s", "s", ""),
    (".", "s", " ", "z"), ("#:.e", "s", " ", "z"), ("#:^##", "s", " ", "z"), ("#:^#", "s", " ", "s"),
    ("u", "s", " ", "s"), (" :#", "s", " ", "z"), (" ", "sch", "", "s k"), ("", "s", "c+", ""),
    ("#", "sm", "", "z m"), ("", "s", "", "s"),
    /* t */
    (" ", "the", " ", "D @"), ("", "to", " ", "t u"), ("", "that", " ", "D { t"), (" ", "this", " ", "D I s"),
    (" ", "they", "", "D e Y"), (" ", "there", "", "D E r"), ("", "ther", "", "D 3"), ("", "their", "", "D E r"),
    (" ", "than", " ", "D { n"), (" ", "them", " ", "D E m"), ("", "these", " ", "D i z"), (" ", "then", "", "D E n"),
    ("", "through", "", "T r u"), ("", "those", "", "D o W z"), ("", "though", " ", "D o W"), (" ", "thus", "", "D V s"),
    ("", "th", "", "T"), ("#:", "ted", " ", "t I d"), ("s", "ti", "#n", "tS"), ("", "ti", "o", "S"),
    ("", "ti", "a", "S"), ("", "tien", "", "S @ n"), ("", "tur", "#", "tS 3"), ("", "tu", "a", "tS u"),
    (" ", "two", "", "t u"), ("", "tch", "", "tS"), ("", "tt", "", "t"), ("", "t", "", "t"),
    /* u */
    (" ", "un", "i", "j u n"), (" ", "un", "", "V n"), (" ", "upon", "", "@ p O n"), ("@", "ur", "#", "U r"),
    ("", "ur", "#", "j U r"), ("", "ur", "", "3"), ("", "u", "^ ", "V"), ("", "u", "^^", "V"),
    ("", "uy", "", "a Y"), (" g", "u", "#", ""), ("g", "u", "%", ""), ("g", "u", "#", "w"),
    ("#n", "u", "", "j u"), ("@", "u", "", "u"), ("", "u", "", "j u"),
    /* v w */
    ("", "view", "", "v j u"), ("", "v", "", "v"),
    (" ", "were", "", "w 3"), ("", "wa", "s", "w A"), ("", "wa", "t", "w A"), ("", "where", "", "w E r"),
    ("", "what", "", "w V t"), ("", "whol", "", "h o W l"), ("", "who", "", "h u"), ("", "wh", "", "w"),
    ("", "war", "", "w O r"), ("", "wor", "^", "w 3"), ("", "wr", "", "r"), ("", "w", "", "w"),
    /* x y z */
    (" ", "x", "", "z"), ("", "x", "", "k s"),
    ("", "young", "", "j V N"), (" ", "you", "", "j u"), (" ", "yes", "", "j E s"), (" ", "y", "", "j"),
    ("#^:", "y", " ", "i"), ("#^:", "y", "i", "i"), (" :", "y", " ", "a Y"), (" :", "y", "#", "a Y"),
    (" :", "y", "^+:#", "I"), (" :", "y", "^#", "a Y"), ("", "y", "", "I"),
    ("", "zz", "", "z"), ("", "z", "", "z"),
    ("", "'", "", ""),
];

fn lvow(c: u8) -> bool {
    is_vletter(c)
}
fn lcons(c: u8) -> bool {
    c.is_ascii_lowercase() && !lvow(c)
}

/// w[i] como no C: 0 depois do fim
fn at(w: &[u8], i: usize) -> u8 {
    if i < w.len() {
        w[i]
    } else {
        0
    }
}

/// casa o contexto direito a partir de w[i]
fn match_right(pat: &[u8], w: &[u8], mut i: usize) -> bool {
    for &p in pat {
        let c = at(w, i);
        match p {
            b' ' => {
                if c.is_ascii_lowercase() {
                    return false;
                }
                if c != 0 {
                    i += 1;
                }
            }
            b'#' => {
                if !lvow(c) {
                    return false;
                }
                while lvow(at(w, i)) {
                    i += 1;
                }
            }
            b':' => {
                while lcons(at(w, i)) {
                    i += 1;
                }
            }
            b'^' => {
                if !lcons(c) {
                    return false;
                }
                i += 1;
            }
            b'.' => {
                if c == 0 || !strchr(b"bdvgjlmnrwz", c) {
                    return false;
                }
                i += 1;
            }
            b'+' => {
                if c == 0 || !strchr(b"eiy", c) {
                    return false;
                }
                i += 1;
            }
            b'&' => {
                if c != 0 && strchr(b"scgzxj", c) {
                    i += 1;
                } else {
                    return false;
                }
            }
            b'@' => {
                if c == 0 || !strchr(b"tsrdlznj", c) {
                    return false;
                }
                i += 1;
            }
            b'%' => {
                let rest = if i < w.len() { &w[i..] } else { &[][..] };
                if rest.starts_with(b"ing") || rest.starts_with(b"ely") {
                    i += 3;
                } else if c == b'e' && (at(w, i + 1) == b'r' || at(w, i + 1) == b's' || at(w, i + 1) == b'd') {
                    i += 2;
                } else if c == b'e' {
                    i += 1;
                } else {
                    return false;
                }
            }
            _ => {
                if c != p {
                    return false;
                }
                i += 1;
            }
        }
    }
    true
}

/// contexto esquerdo, lido de trás para frente a partir de w[i]
fn match_left(pat: &[u8], w: &[u8], mut i: i64) -> bool {
    let g = |i: i64| if i >= 0 { w[i as usize] } else { b' ' };
    for &p in pat.iter().rev() {
        let c = g(i);
        match p {
            b' ' => {
                if c.is_ascii_lowercase() {
                    return false;
                }
                i -= 1;
            }
            b'#' => {
                if !lvow(c) {
                    return false;
                }
                while i >= 0 && lvow(w[i as usize]) {
                    i -= 1;
                }
            }
            b':' => {
                while i >= 0 && lcons(w[i as usize]) {
                    i -= 1;
                }
            }
            b'^' => {
                if !lcons(c) {
                    return false;
                }
                i -= 1;
            }
            b'.' => {
                if !strchr(b"bdvgjlmnrwz", c) || c == b' ' {
                    return false;
                }
                i -= 1;
            }
            b'+' => {
                if !strchr(b"eiy", c) || c == b' ' {
                    return false;
                }
                i -= 1;
            }
            b'&' => {
                if !strchr(b"scgzxj", c) || c == b' ' {
                    return false;
                }
                i -= 1;
            }
            b'@' => {
                if !strchr(b"tsrdlznj", c) || c == b' ' {
                    return false;
                }
                i -= 1;
            }
            _ => {
                if c != p {
                    return false;
                }
                i -= 1;
            }
        }
    }
    true
}

/// peso da sílaba: vogal longa/ditongo, ou duas consoantes antes da próxima vogal
fn heavy(p: &PhVec, v: usize) -> bool {
    let s = p[v].s.b();
    if v + 1 < p.len() && (p[v + 1].s.is(b"Y") || p[v + 1].s.is(b"W")) {
        return true;
    }
    if s == b"i" || s == b"u" || s == b"3" {
        return true;
    }
    let mut c = 0;
    let mut k = v + 1;
    while k < p.len() && !is_vow_sym(p[k].s.b()) {
        c += 1;
        k += 1;
    }
    c >= 2
}

const SST: &[(&str, i32)] = &[
    /* back: quantas sílabas antes do fim fica a tônica (contando o sufixo) */
    ("tion", 2),
    ("sion", 2),
    ("cian", 2),
    ("tial", 2),
    ("cial", 2),
    ("ious", 2),
    ("ic", 2),
    ("ics", 2),
    ("ical", 3),
    ("ity", 3),
    ("ify", 3),
    ("ian", 2),
    ("eer", 1),
    ("ese", 1),
    ("ique", 1),
    ("ette", 1),
    ("oon", 1),
];

fn rules_word(w: &[u8], out: &mut PhVec) {
    let n0 = out.len();
    let n = w.len();
    let mut i = 0;
    while i < n {
        let mut best: Option<&(&str, &str, &str, &str)> = None;
        for r in RULES.iter() {
            let m = r.1.as_bytes();
            if !w[i..].starts_with(m) {
                continue;
            }
            if !match_right(r.2.as_bytes(), w, i + m.len()) {
                continue;
            }
            if !match_left(r.0.as_bytes(), w, i as i64 - 1) {
                continue;
            }
            best = Some(r);
            break;
        }
        let best = match best {
            None => {
                i += 1;
                continue;
            }
            Some(b) => b,
        };
        for t in best.3.split(' ').filter(|t| !t.is_empty()) {
            pv_push(out, t.as_bytes(), 0);
        }
        i += best.1.len();
    }

    /* tônica */
    let mut vs: Vec<usize> = Vec::new();
    for k in n0..out.len() {
        if vs.len() >= 64 {
            break;
        }
        if is_vow_sym(out[k].s.b()) {
            vs.push(k);
        }
    }
    let nv = vs.len() as i32;
    if nv == 0 {
        return;
    }
    let mut st: i32 = 0;
    let mut found = false;
    for (suf, back) in SST.iter() {
        if found {
            break;
        }
        let sl = suf.len();
        if n > sl && w.ends_with(suf.as_bytes()) {
            st = nv - back;
            found = true;
        }
    }
    if !found {
        st = if nv <= 2 {
            0
        } else if heavy(out, vs[(nv - 2) as usize]) {
            nv - 2
        } else {
            nv - 3
        };
    }
    if st < 0 {
        st = 0;
    }
    if st >= nv {
        st = nv - 1;
    }
    out[vs[st as usize]].stress = 1;
    /* átonas curtas e frouxas viram schwa (lemon, sofa), menos i/u/3 e ditongos */
    for k in 0..nv {
        if k == st {
            continue;
        }
        let vk = vs[k as usize];
        let diph = vk + 1 < out.len() && (out[vk + 1].s.is(b"Y") || out[vk + 1].s.is(b"W"));
        if diph {
            continue;
        }
        let x = &mut out[vk];
        if strchr(b"E{AVO", x.s.at(0)) && x.s.at(1) == 0 {
            x.s.set(b"@");
        }
    }
}

/* ---------------------------------------------------------------- palavra */

pub fn g2p_en_word(d: &RoseData, word: &[u8], out: &mut PhVec) {
    let start = out.len();
    let word = cstr(word);
    let v = kv_find(&d.lex, word); /* nomes de letras "a_" e afins */
    let wl = word.len();
    if let Some(v) = v {
        push_arpa(v, out);
    } else if wl == 3 && word[1] == b'_' && word[2] == b's' {
        /* plural de letra soletrada: CDs = c d's */
        let k = [word[0], b'_'];
        if let Some(lv) = kv_find(&d.lex, &k) {
            push_arpa(lv, out);
            let l = if out.len() > start { out[out.len() - 1].s } else { S8::default() };
            if sibilant_sym(l.b()) {
                pv_push(out, b"I", 0);
                pv_push(out, b"z", 0);
            } else {
                pv_push(out, b"z", 0);
            }
        }
    } else {
        let w = fold_ascii(word, 128);
        if !w.is_empty() {
            let v = kv_find(&d.weak, &w).or_else(|| lookup(d, &w));
            if let Some(v) = v {
                push_arpa(v, out);
            } else if !derived(d, &w, out) {
                rules_word(&w, out);
            }
        }
    }
    if out.len() > start {
        out[start].wstart = 1;
    }
}

/* ---------------------------------------------------------------- frase */

fn vowelish_sym(s: &[u8]) -> bool {
    is_vow_sym(s) || s == b"Y" || s == b"W" || s == b"R" || s == b"j" || s == b"w"
}

/// depois de i vem n silábico no fim da palavra: @/I átono + n (button, certain)
fn syl_n_after(p: &PhVec, i: usize) -> bool {
    if i + 1 >= p.len() {
        return false;
    }
    let nx = &p[i + 1];
    nx.stress == 0
        && nx.wstart == 0
        && (nx.s.is(b"@") || nx.s.is(b"I"))
        && i + 2 < p.len()
        && p[i + 2].s.is(b"n")
        && (i + 3 >= p.len() || p[i + 3].wstart != 0)
}

pub fn g2p_en_postlex(d: &RoseData, p: &mut PhVec) {
    /* r depois de vogal e sem vogal em seguida na palavra (door, park, here):
    vira semivogal de saída, como o Y de "my" */
    if d.en_on(EN_RHOTIC) {
        for i in 1..p.len() {
            if !p[i].s.is(b"r") || p[i].wstart != 0 || !is_vow_sym(p[i - 1].s.b()) {
                continue;
            }
            if i + 1 < p.len() && p[i + 1].wstart == 0 && is_vow_sym(p[i + 1].s.b()) {
                continue;
            }
            p[i].s.set(b"R");
        }
    }
    let n = p.len();
    for i in 0..n {
        let has_nx = i + 1 < n;
        let has_pv = i > 0;

        /* "the" antes de vogal: [Di] (the apple) */
        if p[i].wstart != 0
            && p[i].s.is(b"D")
            && has_nx
            && p[i + 1].s.is(b"@")
            && i + 2 < n
            && p[i + 2].wstart != 0
            && is_vow_sym(p[i + 2].s.b())
        {
            p[i + 1].s.set(b"i");
        }

        /* t/d batido: entre vogal (ou r) e vogal átona, sem começar palavra
        tônica (water, city, get it, ladder) */
        if (p[i].s.is(b"t") || p[i].s.is(b"d"))
            && has_pv
            && has_nx
            && p[i + 1].stress == 0
            && is_vow_sym(p[i + 1].s.b())
            && (vowelish_sym(p[i - 1].s.b()) || p[i - 1].s.is(b"r"))
            && p[i].wstart == 0
            && !(p[i + 1].wstart != 0 && p[i + 1].stress != 0)
            && !(d.en_on(EN_FINALS) && syl_n_after(p, i))
        {
            p[i].s.set(b"4");
        }

        /* oclusiva surda aspirada: começo de palavra ou antes de tônica,
        não depois de s (pin, top, attack; mas spin, stop) */
        if (p[i].s.is(b"p") || p[i].s.is(b"t") || p[i].s.is(b"k")) && !(has_pv && p[i].wstart == 0 && p[i - 1].s.is(b"s")) {
            let mut k = i + 1;
            if k < n && p[k].wstart == 0 && (p[k].s.is(b"r") || p[k].s.is(b"l") || p[k].s.is(b"w") || p[k].s.is(b"j")) {
                k += 1;
            }
            if k < n && is_vow_sym(p[k].s.b()) && p[k].wstart == 0 && (p[i].wstart != 0 || p[k].stress != 0) {
                let mut t = p[i].s.b().to_vec();
                t.extend_from_slice(b"_h");
                p[i].s.set(&t);
            }
        }

        /* tr e dr africados: tree = "chree", dream = "jream" */
        if d.en_on(EN_TRDR)
            && has_nx
            && p[i + 1].wstart == 0
            && p[i + 1].s.is(b"r")
            && !(has_pv && p[i].wstart == 0 && (p[i - 1].s.is(b"s") || p[i - 1].s.is(b"n")))
        {
            if p[i].s.is(b"t") || p[i].s.is(b"t_h") {
                p[i].s.set(b"tS");
            } else if p[i].s.is(b"d") {
                p[i].s.set(b"dZ");
            }
        }

        /* l escuro em fim de sílaba: antes de consoante ou no fim da palavra */
        if p[i].s.is(b"l") && p[i].wstart == 0 && (!has_nx || p[i + 1].wstart != 0 || !vowelish_sym(p[i + 1].s.b())) {
            p[i].s.set(b"5");
        }
    }

    if !d.en_on(EN_FINALS) {
        return;
    }
    let mut i: i64 = 0;
    while (i as usize) < p.len() {
        let iu = i as usize;
        let has_nx = iu + 1 < p.len();
        let has_pv = iu > 0;
        let wend = !has_nx || p[iu + 1].wstart != 0;

        /* t antes de n silábico: glote no lugar (button, mountain, certain) */
        if p[iu].s.is(b"t")
            && p[iu].wstart == 0
            && has_pv
            && syl_n_after(p, iu)
            && (vowelish_sym(p[iu - 1].s.b()) || p[iu - 1].s.is(b"n") || p[iu - 1].s.is(b"r"))
        {
            p[iu].s.set(b"t_?");
            i += 1;
            continue;
        }
        /* nt antes de vogal átona: o t some (winter, twenty, internet, want it) */
        if p[iu].s.is(b"t")
            && p[iu].wstart == 0
            && has_pv
            && p[iu - 1].s.is(b"n")
            && has_nx
            && p[iu + 1].stress == 0
            && is_vow_sym(p[iu + 1].s.b())
            && !(p[iu + 1].wstart != 0 && p[iu + 1].stress != 0)
        {
            p.remove(iu);
            continue;
        }
        /* fim de palavra antes de consoante: t vira glote, p/k sem soltura */
        if wend && has_nx && !vowelish_sym(p[iu + 1].s.b()) && !p[iu + 1].s.is(b"_") && has_pv && p[iu].wstart == 0 {
            if p[iu].s.is(b"t") {
                p[iu].s.set(b"t_?");
            } else if p[iu].s.is(b"p") {
                p[iu].s.set(b"p_}");
            } else if p[iu].s.is(b"k") {
                p[iu].s.set(b"k_}");
            }
        }
        i += 1;
    }
}
