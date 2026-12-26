fn main() {
    println!("cargo:rerun-if-changed=build.rs");
    println!("cargo:rerun-if-env-changed=RADICLE_DLL_PATH");
    println!("cargo:rustc-check-cfg=cfg(radicle_dll)");
    if std::env::var_os("RADICLE_DLL_PATH").is_some() {
        println!("cargo:rustc-cfg=radicle_dll");
    }
}
