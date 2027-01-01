//! Carrega os arquivos de dados do idioma (texto UTF-8, editáveis).

use crate::klatt::KlattCfg;
use crate::prosody::{ProsodyCfg, DUR_N, DUR_NAMES};
use crate::util::*;
use std::path::PathBuf;

pub const PC_PAUSE: i32 = 0;
pub const PC_VOWEL: i32 = 1;
pub const PC_NVOWEL: i32 = 2;
pub const PC_GLIDE: i32 = 3;
pub const PC_STOP: i32 = 4;
pub const PC_AFFRICATE: i32 = 5;
pub const PC_FRICATIVE: i32 = 6;
pub const PC_NASAL: i32 = 7;
pub const PC_LIQUID: i32 = 8;
pub const PC_TAP: i32 = 9;
pub const PC_RHOTIC: i32 = 10;

pub const LANG_PT: usize = 0;
pub const LANG_EN: usize = 1;

/* traços do sotaque americano que dá para desligar um a um (página de comparação) */
pub const EN_DEVOICE: u32 = 1;
pub const EN_GLIDE: u32 = 2;
pub const EN_RHOTIC: u32 = 3;
pub const EN_FINALS: u32 = 4;
pub const EN_INTON: u32 = 5;
/// tr/dr africados (tree, dream) e r sem voz depois de p/k aspirados
pub const EN_TRDR: u32 = 7;
/// fim de frase menos alongado (Klatt 1979 é fala de laboratório, lenta)
pub const EN_FINLEN: u32 = 9;
/// r de fim de sílaba mais sutil (door, car)
pub const EN_RSOFT_END: u32 = 10;
/// r de começo de sílaba e "er" mais sutis (red, her)
pub const EN_RSOFT: u32 = 11;
/// melodia americana: chapéu sem vales, pico no nuclear, L* H-H%, fall-rise
pub const EN_TUNE: u32 = 12;
/* ideias tiradas do funcionamento do eSpeak (sem código nem dados dele) */
/// átonas entre acentos um pouco abaixo do acento anterior, em vez do chapéu reto
pub const EN_HEADSTEP: u32 = 14;
/// fim de frase alonga mais as vogais curtas (bit, bet, but) que as longas
pub const EN_FINLAX: u32 = 15;
/* modelos treinados em fala americana gravada (Flite/Festival, flite.txt) */
/// duração de cada som pela árvore de duração
pub const EN_FLDUR: u32 = 17;
/// acentos de tom, tons de fronteira e F0 por sílaba pelos modelos
pub const EN_FLF0: u32 = 18;
/// faixa de tom mais larga: o diagnóstico preferiu o tom exagerado
pub const EN_WIDE: u32 = 19;
/* testados e descartados: 6 (r final mais forte), 8 (r inicial mais grave),
   13 (r com a cor da vogal), 16 (vogal e nasal curtas antes de surda) */

#[derive(Clone, Default)]
pub struct PhDef {
    pub sym: S8,
    pub cls: i32,
    pub voiced: i32,
    /// ms, velocidade normal
    pub dur: i32,
    /// duração mínima (inglês: regras de Klatt), 0 = sem
    pub dmin: i32,
    /// nome do fonema na voz (mapa), até 15 bytes
    pub out: Vec<u8>,
}

/// Alvos do sintetizador de formantes (data/<idioma>/klatt.txt).
#[derive(Clone, Copy, Default, Debug)]
pub struct KTarget {
    pub ok: bool,
    /// formantes F1-F3 e larguras de banda (Hz)
    pub f: [f32; 3],
    pub b: [f32; 3],
    /// vozeamento, aspiração, fricção (dB)
    pub av: f32,
    pub ah: f32,
    pub af: f32,
    /// ramo paralelo A2..A6 (dB)
    pub a: [f32; 5],
    /// bypass (dB)
    pub ab: f32,
    /// zero nasal (270 = sem nasalidade)
    pub fnz: f32,
    /// loci de F2/F3 (0 = sem locus)
    pub l2: f32,
    pub l3: f32,
    /// locus depende da vogal vizinha
    pub velar: bool,
    /// formantes "transparentes" (herda da vogal)
    pub transp: bool,
}

pub type KvTab = Vec<(Vec<u8>, Vec<u8>)>;

#[derive(Clone)]
pub struct SymDef {
    pub cp: Vec<u32>,
    pub text: Vec<u8>,
    pub level: i32,
    pub brk: i32,
}

/// emoji.txt (CLDR): sequência sem FE0F/FE0E, ordenada, e o nome falado
#[derive(Clone)]
pub struct EmoDef {
    pub cp: Vec<u32>,
    pub text: Vec<u8>,
}

pub const NPH: usize = 96;

#[derive(Clone)]
pub struct RoseData {
    /// LANG_* (pela pasta: en-* = inglês)
    pub lang: usize,
    /// traços do inglês ligados (EN_*); ROSE_EN_OFF="1,3" desliga, para comparar
    pub en_feat: u32,
    pub ph: Vec<PhDef>,
    pub kt: Vec<KTarget>,
    pub has_klatt: bool,
    /// ciclos de pulso glotal medidos (src_n x src_len), ou vazio
    pub src: Option<Vec<f32>>,
    pub src_n: i32,
    pub src_len: i32,
    pub lex: KvTab,
    /// estrangeiras.txt (pt-BR): palavras de fora, transcrição literal
    pub est: KvTab,
    /// vogais.txt: E/O tônico aberto ou fechado
    pub vq: KvTab,
    /// homografos.txt: vogal tônica de verbo / de nome
    pub hg: KvTab,
    /// verbos.txt: formas e terminações (-ou)
    pub vb: KvTab,
    /// cjk.txt: ideograma -> pinyin
    pub cjm: Vec<(u32, Vec<u8>)>,
    /// ideograma -> leitura japonesa
    pub cjj: Vec<(u32, Vec<u8>)>,
    pub abbr: KvTab,
    /// inglês: cmudict.txt (ARPAbet)
    pub dict: KvTab,
    /// inglês: fraco.txt, formas átonas de palavras gramaticais
    pub weak: KvTab,
    pub sym: Vec<SymDef>,
    pub emo: Vec<EmoDef>,
    /// inglês: modelos de prosódia do Flite (flite.txt), ou None
    pub fl: Option<std::sync::Arc<crate::flite::Flite>>,
}

impl RoseData {
    pub fn en_on(&self, k: u32) -> bool {
        self.lang == LANG_EN && ((self.en_feat >> k) & 1) != 0
    }
}

/// caminho de arquivo a partir dos bytes da API C (no Windows, na página de
/// código ANSI, como o fopen do C)
pub fn path_from_bytes(b: &[u8]) -> PathBuf {
    #[cfg(windows)]
    {
        if b.is_ascii() {
            return PathBuf::from(String::from_utf8_lossy(b).into_owned());
        }
        extern "system" {
            fn MultiByteToWideChar(cp: u32, flags: u32, s: *const u8, n: i32, w: *mut u16, wn: i32) -> i32;
        }
        use std::os::windows::ffi::OsStringExt;
        unsafe {
            let n = MultiByteToWideChar(0, 0, b.as_ptr(), b.len() as i32, std::ptr::null_mut(), 0);
            if n <= 0 {
                return PathBuf::from(String::from_utf8_lossy(b).into_owned());
            }
            let mut w = vec![0u16; n as usize];
            MultiByteToWideChar(0, 0, b.as_ptr(), b.len() as i32, w.as_mut_ptr(), n);
            PathBuf::from(std::ffi::OsString::from_wide(&w))
        }
    }
    #[cfg(unix)]
    {
        use std::os::unix::ffi::OsStrExt;
        PathBuf::from(std::ffi::OsStr::from_bytes(b))
    }
    #[cfg(not(any(windows, unix)))]
    {
        PathBuf::from(String::from_utf8_lossy(b).into_owned())
    }
}

fn join(dir: &[u8], name: &str) -> Vec<u8> {
    let mut p = dir.to_vec();
    p.push(b'/');
    p.extend_from_slice(name.as_bytes());
    p
}

fn read_file(path: &[u8]) -> Option<Vec<u8>> {
    let mut b = std::fs::read(path_from_bytes(path)).ok()?;
    if let Some(z) = b.iter().position(|&c| c == 0) {
        b.truncate(z);
    }
    if b.len() >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF {
        b.drain(..3);
    }
    Some(b)
}

fn trim(s: &[u8]) -> &[u8] {
    let mut a = 0;
    while a < s.len() && (s[a] == b' ' || s[a] == b'\t') {
        a += 1;
    }
    let mut e = s.len();
    while e > a && (s[e - 1] == b' ' || s[e - 1] == b'\t' || s[e - 1] == b'\r') {
        e -= 1;
    }
    &s[a..e]
}

/// fim sem espaços (o trim do C corta no lugar só o fim)
fn rtrim(s: &[u8]) -> &[u8] {
    let mut e = s.len();
    while e > 0 && (s[e - 1] == b' ' || s[e - 1] == b'\t' || s[e - 1] == b'\r') {
        e -= 1;
    }
    &s[..e]
}

/// Número decimal com ponto (ou vírgula), sem depender do locale.
pub fn num(s: &[u8]) -> f64 {
    let s = cstr(s);
    let mut i = 0;
    let at = |i: usize| if i < s.len() { s[i] } else { 0 };
    let mut sign = 1.0f64;
    let mut v = 0.0f64;
    let mut sc = 1.0f64;
    while at(i) == b' ' || at(i) == b'\t' {
        i += 1;
    }
    if at(i) == b'-' {
        sign = -1.0;
        i += 1;
    } else if at(i) == b'+' {
        i += 1;
    }
    while at(i).is_ascii_digit() {
        v = v * 10.0 + (at(i) - b'0') as f64;
        i += 1;
    }
    if at(i) == b'.' || at(i) == b',' {
        i += 1;
        while at(i).is_ascii_digit() {
            sc /= 10.0;
            v += (at(i) - b'0') as f64 * sc;
            i += 1;
        }
    }
    if at(i) == b'e' || at(i) == b'E' {
        let mut es = 1i32;
        let mut ex = 0i32;
        i += 1;
        if at(i) == b'-' {
            es = -1;
            i += 1;
        } else if at(i) == b'+' {
            i += 1;
        }
        while at(i).is_ascii_digit() {
            ex = ex.wrapping_mul(10).wrapping_add((at(i) - b'0') as i32);
            i += 1;
        }
        v *= crate::m::pow(10.0, (es * ex) as f64);
    }
    sign * v
}

/// Comentário: '#' seguido de espaço ou fim de linha (assim "#\t..." é o símbolo #).
fn is_comment(l: &[u8]) -> bool {
    !l.is_empty() && l[0] == b'#' && (l.len() == 1 || l[1] == b' ' || l[1] == b'#')
}

/// Itera pelas linhas úteis de um arquivo; cb devolve true para abortar.
/// A linha chega sem os espaços do fim (o começo fica, como no C).
fn for_lines(path: &[u8], mut cb: impl FnMut(&[u8]) -> bool) -> Result<(), ()> {
    let buf = read_file(path).ok_or(())?;
    for raw in buf.split(|&c| c == b'\n') {
        let mut l = raw;
        if let Some(&b'\r') = l.last() {
            l = &l[..l.len() - 1];
        }
        if !l.is_empty() && !is_comment(l) {
            let t = trim(l);
            if !t.is_empty() && cb(rtrim(l)) {
                break;
            }
        }
    }
    Ok(())
}

// ---- phonemes.txt ----

fn parse_class(s: &[u8]) -> i32 {
    const NAMES: [&str; 11] = [
        "pause", "vowel", "nvowel", "glide", "stop", "affricate", "fricative", "nasal", "liquid", "tap", "rhotic",
    ];
    NAMES.iter().position(|n| n.as_bytes() == s).map(|i| i as i32).unwrap_or(-1)
}

fn ph_line(d: &mut RoseData, line: &[u8]) -> bool {
    let mut sc = Scan::new(line);
    let sym = match sc.s(15) {
        Some(x) => x,
        None => return false,
    };
    let cls = match sc.s(31) {
        Some(x) => x,
        None => return false,
    };
    let voiced = match sc.d() {
        Some(x) => x,
        None => return false,
    };
    let dur = match sc.d() {
        Some(x) => x,
        None => return false,
    };
    let dmin = sc.d().unwrap_or(0);
    if d.ph.len() >= NPH {
        return true;
    }
    let c = parse_class(cls);
    if c < 0 {
        return false;
    }
    let mut out = sym.to_vec();
    out.truncate(15);
    d.ph.push(PhDef { sym: S8::new(sym), cls: c, voiced, dur, dmin, out });
    false
}

pub fn ph_find(d: &RoseData, sym: &[u8]) -> i32 {
    for (i, p) in d.ph.iter().enumerate() {
        if p.sym.b() == sym {
            return i as i32;
        }
    }
    -1
}

// ---- tabelas chave/valor (lexicon, abbrev) ----

fn kv_line(t: &mut KvTab, line: &[u8]) -> bool {
    let s = trim(line);
    let mut sp = 0;
    while sp < s.len() && s[sp] != b' ' && s[sp] != b'\t' {
        sp += 1;
    }
    if sp >= s.len() {
        return false;
    }
    let val = trim(&s[sp + 1..]);
    if val.is_empty() {
        return false;
    }
    t.push((s[..sp].to_vec(), val.to_vec()));
    false
}

/// busca binária igual à do C
pub fn kv_find<'a>(t: &'a KvTab, key: &[u8]) -> Option<&'a [u8]> {
    let mut lo: i64 = 0;
    let mut hi: i64 = t.len() as i64 - 1;
    while lo <= hi {
        let mid = ((lo + hi) / 2) as usize;
        match key.cmp(&t[mid].0[..]) {
            std::cmp::Ordering::Equal => return Some(&t[mid].1),
            std::cmp::Ordering::Less => hi = mid as i64 - 1,
            std::cmp::Ordering::Greater => lo = mid as i64 + 1,
        }
    }
    None
}

pub fn kv_has(t: &KvTab, key: &[u8]) -> bool {
    kv_find(t, key).is_some()
}

fn load_kv(path: &[u8]) -> KvTab {
    let mut t = KvTab::new();
    if for_lines(path, |l| kv_line(&mut t, l)).is_err() {
        return KvTab::new();
    }
    t.sort_by(|a, b| a.0.cmp(&b.0));
    t
}

// ---- symbols.txt: símbolo<TAB>texto<TAB>nível[<TAB>pausa] ----

fn parse_level(s: &[u8]) -> i32 {
    match s {
        b"none" => 0,
        b"some" => 1,
        b"most" => 2,
        b"all" => 3,
        b"char" => 4,
        _ => 3,
    }
}

fn parse_brk(s: &[u8]) -> i32 {
    match s {
        b"quote" => BRK_QUOTE,
        b"comma" => BRK_COMMA,
        b"semicolon" => BRK_SEMI,
        b"colon" => BRK_COLON,
        b"period" => BRK_PERIOD,
        b"question" => BRK_QUESTION,
        b"exclamation" => BRK_EXCLAM,
        _ => BRK_NONE,
    }
}

fn sym_line(t: &mut Vec<SymDef>, line: &[u8]) -> bool {
    let mut f: Vec<&[u8]> = Vec::new();
    let mut p = line;
    while f.len() < 4 {
        match p.iter().position(|&c| c == b'\t') {
            Some(tab) => {
                f.push(&p[..tab]);
                p = &p[tab + 1..];
            }
            None => {
                f.push(p);
                break;
            }
        }
    }
    if f.len() < 3 || f[0].is_empty() {
        return false;
    }
    let cps = utf8_to_cps(f[0]);
    if cps.is_empty() || cps.len() > 8 {
        return false;
    }
    t.push(SymDef {
        cp: cps,
        text: trim(f[1]).to_vec(),
        level: parse_level(trim(f[2])),
        brk: if f.len() >= 4 { parse_brk(trim(f[3])) } else { BRK_NONE },
    });
    false
}

// ---- emoji.txt: "hex hex ...<TAB>nome" ----

fn emo_line(t: &mut Vec<EmoDef>, line: &[u8]) -> bool {
    let tab = match line.iter().position(|&c| c == b'\t') {
        Some(x) => x,
        None => return false,
    };
    if line[0] == b'#' {
        return false;
    }
    let mut cp = Vec::new();
    let mut p = &line[..tab];
    while !p.is_empty() {
        let (v, used) = strtoul16(p);
        if used == 0 {
            break;
        }
        if cp.len() == 16 {
            return false;
        }
        cp.push(v as u32);
        p = &p[used..];
        while !p.is_empty() && p[0] == b' ' {
            p = &p[1..];
        }
    }
    let nm = trim(&line[tab + 1..]);
    if cp.is_empty() || nm.is_empty() {
        return false;
    }
    t.push(EmoDef { cp, text: nm.to_vec() });
    false
}

fn emo_cmp(x: &EmoDef, y: &EmoDef) -> std::cmp::Ordering {
    for k in 0..x.cp.len().min(y.cp.len()) {
        if x.cp[k] != y.cp[k] {
            return x.cp[k].cmp(&y.cp[k]);
        }
    }
    x.cp.len().cmp(&y.cp.len())
}

// ---- klatt.txt ----
// sym F1 F2 F3 B1 B2 B3 AV AH AF A2 A3 A4 A5 A6 AB FNZ L2 L3 [flags]
// L2/L3 "-" = sem locus; flags: v = locus velar, t = formantes transparentes
fn klatt_line(d: &mut RoseData, line: &[u8]) -> bool {
    let tok: Vec<&[u8]> = line.split(|&c| c == b' ' || c == b'\t').filter(|t| !t.is_empty()).take(24).collect();
    if tok.len() < 20 {
        return false;
    }
    let i = ph_find(d, tok[0]);
    if i < 0 {
        return false;
    }
    let mut v = [0f32; 18];
    for j in 0..18 {
        let t = tok[j + 1];
        v[j] = if t == b"-" { 0.0 } else { num(t) as f32 };
    }
    let k = &mut d.kt[i as usize];
    k.f = [v[0], v[1], v[2]];
    k.b = [v[3], v[4], v[5]];
    k.av = v[6];
    k.ah = v[7];
    k.af = v[8];
    for j in 0..5 {
        k.a[j] = v[9 + j];
    }
    k.ab = v[14];
    k.fnz = if v[15] > 0.0 { v[15] } else { 270.0 };
    k.l2 = v[16];
    k.l3 = v[17];
    k.velar = tok[19].contains(&b'v');
    k.transp = tok[19].contains(&b't');
    k.ok = true;
    d.has_klatt = true;
    false
}

/// cmudict.txt: "palavra FONEMAS", grande (126 mil linhas)
fn load_dict(path: &[u8]) -> KvTab {
    let buf = match read_file(path) {
        Some(b) => b,
        None => return KvTab::new(),
    };
    let mut t = KvTab::with_capacity(buf.iter().filter(|&&c| c == b'\n').count() + 1);
    for raw in buf.split(|&c| c == b'\n') {
        let mut p = raw;
        if let Some(&b'\r') = p.last() {
            p = &p[..p.len() - 1];
        }
        if p.is_empty() || p[0] == b'#' {
            continue;
        }
        if let Some(sp) = p.iter().position(|&c| c == b' ') {
            t.push((p[..sp].to_vec(), p[sp + 1..].to_vec()));
        }
    }
    t.sort_by(|a, b| a.0.cmp(&b.0));
    t
}

// ---- cjk.txt: "m|j <leitura> <cp hex>..." ----

fn load_cjk(d: &mut RoseData, path: &[u8]) {
    let buf = match read_file(path) {
        Some(b) => b,
        None => return,
    };
    for p in buf.split(|&c| c == b'\n') {
        if p.len() >= 2 && (p[0] == b'm' || p[0] == b'j') && p[1] == b' ' {
            let jp = p[0] == b'j';
            let rest = &p[2..];
            let sp = match rest.iter().position(|&c| c == b' ') {
                Some(x) => x,
                None => continue,
            };
            let r = rest[..sp].to_vec();
            let mut q = &rest[sp + 1..];
            while !q.is_empty() {
                let (cp, used) = strtoul16(q);
                if used == 0 {
                    break;
                }
                q = &q[used..];
                while !q.is_empty() && q[0] == b' ' {
                    q = &q[1..];
                }
                let t = if jp { &mut d.cjj } else { &mut d.cjm };
                t.push((cp as u32, r.clone()));
            }
        }
    }
    d.cjm.sort_by_key(|e| e.0);
    d.cjj.sort_by_key(|e| e.0);
}

pub fn cjk_reading(t: &[(u32, Vec<u8>)], cp: u32) -> Option<&[u8]> {
    let mut lo: i64 = 0;
    let mut hi: i64 = t.len() as i64 - 1;
    while lo <= hi {
        let mid = ((lo + hi) / 2) as usize;
        if t[mid].0 == cp {
            return Some(&t[mid].1);
        }
        if t[mid].0 < cp {
            lo = mid as i64 + 1;
        } else {
            hi = mid as i64 - 1;
        }
    }
    None
}

// ---- carga ----

pub fn data_load(dir: &[u8]) -> Result<RoseData, String> {
    let mut d = RoseData {
        lang: LANG_PT,
        en_feat: !0u32,
        ph: Vec::new(),
        kt: vec![KTarget::default(); NPH],
        has_klatt: false,
        src: None,
        src_n: 0,
        src_len: 0,
        lex: KvTab::new(),
        est: KvTab::new(),
        vq: KvTab::new(),
        hg: KvTab::new(),
        vb: KvTab::new(),
        cjm: Vec::new(),
        cjj: Vec::new(),
        abbr: KvTab::new(),
        dict: KvTab::new(),
        weak: KvTab::new(),
        sym: Vec::new(),
        emo: Vec::new(),
        fl: None,
    };
    {
        /* idioma pelo nome da pasta: .../en-US = inglês */
        let mut e = dir.len();
        while e > 0 && (dir[e - 1] == b'/' || dir[e - 1] == b'\\') {
            e -= 1;
        }
        let mut b = e;
        while b > 0 && dir[b - 1] != b'/' && dir[b - 1] != b'\\' {
            b -= 1;
        }
        let nm = &dir[b..e];
        if nm.len() >= 2
            && (nm[0] == b'e' || nm[0] == b'E')
            && (nm[1] == b'n' || nm[1] == b'N')
            && (nm.len() == 2 || nm[2] == b'-' || nm[2] == b'_')
        {
            d.lang = LANG_EN;
        }
    }
    if let Some(off) = std::env::var_os("ROSE_EN_OFF") {
        /* números separados por vírgula: "1,10" */
        let off = off.to_string_lossy().into_owned().into_bytes();
        let mut i = 0;
        while i < off.len() {
            if off[i].is_ascii_digit() {
                let mut k: u32 = 0;
                while i < off.len() && off[i].is_ascii_digit() {
                    k = k.wrapping_mul(10).wrapping_add((off[i] - b'0') as u32);
                    i += 1;
                }
                if k > 0 && k < 32 {
                    d.en_feat &= !(1u32 << k);
                }
            } else {
                i += 1;
            }
        }
    }

    let path = join(dir, "phonemes.txt");
    if for_lines(&path, |l| ph_line(&mut d, l)).is_err() || d.ph.is_empty() {
        return Err(format!("não foi possível ler {}", String::from_utf8_lossy(&path)));
    }
    d.lex = load_kv(&join(dir, "lexicon.txt"));
    d.est = load_kv(&join(dir, "estrangeiras.txt"));
    d.vq = load_kv(&join(dir, "vogais.txt"));
    d.hg = load_kv(&join(dir, "homografos.txt"));
    d.vb = load_kv(&join(dir, "verbos.txt"));
    load_cjk(&mut d, &join(dir, "cjk.txt"));
    d.abbr = load_kv(&join(dir, "abbrev.txt"));
    if d.lang == LANG_EN {
        d.dict = load_dict(&join(dir, "cmudict.txt"));
        d.weak = load_kv(&join(dir, "fraco.txt"));
        d.fl = crate::flite::flite_load(&join(dir, "flite.txt")).map(std::sync::Arc::new);
    }

    let mut sv = Vec::new();
    let _ = for_lines(&join(dir, "symbols.txt"), |l| sym_line(&mut sv, l));
    d.sym = sv;

    let mut ev = Vec::new();
    let _ = for_lines(&join(dir, "emoji.txt"), |l| emo_line(&mut ev, l));
    ev.sort_by(emo_cmp);
    d.emo = ev;

    let _ = for_lines(&join(dir, "klatt.txt"), |l| klatt_line(&mut d, l));
    Ok(d)
}

// ---- perfis de voz: voices/<nome>.txt, linhas "chave valor" ----

pub fn klatt_cfg_default(k: &mut KlattCfg, p: &mut ProsodyCfg) {
    k.oq = 0.58;
    k.rd = 0.0;
    k.tilt = 0.30;
    k.breath = 0.0;
    k.flutter = 0.006;
    k.rough = 1.0;
    k.vqvar = 1.0;
    k.bwscale = 1.0;
    k.fscale = 1.0;
    k.gain = 1.0;
    k.f4 = 3400.0;
    k.b4 = 250.0;
    k.f3ref = 2500.0;
    k.f5 = 4200.0;
    k.b5 = 300.0;
    k.p4 = 3400.0;
    k.p5 = 4400.0;
    k.p6 = 5300.0;
    k.neq = 0; /* sem isso a equalização da voz anterior ficava */
    k.src_mix = 0.0;
    k.src_seq = 0;
    p.pitch = 110.0;
    p.range = 1.0;
    p.tempo = 1.0;
    for i in 0..DUR_N {
        p.durk[i] = 1.0;
    }
    p.cadence = 1.0;
    k.micro = 1.0;
}

/// arquivo de pulso: "N L" e depois N ciclos de L amostras
fn load_pulse(d: &mut RoseData, path: &[u8]) -> Result<(), ()> {
    let mut f: Vec<f32> = Vec::new();
    for_lines(path, |line| {
        let mut s = 0;
        loop {
            while s < line.len() && (line[s] == b' ' || line[s] == b'\t' || line[s] == b'\r') {
                s += 1;
            }
            if s >= line.len() || line[s] == b'#' {
                break;
            }
            let a = s;
            while s < line.len() && line[s] != b' ' && line[s] != b'\t' && line[s] != b'\r' {
                s += 1;
            }
            let tok = &line[a..s.min(a + 39)];
            f.push(num(tok) as f32);
        }
        false
    })?;
    if f.len() < 2 {
        return Err(());
    }
    let n = f[0] as i32;
    let l = f[1] as i32;
    if !(1..=4096).contains(&n) || !(16..=4096).contains(&l) || (f.len() as i64) < 2 + n as i64 * l as i64 {
        return Err(());
    }
    d.src = Some(f[2..2 + (n * l) as usize].to_vec());
    d.src_n = n;
    d.src_len = l;
    Ok(())
}

pub fn data_load_voice(d: &mut RoseData, dir: &[u8], name: &[u8], k: &mut KlattCfg, p: &mut ProsodyCfg) -> i32 {
    if name.iter().any(|&c| c == b'/' || c == b'\\' || c == b'.') {
        return -1; /* só nomes simples */
    }
    let mut tk = k.clone();
    let mut tp = p.clone();
    klatt_cfg_default(&mut tk, &mut tp);
    let mut table: Vec<u8> = b"klatt.txt".to_vec();
    let mut pulse: Vec<u8> = Vec::new();
    let mut path = dir.to_vec();
    path.extend_from_slice(b"/voices/");
    path.extend_from_slice(name);
    path.extend_from_slice(b".txt");
    let r = for_lines(&path, |line| {
        let mut sc = Scan::new(line);
        let key = match sc.s(31) {
            Some(x) => x,
            None => return false,
        };
        let val = match sc.s(255) {
            Some(x) => x,
            None => return false,
        };
        let x = num(val);
        match key {
            b"klatt" => table = val.to_vec(),
            b"pulso" => pulse = val.to_vec(),
            b"pulso_mix" => tk.src_mix = x,
            b"pulso_seq" => tk.src_seq = (x > 0.5) as i32,
            b"eq" => {
                let mut s2 = Scan::new(line);
                s2.skip();
                if tk.neq < 12 {
                    if let (Some(a), Some(b), Some(c)) = (s2.s(39), s2.s(39), s2.s(39)) {
                        let i = tk.neq as usize;
                        tk.eq_f[i] = num(a);
                        tk.eq_g[i] = num(b);
                        tk.eq_q[i] = num(c);
                        tk.neq += 1;
                    }
                }
            }
            b"pitch" => tp.pitch = x,
            b"range" => tp.range = x,
            b"tempo" => tp.tempo = x,
            b"cadencia" => tp.cadence = x,
            b"dur" => {
                let mut s2 = Scan::new(line);
                s2.skip();
                if let (Some(nm), Some(fv)) = (s2.s(31), s2.s(39)) {
                    for i in 0..DUR_N {
                        if nm == DUR_NAMES[i].as_bytes() {
                            let y = num(fv);
                            if (0.5..=2.0).contains(&y) {
                                tp.durk[i] = y;
                            }
                        }
                    }
                }
            }
            b"micro" => tk.micro = x,
            b"oq" => tk.oq = x,
            b"rd" => tk.rd = x,
            b"tilt" => tk.tilt = x,
            b"breath" => tk.breath = x,
            b"flutter" => tk.flutter = x,
            b"rough" => tk.rough = x,
            b"fricramp" => tk.fricramp = x,
            b"burstdb" => tk.burstdb = x,
            b"burstfin" => tk.burstfin = x,
            b"vqvar" => tk.vqvar = x,
            b"bwscale" => tk.bwscale = x,
            b"fscale" => tk.fscale = x,
            b"gain" => tk.gain = x,
            b"f4" => tk.f4 = x,
            b"f3ref" => tk.f3ref = x,
            b"b4" => tk.b4 = x,
            b"f5" => tk.f5 = x,
            b"b5" => tk.b5 = x,
            b"p4" => tk.p4 = x,
            b"p5" => tk.p5 = x,
            b"p6" => tk.p6 = x,
            _ => {}
        }
        false
    });
    if r.is_err() {
        return -1;
    }
    table.truncate(255);
    pulse.truncate(255);
    if table.iter().any(|&c| c == b'/' || c == b'\\') || pulse.iter().any(|&c| c == b'/' || c == b'\\') {
        return -1;
    }

    let save = d.kt.clone();
    let had = d.has_klatt;
    d.kt = vec![KTarget::default(); NPH];
    d.has_klatt = false;
    let mut tpath = dir.to_vec();
    tpath.push(b'/');
    tpath.extend_from_slice(&table);
    if for_lines(&tpath, |l| klatt_line(d, l)).is_err() || !d.has_klatt {
        d.kt = save;
        d.has_klatt = had;
        return -1;
    }
    if !pulse.is_empty() {
        let mut ppath = dir.to_vec();
        ppath.push(b'/');
        ppath.extend_from_slice(&pulse);
        if load_pulse(d, &ppath).is_err() {
            tk.src_mix = 0.0;
        }
    } else {
        d.src = None;
        d.src_n = 0;
        d.src_len = 0;
        tk.src_mix = 0.0;
    }
    tk.fs = k.fs;
    tk.volume = k.volume;
    tp.rate = p.rate;
    *k = tk;
    *p = tp;
    0
}

pub fn data_load_map(d: &mut RoseData, path: &[u8]) -> i32 {
    let r = for_lines(path, |line| {
        let mut sc = Scan::new(line);
        if let (Some(a), Some(b)) = (sc.s(15), sc.s(15)) {
            let i = ph_find(d, a);
            if i >= 0 {
                d.ph[i as usize].out = b.to_vec();
            }
        }
        false
    });
    if r.is_err() {
        -1
    } else {
        0
    }
}
