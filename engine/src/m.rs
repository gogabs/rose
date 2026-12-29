//! Funções matemáticas num lugar só.
//!
//! A build antiga em C (zig cc, Windows) tirava exp, sin, cos, log2 e log10f
//! do compiler_rt do zig, que é um porte da libm do musl; pow, powf, log,
//! tanh, sqrt e floor vinham da biblioteca C do sistema. Aqui é igual: as
//! primeiras vêm do crate `libm` (o mesmo porte do musl) e as outras da
//! biblioteca da plataforma. Com isso o áudio sai amostra por amostra igual
//! ao da build em C (tools/compara_c_rust.py).
#![allow(dead_code)]

#[inline]
pub fn pow(a: f64, b: f64) -> f64 {
    a.powf(b)
}
#[inline]
pub fn powf(a: f32, b: f32) -> f32 {
    a.powf(b)
}
#[inline]
pub fn sqrt(a: f64) -> f64 {
    a.sqrt()
}
#[inline]
pub fn sin(a: f64) -> f64 {
    libm::sin(a)
}
#[inline]
pub fn cos(a: f64) -> f64 {
    libm::cos(a)
}
#[inline]
pub fn exp(a: f64) -> f64 {
    libm::exp(a)
}
#[inline]
pub fn log(a: f64) -> f64 {
    a.ln()
}
#[inline]
pub fn log2(a: f64) -> f64 {
    libm::log2(a)
}
#[inline]
pub fn log10f(a: f32) -> f32 {
    libm::log10f(a)
}
#[inline]
pub fn tanh(a: f64) -> f64 {
    a.tanh()
}
#[inline]
pub fn floor(a: f64) -> f64 {
    a.floor()
}
