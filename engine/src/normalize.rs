//! Normalização: texto UTF-8 -> lista de palavras (minúsculas) e pausas.
//! Números, datas, horas, moeda, porcentagem, ordinais, siglas,
//! abreviações e símbolos (com níveis de pontuação do NVDA).

use crate::data::{kv_find, RoseData, LANG_EN};
use crate::numbers::{num_cardinal, num_ordinal};
use crate::util::*;

const CUR_NONE: i32 = 0;
const CUR_BRL: i32 = 1;
const CUR_USD: i32 = 2;
const CUR_EUR: i32 = 3;
const CUR_GBP: i32 = 4;

/* ---- contexto ----
 * Formatos ambíguos (12:44, 12/10/2026, XXI) só são interpretados quando o
 * texto confirma: "às 12:44", "dia 12/10", "século XXI". Sem pista, leitura
 * literal. Uma expansão também vale para a seguinte ligada por "e", "a",
 * "às"...: "das 10:00 às 12:00", "séculos XIX e XX". */
const CTX_NONE: i32 = 0;
const CTX_TIME: i32 = 1;
const CTX_DATE: i32 = 2;
const CTX_ROM_CARD: i32 = 3;
const CTX_ROM_ORD: i32 = 4;
const CTX_ROM_ORDF: i32 = 5;

#[derive(Clone, Copy)]
struct NCtx {
    end: usize,
    kind: i32,
}

fn sw(b: &mut Vec<u8>, s: &str) {
    sb_word(b, s.as_bytes());
}

/// palavra antes de uma vírgula: "segunda, 12/10"
fn prevw_comma(o: &ItemVec) -> Option<&[u8]> {
    let n = o.len();
    if n < 2 {
        return None;
    }
    let i = n - 1;
    if o[i].typ != IT_BREAK || o[i].brk > BRK_COMMA {
        return None;
    }
    if o[i - 1].typ == IT_WORD {
        Some(&o[i - 1].text)
    } else {
        None
    }
}

const CHAIN_W: &[&str] = &["e", "a", "à", "às", "ao", "aos", "até", "ou"];

/// continuação de uma expansão anterior do mesmo tipo?
fn chained(o: &ItemVec, x: &NCtx, kind: i32) -> bool {
    if x.kind != kind || x.end == 0 || x.end > o.len() {
        return false;
    }
    for i in x.end..o.len() {
        if o[i].typ == IT_BREAK {
            return false;
        }
    }
    if o.len() == x.end {
        return true; /* 10:00-12:00 */
    }
    o.len() - x.end == 1 && in_list(Some(&o[o.len() - 1].text), CHAIN_W)
}

/// palavra (só letras, minúsculas) que começa em c[k], pulando um espaço.
/// wl: tamanho do buffer do C (guarda wl-1 letras). Devolve (palavra, fim).
fn word_after(c: &[u32], k: usize, wl: usize) -> Option<(Vec<u8>, usize)> {
    let n = c.len();
    let mut k = k;
    if k < n && c[k] == b' ' as u32 {
        k += 1;
    }
    let s = k;
    while k < n && uc_isalpha(c[k]) {
        k += 1;
    }
    if k == s {
        return None;
    }
    let mut w = Vec::new();
    for q in s..k {
        if w.len() >= wl - 1 {
            break;
        }
        let lc = uc_lower(c[q]);
        if lc >= 128 {
            return None;
        }
        w.push(lc as u8);
    }
    Some((w, k))
}

const TIME_BEFORE: &[&str] = &[
    "às", "as", "das", "até", "desde", "pelas", "entre", "hora", "horas", "horário", "horários",
];
const TIME_AFTER: &[&str] = &["h", "hs", "hr", "hrs", "hora", "horas"];
const WEEKDAYS: &[&str] = &[
    "segunda", "terça", "quarta", "quinta", "sexta", "sábado", "domingo", "feira", "hoje", "ontem", "amanhã",
];
/* data com dia, mês e ano */
const DATE3_BEFORE: &[&str] = &[
    "dia", "dias", "em", "de", "desde", "até", "entre", "no", "data", "datas", "datado", "datada", "vencimento",
    "nascimento", "nascido", "nascida",
];
/* dia e mês sem ano ("1/2" é ambíguo demais): só com pista forte */
const DATE2_BEFORE: &[&str] = &["dia", "dias"];

fn time_ctx(o: &ItemVec, x: &NCtx) -> bool {
    in_list(prevw(o, 0), TIME_BEFORE) || chained(o, x, CTX_TIME)
}

fn date_ctx(o: &ItemVec, x: &NCtx, with_year: bool) -> bool {
    let p = prevw(o, 0);
    if in_list(p, if with_year { DATE3_BEFORE } else { DATE2_BEFORE }) || in_list(p, WEEKDAYS) {
        return true;
    }
    if in_list(prevw_comma(o), WEEKDAYS) {
        return true;
    }
    chained(o, x, CTX_DATE)
}

/* ---- letras ---- */

fn letter_name(c: u32) -> Option<&'static str> {
    const NAMES: [&str; 26] = [
        "á", "bê", "cê", "dê", "é", "éfe", "gê", "agá", "i", "jóta", "cá", "éle", "ême", "êne", "ó", "pê", "quê",
        "érre", "ésse", "tê", "u", "vê", "dáblio", "xis", "ípsilon", "zê",
    ];
    let c = uc_lower(c);
    if (b'a' as u32..=b'z' as u32).contains(&c) {
        return Some(NAMES[(c - b'a' as u32) as usize]);
    }
    match c {
        0xE7 => Some("cê cedilha"),
        0xE1 | 0xE0 | 0xE2 | 0xE3 => Some("á"),
        0xE9 | 0xEA => Some("é"),
        0xED => Some("i"),
        0xF3 | 0xF4 | 0xF5 => Some("ó"),
        0xFA | 0xFC => Some("u"),
        _ => None,
    }
}

/// Nome de um caractere sozinho (soletrando, digitando): "o" é "ó", não o artigo.
fn char_name(c: u32) -> Option<&'static str> {
    let c = uc_lower(c);
    let r = match c {
        0xE1 => "á agudo",
        0xE0 => "á crase",
        0xE2 => "á circunflexo",
        0xE3 => "á til",
        0xE4 => "á trema",
        0xE5 => "á com anel",
        0xE6 => "á é ligados",
        0xE9 => "é agudo",
        0xE8 => "é grave",
        0xEA => "ê circunflexo",
        0xEB => "é trema",
        0xED => "i agudo",
        0xEC => "i grave",
        0xEE => "i circunflexo",
        0xEF => "i trema",
        0xF3 => "ó agudo",
        0xF2 => "ó grave",
        0xF4 => "ô circunflexo",
        0xF5 => "ó til",
        0xF6 => "ó trema",
        0xF8 => "ó cortado",
        0xFA => "u agudo",
        0xF9 => "u grave",
        0xFB => "u circunflexo",
        0xFC => "u trema",
        0xFD => "ípsilon agudo",
        0xF1 => "êne til",
        0xE7 => "cê cedilha",
        0xDF => "ésse alemão",
        _ => "",
    };
    if !r.is_empty() {
        return Some(r);
    }
    const GREEK: [&str; 25] = [
        "alfa", "beta", "gama", "delta", "épsilon", "zeta", "eta", "teta", "iota", "capa", "lambda", "mi", "ni", "csi",
        "ômicron", "pi", "rô", "sigma final", "sigma", "tau", "ípsilon", "fi", "qui", "psi", "ômega",
    ];
    if (0x3B1..=0x3C9).contains(&c) {
        return Some(GREEK[(c - 0x3B1) as usize]);
    }
    letter_name(c)
}

fn spell(o: &mut ItemVec, c: &[u32]) {
    for &x in c {
        if let Some(nm) = letter_name(x) {
            emit_words(o, nm.as_bytes());
        }
    }
}

fn base_letter(c: u32) -> u32 {
    let c = uc_lower(c);
    match c {
        0xE1 | 0xE0 | 0xE2 | 0xE3 => b'a' as u32,
        0xE9 | 0xEA => b'e' as u32,
        0xED => b'i' as u32,
        0xF3 | 0xF4 | 0xF5 => b'o' as u32,
        0xFA | 0xFC => b'u' as u32,
        0xE7 => b'c' as u32,
        _ => c,
    }
}

fn isv(c: u32) -> bool {
    let c = base_letter(c);
    c == b'a' as u32 || c == b'e' as u32 || c == b'i' as u32 || c == b'o' as u32 || c == b'u' as u32 || c == b'y' as u32
}

fn onset2(a: u32, b: u32) -> bool {
    let a = base_letter(a);
    let b = base_letter(b);
    a < 128 && strchr(b"pbtdcgfvk", a as u8) && (b == b'l' as u32 || b == b'r' as u32)
}

/// Sigla em maiúsculas: dá para ler como palavra? (ONU sim, CPF/IBGE não)
fn pronounceable(c: &[u32]) -> bool {
    let n = c.len();
    let mut hasv = false;
    let mut hasc = false;
    for &x in c {
        if isv(x) {
            hasv = true;
        } else {
            hasc = true;
        }
    }
    if !hasv || !hasc {
        return false; /* EUA, UE: só vogais também soletra */
    }
    for k in 0..n {
        if isv(c[k]) {
            continue;
        }
        let b = base_letter(c[k]);
        if k + 1 < n && isv(c[k + 1]) {
            continue;
        }
        if k + 1 < n && base_letter(c[k + 1]) == b'h' as u32 && (b == b'c' as u32 || b == b'l' as u32 || b == b'n' as u32) {
            continue;
        }
        if k + 2 < n && onset2(c[k], c[k + 1]) && isv(c[k + 2]) {
            continue;
        }
        /* uma consoante de fim de sílaba, logo depois da vogal (ONU, Detran);
           duas seguidas (INSS, OMS) não */
        if k > 0 && isv(c[k - 1]) && b < 128 && strchr(b"lrsmnzx", b as u8) {
            continue;
        }
        return false;
    }
    true
}

/* ---- algarismos romanos ---- */

/// valor de I..MMMCMXCIX em maiúsculas e na forma canônica; 0 se não for
fn roman_value(c: &[u32]) -> i32 {
    const R: [[&str; 10]; 4] = [
        ["", "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX"],
        ["", "X", "XX", "XXX", "XL", "L", "LX", "LXX", "LXXX", "XC"],
        ["", "C", "CC", "CCC", "CD", "D", "DC", "DCC", "DCCC", "CM"],
        ["", "M", "MM", "MMM", "", "", "", "", "", ""],
    ];
    let len = c.len();
    if !(1..=15).contains(&len) {
        return 0;
    }
    let mut s = Vec::with_capacity(len);
    for &x in c {
        if x >= 128 || !strchr(b"IVXLCDM", x as u8) {
            return 0;
        }
        s.push(x as u8);
    }
    /* tenta as dezenas de milhar para baixo, casando o prefixo mais longo */
    let mut pos = 0usize;
    let mut v = 0i32;
    let mut mul = 1000;
    for g in (0..4).rev() {
        let mut best = 0;
        let mut bl = 0usize;
        for dgt in 1..=9 {
            let r = R[g][dgt].as_bytes();
            let l = r.len();
            if l != 0 && l > bl && s[pos..].starts_with(r) {
                best = dgt as i32;
                bl = l;
            }
        }
        pos += bl;
        v += best * mul;
        mul /= 10;
    }
    if pos == len {
        v
    } else {
        0
    }
}

const ROM_CARD_BEFORE: &[&str] = &[
    "século", "séculos", "capítulo", "capítulos", "volume", "volumes", "parte", "partes", "tomo", "tomos", "ato",
    "atos", "livro", "fascículo", "título", "anexo", "anexos", "fase", "seção", "cena",
];
const ROM_TITLES: &[&str] = &[
    "rei", "rainha", "papa", "imperador", "imperatriz", "dom", "dona", "príncipe", "princesa", "czar", "czarina",
    "duque", "duquesa", "conde", "condessa",
];
const ROM_TITLES_F: &[&str] = &["rainha", "imperatriz", "dona", "princesa", "czarina", "duquesa", "condessa"];
const ROM_NAMES: &[&str] = &[
    "pedro", "joão", "paulo", "luís", "luiz", "henrique", "carlos", "jorge", "eduardo", "filipe", "felipe", "afonso",
    "manuel", "fernando", "bento", "pio", "leão", "gregório", "napoleão", "ricardo", "guilherme", "frederico",
    "francisco", "inocêncio", "clemente", "bonifácio", "urbano", "sebastião", "dinis", "alexandre", "nicolau", "ivan",
    "gustavo", "constantino", "justiniano", "otávio", "luís", "sancho", "jaime", "estêvão", "vítor", "humberto",
    "juan", "elizabeth", "isabel", "maria", "catarina", "vitória", "ana", "leonor",
];
const ROM_NAMES_F: &[&str] = &["elizabeth", "isabel", "maria", "catarina", "vitória", "ana", "leonor"];

/// que leitura o contexto pede para o romano em c[..j)?
fn roman_ctx(c: &[u32], j: usize, o: &ItemVec, x: &NCtx) -> i32 {
    let p0 = prevw(o, 0);
    let p1 = prevw(o, 1);
    if in_list(p0, ROM_CARD_BEFORE) {
        return CTX_ROM_CARD;
    }
    /* D. Pedro II, Luís XIV, rei Fulano III, João Paulo II */
    if in_list(p0, ROM_NAMES) || (p0.is_some() && in_list(p1, ROM_TITLES)) {
        let fem = in_list(p0, ROM_NAMES_F) || in_list(p1, ROM_TITLES_F);
        return if fem { CTX_ROM_ORDF } else { CTX_ROM_ORD };
    }
    /* I Guerra Mundial */
    if let Some((w, _)) = word_after(c, j, 16) {
        if w == b"guerra" {
            return CTX_ROM_ORDF;
        }
    }
    for k in CTX_ROM_CARD..=CTX_ROM_ORDF {
        if chained(o, x, k) {
            return k;
        }
    }
    CTX_NONE
}

/* ---- nomes estrangeiros com trema ---- */

/// Müller, Schröder, Händel: ä/ö/ü (fora de gü/qü do português antigo) marcam
/// palavra germânica, com acento na primeira sílaba.
fn umlaut_word(low: &[u32], out: &mut Vec<u8>) -> bool {
    let ll = low.len();
    let mut has = false;
    let mut acc = false;
    for k in 0..ll {
        let ch = low[k];
        if ch == 0xE4 || ch == 0xF6 {
            has = true;
        } else if ch == 0xFC && !(k > 0 && (low[k - 1] == b'g' as u32 || low[k - 1] == b'q' as u32)) {
            has = true;
        } else if matches!(ch, 0xE1 | 0xE9 | 0xED | 0xF3 | 0xFA | 0xE2 | 0xEA | 0xF4) {
            acc = true;
        }
    }
    if !has {
        return false;
    }
    let mut done = acc; /* já tem acento gráfico: respeita */
    for k in 0..ll {
        let mut ch = low[k];
        let vow = ch == b'a' as u32
            || ch == b'e' as u32
            || ch == b'i' as u32
            || ch == b'o' as u32
            || ch == b'u' as u32
            || ch == 0xE4
            || ch == 0xF6
            || ch == 0xFC;
        if vow && !done {
            ch = match ch {
                0x61 => 0xE1,
                0x65 | 0xE4 => 0xE9,
                0x69 | 0xFC => 0xED,
                0x6F => 0xF3,
                0x75 => 0xFA,
                0xF6 => 0xEA,
                _ => ch,
            };
            done = true;
        } else if ch == 0xE4 || ch == 0xF6 {
            ch = b'e' as u32;
        } else if ch == 0xFC && !(k > 0 && (low[k - 1] == b'g' as u32 || low[k - 1] == b'q' as u32)) {
            ch = b'i' as u32;
        }
        sb_putcp(out, ch);
    }
    true
}

/* ---- números ---- */

/// Unidade logo depois de um número: 5 m, 2 l, 30 °C, 1 km/h
const UNITS: &[(&str, &str, &str)] = &[
    ("km/h", "quilômetro por hora", "quilômetros por hora"),
    ("°C", "grau célsios", "graus célsios"),
    ("°F", "grau fárenrráit", "graus fárenrráit"),
    ("°", "grau", "graus"),
    ("km", "quilômetro", "quilômetros"),
    ("cm", "centímetro", "centímetros"),
    ("mm", "milímetro", "milímetros"),
    ("m²", "metro quadrado", "metros quadrados"),
    ("m³", "metro cúbico", "metros cúbicos"),
    ("m", "metro", "metros"),
    ("kg", "quilo", "quilos"),
    ("mg", "miligrama", "miligramas"),
    ("g", "grama", "gramas"),
    ("ml", "mililitro", "mililitros"),
    ("mL", "mililitro", "mililitros"),
    ("l", "litro", "litros"),
    ("L", "litro", "litros"),
    ("ms", "milissegundo", "milissegundos"),
    ("min", "minuto", "minutos"),
    ("s", "segundo", "segundos"),
    ("TB", "terabáite", "terabáites"),
    ("GB", "gigabáite", "gigabáites"),
    ("MB", "megabáite", "megabáites"),
    ("KB", "quilobáite", "quilobáites"),
    ("kB", "quilobáite", "quilobáites"),
    ("GHz", "gigarrértis", "gigarrértis"),
    ("MHz", "megarrértis", "megarrértis"),
    ("kHz", "quilorrértis", "quilorrértis"),
    ("Hz", "rértis", "rértis"),
];

pub(crate) fn unit_at(
    units: &[(&'static str, &'static str, &'static str)],
    c: &[u32],
    k: usize,
) -> Option<(usize, &'static str, &'static str)> {
    let n = c.len();
    for u in units {
        let sc = utf8_to_cps(u.0.as_bytes());
        let sl = sc.len();
        let mut ok = k + sl <= n;
        let mut q = 0;
        while ok && q < sl {
            if c[k + q] != sc[q] {
                ok = false;
            }
            q += 1;
        }
        if !ok {
            continue;
        }
        if k + sl < n && isalnum_cp(c[k + sl]) {
            continue; /* "5 mesas" não é 5 metros */
        }
        return Some((sl, u.1, u.2));
    }
    None
}

fn say_digits(b: &mut Vec<u8>, d: &[u32]) {
    for &x in d {
        if uc_isdigit(x) {
            num_cardinal((x - b'0' as u32) as u64, false, b);
        }
    }
}

pub(crate) fn to_u64(d: &[u32]) -> u64 {
    let mut v: u64 = 0;
    for &x in d {
        if uc_isdigit(x) {
            v = v.wrapping_mul(10).wrapping_add((x - b'0' as u32) as u64);
        }
    }
    v
}

/// Inteiro "natural": dígitos soltos se tiver zero à esquerda ou for longo.
fn say_int(b: &mut Vec<u8>, d: &[u32], fem: bool) {
    let n = d.len();
    if n > 15 || (n > 1 && d[0] == b'0' as u32) {
        say_digits(b, d);
    } else {
        num_cardinal(to_u64(d), fem, b);
    }
}

fn say_frac(b: &mut Vec<u8>, d: &[u32]) {
    let n = d.len();
    let mut z = 0;
    while z < n && d[z] == b'0' as u32 {
        sw(b, "zero");
        z += 1;
    }
    if z < n {
        if n - z <= 3 {
            num_cardinal(to_u64(&d[z..]), false, b);
        } else {
            say_digits(b, &d[z..]);
        }
    }
}

const MONTHS: [&str; 13] = [
    "", "janeiro", "fevereiro", "março", "abril", "maio", "junho", "julho", "agosto", "setembro", "outubro",
    "novembro", "dezembro",
];

/// Divide c[i..j) por um separador; devolve número de partes (guarda até 8).
fn split_parts(c: &[u32], i: usize, j: usize, sep: u32, ps: &mut [usize; 8], pl: &mut [usize; 8]) -> usize {
    let mut np = 0;
    let mut s = i;
    for k in i..=j {
        if k == j || c[k] == sep {
            if np < 8 {
                ps[np] = s;
                pl[np] = k - s;
            }
            np += 1;
            s = k + 1;
        }
    }
    np
}

fn all_digits(c: &[u32], s: usize, l: usize) -> bool {
    if l == 0 {
        return false;
    }
    (0..l).all(|k| uc_isdigit(c[s + k]))
}

fn say_time(b: &mut Vec<u8>, h: u64, m: u64, has_m: bool, s: u64, has_s: bool) {
    num_cardinal(h, true, b);
    sw(b, if h == 1 { "hora" } else { "horas" });
    if has_m && m != 0 {
        sw(b, "e");
        num_cardinal(m, false, b);
        sw(b, if m == 1 { "minuto" } else { "minutos" });
    }
    if has_s && s != 0 {
        sw(b, "e");
        num_cardinal(s, false, b);
        sw(b, if s == 1 { "segundo" } else { "segundos" });
    }
}

fn say_currency(b: &mut Vec<u8>, cur: i32, ip: u64, has_cents: bool, cents: u64) {
    const ONE: [&str; 5] = ["", "real", "dólar", "euro", "libra"];
    const MANY: [&str; 5] = ["", "reais", "dólares", "euros", "libras"];
    let fem = cur == CUR_GBP;
    if ip != 0 || !(has_cents && cents != 0) {
        num_cardinal(ip, fem, b);
        if ip >= 1000000 && ip % 1000000 == 0 {
            sw(b, "de");
        }
        sw(b, if ip == 1 { ONE[cur as usize] } else { MANY[cur as usize] });
    }
    if has_cents && cents != 0 {
        if ip != 0 {
            sw(b, "e");
        }
        num_cardinal(cents, false, b);
        sw(b, if cents == 1 { "centavo" } else { "centavos" });
    }
}

/// Lê um número a partir de c[i]. Devolve o índice seguinte.
fn parse_number(c: &[u32], i: usize, pending_cur: &mut i32, o: &mut ItemVec, x: &mut NCtx) -> usize {
    let n = c.len();
    let mut b: Vec<u8> = Vec::new();
    let mut j = i;
    let mut commas = 0;
    while j < n {
        if uc_isdigit(c[j]) {
            j += 1;
            continue;
        }
        if (c[j] == b'.' as u32 || c[j] == b',' as u32 || c[j] == b':' as u32 || c[j] == b'/' as u32)
            && j + 1 < n
            && uc_isdigit(c[j + 1])
        {
            if c[j] == b',' as u32 {
                commas += 1;
                if commas > 1 {
                    break;
                }
            }
            j += 1;
            continue;
        }
        break;
    }

    let mut has_slash = false;
    let mut has_colon = false;
    let mut has_dot = false;
    let mut comma_at: i64 = -1;
    for k in i..j {
        if c[k] == b'/' as u32 {
            has_slash = true;
        } else if c[k] == b':' as u32 {
            has_colon = true;
        } else if c[k] == b'.' as u32 {
            has_dot = true;
        } else if c[k] == b',' as u32 {
            comma_at = k as i64;
        }
    }

    let mut ps = [0usize; 8];
    let mut pl = [0usize; 8];

    if has_slash {
        let np = split_parts(c, i, j, b'/' as u32, &mut ps, &mut pl);
        if (np == 3 || np == 2)
            && pl[0] <= 2
            && pl[1] <= 2
            && (np == 2 || pl[2] == 2 || pl[2] == 4)
            && all_digits(c, ps[0], pl[0])
            && all_digits(c, ps[1], pl[1])
            && (np == 2 || all_digits(c, ps[2], pl[2]))
            && date_ctx(o, x, np == 3)
        {
            let dd = to_u64(&c[ps[0]..ps[0] + pl[0]]);
            let mm = to_u64(&c[ps[1]..ps[1] + pl[1]]);
            if (1..=31).contains(&dd) && (1..=12).contains(&mm) {
                if dd == 1 {
                    sw(&mut b, "primeiro");
                } else {
                    num_cardinal(dd, false, &mut b);
                }
                sw(&mut b, "de");
                sw(&mut b, MONTHS[mm as usize]);
                if np == 3 {
                    sw(&mut b, "de");
                    num_cardinal(to_u64(&c[ps[2]..ps[2] + pl[2]]), false, &mut b);
                }
                emit_sb(o, &mut b);
                x.end = o.len();
                x.kind = CTX_DATE;
                return j;
            }
        }
        for k in 0..np.min(8) {
            if k != 0 {
                sw(&mut b, "barra");
            }
            say_int(&mut b, &c[ps[k]..ps[k] + pl[k]], false);
        }
        emit_sb(o, &mut b);
        return j;
    }

    if has_colon {
        let np = split_parts(c, i, j, b':' as u32, &mut ps, &mut pl);
        if (np == 2 || np == 3) && pl[0] <= 2 && pl[1] == 2 && (np == 2 || pl[2] == 2) {
            let h = to_u64(&c[ps[0]..ps[0] + pl[0]]);
            let m = to_u64(&c[ps[1]..ps[1] + pl[1]]);
            let s = if np == 3 { to_u64(&c[ps[2]..ps[2] + pl[2]]) } else { 0 };
            let mut we = j;
            let mut after = false;
            if let Some((w, e)) = word_after(c, j, 8) {
                we = e;
                after = in_list(Some(&w), TIME_AFTER) && !(we < n && isalnum_cp(c[we]));
            }
            if h < 24 && m < 60 && s < 60 && (after || time_ctx(o, x)) {
                say_time(&mut b, h, m, true, s, np == 3);
                emit_sb(o, &mut b);
                x.end = o.len();
                x.kind = CTX_TIME;
                return if after { we } else { j };
            }
        }
        for k in 0..np.min(8) {
            if k != 0 {
                sw(&mut b, "dois pontos");
            }
            say_int(&mut b, &c[ps[k]..ps[k] + pl[k]], false);
        }
        emit_sb(o, &mut b);
        return j;
    }

    /* parte inteira e fracionária */
    let int_end = if comma_at >= 0 { comma_at as usize } else { j };
    let mut frac_s = if comma_at >= 0 { comma_at as usize + 1 } else { j };
    let mut frac_l = j - frac_s;
    let mut idig: Vec<u32> = Vec::new();
    let mut dot_decimal = false;

    if has_dot {
        let np = split_parts(c, i, int_end, b'.' as u32, &mut ps, &mut pl);
        let mut thousands = (2..=8).contains(&np) && pl[0] >= 1 && pl[0] <= 3;
        let mut k = 1;
        while k < np && k < 8 && thousands {
            if pl[k] != 3 {
                thousands = false;
            }
            k += 1;
        }
        if np > 8 {
            thousands = false;
        }
        if thousands {
            for k in i..int_end {
                if idig.len() >= 64 {
                    break;
                }
                if uc_isdigit(c[k]) {
                    idig.push(c[k]);
                }
            }
        } else if np == 2 && comma_at < 0 {
            /* 1.5 -> "um ponto cinco" */
            for k in ps[0]..ps[0] + pl[0] {
                if idig.len() >= 64 {
                    break;
                }
                idig.push(c[k]);
            }
            frac_s = ps[1];
            frac_l = pl[1];
            dot_decimal = true;
        } else {
            /* 192.168.0.1 e afins */
            for k in 0..np.min(8) {
                if k != 0 {
                    sw(&mut b, "ponto");
                }
                say_int(&mut b, &c[ps[k]..ps[k] + pl[k]], false);
            }
            if comma_at >= 0 {
                sw(&mut b, "vírgula");
                say_frac(&mut b, &c[frac_s..frac_s + frac_l]);
            }
            emit_sb(o, &mut b);
            *pending_cur = CUR_NONE;
            return j;
        }
    } else {
        for k in i..int_end {
            if idig.len() >= 64 {
                break;
            }
            idig.push(c[k]);
        }
    }

    let has_frac = (comma_at >= 0 || dot_decimal) && frac_l > 0;
    let frac = &c[frac_s..frac_s + frac_l];

    /* moeda */
    if *pending_cur != CUR_NONE {
        let mut cents = 0u64;
        let mut has_c = false;
        if has_frac && frac_l <= 2 {
            cents = to_u64(frac);
            if frac_l == 1 {
                cents *= 10;
            }
            has_c = true;
        }
        if has_frac && frac_l > 2 {
            say_int(&mut b, &idig, false);
            sw(&mut b, "vírgula");
            say_frac(&mut b, frac);
            const MANY: [&str; 5] = ["", "reais", "dólares", "euros", "libras"];
            sw(&mut b, MANY[*pending_cur as usize]);
        } else {
            say_currency(&mut b, *pending_cur, to_u64(&idig), has_c, cents);
        }
        *pending_cur = CUR_NONE;
        emit_sb(o, &mut b);
        return j;
    }

    /* sufixos: 10h30, 1º, 2ª, 50% */
    if !has_frac && j < n && (c[j] == b'h' as u32 || c[j] == b'H' as u32) && !(j + 1 < n && uc_isalpha(c[j + 1])) {
        let h = to_u64(&idig);
        let k = j + 1;
        let mut ml = 0;
        while k + ml < n && ml < 2 && uc_isdigit(c[k + ml]) {
            ml += 1;
        }
        if h < 24 {
            let m = if ml != 0 { to_u64(&c[k..k + ml]) } else { 0 };
            if m < 60 && !(k + ml < n && isalnum_cp(c[k + ml])) {
                say_time(&mut b, h, m, ml > 0, 0, false);
                emit_sb(o, &mut b);
                x.end = o.len();
                x.kind = CTX_TIME;
                return k + ml;
            }
        }
    }

    if !has_frac && j < n && (c[j] == 0xBA || c[j] == 0xAA) {
        num_ordinal(to_u64(&idig) as u32, c[j] == 0xAA, &mut b);
        emit_sb(o, &mut b);
        return j + 1;
    }

    say_int(&mut b, &idig, false);
    if has_frac {
        sw(&mut b, if dot_decimal { "ponto" } else { "vírgula" });
        say_frac(&mut b, frac);
    }

    let mut j = j;
    let mut k = j;
    if k < n && c[k] == b' ' as u32 {
        k += 1;
    }
    if k < n && c[k] == b'%' as u32 {
        sw(&mut b, "por cento");
        j = k + 1;
    } else if let Some((ul, u1, un)) = unit_at(UNITS, c, k) {
        sw(&mut b, if !has_frac && to_u64(&idig) == 1 { u1 } else { un });
        j = k + ul;
    }
    emit_sb(o, &mut b);
    j
}

/* ---- palavras ---- */

fn lower_word(c: &[u32]) -> Vec<u8> {
    let mut h = Vec::new();
    for &x in c {
        sb_putcp(&mut h, uc_lower(x));
    }
    h
}

fn parse_word(d: &RoseData, c: &[u32], i: usize, pending_cur: &mut i32, o: &mut ItemVec, x: &mut NCtx) -> usize {
    let n = c.len();
    let mut j = i;
    while j < n && uc_isalpha(c[j]) {
        j += 1;
    }
    let len = j - i;

    /* palavra composta que está inteira no léxico: e-mail */
    if j + 1 < n && c[j] == b'-' as u32 && uc_isalpha(c[j + 1]) {
        let mut j2 = j;
        while j2 + 1 < n && c[j2] == b'-' as u32 && uc_isalpha(c[j2 + 1]) {
            j2 += 1;
            while j2 < n && uc_isalpha(c[j2]) {
                j2 += 1;
            }
        }
        let h = lower_word(&c[i..j2]);
        if kv_find(&d.lex, &h).is_some() || kv_find(&d.est, &h).is_some() {
            push_item(o, IT_WORD, &h, 0);
            return j2;
        }
    }

    let ll = if len < 128 { len } else { 127 };
    let mut allupper = len >= 2;
    let mut low: Vec<u32> = Vec::with_capacity(ll);
    let mut w: Vec<u8> = Vec::new();
    for k in 0..len {
        if !uc_isupper(c[i + k]) {
            allupper = false;
        }
        let lc = uc_lower(c[i + k]);
        if k < ll {
            low.push(lc);
        }
        sb_putcp(&mut w, lc);
    }

    /* palavra estrangeira da tabela, antes de virar sigla: DJ, McDonald's */
    if !d.est.is_empty() {
        if j + 1 < n && (c[j] == b'\'' as u32 || c[j] == 0x2019) && c[j + 1] == b's' as u32 && (j + 2 >= n || !uc_isalpha(c[j + 2])) {
            let mut ws = w.clone();
            ws.push(b's');
            if kv_find(&d.est, &ws).is_some() {
                push_item(o, IT_WORD, &ws, 0);
                return j + 2;
            }
        }
        if kv_find(&d.est, &w).is_some() {
            push_item(o, IT_WORD, &w, 0);
            return j;
        }
    }

    /* R$ 10, US$ 5 */
    if j < n && c[j] == b'$' as u32 && (w == b"r" || w == b"us") {
        let mut k = j + 1;
        if k < n && c[k] == b' ' as u32 {
            k += 1;
        }
        if k < n && uc_isdigit(c[k]) {
            *pending_cur = if w == b"r" { CUR_BRL } else { CUR_USD };
            return j + 1;
        }
    }

    /* D. Pedro, D. Maria: "dom"/"dona" só antes de nome de nobre conhecido
       (em "Maria D. Silva" o D. é inicial) */
    if len == 1 && c[i] == b'D' as u32 && j + 2 < n && c[j] == b'.' as u32 && c[j + 1] == b' ' as u32 && uc_isupper(c[j + 2]) {
        let mut nx: Vec<u8> = Vec::new();
        let mut k = j + 2;
        while k < n && uc_isalpha(c[k]) {
            sb_putcp(&mut nx, uc_lower(c[k]));
            k += 1;
        }
        let royal = in_list(Some(&nx), ROM_NAMES);
        let fem = in_list(Some(&nx), ROM_NAMES_F);
        if royal {
            push_item(o, IT_WORD, if fem { b"dona" } else { b"dom" }, 0);
            return j + 1;
        }
    }

    /* abreviação com ponto ou indicador ordinal: "sr.", "nº" */
    if j < n && (c[j] == b'.' as u32 || c[j] == 0xBA || c[j] == 0xAA) {
        let mut key = w.clone();
        sb_putcp(&mut key, c[j]);
        if let Some(v) = kv_find(&d.abbr, &key) {
            emit_words(o, v);
            /* "etc." no fim da frase ainda encerra a frase */
            let mut k = j + 1;
            while k < n && c[k] == b' ' as u32 {
                k += 1;
            }
            if c[j] == b'.' as u32 && (k >= n || c[k] == b'\n' as u32) {
                emit_break(o, BRK_PERIOD);
            }
            return j + 1;
        }
    }

    /* algarismo romano, só com contexto: século XXI, D. Pedro II, II Guerra */
    /* "Maria D. Silva": letra com ponto antes de outro nome é inicial */
    let initial = len == 1 && j + 2 < n && c[j] == b'.' as u32 && c[j + 1] == b' ' as u32 && uc_isupper(c[j + 2]);
    if len <= 9 && !initial {
        let rv = roman_value(&c[i..i + len]);
        let kind = if rv > 0 { roman_ctx(c, j, o, x) } else { CTX_NONE };
        if kind != CTX_NONE {
            let mut r: Vec<u8> = Vec::new();
            if kind == CTX_ROM_CARD || rv > 10 {
                num_cardinal(rv as u64, false, &mut r);
            } else {
                num_ordinal(rv as u32, kind == CTX_ROM_ORDF, &mut r);
            }
            emit_sb(o, &mut r);
            x.end = o.len();
            x.kind = kind;
            return j;
        }
    }

    /* plural de sigla: ONGs, CDs, PMs */
    let mut plural = false;
    if len >= 3 && len < 128 && c[i + len - 1] == b's' as u32 {
        plural = true;
        for k in 0..len - 1 {
            if !uc_isupper(c[i + k]) {
                plural = false;
            }
        }
    }
    if plural {
        let bl = ll - 1;
        let mut base: Vec<u8> = Vec::new();
        for k in 0..bl {
            sb_putcp(&mut base, low[k]);
        }
        let n0 = o.len();
        if let Some(ab) = kv_find(&d.abbr, &base) {
            emit_words(o, ab);
        } else if !pronounceable(&low[..bl]) {
            spell(o, &low[..bl]);
        } else {
            push_item(o, IT_WORD, &base, 0);
        }
        if o.len() > n0 && o.last().unwrap().typ == IT_WORD {
            o.last_mut().unwrap().text.push(b's');
        }
        return j;
    }

    if let Some(v) = kv_find(&d.abbr, &w) {
        emit_words(o, v);
        return j;
    }

    if len == 1 {
        let lc = low[0];
        if lc == b'a' as u32
            || lc == b'e' as u32
            || lc == b'o' as u32
            || lc == 0xE0
            || lc == 0xE9
            || lc == 0xE1
            || lc == 0xF3
            || lc == 0xF4
        {
            push_item(o, IT_WORD, &w, 0);
        } else {
            spell(o, &low[..1]);
        }
        return j;
    }

    let hasv = low.iter().any(|&v| isv(v));
    if !hasv || (allupper && len <= 6 && !pronounceable(&low)) {
        spell(o, &low);
        return j;
    }

    let mut g: Vec<u8> = Vec::new();
    if umlaut_word(&low, &mut g) {
        push_item(o, IT_WORD, &g, 0);
        return j;
    }

    push_item(o, IT_WORD, &w, 0);
    j
}

/* ---- emojis (emoji.txt, do CLDR) ---- */

/// emoji mais longo que começa em c[i] (FE0F/FE0E no meio são ignorados):
/// devolve quantos caracteres consome (0 = nenhum) e o nome
pub fn emoji_match<'a>(d: &'a RoseData, c: &[u32], i: usize) -> (usize, Option<&'a [u8]>) {
    let n = c.len();
    if d.emo.is_empty() || i >= n {
        return (0, None);
    }
    /* chave sem seletores de variação, e onde cada caractere termina no texto */
    let mut key = [0u32; 16];
    let mut end = [0usize; 16];
    let mut kl = 0;
    let mut j = i;
    while j < n && kl < 16 {
        if c[j] == 0xFE0F || c[j] == 0xFE0E {
            if kl != 0 {
                end[kl - 1] = j + 1;
            }
            j += 1;
            continue;
        }
        key[kl] = c[j];
        end[kl] = j + 1;
        kl += 1;
        j += 1;
    }
    if kl == 0 {
        return (0, None);
    }
    /* primeira entrada que começa com key[0] (busca binária) */
    let mut lo = 0usize;
    let mut hi = d.emo.len();
    while lo < hi {
        let m = (lo + hi) / 2;
        if d.emo[m].cp[0] < key[0] {
            lo = m + 1;
        } else {
            hi = m;
        }
    }
    let mut best = 0usize;
    let mut name: Option<&[u8]> = None;
    let mut s = lo;
    while s < d.emo.len() && d.emo[s].cp[0] == key[0] {
        let e = &d.emo[s];
        s += 1;
        let el = e.cp.len();
        if el > kl || el <= best {
            continue;
        }
        if (1..el).all(|k| e.cp[k] == key[k]) {
            best = el;
            name = Some(&e.text);
        }
    }
    if best != 0 {
        (end[best - 1] - i, name)
    } else {
        (0, None)
    }
}

/// nome do emoji lido como texto comum: maiúsculas, siglas (EUA, OK, SOS)
fn emit_name(d: &RoseData, name: &[u8], o: &mut ItemVec) {
    let cc = utf8_to_cps(name);
    let mut pend = CUR_NONE;
    let mut x = NCtx { end: 0, kind: CTX_NONE };
    let mut j = 0;
    while j < cc.len() {
        if uc_isalpha(cc[j]) {
            j = parse_word(d, &cc, j, &mut pend, o, &mut x);
        } else {
            j += 1;
        }
    }
}

/* ---- laço principal ---- */

pub fn normalize(d: &RoseData, utf8: &[u8], level: i32, o: &mut ItemVec) {
    if d.lang == LANG_EN {
        crate::normalize_en::normalize_en(d, utf8, level, o);
        return;
    }
    let mut c = utf8_to_cps(utf8);

    /* um caractere sozinho (soletrar, digitar): nome da letra ou do símbolo,
       em qualquer nível de pontuação */
    {
        let mut a = 0;
        let mut b = c.len();
        while a < b && uc_isspace(c[a]) {
            a += 1;
        }
        while b > a && uc_isspace(c[b - 1]) {
            b -= 1;
        }
        if b - a == 1 && !uc_isdigit(c[a]) {
            let mut nm: Option<&[u8]> = char_name(c[a]).map(|s| s.as_bytes());
            if nm.is_none() {
                for s in &d.sym {
                    if s.cp.len() == 1 && s.cp[0] == c[a] {
                        nm = Some(&s.text);
                        break;
                    }
                }
            }
            if let Some(nm) = nm {
                if !nm.is_empty() {
                    emit_words(o, nm);
                    return;
                }
            }
        }
    }
    crate::translit::translit(d, &mut c);
    let n = c.len();
    let mut pending = CUR_NONE;
    let mut ctx = NCtx { end: 0, kind: CTX_NONE };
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

        /* tecla com número (1️⃣, #️⃣) */
        if i + 1 < n
            && (c[i + 1] == 0xFE0F || c[i + 1] == 0x20E3)
            && (uc_isdigit(ch) || ch == b'#' as u32 || ch == b'*' as u32)
        {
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
            i = parse_number(&c, i, &mut pending, o, &mut ctx);
            continue;
        }
        /* palavra coreana (deixada em hangul pelo translit): ko.rs pronuncia */
        if crate::ko::is_syl(ch) {
            let mut j = i;
            while j < n && crate::ko::is_syl(c[j]) {
                j += 1;
            }
            let w: String = c[i..j].iter().filter_map(|&x| char::from_u32(x)).collect();
            push_item(o, IT_WORD, w.as_bytes(), 0);
            i = j;
            continue;
        }
        if uc_isalpha(ch) {
            i = parse_word(d, &c, i, &mut pending, o, &mut ctx);
            continue;
        }

        let prev_alpha = i > 0 && uc_isalpha(c[i - 1]);
        let next_alpha = i + 1 < n && uc_isalpha(c[i + 1]);

        /* guarda-chuva, d'água: separa palavras sem pausa */
        if (ch == b'-' as u32 || ch == 0x2010 || ch == b'\'' as u32 || ch == 0x2019) && prev_alpha && next_alpha {
            i += 1;
            continue;
        }
        /* arquivo.txt, www.site.com.br */
        if ch == b'.' as u32 && i > 0 && isalnum_cp(c[i - 1]) && i + 1 < n && isalnum_cp(c[i + 1]) {
            push_item(o, IT_WORD, b"ponto", 0);
            i += 1;
            continue;
        }
        /* -5 */
        if (ch == b'-' as u32 || ch == 0x2212) && i + 1 < n && uc_isdigit(c[i + 1]) && (i == 0 || !isalnum_cp(c[i - 1])) {
            push_item(o, IT_WORD, b"menos", 0);
            i += 1;
            continue;
        }
        /* $ 10, € 10, £ 10 */
        if ch == b'$' as u32 || ch == 0x20AC || ch == 0xA3 {
            let mut k = i + 1;
            if k < n && c[k] == b' ' as u32 {
                k += 1;
            }
            if k < n && uc_isdigit(c[k]) {
                pending = if ch == b'$' as u32 {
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

        /* tabela de símbolos: casamento mais longo */
        let best = best_symbol(d, &c, i);
        /* emoji: vale quando é mais longo que o símbolo (tom de pele, família,
           bandeira); no empate fica o nome de symbols.txt ("joinha") */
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
        i += 1; /* símbolo desconhecido: ignora */
    }
}

pub(crate) fn best_symbol<'a>(d: &'a RoseData, c: &[u32], i: usize) -> Option<&'a crate::data::SymDef> {
    let n = c.len();
    let mut best: Option<&crate::data::SymDef> = None;
    for sd in &d.sym {
        let sl = sd.cp.len();
        if sl > n - i {
            continue;
        }
        if let Some(b) = best {
            if sl <= b.cp.len() {
                continue;
            }
        }
        if (0..sl).all(|k| c[i + k] == sd.cp[k]) {
            best = Some(sd);
        }
    }
    best
}
