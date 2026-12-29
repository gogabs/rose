//! Normalização do inglês: texto UTF-8 -> palavras (minúsculas) e pausas.
//!
//! Mesmo princípio do português: formato ambíguo só é interpretado com pista
//! no texto. 1999 vira ano depois de "in", "since", "year"...; 10:30 vira
//! hora depois de "at", "from"... ou antes de am/pm; 12/10/2026 fica literal.
//! Siglas soltas nunca viram unidade: "cm", "MG" e afins só são unidade logo
//! depois de um número e na grafia certa (5 cm, 2 GB).

use crate::data::{kv_find, kv_has, RoseData};
use crate::normalize::{best_symbol, emoji_match, to_u64, unit_at};
use crate::util::*;

/* ---------------------------------------------------------------- números */

const ONES: [&str; 20] = [
    "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve",
    "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen",
];
const TENS: [&str; 10] = ["", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"];

fn sw(b: &mut Vec<u8>, s: &str) {
    sb_word(b, s.as_bytes());
}

fn group_en(g: usize, o: &mut Vec<u8>) {
    let mut g = g;
    if g >= 100 {
        sw(o, ONES[g / 100]);
        sw(o, "hundred");
        g %= 100;
    }
    if g == 0 {
        return;
    }
    if g < 20 {
        sw(o, ONES[g]);
    } else {
        sw(o, TENS[g / 10]);
        if g % 10 != 0 {
            sw(o, ONES[g % 10]);
        }
    }
}

pub fn num_en_cardinal(n: u64, o: &mut Vec<u8>) {
    const SC: [&str; 7] = ["", "thousand", "million", "billion", "trillion", "quadrillion", "quintillion"];
    if n == 0 {
        sw(o, "zero");
        return;
    }
    let mut g = [0usize; 7];
    let mut ng = 0;
    let mut n = n;
    while n != 0 && ng < 7 {
        g[ng] = (n % 1000) as usize;
        ng += 1;
        n /= 1000;
    }
    for k in (0..ng).rev() {
        if g[k] == 0 {
            continue;
        }
        group_en(g[k], o);
        if k != 0 {
            sw(o, SC[k]);
        }
    }
}

/// última palavra do cardinal -> ordinal: twenty one -> twenty first
pub fn num_en_ordinal(n: u64, o: &mut Vec<u8>) {
    const IRR: [(&str, &str); 7] = [
        ("one", "first"),
        ("two", "second"),
        ("three", "third"),
        ("five", "fifth"),
        ("eight", "eighth"),
        ("nine", "ninth"),
        ("twelve", "twelfth"),
    ];
    let mut t = Vec::new();
    num_en_cardinal(n, &mut t);
    let last: Vec<u8> = match t.iter().rposition(|&c| c == b' ') {
        Some(p) => {
            sb_word(o, &t[..p]);
            t[p + 1..].to_vec()
        }
        None => t.clone(),
    };
    let l = last.len();
    let mut ow: Vec<u8> = Vec::new();
    let mut done = false;
    for (c, w) in IRR.iter() {
        if last == c.as_bytes() {
            ow = w.as_bytes().to_vec();
            done = true;
            break;
        }
    }
    if !done && l < 40 {
        if l != 0 && last[l - 1] == b'y' {
            ow.extend_from_slice(&last[..l - 1]);
            ow.extend_from_slice(b"ieth");
        } else {
            ow.extend_from_slice(&last);
            ow.extend_from_slice(b"th");
        }
    }
    sb_word(o, &ow);
}

/// ano: 1999 nineteen ninety nine, 1905 nineteen oh five, 2005 two thousand five
fn say_year(y: u64, o: &mut Vec<u8>) {
    let hi = (y / 100) as usize;
    let lo = (y % 100) as usize;
    if (2000..=2009).contains(&y) {
        num_en_cardinal(y, o);
        return;
    }
    if hi % 10 == 0 && lo == 0 {
        num_en_cardinal(y, o); /* 1000, 2000 */
        return;
    }
    group_en(hi, o);
    if lo == 0 {
        sw(o, "hundred");
    } else if lo < 10 {
        sw(o, "oh");
        sw(o, ONES[lo]);
    } else {
        group_en(lo, o);
    }
}

/* ---------------------------------------------------------------- itens */

fn is_apos(c: u32) -> bool {
    c == b'\'' as u32 || c == 0x2019
}

/// palavra ASCII minúscula que começa em c[k] (pula espaços); devolve (palavra, fim)
fn word_after(c: &[u32], k: usize, wl: usize) -> Option<(Vec<u8>, usize)> {
    let n = c.len();
    let mut k = k;
    while k < n && c[k] == b' ' as u32 {
        k += 1;
    }
    let s = k;
    while k < n && (uc_isalpha(c[k]) || (c[k] == b'.' as u32 && k > s && k + 1 < n && uc_isalpha(c[k + 1]))) {
        k += 1;
    }
    if k < n && c[k] == b'.' as u32 && k > s {
        k += 1; /* a.m. */
    }
    if k == s {
        return None;
    }
    let mut w = Vec::new();
    let mut m = 0;
    for q in s..k {
        if m >= wl - 1 {
            break;
        }
        let lc = uc_lower(c[q]);
        if lc >= 128 {
            return None;
        }
        if lc != b'.' as u32 {
            w.push(lc as u8);
            m += 1;
        }
    }
    Some((w, k))
}

/* ---------------------------------------------------------------- letras */

fn spell(o: &mut ItemVec, c: &[u32]) {
    for &x in c {
        let mut l = uc_lower(x);
        if (0xE0..=0xE5).contains(&l) {
            l = b'a' as u32;
        } else if (0xE8..=0xEB).contains(&l) {
            l = b'e' as u32;
        } else if (0xEC..=0xEF).contains(&l) {
            l = b'i' as u32;
        } else if (0xF2..=0xF6).contains(&l) {
            l = b'o' as u32;
        } else if (0xF9..=0xFC).contains(&l) {
            l = b'u' as u32;
        } else if l == 0xE7 {
            l = b'c' as u32;
        } else if l == 0xF1 {
            l = b'n' as u32;
        }
        if (b'a' as u32..=b'z' as u32).contains(&l) {
            push_item(o, IT_WORD, &[l as u8, b'_'], 0);
        } else if uc_isdigit(l) {
            push_item(o, IT_WORD, ONES[(l - b'0' as u32) as usize].as_bytes(), 0);
        }
    }
}

fn lvow(c: u32) -> bool {
    let c = uc_lower(c);
    c == b'a' as u32 || c == b'e' as u32 || c == b'i' as u32 || c == b'o' as u32 || c == b'u' as u32 || c == b'y' as u32
}

/// sigla em maiúsculas que se lê como palavra (NASA, NATO, JSON)?
fn pronounceable(c: &[u32]) -> bool {
    let n = c.len();
    let mut hasv = false;
    let mut hasc = false;
    let mut run = 0;
    for &x in c {
        if lvow(x) {
            hasv = true;
            run = 0;
        } else {
            hasc = true;
            run += 1;
            if run > 2 {
                return false;
            }
        }
    }
    if !hasv || !hasc {
        return false;
    }
    if !lvow(c[0]) && n > 1 && !lvow(c[1]) {
        /* começo com duas consoantes só se for encontro do inglês */
        let a = uc_lower(c[0]);
        let b = uc_lower(c[1]);
        const OK2: &[&str] = &[
            "bl", "br", "cl", "cr", "dr", "fl", "fr", "gl", "gr", "pl", "pr", "sc", "sk", "sl", "sm", "sn", "sp", "st",
            "sw", "tr", "tw", "th", "sh", "ch", "wh", "ph",
        ];
        if a >= 128 || b >= 128 {
            return false;
        }
        let t = [a as u8, b as u8];
        let tl: &[u8] = if t[0] == 0 { &t[..0] } else if t[1] == 0 { &t[..1] } else { &t[..] };
        if !in_list(Some(tl), OK2) {
            return false;
        }
    }
    true
}

/* ---------------------------------------------------------------- contexto */

const MONTHS: &[&str] = &[
    "january", "february", "march", "april", "may", "june", "july", "august", "september", "october", "november",
    "december",
];
const YEAR_BEFORE: &[&str] = &[
    "in", "since", "until", "till", "by", "from", "year", "years", "of", "during", "before", "after", "around",
    "circa", "early", "late", "mid", "between", "summer", "winter", "spring", "fall", "autumn",
];
const TIME_BEFORE: &[&str] = &["at", "from", "until", "till", "by", "around", "about", "before", "after", "between", "to"];

fn is_ampm(w: &[u8]) -> bool {
    w == b"am" || w == b"pm"
}

/* ---------------------------------------------------------------- unidades */

const UNITS: &[(&str, &str, &str)] = &[
    ("km/h", "kilometer per hour", "kilometers per hour"),
    ("mph", "mile per hour", "miles per hour"),
    ("\u{B0}C", "degree celsius", "degrees celsius"),
    ("\u{B0}F", "degree fahrenheit", "degrees fahrenheit"),
    ("\u{B0}", "degree", "degrees"),
    ("km", "kilometer", "kilometers"),
    ("cm", "centimeter", "centimeters"),
    ("mm", "millimeter", "millimeters"),
    ("m\u{B2}", "square meter", "square meters"),
    ("m", "meter", "meters"),
    ("kg", "kilogram", "kilograms"),
    ("mg", "milligram", "milligrams"),
    ("g", "gram", "grams"),
    ("lbs", "pound", "pounds"),
    ("lb", "pound", "pounds"),
    ("oz", "ounce", "ounces"),
    ("ft", "foot", "feet"),
    ("ml", "milliliter", "milliliters"),
    ("mL", "milliliter", "milliliters"),
    ("L", "liter", "liters"),
    ("ms", "millisecond", "milliseconds"),
    ("TB", "terabyte", "terabytes"),
    ("GB", "gigabyte", "gigabytes"),
    ("MB", "megabyte", "megabytes"),
    ("KB", "kilobyte", "kilobytes"),
    ("kB", "kilobyte", "kilobytes"),
    ("GHz", "gigahertz", "gigahertz"),
    ("MHz", "megahertz", "megahertz"),
    ("kHz", "kilohertz", "kilohertz"),
    ("Hz", "hertz", "hertz"),
];

/* ---------------------------------------------------------------- números */

const CUR_NONE: i32 = 0;
const CUR_USD: i32 = 1;
const CUR_EUR: i32 = 2;
const CUR_GBP: i32 = 3;

fn say_digits(b: &mut Vec<u8>, d: &[u32]) {
    for &x in d {
        if uc_isdigit(x) {
            sw(b, ONES[(x - b'0' as u32) as usize]);
        }
    }
}

fn say_int(b: &mut Vec<u8>, d: &[u32]) {
    let n = d.len();
    if n > 15 || (n > 1 && d[0] == b'0' as u32) {
        say_digits(b, d);
    } else {
        num_en_cardinal(to_u64(d), b);
    }
}

fn say_money(b: &mut Vec<u8>, cur: i32, ip: u64, has_c: bool, cents: u64) {
    const ONE: [&str; 4] = ["", "dollar", "euro", "pound"];
    const MANY: [&str; 4] = ["", "dollars", "euros", "pounds"];
    if ip != 0 || !(has_c && cents != 0) {
        num_en_cardinal(ip, b);
        sw(b, if ip == 1 { ONE[cur as usize] } else { MANY[cur as usize] });
    }
    if has_c && cents != 0 {
        if ip != 0 {
            sw(b, "and");
        }
        num_en_cardinal(cents, b);
        sw(
            b,
            if cur == CUR_GBP {
                if cents == 1 {
                    "penny"
                } else {
                    "pence"
                }
            } else if cents == 1 {
                "cent"
            } else {
                "cents"
            },
        );
    }
}

fn parse_number(c: &[u32], i: usize, cur: &mut i32, o: &mut ItemVec) -> usize {
    let n = c.len();
    let mut b: Vec<u8> = Vec::new();
    /* parte inteira com vírgulas de milhar (1,234,567) */
    let mut j = i;
    while j < n && uc_isdigit(c[j]) {
        j += 1;
    }
    if j < n && c[j] == b',' as u32 && j - i <= 3 {
        let mut k = j;
        while k + 3 < n + 1
            && k < n
            && c[k] == b',' as u32
            && k + 3 <= n
            && k + 3 < n + 1
            && k + 1 < n
            && k + 2 < n
            && k + 3 < n
            && uc_isdigit(c[k + 1])
            && uc_isdigit(c[k + 2])
            && uc_isdigit(c[k + 3])
            && !(k + 4 < n && uc_isdigit(c[k + 4]))
        {
            k += 4;
        }
        if k > j {
            j = k;
        }
    }
    let mut dg: Vec<u32> = Vec::new();
    for k in i..j {
        if dg.len() >= 64 {
            break;
        }
        if uc_isdigit(c[k]) {
            dg.push(c[k]);
        }
    }
    let nd = dg.len();

    /* hora: 10:30 (só com pista) */
    if j + 2 < n
        && c[j] == b':' as u32
        && uc_isdigit(c[j + 1])
        && uc_isdigit(c[j + 2])
        && !(j + 3 < n && uc_isdigit(c[j + 3]))
        && nd <= 2
    {
        let h = to_u64(&dg);
        let m = to_u64(&c[j + 1..j + 3]);
        let mut we = j + 3;
        let mut ap = false;
        let mut w: Vec<u8> = Vec::new();
        if let Some((ww, e)) = word_after(c, j + 3, 8) {
            we = e;
            ap = is_ampm(&ww);
            w = ww;
        }
        if h < 24 && m < 60 && (ap || in_list(prevw(o, 0), TIME_BEFORE)) {
            num_en_cardinal(h, &mut b);
            if m == 0 {
                if !ap {
                    sw(&mut b, "o'clock");
                }
            } else if m < 10 {
                sw(&mut b, "oh");
                num_en_cardinal(m, &mut b);
            } else {
                num_en_cardinal(m, &mut b);
            }
            if ap {
                sw(&mut b, if w.first() == Some(&b'a') { "a_" } else { "p_" });
                sw(&mut b, "m_");
            }
            emit_sb(o, &mut b);
            return if ap { we } else { j + 3 };
        }
    }
    /* 10am, 5 pm */
    if nd <= 2 {
        if let Some((w, we)) = word_after(c, j, 8) {
            if is_ampm(&w) && to_u64(&dg) >= 1 && to_u64(&dg) <= 12 {
                num_en_cardinal(to_u64(&dg), &mut b);
                sw(&mut b, if w[0] == b'a' { "a_" } else { "p_" });
                sw(&mut b, "m_");
                emit_sb(o, &mut b);
                return we;
            }
        }
    }
    /* outros com dois pontos ou barra: literal */
    if j + 1 < n && (c[j] == b':' as u32 || c[j] == b'/' as u32) && uc_isdigit(c[j + 1]) {
        say_int(&mut b, &dg);
        let mut k = j;
        while k + 1 < n && (c[k] == b':' as u32 || c[k] == b'/' as u32) && uc_isdigit(c[k + 1]) {
            sw(&mut b, if c[k] == b':' as u32 { "colon" } else { "slash" });
            k += 1;
            let s = k;
            while k < n && uc_isdigit(c[k]) {
                k += 1;
            }
            say_int(&mut b, &c[s..k]);
        }
        emit_sb(o, &mut b);
        return k;
    }
    /* 192.168.0.1 */
    {
        let mut k = j;
        let mut dots = 0;
        while k + 1 < n && c[k] == b'.' as u32 && uc_isdigit(c[k + 1]) {
            dots += 1;
            k += 1;
            while k < n && uc_isdigit(c[k]) {
                k += 1;
            }
        }
        if dots >= 2 {
            say_int(&mut b, &dg);
            let mut q = j;
            while q + 1 < n && c[q] == b'.' as u32 && uc_isdigit(c[q + 1]) {
                sw(&mut b, "dot");
                q += 1;
                let s = q;
                while q < n && uc_isdigit(c[q]) {
                    q += 1;
                }
                say_int(&mut b, &c[s..q]);
            }
            emit_sb(o, &mut b);
            return q;
        }
    }
    /* decimal */
    let mut fs: i64 = -1;
    let mut fl = 0usize;
    if j + 1 < n && c[j] == b'.' as u32 && uc_isdigit(c[j + 1]) {
        fs = (j + 1) as i64;
        let mut k = j + 1;
        while k < n && uc_isdigit(c[k]) {
            k += 1;
        }
        fl = k - (j + 1);
        j = k;
    }
    let frac: &[u32] = if fs >= 0 { &c[fs as usize..fs as usize + fl] } else { &c[0..0] };

    if *cur != CUR_NONE {
        let has_c = fs >= 0 && fl <= 2;
        let cents = if has_c { to_u64(frac).wrapping_mul(if fl == 1 { 10 } else { 1 }) } else { 0 };
        const MANY: [&str; 4] = ["", "dollars", "euros", "pounds"];
        if fs >= 0 && fl > 2 {
            say_int(&mut b, &dg);
            sw(&mut b, "point");
            say_digits(&mut b, frac);
            sw(&mut b, MANY[*cur as usize]);
        } else {
            let ip = to_u64(&dg);
            /* $5 million */
            let mut done = false;
            if !has_c {
                if let Some((w, we)) = word_after(c, j, 16) {
                    if w == b"million" || w == b"billion" || w == b"trillion" || w == b"thousand" {
                        num_en_cardinal(ip, &mut b);
                        sb_word(&mut b, &w);
                        sw(&mut b, MANY[*cur as usize]);
                        j = we;
                        done = true;
                    }
                }
            }
            if !done {
                say_money(&mut b, *cur, ip, has_c, cents);
            }
        }
        *cur = CUR_NONE;
        emit_sb(o, &mut b);
        return j;
    }

    /* ordinal: 1st, 22nd, 3rd, 4th */
    if fs < 0 && j + 1 < n {
        let a = uc_lower(c[j]);
        let z = uc_lower(c[j + 1]);
        let ord = (a == b's' as u32 && z == b't' as u32)
            || (a == b'n' as u32 && z == b'd' as u32)
            || (a == b'r' as u32 && z == b'd' as u32)
            || (a == b't' as u32 && z == b'h' as u32);
        if ord && !(j + 2 < n && uc_isalpha(c[j + 2])) {
            num_en_ordinal(to_u64(&dg), &mut b);
            emit_sb(o, &mut b);
            return j + 2;
        }
    }
    /* década: 1990s, '90s */
    if fs < 0 && nd == 4 && j < n && c[j] == b's' as u32 && !(j + 1 < n && uc_isalpha(c[j + 1])) && dg[3] == b'0' as u32 {
        let y = to_u64(&dg);
        let mut t = Vec::new();
        say_year(y, &mut t);
        /* última palavra no plural: nineties, hundreds, thousands */
        let ls = match t.iter().rposition(|&c| c == b' ') {
            Some(p) => p + 1,
            None => 0,
        };
        let last = t[ls..].to_vec();
        let l = last.len();
        b.extend_from_slice(&t[..ls]);
        if l > 0 && last[l - 1] == b'y' {
            b.extend_from_slice(&last[..l - 1]);
            b.extend_from_slice(b"ies");
        } else {
            b.extend_from_slice(&last);
            b.extend_from_slice(b"s");
        }
        emit_sb(o, &mut b);
        return j + 1;
    }
    /* ano, só com pista: in 1999, since 2010, May 1990 */
    if fs < 0 && nd == 4 && j - i == 4 {
        let y = to_u64(&dg);
        let p0 = prevw(o, 0);
        let mut ctx = in_list(p0, YEAR_BEFORE) || in_list(p0, MONTHS);
        /* "May 5, 1990": número de dia + vírgula antes */
        if !ctx && o.len() >= 3 && o[o.len() - 1].typ == IT_BREAK && o[o.len() - 1].brk == BRK_COMMA {
            ctx = true;
        }
        if ctx && (1100..=2099).contains(&y) {
            say_year(y, &mut b);
            emit_sb(o, &mut b);
            return j;
        }
    }
    /* dia depois do mês: December 22 -> December twenty second */
    if fs < 0 && nd <= 2 && in_list(prevw(o, 0), MONTHS) {
        let dd = to_u64(&dg);
        if (1..=31).contains(&dd) {
            num_en_ordinal(dd, &mut b);
            emit_sb(o, &mut b);
            return j;
        }
    }

    say_int(&mut b, &dg);
    if fs >= 0 {
        sw(&mut b, "point");
        say_digits(&mut b, frac);
    }
    let mut k = j;
    if k < n && c[k] == b' ' as u32 {
        k += 1;
    }
    if k < n && c[k] == b'%' as u32 {
        sw(&mut b, "percent");
        j = k + 1;
    } else if let Some((ul, u1, un)) = unit_at(UNITS, c, k) {
        sw(&mut b, if fs < 0 && to_u64(&dg) == 1 { u1 } else { un });
        j = k + ul;
    }
    emit_sb(o, &mut b);
    j
}

/* ---------------------------------------------------------------- palavras */

fn parse_word(d: &RoseData, c: &[u32], i: usize, cur: &mut i32, o: &mut ItemVec) -> usize {
    let n = c.len();
    let mut j = i;
    while j < n && (uc_isalpha(c[j]) || (is_apos(c[j]) && j + 1 < n && uc_isalpha(c[j + 1]) && j > i)) {
        j += 1;
    }
    /* posse no plural: the boys' room */
    if j < n && is_apos(c[j]) && j > i && uc_lower(c[j - 1]) == b's' as u32 && !(j + 1 < n && uc_isalpha(c[j + 1])) {
        j += 1;
    }
    let len = j - i;

    let mut w: Vec<u8> = Vec::new();
    let mut allupper = true;
    let mut nlet = 0;
    for k in i..j {
        if uc_isalpha(c[k]) {
            nlet += 1;
            if !uc_isupper(c[k]) {
                allupper = false;
            }
        }
        sb_putcp(&mut w, if is_apos(c[k]) { b'\'' as u32 } else { uc_lower(c[k]) });
    }

    /* e.g., i.e., a.m., U.S.A.: letras soltas com pontos */
    if len == 1 && j + 1 < n && c[j] == b'.' as u32 && uc_isalpha(c[j + 1]) && (j + 2 >= n || !uc_isalpha(c[j + 2])) {
        let mut k = j;
        let mut l: Vec<u32> = vec![c[i]];
        while k + 1 < n && c[k] == b'.' as u32 && uc_isalpha(c[k + 1]) && (k + 2 >= n || !uc_isalpha(c[k + 2])) && l.len() < 16 {
            l.push(c[k + 1]);
            k += 2;
        }
        if k < n && c[k] == b'.' as u32 {
            k += 1;
        }
        let mut key: Vec<u8> = Vec::new();
        for &x in &l {
            if key.len() >= 36 {
                break;
            }
            key.push(uc_lower(x) as u8);
            key.push(b'.');
        }
        let key = cstr(&key).to_vec();
        if let Some(v) = kv_find(&d.abbr, &key) {
            emit_words(o, v);
        } else {
            spell(o, &l);
        }
        return k;
    }

    /* $ depois de US: US$ 5 */
    if j < n && c[j] == b'$' as u32 && w == b"us" {
        let mut k = j + 1;
        if k < n && c[k] == b' ' as u32 {
            k += 1;
        }
        if k < n && uc_isdigit(c[k]) {
            *cur = CUR_USD;
            return j + 1;
        }
    }

    /* abreviação com ponto: Mr., Dr., etc. */
    if j < n && c[j] == b'.' as u32 {
        let mut key = w.clone();
        key.push(b'.');
        let mut v: Option<&[u8]> = kv_find(&d.abbr, &key);
        let mut k = j + 1;
        while k < n && c[k] == b' ' as u32 {
            k += 1;
        }
        /* St. Louis (saint) x Main St. (street) */
        if key == b"st." {
            let mut q: i64 = i as i64 - 1;
            while q >= 0 && c[q as usize] == b' ' as u32 {
                q -= 1;
            }
            while q > 0 && isalnum_cp(c[q as usize - 1]) {
                q -= 1;
            }
            let prev_name = q >= 0 && (q as usize) < i && (uc_isupper(c[q as usize]) || uc_isdigit(c[q as usize]));
            v = Some(if k < n && uc_isupper(c[k]) && !prev_name { b"saint" } else { b"street" });
        }
        /* No. 5 */
        if key == b"no." && !(k < n && uc_isdigit(c[k])) {
            v = None;
        }
        if let Some(v) = v {
            emit_words(o, v);
            if k >= n || c[k] == b'\n' as u32 {
                emit_break(o, BRK_PERIOD);
            }
            return j + 1;
        }
    }

    /* plural de sigla: CDs, URLs */
    if len >= 3 && c[j - 1] == b's' as u32 {
        let up = (i..j - 1).all(|k| uc_isupper(c[k]));
        if up && !pronounceable(&c[i..i + len - 1]) {
            spell(o, &c[i..i + len - 2]);
            let t0 = uc_lower(c[j - 2]) as u8;
            let t = [t0, b'_', b's'];
            push_item(o, IT_WORD, cstr(&t), 0);
            return j;
        }
    }

    /* abreviação sem ponto, só formas que nunca são palavra */
    if let Some(v) = kv_find(&d.abbr, &w) {
        emit_words(o, v);
        return j;
    }

    if nlet == 1 {
        /* "a" e "I" são palavras; outras letras soltas, o nome da letra */
        if w == b"a" || (w == b"i" && c[i] == b'I' as u32) {
            push_item(o, IT_WORD, &w, 0);
        } else {
            spell(o, &c[i..i + 1]);
        }
        return j;
    }

    let hasv = (i..j).any(|k| lvow(c[k]));
    if !hasv && uc_lower(c[i]) < 128 && !(len == 3 && w == b"hmm") {
        /* sem vogal: sigla (HTML, MP3) — "rhythm" tem y e passa */
        spell(o, &c[i..i + len]);
        return j;
    }
    if allupper && nlet >= 2 {
        let known = kv_has(&d.dict, &w) || kv_has(&d.lex, &w);
        if nlet <= 3 && !kv_has(&d.lex, &w) {
            spell(o, &c[i..i + len]);
            return j;
        }
        if nlet <= 5 && !(known && pronounceable(&c[i..i + len])) {
            spell(o, &c[i..i + len]);
            return j;
        }
    }
    push_item(o, IT_WORD, &w, 0);
    j
}

/* ---------------------------------------------------------------- laço */

/// emoji name read as ordinary text: capitals, acronyms (ATM, OK, SOS)
fn emit_name(d: &RoseData, name: &[u8], o: &mut ItemVec) {
    let cc = utf8_to_cps(name);
    let mut cur = CUR_NONE;
    let mut j = 0;
    while j < cc.len() {
        if uc_isalpha(cc[j]) {
            j = parse_word(d, &cc, j, &mut cur, o);
        } else {
            j += 1;
        }
    }
}

pub fn normalize_en(d: &RoseData, utf8: &[u8], level: i32, o: &mut ItemVec) {
    let c = utf8_to_cps(utf8);
    let n = c.len();

    /* um caractere sozinho: nome da letra ou do símbolo */
    {
        let mut a = 0;
        let mut b = n;
        while a < b && uc_isspace(c[a]) {
            a += 1;
        }
        while b > a && uc_isspace(c[b - 1]) {
            b -= 1;
        }
        if b - a == 1 && !uc_isdigit(c[a]) {
            if uc_isalpha(c[a]) {
                spell(o, &c[a..a + 1]);
                if !o.is_empty() {
                    return;
                }
            }
            for s in &d.sym {
                if s.cp.len() == 1 && s.cp[0] == c[a] && !s.text.is_empty() {
                    emit_words(o, &s.text);
                    return;
                }
            }
        }
    }

    let mut cur = CUR_NONE;
    let mut i = 0;
    while i < n {
        let ch = c[i];
        if ch == 0xFE0F || ch == 0xFE0E || ch == 0x200D || ch == 0xFEFF || ch == 0x200B || ch == 0xAD {
            i += 1;
            continue;
        }
        if uc_isspace(ch) {
            let mut nl = 0;
            while i < n && uc_isspace(c[i]) {
                if c[i] == b'\n' as u32 {
                    nl += 1;
                }
                i += 1;
            }
            if nl >= 2 {
                emit_break(o, BRK_PARA);
            }
            continue;
        }
        /* keycap (1️⃣, #️⃣) */
        if i + 1 < n && (c[i + 1] == 0xFE0F || c[i + 1] == 0x20E3) && (uc_isdigit(ch) || ch == b'#' as u32 || ch == b'*' as u32) {
            let (el, en) = emoji_match(d, &c, i);
            if el > 1 {
                if level >= 1 {
                    emit_name(d, en.unwrap_or(b""), o);
                }
                i += el;
                continue;
            }
        }
        if uc_isdigit(ch) {
            i = parse_number(&c, i, &mut cur, o);
            continue;
        }
        if uc_isalpha(ch) {
            i = parse_word(d, &c, i, &mut cur, o);
            continue;
        }

        let prev_alpha = i > 0 && uc_isalpha(c[i - 1]);
        let next_alpha = i + 1 < n && uc_isalpha(c[i + 1]);
        /* well-known: palavras separadas sem pausa */
        if (ch == b'-' as u32 || ch == 0x2010) && prev_alpha && next_alpha {
            i += 1;
            continue;
        }
        /* file.txt, www.example.com */
        if ch == b'.' as u32 && i > 0 && isalnum_cp(c[i - 1]) && i + 1 < n && isalnum_cp(c[i + 1]) {
            push_item(o, IT_WORD, b"dot", 0);
            i += 1;
            continue;
        }
        /* -5 */
        if (ch == b'-' as u32 || ch == 0x2212) && i + 1 < n && uc_isdigit(c[i + 1]) && (i == 0 || !isalnum_cp(c[i - 1])) {
            push_item(o, IT_WORD, b"minus", 0);
            i += 1;
            continue;
        }
        /* $5, €10, £3 */
        if ch == b'$' as u32 || ch == 0x20AC || ch == 0xA3 {
            let mut k = i + 1;
            if k < n && c[k] == b' ' as u32 {
                k += 1;
            }
            if k < n && uc_isdigit(c[k]) {
                cur = if ch == b'$' as u32 {
                    CUR_USD
                } else if ch == 0x20AC {
                    CUR_EUR
                } else {
                    CUR_GBP
                };
                i += 1;
                continue;
            }
        }
        let best = best_symbol(d, &c, i);
        /* emoji: wins when longer than the symbol (skin tone, family, flag) */
        if ch >= 0x2000 {
            let (el, en) = emoji_match(d, &c, i);
            if el > best.map(|b| b.cp.len()).unwrap_or(0) {
                if level >= 1 {
                    emit_name(d, en.unwrap_or(b""), o);
                }
                i += el;
                continue;
            }
        }
        if let Some(best) = best {
            if best.level <= level {
                emit_words(o, &best.text);
            }
            emit_break(o, best.brk);
            i += best.cp.len();
            continue;
        }
        i += 1;
    }
}
