//! Rose como motor SAPI 5. O servidor COM está em C (rose_sapi.c, compilado
//! pelo build.rs); este crate só junta o C ao motor e exporta as funções COM.
// o C chama rose_new, rose_synth...: o motor precisa entrar inteiro na DLL
pub use rose::ffi;
