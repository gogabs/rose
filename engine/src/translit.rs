//! Transliteração antes da normalização.
//!
//! - Grego e cirílico viram letras latinas numa grafia que as regras do
//!   português leem de forma próxima (Москва -> Moskva, Ελλάδα -> Elláda).
//! - Alfabetos sem transliteração viram um aviso ("texto em árabe"), uma vez
//!   por trecho, em vez de silêncio.

use crate::data::{cjk_reading, RoseData};
use crate::util::*;

/// texto UTF-8; maiúscula na 1ª letra se up
fn puts8(b: &mut Vec<u32>, s: &[u8], up: bool) {
    let c = utf8_to_cps(cstr(s));
    for (i, &x) in c.iter().enumerate() {
        let mut x = x;
        if up && i == 0 && (b'a' as u32..=b'z' as u32).contains(&x) {
            x -= 32;
        }
        b.push(x);
    }
}

fn is_vowel_out(c: u32) -> bool {
    c == b'a' as u32
        || c == b'e' as u32
        || c == b'i' as u32
        || c == b'o' as u32
        || c == b'u' as u32
        || c == 0xE1
        || c == 0xE9
        || c == 0xED
        || c == 0xF3
        || c == 0xFA
}

fn last_is_vowel(b: &[u32]) -> bool {
    match b.last() {
        None => false,
        Some(&c) => {
            let c = if (b'A' as u32..=b'Z' as u32).contains(&c) { c + 32 } else { c };
            is_vowel_out(c)
        }
    }
}

/* ---------------- cirílico ---------------- */

fn cyr_lower(c: u32) -> Option<&'static str> {
    const RU: [&str; 32] = [
        "a", "b", "v", "g", "d", "e", "j", "z", "i", "i", "k", "l", "m", "n", "o", "p", "r", "s", "t", "u", "f", "rr",
        "ts", "tch", "ch", "ch", "", "i", "", "e", "iu", "ia",
    ];
    if (0x430..=0x44F).contains(&c) {
        return Some(RU[(c - 0x430) as usize]);
    }
    match c {
        0x451 => Some("io"),
        0x456 => Some("i"),
        0x457 => Some("i"),
        0x454 => Some("ie"),
        0x491 => Some("g"),
        0x452 => Some("dj"),
        0x458 => Some("i"),
        0x459 => Some("lh"),
        0x45A => Some("nh"),
        0x45B => Some("tch"),
        0x45F => Some("dj"),
        0x45E => Some("u"),
        0x453 => Some("gu"),
        0x45C => Some("k"),
        0x455 => Some("dz"),
        _ => None,
    }
}

fn cyr_to_lower(c: u32) -> (u32, bool) {
    if (0x410..=0x42F).contains(&c) {
        return (c + 0x20, true);
    }
    if (0x400..=0x40F).contains(&c) {
        return (c + 0x50, true);
    }
    if c == 0x490 {
        return (0x491, true);
    }
    (c, false)
}

fn is_cyr(c: u32) -> bool {
    (0x400..=0x45F).contains(&c) || c == 0x490 || c == 0x491
}

fn first(s: &str) -> u8 {
    s.as_bytes().first().copied().unwrap_or(0)
}

fn translit_cyr(b: &mut Vec<u32>, c: &[u32], i: usize) {
    let n = c.len();
    let (x, up) = cyr_to_lower(c[i]);
    let mut t = match cyr_lower(x) {
        Some(t) => t,
        None => return,
    };
    let nx = if i + 1 < n && is_cyr(c[i + 1]) { cyr_to_lower(c[i + 1]).0 } else { 0 };
    let tn = if nx != 0 { cyr_lower(nx) } else { None };
    let next_vowel = tn.map_or(false, |s| is_vowel_out(first(s) as u32));
    let next_front = tn.map_or(false, |s| first(s) == b'e' || first(s) == b'i');
    let start = !(i > 0 && is_cyr(c[i - 1]));
    /* с entre vogais: ss; г antes de e/i: gu; х no começo: r (já é R) */
    if x == 0x441 && last_is_vowel(b) && next_vowel {
        t = "ss";
    } else if x == 0x433 && next_front {
        t = "gu";
    } else if x == 0x445 && start {
        t = "r";
    } else if x == 0x440 && !start && last_is_vowel(b) && next_vowel {
        t = "r";
    }
    puts8(b, t.as_bytes(), up);
}

/* ---------------- grego (pronúncia moderna) ---------------- */

fn is_greek(c: u32) -> bool {
    (0x386..=0x3CE).contains(&c)
}

/// minúscula sem acento; (letra, maiúscula, tinha acento tônico)
fn gr_base(c: u32) -> (u32, bool, bool) {
    match c {
        0x386 => return (0x3B1, true, true),
        0x388 => return (0x3B5, true, true),
        0x389 => return (0x3B7, true, true),
        0x38A => return (0x3B9, true, true),
        0x38C => return (0x3BF, true, true),
        0x38E => return (0x3C5, true, true),
        0x38F => return (0x3C9, true, true),
        0x3AC => return (0x3B1, false, true),
        0x3AD => return (0x3B5, false, true),
        0x3AE => return (0x3B7, false, true),
        0x3AF => return (0x3B9, false, true),
        0x3CC => return (0x3BF, false, true),
        0x3CD => return (0x3C5, false, true),
        0x3CE => return (0x3C9, false, true),
        0x390 => return (0x3B9, false, true),
        0x3B0 => return (0x3C5, false, true),
        0x3CA => return (0x3B9, false, false),
        0x3CB => return (0x3C5, false, false),
        0x3C2 => return (0x3C3, false, false),
        _ => {}
    }
    if (0x391..=0x3A9).contains(&c) {
        return (c + 0x20, true, false);
    }
    (c, false, false)
}

fn gr_letter(x: u32) -> Option<&'static str> {
    const T: [&str; 25] = [
        "a", "v", "g", "d", "e", "z", "i", "t", "i", "k", "l", "m", "n", "ks", "o", "p", "r", "s", "s", "t", "i", "f",
        "rr", "ps", "o",
    ];
    if (0x3B1..=0x3C9).contains(&x) {
        return Some(T[(x - 0x3B1) as usize]);
    }
    None
}

/// vogal acentuada em português (marca a tônica)
fn acc_vowel(v: u8) -> Option<&'static str> {
    match v {
        b'a' => Some("á"),
        b'e' => Some("é"),
        b'i' => Some("í"),
        b'o' => Some("ó"),
        b'u' => Some("ú"),
        _ => None,
    }
}

fn translit_greek(b: &mut Vec<u32>, c: &[u32], i: usize) -> usize {
    let n = c.len();
    let (x, up, acc) = gr_base(c[i]);
    let (y, _up2, acc2) = if i + 1 < n && is_greek(c[i + 1]) { gr_base(c[i + 1]) } else { (0, false, false) };
    let start = !(i > 0 && is_greek(c[i - 1]));
    let mut t: Option<&str> = None;
    let mut used = 1;
    let mut a = acc;
    /* dígrafos */
    if x == 0x3BF && y == 0x3C5 {
        t = Some("u");
        used = 2;
        a = acc2;
    } else if x == 0x3B1 && y == 0x3B9 {
        t = Some("e");
        used = 2;
        a = acc2;
    } else if (x == 0x3B5 || x == 0x3BF) && y == 0x3B9 {
        t = Some("i");
        used = 2;
        a = acc2;
    } else if x == 0x3BC && y == 0x3C0 {
        t = Some(if start { "b" } else { "mb" });
        used = 2;
    } else if x == 0x3BD && y == 0x3C4 {
        t = Some(if start { "d" } else { "nd" });
        used = 2;
    } else if x == 0x3B3 && y == 0x3BA {
        t = Some(if start { "g" } else { "ng" });
        used = 2;
    } else if x == 0x3B3 && y == 0x3B3 {
        t = Some("ng");
        used = 2;
    }
    let mut t = match t {
        Some(t) => t,
        None => {
            let mut t = match gr_letter(x) {
                Some(t) => t,
                None => return 1,
            };
            let nx = if y != 0 { gr_base(c[i + 1]).0 } else { 0 };
            let tn = if nx != 0 { gr_letter(nx) } else { None };
            let next_vowel = tn.map_or(false, |s| is_vowel_out(first(s) as u32));
            if x == 0x3C3 && last_is_vowel(b) && next_vowel {
                t = "ss";
            } else if x == 0x3B3 && tn.map_or(false, |s| first(s) == b'e' || first(s) == b'i') {
                t = "gu";
            } else if x == 0x3C7 && start {
                t = "r";
            } else if x == 0x3C1 && !start && last_is_vowel(b) && next_vowel {
                t = "r";
            }
            t
        }
    };
    if a && t.len() == 1 {
        if let Some(av) = acc_vowel(t.as_bytes()[0]) {
            t = av;
        }
    }
    puts8(b, t.as_bytes(), up);
    used
}

/* ---------------- alfabetos só anunciados ---------------- */

const SC_NONE: i32 = 0;
const SC_HAN: i32 = 1;
const SC_KANA: i32 = 2;
const SC_HANGUL: i32 = 3;
const SC_ARABIC: i32 = 4;
const SC_HEBREW: i32 = 5;
const SC_DEVA: i32 = 6;
const SC_THAI: i32 = 7;
const SC_ARMEN: i32 = 8;
const SC_GEORG: i32 = 9;
const SC_BENGALI: i32 = 10;
const SC_TAMIL: i32 = 11;
const SC_ETHIOPIC: i32 = 12;

fn script_of(c: u32) -> i32 {
    if (0x4E00..=0x9FFF).contains(&c) || (0x3400..=0x4DBF).contains(&c) || (0xF900..=0xFAFF).contains(&c) || (0x20000..=0x2FFFF).contains(&c) {
        return SC_HAN;
    }
    if (0x3040..=0x30FF).contains(&c) {
        return SC_KANA;
    }
    if (0xAC00..=0xD7AF).contains(&c) || (0x1100..=0x11FF).contains(&c) || (0x3130..=0x318F).contains(&c)
        || (0xFFA0..=0xFFDC).contains(&c)
    {
        return SC_HANGUL;
    }
    if (0x600..=0x6FF).contains(&c) || (0x750..=0x77F).contains(&c) || (0xFB50..=0xFDFF).contains(&c) || (0xFE70..=0xFEFF).contains(&c) {
        return SC_ARABIC;
    }
    if (0x590..=0x5FF).contains(&c) {
        return SC_HEBREW;
    }
    if (0x900..=0x97F).contains(&c) {
        return SC_DEVA;
    }
    if (0xE00..=0xE7F).contains(&c) {
        return SC_THAI;
    }
    if (0x530..=0x58F).contains(&c) {
        return SC_ARMEN;
    }
    if (0x10A0..=0x10FF).contains(&c) {
        return SC_GEORG;
    }
    if (0x980..=0x9FF).contains(&c) {
        return SC_BENGALI;
    }
    if (0xB80..=0xBFF).contains(&c) {
        return SC_TAMIL;
    }
    if (0x1200..=0x139F).contains(&c) {
        return SC_ETHIOPIC;
    }
    SC_NONE
}

fn script_name(s: i32) -> &'static str {
    match s {
        SC_HAN => "chinês",
        SC_KANA => "japonês",
        SC_HANGUL => "coreano",
        SC_ARABIC => "árabe",
        SC_HEBREW => "hebraico",
        SC_DEVA => "híndi",
        SC_THAI => "tailandês",
        SC_ARMEN => "armênio",
        SC_GEORG => "georgiano",
        SC_BENGALI => "bengali",
        SC_TAMIL => "tâmil",
        SC_ETHIOPIC => "amárico",
        _ => "",
    }
}

/* ---------------- chinês: pinyin -> grafia lida pelo português ---------------- */

fn trunc(mut v: Vec<u8>, cap: usize) -> Vec<u8> {
    /* snprintf num buffer de cap bytes */
    v.truncate(cap - 1);
    v
}

/// uma sílaba de pinyin sem tom ("zhong", "xie", "nv")
fn pinyin_pt(b: &mut Vec<u32>, py: &[u8]) {
    const I2: [(&str, &str); 3] = [("zh", "dj"), ("ch", "tch"), ("sh", "ch")];
    const I1: &[u8] = b"bpmfdtnlgkhjqxrzcsyw";
    const I1PT: [&str; 20] = [
        "b", "p", "m", "f", "d", "t", "n", "l", "g", "k", "r", "dj", "tch", "ch", "j", "dz", "ts", "s", "i", "u",
    ];
    let mut ini: &[u8] = b"";
    let mut f: &[u8] = py;
    let mut ic: u8 = 0;
    for k in 0..3 {
        if py.starts_with(I2[k].0.as_bytes()) {
            ini = I2[k].1.as_bytes();
            f = &py[2..];
            ic = b'Z';
            break;
        }
    }
    if ini.is_empty() && !py.is_empty() {
        if let Some(q) = I1.iter().position(|&x| x == py[0]) {
            ini = I1PT[q].as_bytes();
            f = &py[1..];
            ic = py[0];
        }
    }
    let palatal = ic == b'j' || ic == b'q' || ic == b'x' || ic == b'y';
    /* finais */
    let f0 = f.first().copied().unwrap_or(0);
    let mut fin: Vec<u8> = f.to_vec();
    if ic == b'y' || ic == b'w' {
        /* y/w só marcam o começo: yi -> i, ya -> ia, wu -> u, wo -> uo */
        if (ic == b'y' && f0 == b'i') || (ic == b'w' && f0 == b'u') {
            ini = b"";
        }
    }
    if palatal && f0 == b'u' {
        /* ju, xue, yun: u é ü */
        let mut t = b"v".to_vec();
        t.extend_from_slice(&f[1..]);
        fin = trunc(t, 16);
        if ic == b'y' {
            ini = b"";
        }
    }
    const F: [(&str, &str); 18] = [
        ("iong", "iun"),
        ("ong", "un"),
        ("ang", "an"),
        ("eng", "en"),
        ("ing", "in"),
        ("ian", "ien"),
        ("iu", "iu"),
        ("ui", "uêi"),
        ("un", "uen"),
        ("uo", "uô"),
        ("ie", "ié"),
        ("ve", "iué"),
        ("van", "iuen"),
        ("vn", "iun"),
        ("v", "iu"),
        ("e", "ê"),
        ("o", "ô"),
        ("er", "ar"),
    ];
    let mut fp: Vec<u8> = fin.clone();
    let mut mapped = false;
    for (a, z) in F.iter() {
        if fin == a.as_bytes() {
            fp = z.as_bytes().to_vec();
            mapped = true;
            break;
        }
    }
    if !mapped {
        /* outras finais em -ng: só a nasal */
        let l = fin.len();
        if l >= 3 && &fin[l - 2..] == b"ng" {
            fp = trunc(fin[..l - 1].to_vec(), 16);
        }
    }
    /* g antes de e/i vira gu */
    let fp0 = fp.first().copied().unwrap_or(0);
    if ini == b"g" && (fp0 == b'e' || fp0 == b'i' || fp.starts_with("ê".as_bytes())) {
        ini = b"gu";
    }
    let mut out = ini.to_vec();
    out.extend_from_slice(&fp);
    let out = trunc(out, 32);
    puts8(b, &out, false);
}

/* ---------------- japonês: kana -> romaji (Hepburn) ---------------- */

const KANA: [&str; 86] = [
    /* U+3041..U+3096 */
    "a", "a", "i", "i", "u", "u", "e", "e", "o", "o", "ka", "ga", "ki", "gi", "ku", "gu", "ke", "ge", "ko", "go", "sa",
    "za", "shi", "ji", "su", "zu", "se", "ze", "so", "zo", "ta", "da", "chi", "ji", "", "tsu", "zu", "te", "de", "to",
    "do", "na", "ni", "nu", "ne", "no", "ha", "ba", "pa", "hi", "bi", "pi", "fu", "bu", "pu", "he", "be", "pe", "ho",
    "bo", "po", "ma", "mi", "mu", "me", "mo", "ya", "ya", "yu", "yu", "yo", "yo", "ra", "ri", "ru", "re", "ro", "wa",
    "wa", "i", "e", "o", "n", "vu", "ka", "ke",
];

fn kana_index(c: u32) -> i32 {
    if (0x3041..=0x3096).contains(&c) {
        return (c - 0x3041) as i32;
    }
    if (0x30A1..=0x30F6).contains(&c) {
        return (c - 0x30A1) as i32;
    }
    -1
}

/// romaji (Hepburn, minúsculo) -> grafia lida pelo português
fn romaji_pt(b: &mut Vec<u32>, r: &[u8]) {
    let r = cstr(r);
    let mut o: Vec<u8> = Vec::new();
    let at = |i: usize| if i < r.len() { r[i] } else { 0 };
    let mut i = 0;
    while i < r.len() && o.len() < 128 - 6 {
        let s = &r[i..];
        let prev_v = !o.is_empty() && b"aeiou".contains(o.last().unwrap());
        if s.starts_with(b"sh") {
            o.extend_from_slice(b"ch");
            i += 1;
        } else if s.starts_with(b"ch") {
            o.extend_from_slice(b"tch");
            i += 1;
        } else if s[0] == b'j' {
            o.extend_from_slice(b"dj");
        } else if s[0] == b'y' {
            o.push(b'i');
        } else if s[0] == b'w' {
            o.push(b'u');
        } else if s[0] == b'h' && i > 0 {
            o.extend_from_slice(b"rr");
        } else if s[0] == b'h' {
            o.push(b'r');
        } else if s[0] == b's' && prev_v {
            o.extend_from_slice(b"ss");
        } else if s[0] == b'g' && (at(i + 1) == b'e' || at(i + 1) == b'i') {
            o.extend_from_slice(b"gu");
        } else if s.starts_with(b"ou") || s.starts_with(b"oo") {
            o.extend_from_slice("ô".as_bytes());
            i += 1;
        } else if s.starts_with(b"uu") {
            o.push(b'u');
            i += 1;
        } else {
            o.push(s[0]);
        }
        i += 1;
    }
    puts8(b, &o, false);
}

/// um trecho de kana contínuo -> uma palavra
fn kana_run(b: &mut Vec<u32>, c: &[u32], i: usize) -> usize {
    let n = c.len();
    let mut i = i;
    let mut r: Vec<u8> = Vec::new();
    while i < n && r.len() < 256 - 8 {
        let x = c[i];
        if x == 0x30FC || x == 0x30FB {
            /* ー ・ */
            i += 1;
            continue;
        }
        let k = kana_index(x);
        if k < 0 {
            break;
        }
        let mut s: &[u8] = KANA[k as usize].as_bytes();
        let small = k == 66 || k == 68 || k == 70; /* ゃゅょ */
        if small && r.len() >= 2 && *r.last().unwrap() == b'i' {
            /* kya, sha, cha, ja */
            r.pop();
            let m = r.len();
            if m >= 2 && (r[m - 1] == b'h' || r[m - 1] == b'j') {
                s = &s[1..]; /* shi+ya -> sha */
            }
        } else if k == 0x22 {
            /* っ: dobra a consoante seguinte (aqui, só some) */
            i += 1;
            continue;
        }
        /* こんにちは, こんばんは: o は final é a partícula, lida wa */
        if x == 0x306F
            && i >= 4
            && c[i - 4] == 0x3053
            && c[i - 3] == 0x3093
            && ((c[i - 2] == 0x306B && c[i - 1] == 0x3061) || (c[i - 2] == 0x3070 && c[i - 1] == 0x3093))
        {
            s = b"wa";
        }
        r.extend_from_slice(s);
        i += 1;
    }
    if !r.is_empty() {
        romaji_pt(b, &r);
        b.push(b' ' as u32);
    }
    i
}

/* ---------------- coreano: hangul -> romanização ---------------- */

/// Hangul fica como está: a pronúncia é feita em ko.rs, com as regras do coreano.
fn hangul_word(b: &mut Vec<u32>, c: &[u32], pi: &mut usize) {
    if std::env::var_os("ROSE_KO_ANTIGO").is_some() {
        return hangul_word_pt(b, c, pi); /* só para comparar com a leitura antiga */
    }
    let mut i = *pi;
    while i < c.len() && (0xAC00..=0xD7A3).contains(&c[i]) {
        b.push(c[i]);
        i += 1;
    }
    b.push(b' ' as u32);
    *pi = i;
}

/// romanização antiga (lida pelo português): ROSE_KO_ANTIGO=1, para comparar
fn hangul_word_pt(b: &mut Vec<u32>, c: &[u32], pi: &mut usize) {
    const L: [&str; 19] = [
        "g", "k", "n", "d", "t", "r", "m", "b", "p", "s", "s", "", "dj", "tch", "tch", "k", "t", "p", "r",
    ];
    const V: [&str; 21] = [
        "a", "é", "ia", "ié", "ó", "e", "ió", "ie", "o", "ua", "ué", "ué", "io", "u", "uó", "ué", "ui", "iu", "u",
        "ui", "i",
    ];
    const T: [&str; 28] = [
        "", "k", "k", "k", "n", "n", "n", "t", "l", "k", "m", "l", "l", "l", "p", "l", "m", "p", "p", "t", "t", "n",
        "t", "t", "k", "t", "p", "t",
    ];
    let n = c.len();
    let mut o: Vec<u8> = Vec::new();
    let mut i = *pi;
    while i < n && (0xAC00..=0xD7A3).contains(&c[i]) && o.len() < 256 - 12 {
        let s = (c[i] - 0xAC00) as usize;
        let mut l = L[s / 588];
        let v = V[(s % 588) / 28];
        let t = T[s % 28];
        let prev_v = !o.is_empty() && b"aeiou".contains(o.last().unwrap());
        if !o.is_empty() && l == "r" && s / 588 == 18 {
            l = ""; /* ㅎ no meio: some */
        }
        if prev_v && l == "s" {
            l = "ss";
        }
        if l == "g" && (first(v) == b'e' || first(v) == b'i') {
            l = "gu";
        }
        o.extend_from_slice(l.as_bytes());
        o.extend_from_slice(v.as_bytes());
        o.extend_from_slice(t.as_bytes());
        o.truncate(255);
        i += 1;
    }
    puts8(b, &o, false);
    b.push(b' ' as u32);
    *pi = i;
}

/// Nome coreano de uma letra solta (jamo), escrito em hangul: ㅇ é 이응 (ieung),
/// ㄱ é 기역 (giyeok); a vogal se chama pelo próprio som (ㅏ é 아). O nome
/// é lido depois como qualquer palavra coreana.
fn jamo_name(c: u32) -> Option<&'static str> {
    const CONS: [&str; 30] = [
        "기역", "쌍기역", "기역 시옷", "니은", "니은 지읒", "니은 히읗", "디귿", "쌍디귿", "리을", "리을 기역",
        "리을 미음", "리을 비읍", "리을 시옷", "리을 티읕", "리을 피읖", "리을 히읗", "미음", "비읍", "쌍비읍",
        "비읍 시옷", "시옷", "쌍시옷", "이응", "지읒", "쌍지읒", "치읓", "키읔", "티읕", "피읖", "히읗",
    ];
    const VOG: [&str; 21] = [
        "아", "애", "야", "얘", "어", "에", "여", "예", "오", "와", "왜", "외", "요", "우", "워", "웨", "위", "유",
        "으", "의", "이",
    ];
    /* jamo de composição (U+1100...) -> jamo de compatibilidade (U+3131...) */
    const INI: [u32; 19] = [
        0x3131, 0x3132, 0x3134, 0x3137, 0x3138, 0x3139, 0x3141, 0x3142, 0x3143, 0x3145, 0x3146, 0x3147, 0x3148,
        0x3149, 0x314A, 0x314B, 0x314C, 0x314D, 0x314E,
    ];
    const FIN: [u32; 27] = [
        0x3131, 0x3132, 0x3133, 0x3134, 0x3135, 0x3136, 0x3137, 0x3139, 0x313A, 0x313B, 0x313C, 0x313D, 0x313E,
        0x313F, 0x3140, 0x3141, 0x3142, 0x3144, 0x3145, 0x3146, 0x3147, 0x3148, 0x314A, 0x314B, 0x314C, 0x314D,
        0x314E,
    ];
    let k = match c {
        0x1100..=0x1112 => INI[(c - 0x1100) as usize],
        0x1161..=0x1175 => 0x314F + (c - 0x1161),
        0x11A8..=0x11C2 => FIN[(c - 0x11A8) as usize],
        0xFFA1..=0xFFBE => 0x3131 + (c - 0xFFA1), /* meia largura: mesma ordem */
        0xFFC2..=0xFFC7 => 0x314F + (c - 0xFFC2),
        0xFFCA..=0xFFCF => 0x3155 + (c - 0xFFCA),
        0xFFD2..=0xFFD7 => 0x315B + (c - 0xFFD2),
        0xFFDA..=0xFFDC => 0x3161 + (c - 0xFFDA),
        _ => c,
    };
    match k {
        0x3131..=0x314E => Some(CONS[(k - 0x3131) as usize]),
        0x314F..=0x3163 => Some(VOG[(k - 0x314F) as usize]),
        _ => None,
    }
}

/// sinais que não quebram um trecho (espaço, pontuação CJK, marcas)
fn run_glue(c: u32) -> bool {
    c == b' ' as u32
        || (0x3000..=0x303F).contains(&c)
        || (0xFF00..=0xFF0F).contains(&c)
        || c == 0x200C
        || c == 0x200D
        || (0x64B..=0x65F).contains(&c)
}

pub fn translit(d: &RoseData, pc: &mut Vec<u32>) {
    let c = &*pc;
    let n = c.len();
    if !c.iter().any(|&x| x >= 0x370) {
        return;
    }

    let mut b: Vec<u32> = Vec::with_capacity(n + 16);
    let mut i = 0;
    let mut last_sc = SC_NONE; /* anuncia o idioma só quando muda */
    while i < n {
        let x = c[i];
        if uc_isalpha(x) || uc_isdigit(x) || is_greek(x) || is_cyr(x) {
            last_sc = SC_NONE;
        }
        if is_greek(x) {
            i += translit_greek(&mut b, c, i);
            continue;
        }
        if is_cyr(x) {
            translit_cyr(&mut b, c, i);
            i += 1;
            continue;
        }
        let mut sc = script_of(x);
        if sc != SC_NONE {
            /* trecho: o mesmo alfabeto (chinês e japonês contam juntos) e cola */
            let mut j = i;
            let mut kana = false;
            let hanko = sc == SC_HAN || sc == SC_KANA;
            while j < n {
                let s2 = script_of(c[j]);
                if s2 == sc || (hanko && (s2 == SC_HAN || s2 == SC_KANA)) {
                    if s2 == SC_KANA {
                        kana = true;
                    }
                    j += 1;
                } else if run_glue(c[j]) {
                    j += 1;
                } else {
                    break;
                }
            }
            while j > i && c[j - 1] == b' ' as u32 {
                j -= 1;
            }
            if hanko {
                sc = if kana { SC_KANA } else { SC_HAN };
            }
            let can = (sc == SC_HAN && !d.cjm.is_empty()) || sc == SC_KANA || sc == SC_HANGUL;
            b.push(b' ' as u32);
            if sc != last_sc {
                if !can {
                    puts8(&mut b, "texto em ".as_bytes(), false);
                }
                puts8(&mut b, script_name(sc).as_bytes(), false);
                b.push(b' ' as u32);
            }
            last_sc = sc;
            if can {
                /* romaniza o trecho: chinês e kanji sílaba a sílaba, kana e
                   hangul por palavra; pontuação CJK vira vírgula/ponto */
                let cj = &c[..j];
                let mut k = i;
                while k < j {
                    let y = c[k];
                    let s2 = script_of(y);
                    if s2 == SC_HANGUL && (0xAC00..=0xD7A3).contains(&y) {
                        hangul_word(&mut b, cj, &mut k);
                        continue;
                    }
                    if s2 == SC_HANGUL {
                        if let Some(nm) = jamo_name(y) {
                            /* letra solta: lê o nome (palavra por palavra do nome) */
                            let nc: Vec<u32> = nm.chars().map(|ch| ch as u32).collect();
                            let mut q = 0;
                            while q < nc.len() {
                                if nc[q] == b' ' as u32 {
                                    q += 1;
                                } else {
                                    hangul_word(&mut b, &nc, &mut q);
                                }
                            }
                            k += 1;
                            continue;
                        }
                    }
                    if s2 == SC_KANA {
                        let k2 = kana_run(&mut b, cj, k);
                        k = if k2 > k { k2 } else { k + 1 }; /* marca sem leitura (゚ ヽ): pula */
                        continue;
                    }
                    if s2 == SC_HAN {
                        let r = if sc == SC_KANA { cjk_reading(&d.cjj, y) } else { cjk_reading(&d.cjm, y) };
                        if let Some(r) = r {
                            if sc == SC_KANA {
                                romaji_pt(&mut b, r);
                            } else {
                                pinyin_pt(&mut b, r);
                            }
                            b.push(b' ' as u32);
                        }
                        k += 1;
                        continue;
                    }
                    if y == 0x3002 || y == 0xFF0E {
                        puts8(&mut b, b". ", false);
                    } else if y == 0x3001 || y == 0xFF0C {
                        puts8(&mut b, b", ", false);
                    } else if y == 0xFF1F {
                        puts8(&mut b, b"? ", false);
                    } else if y == 0xFF01 {
                        puts8(&mut b, b"! ", false);
                    } else {
                        b.push(b' ' as u32);
                    }
                    k += 1;
                }
            }
            i = j;
            continue;
        }
        b.push(x);
        i += 1;
    }
    *pc = b;
}
