//! ProsÃ³dia do inglÃªs pelos modelos treinados do Flite (data/en-US/flite.txt).
//!
//! O Flite (CMU) traz, convertidos do Festival (Universidade de Edimburgo),
//! modelos treinados no Boston University FM Radio Data Corpus: uma Ã¡rvore
//! (CART) que prevÃª a duraÃ§Ã£o de cada fonema como escore z, Ã¡rvores que pÃµem os
//! acentos de tom (H*, !H*, L+H*) e os tons de fronteira (L-L%, H-H%...) em cada
//! sÃ­laba, e uma regressÃ£o linear que dÃ¡ o F0 no comeÃ§o, no meio e no fim de
//! cada sÃ­laba (Black e Hunt, ICSLP 1996).
//!
//! Este arquivo nÃ£o usa cÃ³digo do Flite: sÃ³ os modelos (os dados), lidos de
//! flite.txt, e reconstrÃ³i aqui os traÃ§os que as Ã¡rvores perguntam (sÃ­laba,
//! palavra, vizinhos, acentos), com a mesma definiÃ§Ã£o do Festival.

use crate::data::path_from_bytes;
use crate::util::*;

// ---- dados ----

#[derive(Clone, Default)]
struct FNode {
    /// I (Ã©), L (menor), F (folha); 0 = nÃ³ que o arquivo nÃ£o trouxe
    op: u8,
    feat: i32,
    no: i32,
    s: Option<Vec<u8>>,
    f: f32,
}

#[derive(Clone, Default)]
struct FCart {
    feat: Vec<Option<Vec<u8>>>,
    n: Vec<FNode>,
}

#[derive(Clone)]
struct FTerm {
    feat: Vec<u8>,
    s: f32,
    m: f32,
    e: f32,
    typ: Option<Vec<u8>>,
}

const FL_NPH: usize = 64;
const FL_NG: usize = 16;

#[derive(Clone, Default)]
pub struct Flite {
    ph: Vec<Vec<u8>>,
    /// vc vlng vheight vfront vrnd ctype cplace cvox
    pf: Vec<[Vec<u8>; 8]>,
    mean: Vec<f32>,
    sd: Vec<f32>,
    /// nome da classe (in, to, det...) e as palavras
    gcls: Vec<Vec<u8>>,
    gw: Vec<Vec<Vec<u8>>>,
    t: Vec<FTerm>,
    dur: FCart,
    acc: FCart,
    tone: FCart,
}

/// atof do C (locale "C")
pub fn c_atof(s: &[u8]) -> f64 {
    let mut i = 0;
    while i < s.len() && c_isspace(s[i]) {
        i += 1;
    }
    let st = i;
    if i < s.len() && (s[i] == b'+' || s[i] == b'-') {
        i += 1;
    }
    let ds = i;
    while i < s.len() && s[i].is_ascii_digit() {
        i += 1;
    }
    let mut nd = i - ds;
    if i < s.len() && s[i] == b'.' {
        i += 1;
        let fs = i;
        while i < s.len() && s[i].is_ascii_digit() {
            i += 1;
        }
        nd += i - fs;
    }
    if nd == 0 {
        // inf/nan
        let r = &s[ds..];
        let low: Vec<u8> = r.iter().take(8).map(|c| c.to_ascii_lowercase()).collect();
        let neg = st < ds && s[st] == b'-';
        let v = if low.starts_with(b"inf") {
            f64::INFINITY
        } else if low.starts_with(b"nan") {
            f64::NAN
        } else {
            return 0.0;
        };
        return if neg { -v } else { v };
    }
    let mut e = i;
    if e < s.len() && (s[e] == b'e' || s[e] == b'E') {
        let mut k = e + 1;
        if k < s.len() && (s[k] == b'+' || s[k] == b'-') {
            k += 1;
        }
        if k < s.len() && s[k].is_ascii_digit() {
            while k < s.len() && s[k].is_ascii_digit() {
                k += 1;
            }
            e = k;
        }
    }
    let txt = std::str::from_utf8(&s[st..e]).unwrap_or("0");
    let txt = if txt.ends_with('.') || txt.contains(".e") || txt.contains(".E") {
        txt.replacen('.', ".0", 1)
    } else {
        txt.to_string()
    };
    let txt = if txt.starts_with('.') || txt.starts_with("-.") || txt.starts_with("+.") {
        txt.replacen('.', "0.", 1)
    } else {
        txt
    };
    txt.parse::<f64>().unwrap_or(0.0)
}

fn trunc(s: &[u8], n: usize) -> Vec<u8> {
    s[..s.len().min(n)].to_vec()
}

impl Flite {
    fn ph_idx(&self, s: &[u8]) -> i32 {
        self.ph.iter().position(|p| p == s).map_or(-1, |i| i as i32)
    }
}

pub fn flite_load(path: &[u8]) -> Option<Flite> {
    let buf = std::fs::read(path_from_bytes(path)).ok()?;
    let mut f = Flite { mean: vec![0.0; FL_NPH], sd: vec![0.0; FL_NPH], ..Default::default() };
    // qual Ã¡rvore estÃ¡ sendo lida: 0 nenhuma, 1 dur, 2 acc, 3 tone
    let mut cur = 0;
    let (mut cf, mut cn) = (0usize, 0usize);
    // como o fgets com 1024 bytes
    let mut lines: Vec<&[u8]> = Vec::new();
    {
        let mut a = 0;
        while a < buf.len() {
            let mut b = a;
            while b < buf.len() && b - a < 1023 && buf[b] != b'\n' {
                b += 1;
            }
            if b < buf.len() && buf[b] == b'\n' && b - a < 1023 {
                b += 1;
            }
            lines.push(&buf[a..b]);
            a = b;
        }
    }
    for raw in lines {
        let mut line = raw;
        if let Some(z) = line.iter().position(|&c| c == 0) {
            line = &line[..z];
        }
        while let Some(&c) = line.last() {
            if c == b'\n' || c == b'\r' {
                line = &line[..line.len() - 1];
            } else {
                break;
            }
        }
        if line.is_empty() || line[0] == b'#' {
            continue;
        }
        let tok: Vec<&[u8]> = line.split(|&c| c == b' ').filter(|t| !t.is_empty()).take(40).collect();
        let nt = tok.len();
        if nt == 0 {
            continue;
        }
        let cart = |f: &mut Flite, c: i32| -> *mut FCart {
            match c {
                1 => &mut f.dur,
                2 => &mut f.acc,
                3 => &mut f.tone,
                _ => std::ptr::null_mut(),
            }
        };
        match tok[0] {
            b"ph" if nt >= 10 && f.ph.len() < FL_NPH => {
                f.ph.push(trunc(tok[1], 7));
                f.pf.push(std::array::from_fn(|j| trunc(tok[2 + j], 3)));
            }
            b"dur" if nt >= 4 => {
                let k = f.ph_idx(tok[1]);
                if k >= 0 {
                    f.mean[k as usize] = c_atof(tok[2]) as f32;
                    f.sd[k as usize] = c_atof(tok[3]) as f32;
                }
            }
            b"gpos" if nt >= 2 && f.gcls.len() < FL_NG => {
                f.gcls.push(tok[1].to_vec());
                f.gw.push(tok[1..].iter().map(|t| t.to_vec()).collect());
            }
            b"f0lr" if nt >= 6 => {
                f.t.push(FTerm {
                    feat: tok[1].to_vec(),
                    s: c_atof(tok[2]) as f32,
                    m: c_atof(tok[3]) as f32,
                    e: c_atof(tok[4]) as f32,
                    typ: if tok[5] != b"-" { Some(tok[5].to_vec()) } else { None },
                });
            }
            b"cart" if nt >= 4 => {
                cur = match tok[1] {
                    b"durz" => 1,
                    b"int_accent" => 2,
                    b"int_tone" => 3,
                    _ => 0,
                };
                let p = cart(&mut f, cur);
                if !p.is_null() {
                    let c = unsafe { &mut *p };
                    c.feat = vec![None; c_atoi(tok[2]).max(0) as usize];
                    c.n = vec![FNode::default(); c_atoi(tok[3]).max(0) as usize];
                }
                cf = 0;
                cn = 0;
            }
            _ => {
                let p = cart(&mut f, cur);
                if p.is_null() {
                    continue;
                }
                let c = unsafe { &mut *p };
                if tok[0] == b"feat" && nt >= 2 && cf < c.feat.len() {
                    c.feat[cf] = Some(tok[1].to_vec());
                    cf += 1;
                } else if tok[0] == b"leaf" && nt >= 2 && cn < c.n.len() {
                    c.n[cn] = FNode { op: b'F', feat: 0, no: 0, s: Some(tok[1].to_vec()), f: c_atof(tok[1]) as f32 };
                    cn += 1;
                } else if tok[0] == b"node" && nt >= 5 && cn < c.n.len() {
                    c.n[cn] = FNode {
                        op: if tok[2] == b"LESS" { b'L' } else { b'I' },
                        feat: c_atoi(tok[1]) as i32,
                        no: c_atoi(tok[3]) as i32,
                        s: Some(tok[4].to_vec()),
                        f: c_atof(tok[4]) as f32,
                    };
                    cn += 1;
                }
            }
        }
    }
    if f.ph.is_empty() || f.dur.n.is_empty() || f.acc.n.is_empty() || f.tone.n.is_empty() || f.t.is_empty() {
        return None;
    }
    Some(f)
}

/// classe gramatical da palavra (1 + Ã­ndice em gcls), 0 = palavra de conteÃºdo
pub fn flite_gpos(f: &Flite, w: &[u8]) -> i32 {
    for (k, ws) in f.gw.iter().enumerate() {
        if ws[1..].iter().any(|x| x == w) {
            return k as i32 + 1;
        }
    }
    0
}

// ---- a frase como o Festival a vÃª: fonemas, sÃ­labas, palavras ----

#[derive(Clone, Copy)]
struct FSeg {
    /// Ã­ndice no fonema do Flite
    ph: usize,
    syl: i32,
    pv: i32,
    npv: i32,
}

#[derive(Clone, Copy)]
struct FSyl<'a> {
    s0: i32,
    s1: i32,
    vow: i32,
    word: i32,
    stress: i32,
    acc: Option<&'a [u8]>,
    tone: Option<&'a [u8]>,
}

#[derive(Clone, Copy, Default)]
struct FWord {
    y0: i32,
    y1: i32,
    gp: i32,
}

struct FCtx<'a> {
    f: &'a Flite,
    /// S[0] e S[ns-1]: pausa
    s: Vec<FSeg>,
    y: Vec<FSyl<'a>>,
    w: Vec<FWord>,
    /// 4 fim de frase, 3 vÃ­rgula
    brk: i32,
    ynq: bool,
}

/// sÃ­mbolo do Rose (+ semivogal de saÃ­da) -> fonema do Flite
fn map_ph(s: &[u8], next: Option<&[u8]>, eat: &mut usize) -> Option<&'static [u8]> {
    *eat = 0;
    if next == Some(b"Y") {
        let r: Option<&'static [u8]> = match s {
            b"a" => Some(b"ay"),
            b"e" => Some(b"ey"),
            b"O" => Some(b"oy"),
            _ => None,
        };
        if r.is_some() {
            *eat = 1;
            return r;
        }
    }
    if next == Some(b"W") {
        let r: Option<&'static [u8]> = match s {
            b"a" => Some(b"aw"),
            b"o" => Some(b"ow"),
            _ => None,
        };
        if r.is_some() {
            *eat = 1;
            return r;
        }
    }
    const M: &[(&[u8], &[u8])] = &[
        (b"i", b"iy"), (b"I", b"ih"), (b"e", b"ey"), (b"E", b"eh"), (b"{", b"ae"), (b"A", b"aa"),
        (b"O", b"ao"), (b"o", b"ow"), (b"U", b"uh"), (b"u", b"uw"), (b"V", b"ah"), (b"@", b"ax"),
        (b"3", b"er"), (b"a", b"aa"),
        (b"p", b"p"), (b"p_h", b"p"), (b"p_}", b"p"), (b"b", b"b"), (b"t", b"t"), (b"t_h", b"t"),
        (b"t_?", b"t"), (b"d", b"d"), (b"4", b"d"), (b"k", b"k"), (b"k_h", b"k"), (b"k_}", b"k"),
        (b"g", b"g"), (b"tS", b"ch"), (b"dZ", b"jh"), (b"f", b"f"), (b"v", b"v"), (b"T", b"th"),
        (b"D", b"dh"), (b"s", b"s"), (b"z", b"z"), (b"S", b"sh"), (b"Z", b"zh"), (b"h", b"hh"),
        (b"m", b"m"), (b"n", b"n"), (b"N", b"ng"), (b"l", b"l"), (b"5", b"l"), (b"r", b"r"),
        (b"R", b"r"), (b"w", b"w"), (b"W", b"w"), (b"j", b"y"), (b"Y", b"y"),
    ];
    /* tr/dr africados pelo Rose (tree, dress): para o modelo continuam t r / d r */
    if next == Some(b"r") {
        if s == b"tS" {
            return Some(b"t");
        }
        if s == b"dZ" {
            return Some(b"d");
        }
    }
    M.iter().find(|m| m.0 == s).map(|m| m.1)
}

const ZERO: &[u8] = b"0";

impl<'a> FCtx<'a> {
    fn ns(&self) -> i32 {
        self.s.len() as i32
    }
    fn ny(&self) -> i32 {
        self.y.len() as i32
    }
    fn nw(&self) -> i32 {
        self.w.len() as i32
    }
    fn pf(&self, k: i32, j: usize) -> &'a [u8] {
        if k < 0 || k >= self.ns() {
            ZERO
        } else {
            &self.f.pf[self.s[k as usize].ph][j]
        }
    }
    fn isv(&self, k: i32) -> bool {
        self.pf(k, 0).first() == Some(&b'+')
    }
    fn name(&self, k: i32) -> &'a [u8] {
        &self.f.ph[self.s[k as usize].ph]
    }

    /// ataque possÃ­vel em inglÃªs (para dividir sÃ­labas: mÃ¡ximo ataque); fonemas a..b-1
    fn legal_onset(&self, a: i32, b: i32) -> bool {
        let n = b - a;
        if n <= 1 {
            return true;
        }
        let x = self.name(a);
        let last = self.name(b - 1);
        let liq = matches!(last, b"l" | b"r" | b"w" | b"y");
        if n == 2 {
            let x1 = self.name(a + 1);
            if x == b"s" && x1.len() == 1 && strchr(b"ptkmnfwl", x1[0]) {
                return true;
            }
            let ct = &self.f.pf[self.s[a as usize].ph][5];
            let c0 = ct.first().copied().unwrap_or(0);
            if liq && (c0 == b's' || c0 == b'f') && x != b"ng" {
                if matches!(x, b"t" | b"d" | b"th") && last == b"l" {
                    return false;
                }
                return true;
            }
            return false;
        }
        if n == 3 && x == b"s" {
            let m = self.name(a + 1);
            return matches!(m, b"p" | b"t" | b"k") && liq;
        }
        false
    }

    fn build(&mut self, pv: &PhVec) -> bool {
        let n = pv.len();
        let pau = self.f.ph_idx(b"pau");
        if pau < 0 {
            return false;
        }
        let pau = pau as usize;
        self.s.push(FSeg { ph: pau, syl: -1, pv: -1, npv: 0 });
        let mut wst = vec![false; n + 2];
        let mut gp = vec![0i32; n + 2];
        let mut st = vec![0i32; n + 2];
        let mut i = 0;
        while i < n {
            let mut eat = 0;
            let nx = if i + 1 < n && pv[i + 1].wstart == 0 { Some(pv[i + 1].s.b()) } else { None };
            let m = map_ph(pv[i].s.b(), nx, &mut eat);
            let k = m.map_or(-1, |m| self.f.ph_idx(m));
            if k < 0 {
                i += 1; /* pausa interna ou sÃ­mbolo sem par: fica fora */
                continue;
            }
            let at = self.s.len();
            self.s.push(FSeg { ph: k as usize, syl: -1, pv: i as i32, npv: 1 + eat as i32 });
            wst[at] = pv[i].wstart != 0 || at == 1;
            gp[at] = pv[i].gp as i32;
            st[at] = (pv[i].stress == 1) as i32;
            i += 1 + eat;
        }
        self.s.push(FSeg { ph: pau, syl: -1, pv: -1, npv: 0 });
        /* palavras e sÃ­labas */
        let ns = self.ns();
        let mut a = 1;
        while a < ns - 1 {
            let mut b = a + 1;
            while b < ns - 1 && !wst[b as usize] {
                b += 1;
            }
            let w = self.nw();
            self.w.push(FWord { gp: gp[a as usize], y0: self.ny(), y1: 0 });
            /* nÃºcleos */
            let mut vs: Vec<i32> = Vec::new();
            let mut k = a;
            while k < b && vs.len() < 64 {
                if self.isv(k) {
                    vs.push(k);
                }
                k += 1;
            }
            if vs.is_empty() {
                /* palavra sem vogal: uma sÃ­laba sÃ³ */
                self.y.push(FSyl { s0: a, s1: b - 1, vow: a, word: w, stress: 0, acc: None, tone: None });
            } else {
                let mut start = a;
                for q in 0..vs.len() {
                    let end;
                    if q + 1 < vs.len() {
                        /* consoantes entre as vogais: o maior ataque possÃ­vel vai para a prÃ³xima */
                        let (c0, c1) = (vs[q] + 1, vs[q + 1]);
                        let mut on = c1;
                        while on > c0 && self.legal_onset(on - 1, c1) {
                            on -= 1;
                        }
                        end = on - 1;
                    } else {
                        end = b - 1;
                    }
                    self.y.push(FSyl { s0: start, s1: end, vow: vs[q], word: w, stress: st[vs[q] as usize], acc: None, tone: None });
                    start = end + 1;
                }
            }
            let y1 = self.ny() - 1;
            self.w[w as usize].y1 = y1;
            for j in self.w[w as usize].y0..=y1 {
                let (s0, s1) = (self.y[j as usize].s0, self.y[j as usize].s1);
                for k in s0..=s1 {
                    self.s[k as usize].syl = j;
                }
            }
            a = b;
        }
        self.ny() > 0
    }

    // ---- traÃ§os ----

    fn accented(&self, j: i32) -> bool {
        j >= 0 && j < self.ny() && (self.y[j as usize].acc.is_some() || self.y[j as usize].tone.is_some())
    }

    fn syl_break(&self, j: i32) -> i32 {
        let y = &self.y[j as usize];
        if j != self.w[y.word as usize].y1 {
            return 0;
        }
        if y.word == self.nw() - 1 {
            return self.brk;
        }
        1
    }

    fn sylfeat(&self, j: i32, f: &[u8]) -> Vec<u8> {
        if j < 0 || j >= self.ny() {
            return ZERO.to_vec();
        }
        let y = &self.y[j as usize];
        let it = |v: i32| v.to_string().into_bytes();
        match f {
            b"stress" => return if y.stress != 0 { b"1".to_vec() } else { ZERO.to_vec() },
            b"accented" => return if self.accented(j) { b"1".to_vec() } else { ZERO.to_vec() },
            b"accent" => return y.acc.unwrap_or(ZERO).to_vec(),
            b"endtone" => return y.tone.unwrap_or(ZERO).to_vec(),
            b"syl_break" | b"old_syl_break" => return it(self.syl_break(j)),
            b"syl_codasize" => {
                let (mut k, mut n) = (y.s1, 1);
                while k >= y.s0 && !self.isv(k) {
                    n += 1;
                    k -= 1;
                }
                return it(n);
            }
            b"syl_onsetsize" => {
                let (mut k, mut n) = (y.s0, 0);
                while k <= y.s1 && !self.isv(k) {
                    n += 1;
                    k += 1;
                }
                return it(n);
            }
            b"syl_in" => return it(j),
            b"syl_out" => return it(self.ny() - 1 - j),
            b"ssyl_in" | b"asyl_in" => {
                let a = f[0] == b'a';
                let mut n = 0;
                for q in 0..j {
                    n += if a { self.accented(q) as i32 } else { self.y[q as usize].stress };
                }
                return it(n);
            }
            b"ssyl_out" | b"asyl_out" => {
                let a = f[0] == b'a';
                let mut n = 0;
                for q in j + 1..self.ny() {
                    n += if a { self.accented(q) as i32 } else { self.y[q as usize].stress };
                }
                return it(n);
            }
            b"last_accent" => {
                let mut n = 0;
                let mut q = j;
                while q >= 0 {
                    if self.accented(q) {
                        return it(n);
                    }
                    q -= 1;
                    n += 1;
                }
                return it(n);
            }
            b"next_accent" => {
                let mut n = 0;
                for q in j + 1..self.ny() {
                    if self.accented(q) {
                        return it(n);
                    }
                    n += 1;
                }
                return it(n);
            }
            b"position_type" => {
                let w = &self.w[y.word as usize];
                return if w.y0 == w.y1 {
                    b"single".to_vec()
                } else if j == w.y1 {
                    b"final".to_vec()
                } else if j == w.y0 {
                    b"initial".to_vec()
                } else {
                    b"mid".to_vec()
                };
            }
            /* como no Festival: Ãºltima sÃ­laba de pergunta de sim/nÃ£o */
            b"lisp_syl_yn_question" => {
                return if self.ynq && j == self.ny() - 1 { b"1".to_vec() } else { ZERO.to_vec() };
            }
            _ => {}
        }
        ZERO.to_vec() /* sub_phrases, EMPH e o que o Rose nÃ£o sabe: padrÃ£o do Flite */
    }

    fn wordfeat(&self, w: i32, f: &[u8]) -> Vec<u8> {
        if w < 0 || w >= self.nw() {
            return ZERO.to_vec();
        }
        let ww = &self.w[w as usize];
        match f {
            b"gpos" => {
                if ww.gp != 0 {
                    self.f.gcls[(ww.gp - 1) as usize].clone()
                } else {
                    b"content".to_vec()
                }
            }
            b"word_numsyls" => (ww.y1 - ww.y0 + 1).to_string().into_bytes(),
            _ => ZERO.to_vec(),
        }
    }

    fn segfeat(&self, k: i32, f: &[u8]) -> Vec<u8> {
        if k < 0 || k >= self.ns() {
            return ZERO.to_vec();
        }
        const PF: [&[u8]; 8] = [b"ph_vc", b"ph_vlng", b"ph_vheight", b"ph_vfront", b"ph_vrnd", b"ph_ctype", b"ph_cplace", b"ph_cvox"];
        if f == b"name" {
            return self.name(k).to_vec();
        }
        if let Some(j) = PF.iter().position(|p| *p == f) {
            return self.pf(k, j).to_vec();
        }
        let j = self.s[k as usize].syl;
        if j < 0 {
            return if f == b"seg_onsetcoda" { b"coda".to_vec() } else { ZERO.to_vec() };
        }
        let y = &self.y[j as usize];
        match f {
            b"seg_onsetcoda" => {
                for q in k + 1..=y.s1 {
                    if self.isv(q) {
                        return b"onset".to_vec();
                    }
                }
                b"coda".to_vec()
            }
            b"pos_in_syl" => (k - y.s0).to_string().into_bytes(),
            b"seg_onset_stop" => {
                let mut q = y.s0;
                while q <= y.s1 && !self.isv(q) {
                    if self.pf(q, 5).first() == Some(&b's') {
                        return b"1".to_vec();
                    }
                    q += 1;
                }
                ZERO.to_vec()
            }
            b"seg_coda_fric" => {
                let mut q = y.s1;
                while q >= y.s0 && !self.isv(q) {
                    if self.pf(q, 5).first() == Some(&b'f') {
                        return b"1".to_vec();
                    }
                    q -= 1;
                }
                ZERO.to_vec()
            }
            _ => ZERO.to_vec(),
        }
    }

    /// caminho do Festival: "p.p.ph_vlng", "R:SylStructure.parent.R:Word.n.gpos"...
    /// nÃ­vel 0 fonema, 1 sÃ­laba, 2 palavra, 3 acima (Token: nada que o Rose saiba)
    fn feature(&self, mut level: i32, mut idx: i32, path: &[u8]) -> Vec<u8> {
        let p = &path[..path.len().min(127)];
        let parts: Vec<&[u8]> = p.split(|&c| c == b'.').collect();
        let (last, pre) = parts.split_last().unwrap();
        for q in pre {
            if q.starts_with(b"R:") {
                if *q == b"R:Token" {
                    level = if level < 2 { 2 } else { level };
                }
            } else if *q == b"parent" {
                if level == 0 {
                    idx = if idx >= 0 && idx < self.ns() { self.s[idx as usize].syl } else { -1 };
                    level = 1;
                } else if level == 1 {
                    idx = if idx >= 0 && idx < self.ny() { self.y[idx as usize].word } else { -1 };
                    level = 2;
                } else {
                    level = 3;
                }
                if idx < 0 {
                    return ZERO.to_vec();
                }
            } else if *q == b"p" {
                idx -= 1;
            } else if *q == b"n" {
                idx += 1;
            } else {
                return ZERO.to_vec();
            }
        }
        match level {
            0 => self.segfeat(idx, last),
            1 => self.sylfeat(idx, last),
            2 => self.wordfeat(idx, last),
            _ => ZERO.to_vec(),
        }
    }

    fn cart_run(&self, t: &'a FCart, level: i32, idx: i32) -> Option<&'a FNode> {
        let mut nd: i32 = 0;
        let nn = t.n.len() as i32;
        let mut guard = 0;
        while guard < 10000 && nd >= 0 && nd < nn {
            let x = &t.n[nd as usize];
            if x.op == b'F' {
                return Some(x);
            }
            let v = if x.feat >= 0 && (x.feat as usize) < t.feat.len() {
                self.feature(level, idx, t.feat[x.feat as usize].as_deref().unwrap_or(b""))
            } else {
                ZERO.to_vec()
            };
            let r = if x.op == b'L' { c_atof(&v) < x.f as f64 } else { Some(v.as_slice()) == x.s.as_deref() };
            nd = if r { nd + 1 } else { x.no };
            guard += 1;
        }
        None
    }
}

fn keep(s: Option<&[u8]>) -> Option<&[u8]> {
    match s {
        Some(x) if x != b"NONE" => Some(x),
        _ => None,
    }
}

/// PrevisÃµes do Flite para uma frase.
pub struct FlitePhrase {
    /// duraÃ§Ã£o em ms prevista para o fonema i (0 = sem previsÃ£o: fica a do Rose;
    /// negativo: total do ditongo, a dividir; -1 na semivogal)
    pub dur: Vec<f64>,
    /// atÃ© 3 pontos de F0 por fonema, em fraÃ§Ã£o 0..100 da duraÃ§Ã£o e em Hz
    pub npt: Vec<i32>,
    pub pos: Vec<[f32; 3]>,
    pub hz: Vec<[f32; 3]>,
}

pub fn flite_phrase(f: Option<&Flite>, pv: &PhVec, brk: i32, ynq: bool, mean: f64, sd: f64) -> FlitePhrase {
    let n = pv.len();
    let mut o = FlitePhrase { dur: vec![0.0; n], npt: vec![0; n], pos: vec![[0.0; 3]; n], hz: vec![[0.0; 3]; n] };
    let f = match f {
        Some(f) if n > 0 => f,
        _ => return o,
    };
    let mut c = FCtx { f, s: Vec::new(), y: Vec::new(), w: Vec::new(), brk: if brk >= BRK_PERIOD { 4 } else { 3 }, ynq };
    if !c.build(pv) {
        return o;
    }

    /* acentos de tom e tons de fronteira, sÃ­laba a sÃ­laba */
    for j in 0..c.ny() {
        let a = c.cart_run(&f.acc, 1, j);
        c.y[j as usize].acc = a.and_then(|a| keep(a.s.as_deref()));
        let t = c.cart_run(&f.tone, 1, j);
        c.y[j as usize].tone = t.and_then(|t| keep(t.s.as_deref()));
    }
    if std::env::var_os("ROSE_FLITE_DEBUG").is_some() {
        for j in 0..c.ny() {
            let y = c.y[j as usize];
            let mut l = format!("syl {}:", j);
            for k in y.s0..=y.s1 {
                l.push(' ');
                l.push_str(&String::from_utf8_lossy(c.name(k)));
            }
            let sh = |x: Option<&[u8]>| x.map_or("-".to_string(), |x| String::from_utf8_lossy(x).into_owned());
            eprintln!(
                "{}  stress {} gpos {} acc {} tone {}",
                l,
                y.stress,
                String::from_utf8_lossy(&c.wordfeat(y.word, b"gpos")),
                sh(y.acc),
                sh(y.tone)
            );
        }
    }

    /* duraÃ§Ã£o: escore z da Ã¡rvore * desvio + mÃ©dia do fonema */
    for k in 1..c.ns() - 1 {
        let z = match c.cart_run(&f.dur, 0, k) {
            Some(z) => z,
            None => continue,
        };
        let sg = c.s[k as usize];
        let p = sg.ph;
        let mut ms = 1000.0 * ((z.f * f.sd[p] + f.mean[p]) as f64);
        if ms < 15.0 {
            ms = 15.0;
        }
        let i = sg.pv as usize;
        if sg.npv == 2 {
            /* ditongo: o Rose divide entre vogal e semivogal */
            o.dur[i] = -ms; /* sinal: total do par, a dividir por quem chama */
            o.dur[i + 1] = -1.0;
        } else {
            o.dur[i] = ms;
        }
    }

    /* F0: regressÃ£o por sÃ­laba (inÃ­cio, meio, fim), no espaÃ§o do modelo
       (mÃ©dia 170, desvio 34) e levado para a mÃ©dia/desvio da voz */
    let mapf = |v: f64| ((v - 170.0) / 34.0) * sd + mean;
    let mut lend = 0f64;
    let add = |o: &mut FlitePhrase, i: i32, pos: f32, hz: f64| {
        if i >= 0 {
            let i = i as usize;
            if o.npt[i] < 3 {
                o.pos[i][o.npt[i] as usize] = pos;
                o.hz[i][o.npt[i] as usize] = hz as f32;
                o.npt[i] += 1;
            }
        }
    };
    for j in 0..c.ny() {
        let (mut s, mut m, mut e) = (0f64, 0f64, 0f64);
        let mut last: Option<&[u8]> = None;
        let mut v: Vec<u8> = ZERO.to_vec();
        for t in &f.t {
            if t.feat == b"Intercept" {
                s += t.s as f64;
                m += t.m as f64;
                e += t.e as f64;
                continue;
            }
            if last != Some(t.feat.as_slice()) {
                v = c.feature(1, j, &t.feat);
                last = Some(&t.feat);
            }
            let x = match &t.typ {
                Some(ty) => (v == *ty) as i32 as f64,
                None => c_atof(&v),
            };
            s += x * t.s as f64;
            m += x * t.m as f64;
            e += x * t.e as f64;
        }
        if j == 0 {
            lend = mapf(s);
        }
        let y = c.y[j as usize];
        /* inÃ­cio: no comeÃ§o da sÃ­laba, mÃ©dia com o fim da anterior */
        let i0 = c.s[y.s0 as usize].pv;
        add(&mut o, i0, 0.0, (mapf(s) + lend) / 2.0);
        /* meio: no meio da vogal (no ditongo, perto do fim da parte vocÃ¡lica) */
        let sv = c.s[y.vow as usize];
        add(&mut o, sv.pv, if sv.npv == 2 { 80.0 } else { 50.0 }, mapf(m));
        lend = mapf(e);
        if j == c.ny() - 1 {
            /* antes da pausa: o fim tambÃ©m vira ponto */
            let s1 = c.s[y.s1 as usize];
            add(&mut o, s1.pv + s1.npv - 1, 100.0, lend);
        }
    }
    o
}
