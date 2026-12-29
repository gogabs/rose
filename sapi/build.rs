// Compila sapi/rose_sapi.c (servidor COM do SAPI 5) e exporta as funções COM
// da DLL, como fazia o rose_sapi.def.
fn main() {
    println!("cargo:rerun-if-changed=rose_sapi.c");
    println!("cargo:rerun-if-changed=../include/rose.h");
    if std::env::var("CARGO_CFG_TARGET_OS").as_deref() != Ok("windows") {
        return; // SAPI só existe no Windows
    }
    cc::Build::new()
        .file("rose_sapi.c")
        .include("../include")
        .define("UNICODE", None)
        .define("_UNICODE", None)
        .warnings(false)
        // inteiro: o DllMain do C tem de vencer o DllMain vazio da CRT
        .link_lib_modifier("+whole-archive")
        .compile("rose_sapi_c");
    for lib in ["ole32", "advapi32", "uuid", "user32"] {
        println!("cargo:rustc-link-lib={lib}");
    }
    for f in ["DllGetClassObject", "DllCanUnloadNow", "DllRegisterServer", "DllUnregisterServer", "DllInstall"] {
        println!("cargo:rustc-cdylib-link-arg=/EXPORT:{f},PRIVATE");
    }
}
