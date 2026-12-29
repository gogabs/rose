//! A API C de include/rose.h, com os mesmos nomes e o mesmo comportamento.

use crate::engine::Rose;
use std::ffi::{c_char, c_int, c_short, c_void, CStr};

pub type RoseWriteFn = Option<unsafe extern "C" fn(user: *mut c_void, data: *const c_char, len: usize)>;
pub type RoseAudioFn = Option<unsafe extern "C" fn(user: *mut c_void, pcm: *const c_short, n: usize) -> c_int>;

unsafe fn bytes<'a>(p: *const c_char) -> &'a [u8] {
    if p.is_null() {
        b""
    } else {
        CStr::from_ptr(p).to_bytes()
    }
}

unsafe fn rose_mut<'a>(f: *mut Rose) -> Option<&'a mut Rose> {
    f.as_mut()
}

/// snprintf(err, errlen, "%s", msg)
unsafe fn put_err(err: *mut c_char, errlen: usize, msg: &str) {
    if err.is_null() || errlen == 0 {
        return;
    }
    let b = msg.as_bytes();
    let n = b.len().min(errlen - 1);
    std::ptr::copy_nonoverlapping(b.as_ptr() as *const c_char, err, n);
    *err.add(n) = 0;
}

#[no_mangle]
pub unsafe extern "C" fn rose_new(datadir: *const c_char, err: *mut c_char, errlen: usize) -> *mut Rose {
    match Rose::new(bytes(datadir)) {
        Ok(r) => Box::into_raw(Box::new(r)),
        Err(e) => {
            put_err(err, errlen, &e);
            std::ptr::null_mut()
        }
    }
}

#[no_mangle]
pub unsafe extern "C" fn rose_free(f: *mut Rose) {
    if !f.is_null() {
        drop(Box::from_raw(f));
    }
}

#[no_mangle]
pub unsafe extern "C" fn rose_set_voice(f: *mut Rose, name: *const c_char) -> c_int {
    match rose_mut(f) {
        Some(f) => f.set_voice(bytes(name)),
        None => -1,
    }
}

#[no_mangle]
pub unsafe extern "C" fn rose_set_rate(f: *mut Rose, percent: c_int) {
    if let Some(f) = rose_mut(f) {
        f.set_rate(percent)
    }
}

#[no_mangle]
pub unsafe extern "C" fn rose_set_pitch(f: *mut Rose, hz: c_int) {
    if let Some(f) = rose_mut(f) {
        f.set_pitch(hz)
    }
}

#[no_mangle]
pub unsafe extern "C" fn rose_set_punct_level(f: *mut Rose, level: c_int) {
    if let Some(f) = rose_mut(f) {
        f.set_punct_level(level)
    }
}

#[no_mangle]
pub unsafe extern "C" fn rose_set_pitch_scale(f: *mut Rose, percent: c_int) {
    if let Some(f) = rose_mut(f) {
        f.set_pitch_scale(percent)
    }
}

#[no_mangle]
pub unsafe extern "C" fn rose_set_inflection(f: *mut Rose, percent: c_int) {
    if let Some(f) = rose_mut(f) {
        f.set_inflection(percent)
    }
}

#[no_mangle]
pub unsafe extern "C" fn rose_voice_pitch(f: *mut Rose) -> c_int {
    match rose_mut(f) {
        Some(f) => f.voice_pitch(),
        None => 0,
    }
}

#[no_mangle]
pub unsafe extern "C" fn rose_set_language(f: *mut Rose, lang: *const c_char) -> c_int {
    match rose_mut(f) {
        Some(f) if !lang.is_null() => f.set_language(bytes(lang)),
        _ => -1,
    }
}

#[no_mangle]
pub unsafe extern "C" fn rose_has_language(f: *mut Rose, lang: *const c_char) -> c_int {
    match rose_mut(f) {
        Some(f) if !lang.is_null() => f.has_language(bytes(lang)) as c_int,
        _ => 0,
    }
}

#[no_mangle]
pub unsafe extern "C" fn rose_load_voice_map(f: *mut Rose, path: *const c_char) -> c_int {
    match rose_mut(f) {
        Some(f) => f.load_voice_map(bytes(path)),
        None => -1,
    }
}

#[no_mangle]
pub unsafe extern "C" fn rose_text_to_pho(f: *mut Rose, utf8: *const c_char, write: RoseWriteFn, user: *mut c_void) -> c_int {
    let f = match rose_mut(f) {
        Some(f) => f,
        None => return -1,
    };
    let out = f.text_to_pho(bytes(utf8));
    if let Some(w) = write {
        if !out.is_empty() {
            w(user, out.as_ptr() as *const c_char, out.len());
        }
    }
    0
}

#[no_mangle]
pub unsafe extern "C" fn rose_set_volume(f: *mut Rose, percent: c_int) {
    if let Some(f) = rose_mut(f) {
        f.set_volume(percent)
    }
}

#[no_mangle]
pub unsafe extern "C" fn rose_sample_rate(f: *mut Rose) -> c_int {
    match rose_mut(f) {
        Some(f) => f.sample_rate(),
        None => 0,
    }
}

#[no_mangle]
pub unsafe extern "C" fn rose_synth(f: *mut Rose, utf8: *const c_char, audio: RoseAudioFn, user: *mut c_void) -> c_int {
    let f = match rose_mut(f) {
        Some(f) => f,
        None => return -1,
    };
    let mut cb = |pcm: &[i16]| -> bool {
        match audio {
            Some(a) => a(user, pcm.as_ptr(), pcm.len()) != 0,
            None => false,
        }
    };
    f.synth(bytes(utf8), &mut cb)
}

#[no_mangle]
pub unsafe extern "C" fn rose_text_to_phonemes(f: *mut Rose, utf8: *const c_char, write: RoseWriteFn, user: *mut c_void) -> c_int {
    let f = match rose_mut(f) {
        Some(f) => f,
        None => return -1,
    };
    let out = f.text_to_phonemes(bytes(utf8));
    if let Some(w) = write {
        if !out.is_empty() {
            w(user, out.as_ptr() as *const c_char, out.len());
        }
    }
    0
}
