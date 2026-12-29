//! O motor: duas línguas carregadas, voz, velocidade, e as três saídas
//! (áudio, .pho e transcrição).

use crate::data::*;
use crate::g2p::{g2p_postlex, g2p_word_ctx};
use crate::klatt::{klatt_render, KlattCfg};
use crate::normalize::normalize;
use crate::prosody::{prosody_phrase, segs_to_pho, ProsodyCfg, Seg, SegVec};
use crate::util::*;

pub const ROSE_PUNCT_NONE: i32 = 0;
pub const ROSE_PUNCT_SOME: i32 = 1;
pub const ROSE_PUNCT_MOST: i32 = 2;
pub const ROSE_PUNCT_ALL: i32 = 3;

pub struct Rose {
    /// LANG_PT, LANG_EN
    l: [Option<RoseData>; 2],
    /// idioma da pasta passada a Rose::new
    primary: usize,
    /// idioma atual
    cur: usize,
    level: i32,
    pc: ProsodyCfg,
    kc: KlattCfg,
    dir: [Vec<u8>; 2],
    base_pitch: f64,
    base_range: f64,
    pitch_pct: i32,
    infl_pct: i32,
}

/// a outra língua fica na pasta irmã: data/pt-BR <-> data/en-US
fn sibling_dir(dir: &[u8], lang: usize) -> Vec<u8> {
    let mut l = dir.len();
    while l > 0 && (dir[l - 1] == b'/' || dir[l - 1] == b'\\') {
        l -= 1;
    }
    let mut b = l;
    while b > 0 && dir[b - 1] != b'/' && dir[b - 1] != b'\\' {
        b -= 1;
    }
    let mut o = dir[..b].to_vec();
    o.extend_from_slice(if lang == LANG_EN { b"en-US" } else { b"pt-BR" });
    o.truncate(1023);
    o
}

fn lang_code(lang: &[u8]) -> i32 {
    let g = |i: usize| lang.get(i).copied().unwrap_or(0);
    if g(0) == 0 || g(1) == 0 {
        return -1;
    }
    let a = g(0) | 0x20;
    let b = g(1) | 0x20;
    if g(2) != 0 && g(2) != b'-' && g(2) != b'_' {
        return -1;
    }
    if a == b'p' && b == b't' {
        return LANG_PT as i32;
    }
    if a == b'e' && b == b'n' {
        return LANG_EN as i32;
    }
    -1
}

/* ---- pistas de entonação por palavra ---- */

const WH1: &[&str] = &[
    "que", "quem", "qual", "quais", "quando", "onde", "aonde", "como", "quanto", "quanta", "quantos", "quantas", "cadê",
    "porque",
];
const WH_PRE: &[&str] = &["o", "por", "pra", "para", "de", "com", "em", "a", "do", "da"];
const CUES: &[&str] = &[
    "que", "porque", "quando", "onde", "se", "mas", "pois", "como", "enquanto", "embora", "para", "pra", "e", "ou", "nem",
    "até", "depois", "antes", "sem", "porém", "então", "caso",
];
const WH1_EN: &[&str] = &["what", "where", "when", "who", "whom", "whose", "why", "how", "which"];
const WH_PRE_EN: &[&str] = &["and", "but", "so", "or"];
const CUES_EN: &[&str] = &[
    "and", "but", "because", "which", "that", "when", "while", "although", "though", "if", "so", "or", "unless", "since",
    "until", "where", "who", "whereas", "before", "after",
];

fn tag_range(ph: &mut PhVec, a: usize, b: usize, t: u8) {
    for p in ph[a..b].iter_mut() {
        p.tag |= t;
    }
}

/// forma verbal conhecida ou terminação de verbo (verbos.txt)
fn verb_like(d: &RoseData, w: &[u8]) -> bool {
    if kv_find(&d.vb, w).is_some() {
        return true;
    }
    let n = w.len();
    for (k, v) in d.vb.iter() {
        if k.first() != Some(&b'-') {
            continue;
        }
        let suf = &k[1..];
        let m = suf.len();
        let stem = c_atoi(v);
        let need = m + if stem > 0 { stem as usize } else { 2 };
        if n >= need && w.ends_with(suf) {
            return true;
        }
    }
    false
}

/// g2p da palavra e etiquetas para a prosódia. widx: posição na frase;
/// pstart: começo da palavra anterior em ph (-1 se não houver).
fn add_word(d: &RoseData, ph: &mut PhVec, w: &[u8], prev: Option<&[u8]>, widx: i32, pstart: &mut i64) {
    let st = ph.len();
    let en = d.lang == LANG_EN;
    let (wh1, whp, cues) = if en { (WH1_EN, WH_PRE_EN, CUES_EN) } else { (WH1, WH_PRE, CUES) };
    g2p_word_ctx(d, w, prev, ph);
    if en {
        if let Some(fl) = &d.fl {
            let gp = crate::flite::flite_gpos(fl, w) as u8;
            for x in &mut ph[st..] {
                x.gp = gp;
            }
        }
    }
    if (widx == 0 && in_list(Some(w), wh1)) || (widx == 1 && in_list(prev, whp) && in_list(Some(w), wh1)) {
        let e = ph.len();
        tag_range(ph, st, e, TAG_WH);
    }
    let conj = if en { w == b"and" || w == b"or" } else { w == b"e" || w == b"ou" };
    if conj && *pstart >= 0 {
        tag_range(ph, *pstart as usize, st, TAG_PRECONJ);
    }
    if widx > 0 && ph.len() > st && in_list(Some(w), cues) {
        ph[st].tag |= TAG_CUE;
    }
    if widx > 0 && ph.len() > st && verb_like(d, w) {
        ph[st].tag |= TAG_VERB;
    }
    *pstart = st as i64;
}

fn pause_seg(d: &RoseData, dur: f64) -> Seg {
    Seg { s: S8::new(b"_"), ph: ph_find(d, b"_"), dur, ..Default::default() }
}

const BRK_PT: [&str; 9] = ["", "aspas", "vírgula", "ponto e vírgula", "dois pontos", "ponto", "interrogação", "exclamação", "parágrafo"];
const BRK_EN: [&str; 9] = ["", "quote", "comma", "semicolon", "colon", "period", "question", "exclamation", "paragraph"];

fn brk_name(b: i32, lang: usize) -> &'static str {
    if (0..=BRK_PARA).contains(&b) {
        if lang == LANG_EN {
            BRK_EN[b as usize]
        } else {
            BRK_PT[b as usize]
        }
    } else {
        ""
    }
}

impl Rose {
    fn d(&self) -> &RoseData {
        self.l[self.cur].as_ref().unwrap()
    }

    fn apply_scales(&mut self) {
        self.pc.pitch = self.base_pitch * self.pitch_pct as f64 / 100.0;
        if self.pc.pitch < 40.0 {
            self.pc.pitch = 40.0;
        }
        if self.pc.pitch > 400.0 {
            self.pc.pitch = 400.0;
        }
        self.pc.range = self.base_range * self.infl_pct as f64 / 100.0;
    }

    fn remember_voice(&mut self) {
        self.base_pitch = self.pc.pitch;
        self.base_range = if self.pc.range > 0.0 { self.pc.range } else { 1.0 };
        self.apply_scales();
    }

    /// voz nas duas línguas: o perfil (tom, fonte, ritmo) vem da língua
    /// principal; da outra, só os alvos de formantes da mesma voz
    fn load_voice_all(&mut self, name: &[u8]) -> i32 {
        let pr = self.primary;
        let ot = 1 - pr;
        let r = data_load_voice(self.l[pr].as_mut().unwrap(), &self.dir[pr], name, &mut self.kc, &mut self.pc);
        if self.l[ot].is_some() {
            let mut k = self.kc.clone();
            let mut p = self.pc.clone();
            let lo = self.l[ot].as_mut().unwrap();
            if data_load_voice(lo, &self.dir[ot], name, &mut k, &mut p) < 0 {
                data_load_voice(lo, &self.dir[ot], b"ambar", &mut k, &mut p);
            }
            let (src, sn, sl) = {
                let lp = self.l[pr].as_ref().unwrap();
                (lp.src.clone(), lp.src_n, lp.src_len)
            };
            let lo = self.l[ot].as_mut().unwrap();
            lo.src = None;
            lo.src_n = 0;
            lo.src_len = 0;
            if let Some(s) = src {
                lo.src = Some(s);
                lo.src_n = sn;
                lo.src_len = sl;
            }
        }
        r
    }

    pub fn new(datadir: &[u8]) -> Result<Rose, String> {
        let tmp = data_load(datadir)?;
        let pr = tmp.lang;
        let mut f = Rose {
            l: [None, None],
            primary: pr,
            cur: pr,
            level: ROSE_PUNCT_SOME,
            pc: ProsodyCfg::default(),
            kc: KlattCfg::default(),
            dir: [Vec::new(), Vec::new()],
            base_pitch: 0.0,
            base_range: 0.0,
            pitch_pct: 0,
            infl_pct: 0,
        };
        f.l[pr] = Some(tmp);
        let mut d0 = datadir.to_vec();
        d0.truncate(1023);
        f.dir[pr] = d0;
        f.dir[1 - pr] = sibling_dir(datadir, 1 - pr);
        match data_load(&f.dir[1 - pr]) {
            Ok(t) if t.lang == 1 - pr => f.l[1 - pr] = Some(t),
            _ => f.dir[1 - pr].clear(),
        }
        f.pc.rate = 1.0;
        f.kc.fs = 22050;
        f.kc.volume = 1.0;
        klatt_cfg_default(&mut f.kc, &mut f.pc);
        f.load_voice_all(b"ambar"); /* se existir */
        f.pitch_pct = 100;
        f.infl_pct = 100;
        f.remember_voice();
        Ok(f)
    }

    pub fn set_voice(&mut self, name: &[u8]) -> i32 {
        let rate = self.pc.rate;
        let r = self.load_voice_all(name);
        self.pc.rate = rate;
        self.remember_voice();
        r
    }

    pub fn has_language(&self, lang: &[u8]) -> bool {
        let l = lang_code(lang);
        l >= 0 && self.l[l as usize].is_some()
    }

    pub fn set_language(&mut self, lang: &[u8]) -> i32 {
        let l = lang_code(lang);
        if l < 0 || self.l[l as usize].is_none() {
            return -1;
        }
        self.cur = l as usize;
        0
    }

    pub fn set_pitch_scale(&mut self, percent: i32) {
        self.pitch_pct = percent.clamp(25, 400);
        self.apply_scales();
    }

    pub fn set_inflection(&mut self, percent: i32) {
        self.infl_pct = percent.clamp(0, 300);
        self.apply_scales();
    }

    pub fn voice_pitch(&self) -> i32 {
        (self.base_pitch + 0.5) as i32
    }

    pub fn set_rate(&mut self, percent: i32) {
        self.pc.rate = percent.clamp(25, 600) as f64 / 100.0;
    }

    pub fn set_pitch(&mut self, hz: i32) {
        let hz = hz.clamp(40, 400);
        self.pc.pitch = hz as f64;
        self.base_pitch = hz as f64;
        self.pitch_pct = 100;
    }

    pub fn set_punct_level(&mut self, level: i32) {
        self.level = level.clamp(0, 3);
    }

    pub fn load_voice_map(&mut self, path: &[u8]) -> i32 {
        let cur = self.cur;
        data_load_map(self.l[cur].as_mut().unwrap(), path)
    }

    pub fn set_volume(&mut self, percent: i32) {
        self.kc.volume = percent.clamp(0, 200) as f64 / 100.0;
    }

    pub fn sample_rate(&self) -> i32 {
        self.kc.fs
    }

    /// Texto -> segmentos (fonema, duração, F0), com pausa inicial curta.
    fn text_to_segs(&self, text: &[u8]) -> SegVec {
        let d = self.d();
        let mut it: ItemVec = Vec::new();
        normalize(d, text, self.level, &mut it);
        let mut out: SegVec = vec![pause_seg(d, 30.0)];
        let mut ph: PhVec = Vec::new();
        let mut prev: Option<&[u8]> = None;
        let mut widx = 0;
        let mut pstart: i64 = -1;
        for item in it.iter() {
            if item.typ == IT_WORD {
                add_word(d, &mut ph, &item.text, prev, widx, &mut pstart);
                widx += 1;
                prev = Some(&item.text);
            } else {
                prev = None;
                widx = 0;
                pstart = -1;
                g2p_postlex(d, &mut ph);
                prosody_phrase(d, &ph, item.brk, &self.pc, &mut out);
                ph.clear();
            }
        }
        if !ph.is_empty() {
            g2p_postlex(d, &mut ph);
            prosody_phrase(d, &ph, BRK_NONE, &self.pc, &mut out);
        }
        out
    }

    /// Texto -> .pho (MBROLA)
    pub fn text_to_pho(&self, text: &[u8]) -> Vec<u8> {
        let s = self.text_to_segs(text);
        let mut out = Vec::new();
        segs_to_pho(self.d(), &s, &mut out);
        out
    }

    /// Texto -> áudio, trecho a trecho: cada frase vai para o áudio assim que
    /// fica pronta. `audio` devolve true para interromper.
    /// 0 = ok, 1 = interrompido, -1 = sem tabela de formantes.
    pub fn synth(&mut self, text: &[u8], audio: &mut dyn FnMut(&[i16]) -> bool) -> i32 {
        if !self.d().has_klatt {
            return -1;
        }
        self.kc.rate = self.pc.rate * (if self.pc.tempo > 0.3 { self.pc.tempo } else { 1.0 });
        let d = self.d();
        let mut it: ItemVec = Vec::new();
        normalize(d, text, self.level, &mut it);
        let mut s: SegVec = vec![pause_seg(d, 10.0)];
        let mut ph: PhVec = Vec::new();
        let mut r = 0;
        let mut prev: Option<&[u8]> = None;
        let mut widx = 0;
        let mut pstart: i64 = -1;
        for item in it.iter() {
            if r != 0 {
                break;
            }
            if item.typ == IT_WORD {
                add_word(d, &mut ph, &item.text, prev, widx, &mut pstart);
                widx += 1;
                prev = Some(&item.text);
                continue;
            }
            prev = None;
            widx = 0;
            pstart = -1;
            g2p_postlex(d, &mut ph);
            prosody_phrase(d, &ph, item.brk, &self.pc, &mut s);
            ph.clear();
            r = klatt_render(d, &s, &self.kc, audio);
            s.clear();
        }
        if r == 0 && !ph.is_empty() {
            g2p_postlex(d, &mut ph);
            prosody_phrase(d, &ph, BRK_NONE, &self.pc, &mut s);
        }
        if r == 0 && s.len() > 1 {
            r = klatt_render(d, &s, &self.kc, audio);
        }
        r
    }

    /// Depuração: uma linha por palavra, "palavra<TAB>fonemas".
    pub fn text_to_phonemes(&self, text: &[u8]) -> Vec<u8> {
        let d = self.d();
        let mut it: ItemVec = Vec::new();
        normalize(d, text, self.level, &mut it);
        let mut out: Vec<u8> = Vec::new();
        let mut ph: PhVec = Vec::new();
        let n = it.len();
        let mut starts = vec![0usize; n + 1];
        let mut first = 0usize;
        for i in 0..=n {
            let end = i == n || it[i].typ == IT_BREAK;
            if !end {
                starts[i] = ph.len();
                let prev = if i > first { Some(&it[i - 1].text[..]) } else { None };
                g2p_word_ctx(d, &it[i].text, prev, &mut ph);
                continue;
            }
            let nprod_end = ph.len();
            g2p_postlex(d, &mut ph);
            let mut k = 0usize;
            for w in first..i {
                let produced = (if w + 1 < i { starts[w + 1] } else { nprod_end }) as i64 - starts[w] as i64;
                out.extend_from_slice(cstr(&it[w].text));
                out.push(b'\t');
                if produced > 0 && k < ph.len() {
                    let mut b = k + 1;
                    while b < ph.len() && ph[b].wstart == 0 {
                        b += 1;
                    }
                    for m in k..b {
                        if ph[m].stress != 0 {
                            out.push(if ph[m].stress == 2 { b',' } else { b'\'' });
                        }
                        out.extend_from_slice(ph[m].s.b());
                        if m + 1 < b {
                            out.push(b' ');
                        }
                    }
                    k = b;
                }
                out.push(b'\n');
            }
            if i < n {
                out.extend_from_slice(b"| ");
                out.extend_from_slice(brk_name(it[i].brk, d.lang).as_bytes());
                out.push(b'\n');
            }
            ph.clear();
            first = i + 1;
        }
        out
    }
}
