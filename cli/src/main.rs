//! rose: texto -> fala (WAV), .pho (MBROLA) ou lista de fonemas.
//!
//!   rose [opções] [texto...]
//!     -a         fala o texto (Windows)
//!     -w ARQ     grava WAV
//!     -V VOZ     ambar (padrão), jade, onix ou quartzo
//!     -L LÍNGUA  pt ou en
//!     -d PASTA   dados do idioma (padrão: data/pt-BR)
//!     -f ARQ     lê o texto de um arquivo UTF-8 (padrão: argumentos ou stdin)
//!     -o ARQ     grava a saída em arquivo
//!     -r PCT     velocidade em % (100 = normal)
//!     -p HZ      tom de base
//!     -v PCT     volume em %
//!     -l NÍVEL   pontuação: none, some, most, all (padrão some)
//!     -m ARQ     mapa de fonemas para a voz MBROLA
//!     -x         mostra fonemas por palavra em vez de .pho

use rose::Rose;
use std::io::{Read, Write};
use std::path::PathBuf;
use std::process::ExitCode;

fn atoi(s: &str) -> i32 {
    let b = s.as_bytes();
    let mut i = 0;
    while i < b.len() && (b[i] == b' ' || (9..=13).contains(&b[i])) {
        i += 1;
    }
    let mut neg = false;
    if i < b.len() && (b[i] == b'+' || b[i] == b'-') {
        neg = b[i] == b'-';
        i += 1;
    }
    let mut v: i64 = 0;
    while i < b.len() && b[i].is_ascii_digit() {
        v = (v * 10 + (b[i] - b'0') as i64).min(i32::MAX as i64 + 1);
        i += 1;
    }
    if neg {
        v = -v;
    }
    v.clamp(i32::MIN as i64, i32::MAX as i64) as i32
}

fn exe_dir() -> String {
    match std::env::current_exe() {
        Ok(p) => {
            let s = p.to_string_lossy().into_owned();
            match s.rfind(['/', '\\']) {
                Some(k) => s[..k].to_string(),
                None => ".".to_string(),
            }
        }
        Err(_) => ".".to_string(),
    }
}

fn find_data() -> String {
    if let Ok(env) = std::env::var("ROSE_DATA") {
        return env;
    }
    if std::fs::File::open("data/pt-BR/phonemes.txt").is_ok() {
        return "data/pt-BR".into();
    }
    let ed = exe_dir();
    for rel in ["/data/pt-BR", "/../data/pt-BR"] {
        let test = format!("{ed}{rel}/phonemes.txt");
        if std::fs::File::open(&test).is_ok() {
            return format!("{ed}{rel}");
        }
    }
    "data/pt-BR".into()
}

fn make_wav(pcm: &[i16], fs: i32) -> Vec<u8> {
    let data = pcm.len() * 2;
    let mut w = Vec::with_capacity(44 + data);
    w.extend_from_slice(b"RIFF");
    w.extend_from_slice(&((36 + data) as u32).to_le_bytes());
    w.extend_from_slice(b"WAVEfmt ");
    w.extend_from_slice(&16u32.to_le_bytes());
    w.extend_from_slice(&1u16.to_le_bytes());
    w.extend_from_slice(&1u16.to_le_bytes());
    w.extend_from_slice(&(fs as u32).to_le_bytes());
    w.extend_from_slice(&((fs as u32).wrapping_mul(2)).to_le_bytes());
    w.extend_from_slice(&2u16.to_le_bytes());
    w.extend_from_slice(&16u16.to_le_bytes());
    w.extend_from_slice(b"data");
    w.extend_from_slice(&(data as u32).to_le_bytes());
    for s in pcm {
        w.extend_from_slice(&s.to_le_bytes());
    }
    w
}

#[cfg(windows)]
fn play_wav(wav: &[u8]) {
    #[link(name = "winmm")]
    extern "system" {
        fn PlaySoundA(psz: *const u8, hmod: *mut std::ffi::c_void, flags: u32) -> i32;
    }
    const SND_SYNC: u32 = 0x0000;
    const SND_MEMORY: u32 = 0x0004;
    unsafe {
        PlaySoundA(wav.as_ptr(), std::ptr::null_mut(), SND_MEMORY | SND_SYNC);
    }
}

#[cfg(not(windows))]
fn play_wav(_wav: &[u8]) {
    eprintln!("reprodução direta só no Windows; use -w");
}

const USAGE: &str = "uso: rose [-a] [-w saida.wav] [-V voz] [-L pt|en] [-d dados] [-f entrada] [-o saida.pho]
          [-r velocidade%] [-p hz] [-v volume%] [-l none|some|most|all]
          [-m mapa] [-x] [texto...]
  -a  fala o texto    -w  grava WAV    sem -a/-w: gera .pho (MBROLA)
  -V  voz: ambar (padrão), jade, onix ou quartzo
  -x  mostra fonemas por palavra
";

fn main() -> ExitCode {
    let argv: Vec<String> = std::env::args_os().map(|a| a.to_string_lossy().into_owned()).collect();
    let argc = argv.len();

    let mut datadir: Option<String> = None;
    let mut infile: Option<String> = None;
    let mut outfile: Option<String> = None;
    let mut mapfile: Option<String> = None;
    let mut wavfile: Option<String> = None;
    let mut voice: Option<String> = None;
    let mut lang: Option<String> = None;
    let (mut rate, mut pitch, mut level, mut phon, mut play, mut volume) = (100, 0, rose::ROSE_PUNCT_SOME, false, false, 100);
    let mut i = 1;
    while i < argc {
        let a = argv[i].as_bytes();
        if a.first() != Some(&b'-') || a.len() < 2 {
            break;
        }
        if a == b"--" {
            i += 1;
            break;
        }
        let v: Option<String> = argv.get(i + 1).cloned();
        match a[1] {
            b'd' => {
                datadir = v;
                i += 1;
            }
            b'f' => {
                infile = v;
                i += 1;
            }
            b'o' => {
                outfile = v;
                i += 1;
            }
            b'm' => {
                mapfile = v;
                i += 1;
            }
            b'r' => {
                rate = v.as_deref().map_or(100, atoi);
                i += 1;
            }
            b'p' => {
                pitch = v.as_deref().map_or(0, atoi);
                i += 1;
            }
            b'V' => {
                voice = v;
                i += 1;
            }
            b'L' => {
                lang = v;
                i += 1;
            }
            b'l' => {
                if let Some(v) = v {
                    level = match v.as_str() {
                        "none" => 0,
                        "some" => 1,
                        "most" => 2,
                        _ => 3,
                    };
                    i += 1;
                }
            }
            b'x' => phon = true,
            b'w' => {
                wavfile = v;
                i += 1;
            }
            b'a' => play = true,
            b'v' => {
                volume = v.as_deref().map_or(100, atoi);
                i += 1;
            }
            c => {
                eprint!("{USAGE}");
                return ExitCode::from(if c == b'h' { 0 } else { 2 });
            }
        }
        i += 1;
    }

    let mut text: Vec<u8> = if i < argc {
        argv[i..].join(" ").into_bytes()
    } else if let Some(inf) = &infile {
        match std::fs::read(PathBuf::from(inf)) {
            Ok(b) => b,
            Err(_) => {
                eprintln!("não abri {inf}");
                return ExitCode::from(1);
            }
        }
    } else {
        let mut b = Vec::new();
        let _ = std::io::stdin().read_to_end(&mut b);
        b
    };
    /* como no C: o texto termina no primeiro byte nulo */
    if let Some(z) = text.iter().position(|&c| c == 0) {
        text.truncate(z);
    }
    /* pula BOM */
    let t: &[u8] = if text.starts_with(&[0xEF, 0xBB, 0xBF]) { &text[3..] } else { &text[..] };

    let dd = datadir.unwrap_or_else(find_data);
    let mut f = match Rose::new(dd.as_bytes()) {
        Ok(f) => f,
        Err(e) => {
            let mut e = e.into_bytes();
            e.truncate(255);
            eprintln!("erro: {}", String::from_utf8_lossy(&e));
            return ExitCode::from(1);
        }
    };
    if let Some(l) = &lang {
        if f.set_language(l.as_bytes()) < 0 {
            eprintln!("idioma indisponível: {l}");
            return ExitCode::from(1);
        }
    }
    if let Some(v) = &voice {
        if f.set_voice(v.as_bytes()) < 0 {
            eprintln!("voz desconhecida: {v}");
            return ExitCode::from(1);
        }
    }
    f.set_rate(rate);
    if pitch > 0 {
        f.set_pitch(pitch);
    }
    f.set_punct_level(level);
    if let Some(m) = &mapfile {
        if f.load_voice_map(m.as_bytes()) < 0 {
            eprintln!("não abri o mapa {m}");
            return ExitCode::from(1);
        }
    }

    if wavfile.is_some() || play {
        f.set_volume(volume);
        let mut pcm: Vec<i16> = Vec::new();
        let r = f.synth(t, &mut |b: &[i16]| {
            pcm.extend_from_slice(b);
            false
        });
        if r < 0 {
            eprintln!("erro: a voz não tem klatt.txt");
            return ExitCode::from(1);
        }
        let wav = make_wav(&pcm, f.sample_rate());
        if let Some(wf) = &wavfile {
            if std::fs::write(PathBuf::from(wf), &wav).is_err() {
                eprintln!("não criei {wf}");
                return ExitCode::from(1);
            }
        }
        if play {
            play_wav(&wav);
        }
        return ExitCode::SUCCESS;
    }

    let out = if phon { f.text_to_phonemes(t) } else { f.text_to_pho(t) };
    match &outfile {
        Some(of) => {
            if std::fs::write(PathBuf::from(of), &out).is_err() {
                eprintln!("não criei {of}");
                return ExitCode::from(1);
            }
        }
        None => {
            let so = std::io::stdout();
            let mut so = so.lock();
            let _ = so.write_all(&out);
            let _ = so.flush();
        }
    }
    ExitCode::SUCCESS
}
