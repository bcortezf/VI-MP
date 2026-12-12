//! SHA-256 manifest for the client files beside `vimp.exe` (`client.sha256`).
//!
//! Written on every release install (`update::install`) and by `tools/package-release.ps1`.
//! Before copying into a game layer, `install_parts` checks that each source file still matches,
//! so a swapped `vimp.asi` while the launcher is open cannot be used on Connect. The window keeps
//! read handles on those files (no write/delete share) for the same reason, and drops them before
//! `vimp update` so the files can be renamed.

use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

use crate::update::{dev_build, sha256_file};

/// Beside `vimp.exe`.
pub const MANIFEST: &str = "client.sha256";

/// Relative paths inside the install folder (forward slashes, as in the zip).
pub const TRACKED: &[&str] = &["vimp.asi", "ViceHook.dll", "loader/xinput1_4.dll"];

pub fn manifest_path(dir: &Path) -> PathBuf {
    dir.join(MANIFEST)
}

fn rel_path(dir: &Path, rel: &str) -> PathBuf {
    Path::new(rel).components().fold(dir.to_path_buf(), |p, c| p.join(c.as_os_str()))
}

fn same_path(a: &Path, b: &Path) -> bool {
    a.as_os_str().to_string_lossy().eq_ignore_ascii_case(&b.as_os_str().to_string_lossy())
}

/// True when `src` is the tracked file beside `install_dir`, not a `vimp config asi` override elsewhere.
pub fn applies(install_dir: &Path, rel_key: &str, src: &Path) -> bool {
    same_path(&rel_path(install_dir, rel_key), src)
}

fn parse(text: &str) -> BTreeMap<String, String> {
    let mut m = BTreeMap::new();
    for line in text.lines() {
        let line = line.trim();
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        let Some((hash, name)) = line.split_once('\t').or_else(|| line.split_once(char::is_whitespace)) else {
            continue;
        };
        let hash = hash.trim().to_ascii_lowercase();
        let name = name.trim().replace('\\', "/");
        if hash.len() == 64 && hash.bytes().all(|b| b.is_ascii_hexdigit()) {
            m.insert(name, hash);
        }
    }
    m
}

fn format_manifest(m: &BTreeMap<String, String>) -> String {
    let mut s =
        String::from("# VI:MP: SHA-256 of client files beside vimp.exe. Checked before Connect; do not edit.\n");
    for key in TRACKED {
        if let Some(h) = m.get(*key) {
            s.push_str(h);
            s.push('\t');
            s.push_str(key);
            s.push('\n');
        }
    }
    s
}

fn load(dir: &Path) -> Result<BTreeMap<String, String>, String> {
    let path = manifest_path(dir);
    let text = std::fs::read_to_string(&path).map_err(|e| format!("cannot read {}: {e}", path.display()))?;
    Ok(parse(&text))
}

/// Maps a destination file name (in mods or beside the layer) to the manifest key.
pub fn tracked_key(file_name: &str) -> Option<&'static str> {
    match file_name {
        "vimp.asi" => Some("vimp.asi"),
        "ViceHook.dll" => Some("ViceHook.dll"),
        "xinput1_4.dll" => Some("loader/xinput1_4.dll"),
        _ => None,
    }
}

/// Writes `client.sha256` from the tracked files that exist under `install_dir`.
pub fn write_digest(install_dir: &Path) -> Result<(), String> {
    let mut m = BTreeMap::new();
    for key in TRACKED {
        let p = rel_path(install_dir, key);
        if p.is_file() {
            m.insert((*key).to_string(), sha256_file(&p)?);
        }
    }
    if m.is_empty() {
        return Ok(());
    }
    let path = manifest_path(install_dir);
    std::fs::write(&path, format_manifest(&m)).map_err(|e| format!("cannot write {}: {e}", path.display()))
}

/// Whether `path` matches `install_dir/client.sha256` when it is the release copy of that file.
pub fn matches(install_dir: &Path, rel_key: &str, path: &Path) -> bool {
    verify_source(install_dir, rel_key, path).is_ok()
}

/// Checks `src` when it is the file beside `install_dir`; config overrides elsewhere are skipped.
pub fn verify_source(install_dir: &Path, rel_key: &str, path: &Path) -> Result<(), String> {
    if applies(install_dir, rel_key, path) {
        verify_file(install_dir, rel_key, path)
    } else {
        Ok(())
    }
}

/// Checks one file against the manifest beside `install_dir`.
fn verify_file(install_dir: &Path, rel_key: &str, path: &Path) -> Result<(), String> {
    let manifest = manifest_path(install_dir);
    if !manifest.is_file() {
        if dev_build(install_dir) {
            return Ok(());
        }
        return Err(format!(
            "{} is missing beside {}: run `vimp update` or restore the release files",
            MANIFEST,
            install_dir.display()
        ));
    }
    let m = load(install_dir)?;
    let Some(want) = m.get(rel_key) else {
        return Ok(());
    };
    let have = sha256_file(path)?;
    if have == *want {
        return Ok(());
    }
    let base = Path::new(rel_key).file_name().and_then(|n| n.to_str()).unwrap_or(rel_key);
    Err(format!(
        "{base} does not match this VI:MP install (the file was changed or is not from this release): \
         run Update in the window or put back the files from the zip"
    ))
}

/// Keeps the tracked client files open for read without write/delete share (Windows).
pub struct ClientHold(#[allow(dead_code)] Vec<std::fs::File>);

pub fn hold_client_files(install_dir: &Path) -> ClientHold {
    let mut v = Vec::new();
    for key in TRACKED {
        let p = rel_path(install_dir, key);
        if p.is_file() {
            if let Ok(f) = open_hold(&p) {
                v.push(f);
            }
        }
    }
    ClientHold(v)
}

fn open_hold(path: &Path) -> Result<std::fs::File, std::io::Error> {
    let mut o = std::fs::OpenOptions::new();
    o.read(true);
    #[cfg(windows)]
    {
        use std::os::windows::fs::OpenOptionsExt;
        o.share_mode(1); // FILE_SHARE_READ: others may read; not replace or delete
    }
    o.open(path)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn tmp(tag: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("vimp-digest-{tag}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(d.join("loader")).unwrap();
        d
    }

    #[test]
    fn manifest_round_trips() {
        let d = tmp("rt");
        std::fs::write(d.join("vimp.asi"), b"asi").unwrap();
        std::fs::write(d.join("ViceHook.dll"), b"vh").unwrap();
        std::fs::write(d.join("loader").join("xinput1_4.dll"), b"ldr").unwrap();
        write_digest(&d).unwrap();
        let m = load(&d).unwrap();
        assert_eq!(m.len(), 3);
        verify_source(&d, "vimp.asi", &d.join("vimp.asi")).unwrap();
        std::fs::write(d.join("vimp.asi"), b"tampered").unwrap();
        assert!(verify_source(&d, "vimp.asi", &d.join("vimp.asi")).unwrap_err().contains("does not match"));
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn missing_manifest_is_ok_in_dev_layout() {
        let d = tmp("dev");
        let target = d.join("target").join("release");
        std::fs::create_dir_all(&target).unwrap();
        std::fs::write(d.join("Cargo.toml"), b"[package]\n").unwrap();
        std::fs::write(target.join("vimp.exe"), b"x").unwrap();
        let f = target.join("vimp.asi");
        std::fs::write(&f, b"x").unwrap();
        assert!(dev_build(&target));
        verify_file(&target, "vimp.asi", &f).unwrap();
        let _ = std::fs::remove_dir_all(&d);
    }
}