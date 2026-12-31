//! Rose (Really Open Speech Engine): sintetizador de voz por formantes
//! para português do Brasil e inglês americano.
//!
//! A API Rust fica em [`Rose`]; a API C (include/rose.h) é exportada pela
//! biblioteca dinâmica e pela estática com os mesmos nomes de sempre.

mod data;
mod engine;
mod flite;
mod g2p;
mod g2p_en;
mod klatt;
mod m;
mod normalize;
mod normalize_en;
mod numbers;
mod prosody;
mod prosody_en;
mod ko;
mod translit;
mod util;

pub mod ffi;

pub use engine::{Rose, ROSE_PUNCT_ALL, ROSE_PUNCT_MOST, ROSE_PUNCT_NONE, ROSE_PUNCT_SOME};
