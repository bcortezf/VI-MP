// Puts the VI:MP icon (vimp.rc, vimp.ico) into vimp.exe on Windows.
fn main() {
    println!("cargo:rerun-if-changed=vimp.rc");
    println!("cargo:rerun-if-changed=vimp.ico");
    if std::env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("windows") {
        embed_resource::compile("vimp.rc", embed_resource::NONE).manifest_optional().unwrap();
    }
}
