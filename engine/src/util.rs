//! Texto, UTF-8, classes de caracteres e os vetores de fonemas.
//!
//! O texto interno é sempre `Vec<u8>` (bytes UTF-8), como no C: algumas
//! regras cortam palavras por tamanho em bytes, e o resultado tem de ser o mesmo.

/// Nome curto de fonema: até 7 bytes, como os `char s[8]` do C (strncpy).
#[derive(Clone, Copy, PartialEq, Eq, Default)]
pub struct S8(pub [u8; 8]);

impl S8 {
    pub fn new(s: &[u8]) -> S8 {
        let mut o = [0u8; 8];
        let mut n = 0;
        while n < 7 && n < s.len() && s[n] != 0 {
            o[n] = s[n];
            n += 1;
        }
        S8(o)
    }
    pub fn b(&self) -> &[u8] {
        let n = self.0.iter().position(|&c| c == 0).unwrap_or(8);
        &self.0[..n]
    }
    pub fn is(&self, s: &[u8]) -> bool {
        self.b() == s
    }
    pub fn set(&mut self, s: &[u8]) {
        *self = S8::new(s);
    }
    /// s[k] como no C (0 depois do fim)
    pub fn at(&self, k: usize) -> u8 {
        if k < 8 {
            self.0[k]
        } else {
            0
        }
    }
}

impl std::fmt::Debug for S8 {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "{}", String::from_utf8_lossy(self.b()))
    }
}

/// `strchr(set, c) != NULL` do C: o caractere 0 também "está" no conjunto.
pub fn strchr(set: &[u8], c: u8) -> bool {
    c == 0 || set.contains(&c)
}

/// sb_word: acrescenta com espaço separador
pub fn sb_word(b: &mut Vec<u8>, w: &[u8]) {
    if w.is_empty() {
        return;
    }
    if !b.is_empty() && *b.last().unwrap() != b' ' {
        b.push(b' ');
    }
    b.extend_from_slice(w);
}

pub fn utf8_encode(c: u32, o: &mut Vec<u8>) {
    if c < 0x80 {
        o.push(c as u8);
    } else if c < 0x800 {
        o.push((0xC0 | (c >> 6)) as u8);
        o.push((0x80 | (c & 0x3F)) as u8);
    } else if c < 0x10000 {
        o.push((0xE0 | (c >> 12)) as u8);
        o.push((0x80 | ((c >> 6) & 0x3F)) as u8);
        o.push((0x80 | (c & 0x3F)) as u8);
    } else {
        o.push((0xF0 | (c >> 18)) as u8);
        o.push((0x80 | ((c >> 12) & 0x3F)) as u8);
        o.push((0x80 | ((c >> 6) & 0x3F)) as u8);
        o.push((0x80 | (c & 0x3F)) as u8);
    }
}

pub fn sb_putcp(b: &mut Vec<u8>, cp: u32) {
    utf8_encode(cp, b);
}

pub fn utf8_to_cps(s: &[u8]) -> Vec<u32> {
    let len = s.len();
    let mut v = Vec::with_capacity(len + 1);
    let mut i = 0;
    while i < len {
        let c = s[i] as u32;
        let (mut cp, extra) = if c < 0x80 {
            (c, 0)
        } else if c < 0xC0 {
            (0xFFFD, 0)
        } else if c < 0xE0 {
            (c & 0x1F, 1)
        } else if c < 0xF0 {
            (c & 0x0F, 2)
        } else {
            (c & 0x07, 3)
        };
        i += 1;
        for _ in 0..extra {
            if i >= len || (s[i] & 0xC0) != 0x80 {
                cp = 0xFFFD;
                break;
            }
            cp = (cp << 6) | (s[i] & 0x3F) as u32;
            i += 1;
        }
        v.push(cp);
    }
    v
}

/// texto de uma string C: até o primeiro 0
pub fn cstr(s: &[u8]) -> &[u8] {
    match s.iter().position(|&c| c == 0) {
        Some(n) => &s[..n],
        None => s,
    }
}

// ---- classes de caracteres (latim) ----

pub fn uc_isupper(c: u32) -> bool {
    if (b'A' as u32..=b'Z' as u32).contains(&c) {
        return true;
    }
    if (0xC0..=0xDE).contains(&c) && c != 0xD7 {
        return true;
    }
    if c == 0x178 {
        return true;
    }
    if (0x139..=0x148).contains(&c) || (0x179..=0x17E).contains(&c) {
        return (c & 1) == 1;
    }
    if (0x100..=0x17F).contains(&c) {
        return (c & 1) == 0 && c != 0x138;
    }
    false
}

pub fn uc_lower(c: u32) -> u32 {
    if (b'A' as u32..=b'Z' as u32).contains(&c) {
        return c + 32;
    }
    if (0xC0..=0xDE).contains(&c) && c != 0xD7 {
        return c + 32;
    }
    if c == 0x178 {
        return 0xFF;
    }
    if (0x139..=0x148).contains(&c) || (0x179..=0x17E).contains(&c) {
        return if c & 1 != 0 { c + 1 } else { c };
    }
    if (0x100..=0x17F).contains(&c) && (c & 1) == 0 && c != 0x138 {
        return c + 1;
    }
    c
}

pub fn uc_isalpha(c: u32) -> bool {
    if (b'a' as u32..=b'z' as u32).contains(&c) || (b'A' as u32..=b'Z' as u32).contains(&c) {
        return true;
    }
    (0xC0..=0x24F).contains(&c) && c != 0xD7 && c != 0xF7
}

pub fn uc_isdigit(c: u32) -> bool {
    (b'0' as u32..=b'9' as u32).contains(&c)
}

pub fn uc_isspace(c: u32) -> bool {
    c == b' ' as u32
        || c == b'\t' as u32
        || c == b'\n' as u32
        || c == b'\r' as u32
        || c == 0x0C
        || c == 0x0B
        || c == 0xA0
        || c == 0x2028
        || c == 0x2029
        || (0x2000..=0x200A).contains(&c)
        || c == 0x202F
        || c == 0x3000
}

pub fn isalnum_cp(c: u32) -> bool {
    uc_isalpha(c) || uc_isdigit(c)
}

// ---- fonemas ----

/// palavra interrogativa (que, quem, onde...) no começo da frase
pub const TAG_WH: u8 = 1;
/// palavra logo antes de "e"/"ou" (listas: arroz, feijão e salada)
pub const TAG_PRECONJ: u8 = 2;
/// começo de palavra onde uma frase longa pode se dividir (que, quando, e...)
pub const TAG_CUE: u8 = 4;
/// começo de palavra que parece verbo (verbos.txt): fim de sujeito longo antes dele
pub const TAG_VERB: u8 = 8;
/// fonema de palavra coreana (ko.rs): as regras do português não mexem nele
pub const TAG_KO: u8 = 16;
/// fonema de palavra estrangeira (estrangeiras.txt): transcrição literal, as regras não mexem
pub const TAG_LIT: u8 = 32;

#[derive(Clone, Copy, Default, Debug)]
pub struct Ph {
    pub s: S8,
    /// vogal tônica (2 = secundária, inglês)
    pub stress: u8,
    /// primeiro fonema da palavra
    pub wstart: u8,
    /// pistas para a entonação (TAG_*)
    pub tag: u8,
    /// inglês: classe gramatical da palavra (flite.txt), 0 = conteúdo
    pub gp: u8,
}

pub type PhVec = Vec<Ph>;

pub fn pv_push(p: &mut PhVec, s: &[u8], stress: i32) {
    p.push(Ph {
        s: S8::new(s),
        stress: if stress == 2 {
            2
        } else if stress != 0 {
            1
        } else {
            0
        },
        wstart: 0,
        tag: 0,
        gp: 0,
    });
}

// ---- normalização ----

pub const IT_WORD: i32 = 0;
pub const IT_BREAK: i32 = 1;

#[derive(Clone, Debug)]
pub struct Item {
    pub typ: i32,
    pub text: Vec<u8>,
    pub brk: i32,
}

pub type ItemVec = Vec<Item>;

pub const BRK_NONE: i32 = 0;
pub const BRK_QUOTE: i32 = 1;
pub const BRK_COMMA: i32 = 2;
pub const BRK_SEMI: i32 = 3;
pub const BRK_COLON: i32 = 4;
pub const BRK_PERIOD: i32 = 5;
pub const BRK_QUESTION: i32 = 6;
pub const BRK_EXCLAM: i32 = 7;
pub const BRK_PARA: i32 = 8;

pub fn push_item(o: &mut ItemVec, typ: i32, text: &[u8], brk: i32) {
    o.push(Item { typ, text: text.to_vec(), brk });
}

/// palavras separadas por espaço; cada uma cortada em 255 bytes (char tmp[256] do C)
pub fn emit_words(o: &mut ItemVec, text: &[u8]) {
    let text = cstr(text);
    let mut p = 0;
    let n = text.len();
    while p < n {
        while p < n && text[p] == b' ' {
            p += 1;
        }
        if p >= n {
            break;
        }
        let mut e = p;
        while e < n && text[e] != b' ' {
            e += 1;
        }
        let l = (e - p).min(255);
        push_item(o, IT_WORD, &text[p..p + l], 0);
        p = e;
    }
}

pub fn emit_sb(o: &mut ItemVec, b: &mut Vec<u8>) {
    if !b.is_empty() {
        emit_words(o, b);
    }
    b.clear();
}

pub fn emit_break(o: &mut ItemVec, brk: i32) {
    if brk == BRK_NONE || o.is_empty() {
        return;
    }
    let last = o.last_mut().unwrap();
    if last.typ == IT_BREAK {
        if brk > last.brk {
            last.brk = brk;
        }
        return;
    }
    o.push(Item { typ: IT_BREAK, text: Vec::new(), brk });
}

/// k-ésima palavra antes da posição atual (0 = a última), sem atravessar pausa
pub fn prevw(o: &ItemVec, k: i32) -> Option<&[u8]> {
    let mut k = k;
    for it in o.iter().rev() {
        if it.typ == IT_BREAK {
            return None;
        }
        if k == 0 {
            return Some(&it.text);
        }
        k -= 1;
    }
    None
}

pub fn in_list(w: Option<&[u8]>, l: &[&str]) -> bool {
    match w {
        None => false,
        Some(w) => l.iter().any(|x| x.as_bytes() == w),
    }
}

/// atoi do C
pub fn c_atoi(s: &[u8]) -> i64 {
    let mut i = 0;
    while i < s.len() && matches!(s[i], b' ' | b'\t' | b'\n' | b'\r' | 0x0B | 0x0C) {
        i += 1;
    }
    let mut neg = false;
    if i < s.len() && (s[i] == b'-' || s[i] == b'+') {
        neg = s[i] == b'-';
        i += 1;
    }
    let mut v: i64 = 0;
    while i < s.len() && s[i].is_ascii_digit() {
        v = v.wrapping_mul(10).wrapping_add((s[i] - b'0') as i64);
        i += 1;
    }
    if neg {
        -v
    } else {
        v
    }
}

pub fn c_isspace(c: u8) -> bool {
    matches!(c, b' ' | b'\t' | b'\n' | b'\r' | 0x0B | 0x0C)
}

/// Leitor no estilo sscanf ("%15s %d"): %Ns lê até N bytes sem espaço.
pub struct Scan<'a> {
    s: &'a [u8],
    p: usize,
}

impl<'a> Scan<'a> {
    pub fn new(s: &'a [u8]) -> Scan<'a> {
        Scan { s: cstr(s), p: 0 }
    }
    fn skip_ws(&mut self) {
        while self.p < self.s.len() && c_isspace(self.s[self.p]) {
            self.p += 1;
        }
    }
    /// %Ns (max = N); None se não há mais nada
    pub fn s(&mut self, max: usize) -> Option<&'a [u8]> {
        self.skip_ws();
        let a = self.p;
        while self.p < self.s.len() && !c_isspace(self.s[self.p]) && self.p - a < max {
            self.p += 1;
        }
        if self.p == a {
            None
        } else {
            Some(&self.s[a..self.p])
        }
    }
    /// %*s
    pub fn skip(&mut self) -> bool {
        self.s(usize::MAX).is_some()
    }
    /// %d
    pub fn d(&mut self) -> Option<i32> {
        self.skip_ws();
        let mut q = self.p;
        let mut neg = false;
        if q < self.s.len() && (self.s[q] == b'-' || self.s[q] == b'+') {
            neg = self.s[q] == b'-';
            q += 1;
        }
        let a = q;
        let mut v: i64 = 0;
        while q < self.s.len() && self.s[q].is_ascii_digit() {
            v = v.saturating_mul(10).saturating_add((self.s[q] - b'0') as i64);
            q += 1;
        }
        if q == a {
            return None;
        }
        self.p = q;
        let v = if neg { -v } else { v };
        Some(v as i32)
    }
}

/// strtoul(p, &q, 16): devolve (valor, bytes consumidos; 0 = nada lido)
pub fn strtoul16(s: &[u8]) -> (u64, usize) {
    let mut i = 0;
    while i < s.len() && c_isspace(s[i]) {
        i += 1;
    }
    let mut neg = false;
    if i < s.len() && (s[i] == b'+' || s[i] == b'-') {
        neg = s[i] == b'-';
        i += 1;
    }
    if i + 1 < s.len() && s[i] == b'0' && (s[i + 1] == b'x' || s[i + 1] == b'X') && i + 2 < s.len() && s[i + 2].is_ascii_hexdigit() {
        i += 2;
    }
    let a = i;
    let mut v: u64 = 0;
    while i < s.len() && s[i].is_ascii_hexdigit() {
        let d = (s[i] as char).to_digit(16).unwrap() as u64;
        v = v.wrapping_mul(16).wrapping_add(d);
        i += 1;
    }
    if i == a {
        return (0, 0);
    }
    if neg {
        v = v.wrapping_neg();
    }
    (v, i)
}
