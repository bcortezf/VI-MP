//! The client in the game layer's mods only while a game started by VI:MP runs.
//!
//! larp and VODKA load everything in their `mods` folder, so a vimp.asi left there would start VI:MP in a game
//! the player opened on their own. `vimp play` therefore puts the client in (prepare + install), hands the
//! session to a small detached `vimp mods-guard` that follows the game (the layer's process and the ones it
//! starts), and when the last game of VI:MP is gone the files come out again and whatever was there before
//! under the same name (another mod's ViceHook.dll) comes back.
//!
//! What is in, and for whom, is a manifest beside config.ini (`mods-installed.txt`): one `file` line per file we
//! put in (with the copy of a file it replaced, if any) and one `session` line per live owner (the vimp.exe
//! preparing a start, then the guard), each a pid and its creation time so a reused pid is not mistaken for it.
//! A session whose process is gone (a crash, a closed console) no longer counts: the next `vimp play`, the
//! window, or the guard of another game then takes the files out (`cleanup`).
//!
//! vimp.ini is not one of these files: it holds the player's in-game settings and loads nothing by itself.

use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};

/// An owner of the installed client: a process, by pid and creation time (100 ns since 1601; 0 if unknown).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Session {
    pub pid: u32,
    pub created: u64,
}

impl Session {
    pub fn this_process() -> Session {
        let pid = std::process::id();
        Session { pid, created: sys::created(pid).unwrap_or(0) }
    }

    pub fn of(pid: u32) -> Session {
        Session { pid, created: sys::created(pid).unwrap_or(0) }
    }
}

/// Whether the process of `s` still runs (the real check; tests pass their own).
pub fn alive(s: &Session) -> bool {
    sys::alive(s.pid, s.created)
}

/// One file we put in: where, and the copy of what was there before (to put back), if anything was.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Entry {
    pub dst: PathBuf,
    pub backup: Option<PathBuf>,
}

#[derive(Default, Debug, PartialEq, Eq)]
struct Manifest {
    files: Vec<Entry>,
    sessions: Vec<Session>,
}

impl Manifest {
    fn parse(text: &str) -> Manifest {
        let mut m = Manifest::default();
        for line in text.lines() {
            let f: Vec<&str> = line.split('\t').collect();
            match f.as_slice() {
                ["file", dst, backup] => m.files.push(Entry {
                    dst: PathBuf::from(dst),
                    backup: (!backup.is_empty()).then(|| PathBuf::from(backup)),
                }),
                ["session", pid, created] => {
                    if let (Ok(pid), Ok(created)) = (pid.parse(), created.parse()) {
                        m.sessions.push(Session { pid, created });
                    }
                }
                _ => {}
            }
        }
        m
    }

    fn text(&self) -> String {
        let mut s = String::from("# VI:MP: the client files `vimp play` put in a game's mods, and who uses them. Not for editing.\n");
        for e in &self.files {
            let b = e.backup.as_ref().map(|b| b.display().to_string()).unwrap_or_default();
            s.push_str(&format!("file\t{}\t{b}\n", e.dst.display()));
        }
        for x in &self.sessions {
            s.push_str(&format!("session\t{}\t{}\n", x.pid, x.created));
        }
        s
    }

    fn records(&self, dst: &Path) -> bool {
        self.files.iter().any(|e| same_path(&e.dst, dst))
    }
}

fn same_path(a: &Path, b: &Path) -> bool {
    a.as_os_str().to_string_lossy().eq_ignore_ascii_case(&b.as_os_str().to_string_lossy())
}

/// A file to put in, and whether whatever is already there under its name is ours (another VI:MP install,
/// to replace and later take out) or someone else's (to keep aside and put back).
pub struct Want {
    pub dst: PathBuf,
    pub existing_is_ours: bool,
}

/// The manifest of one config folder. Every change takes `<manifest>.lock` first: a guard ending while another
/// game starts must not lose the other's line.
pub struct Guard {
    pub manifest: PathBuf,
}

/// What taking the client out did.
#[derive(Default, Debug, PartialEq, Eq)]
pub struct Removed {
    /// Files of ours that are gone now.
    pub removed: Vec<PathBuf>,
    /// Files that were there before and are back.
    pub restored: Vec<PathBuf>,
    /// Files a running program still holds: they stay listed, and go at the next cleanup.
    pub held: Vec<PathBuf>,
}

impl Removed {
    pub fn lines(&self) -> Vec<String> {
        let mut v: Vec<String> = self.removed.iter().map(|p| format!("removed {}", p.display())).collect();
        v.extend(self.restored.iter().map(|p| format!("put back the one that was there before: {}", p.display())));
        v.extend(self.held.iter().map(|p| format!("{} is still in use; it goes next time", p.display())));
        v
    }

    pub fn is_empty(&self) -> bool {
        self.removed.is_empty() && self.restored.is_empty() && self.held.is_empty()
    }
}

struct Lock(PathBuf);

impl Drop for Lock {
    fn drop(&mut self) {
        let _ = std::fs::remove_file(&self.0);
    }
}

impl Guard {
    pub fn new(manifest: PathBuf) -> Guard {
        Guard { manifest }
    }

    fn lock(&self) -> Result<Lock, String> {
        let path = PathBuf::from(format!("{}.lock", self.manifest.display()));
        if let Some(d) = path.parent() {
            let _ = std::fs::create_dir_all(d);
        }
        let start = Instant::now();
        loop {
            match std::fs::OpenOptions::new().write(true).create_new(true).open(&path) {
                Ok(_) => return Ok(Lock(path)),
                Err(e) if e.kind() == std::io::ErrorKind::AlreadyExists => {
                    // A lock left by a process that died while holding it: older than a few seconds.
                    let stale = std::fs::metadata(&path)
                        .and_then(|m| m.modified())
                        .ok()
                        .and_then(|t| t.elapsed().ok())
                        .is_some_and(|age| age > Duration::from_secs(10));
                    if stale {
                        let _ = std::fs::remove_file(&path);
                    } else if start.elapsed() > Duration::from_secs(15) {
                        return Err(format!("{} is busy (another vimp?)", path.display()));
                    } else {
                        std::thread::sleep(Duration::from_millis(50));
                    }
                }
                Err(e) => return Err(format!("cannot write {}: {e}", path.display())),
            }
        }
    }

    fn load(&self) -> Manifest {
        Manifest::parse(&std::fs::read_to_string(&self.manifest).unwrap_or_default())
    }

    fn store(&self, m: &Manifest) -> Result<(), String> {
        if m.files.is_empty() && m.sessions.is_empty() {
            return match std::fs::remove_file(&self.manifest) {
                Err(e) if e.kind() != std::io::ErrorKind::NotFound => Err(format!("cannot remove {}: {e}", self.manifest.display())),
                _ => Ok(()),
            };
        }
        if let Some(d) = self.manifest.parent() {
            std::fs::create_dir_all(d).map_err(|e| format!("cannot make {}: {e}", d.display()))?;
        }
        std::fs::write(&self.manifest, m.text()).map_err(|e| format!("cannot write {}: {e}", self.manifest.display()))
    }

    /// Whether the manifest lists `dst` (we put it there and it is not out yet).
    pub fn records(&self, dst: &Path) -> bool {
        self.load().records(dst)
    }

    /// Before the client is copied in: sets aside what someone else has under our names, lists the files, and
    /// adds `owner` as a session. Takes out first what a gone session left behind.
    pub fn prepare(&self, wants: &[Want], owner: Session, alive: &dyn Fn(&Session) -> bool) -> Result<Removed, String> {
        let _l = self.lock()?;
        let mut m = self.load();
        let cleaned = take_out_if_unused(&mut m, alive);
        for w in wants {
            if m.records(&w.dst) {
                continue;
            }
            let mut backup = None;
            if w.dst.is_file() && !w.existing_is_ours {
                let b = free_backup_name(&w.dst);
                std::fs::rename(&w.dst, &b)
                    .map_err(|e| format!("cannot set {} aside (to put ours in): {e}", w.dst.display()))?;
                backup = Some(b);
            }
            m.files.push(Entry { dst: w.dst.clone(), backup });
        }
        if !m.sessions.contains(&owner) {
            m.sessions.push(owner);
        }
        self.store(&m)?;
        Ok(cleaned)
    }

    /// `to` takes over from `from` (vimp play hands the game to its guard).
    pub fn hand_over(&self, from: Session, to: Session) -> Result<(), String> {
        let _l = self.lock()?;
        let mut m = self.load();
        m.sessions.retain(|s| *s != from);
        if !m.sessions.contains(&to) {
            m.sessions.push(to);
        }
        self.store(&m)
    }

    /// `owner` is done: if no other session is alive, the client comes out.
    pub fn release(&self, owner: Session, alive: &dyn Fn(&Session) -> bool) -> Result<Removed, String> {
        let _l = self.lock()?;
        let mut m = self.load();
        m.sessions.retain(|s| *s != owner);
        let r = take_out_if_unused(&mut m, alive);
        self.store(&m)?;
        Ok(r)
    }

    /// Takes out what sessions that are gone left behind (vimp.exe crashed, the PC restarted...).
    pub fn cleanup(&self, alive: &dyn Fn(&Session) -> bool) -> Result<Removed, String> {
        let _l = self.lock()?;
        let mut m = self.load();
        if m.files.is_empty() && m.sessions.is_empty() {
            return Ok(Removed::default());
        }
        let r = take_out_if_unused(&mut m, alive);
        self.store(&m)?;
        Ok(r)
    }

    /// Takes everything out now, sessions or not (`vimp remove`).
    pub fn take_out_all(&self) -> Result<Removed, String> {
        let _l = self.lock()?;
        let mut m = self.load();
        m.sessions.clear();
        let r = take_out(&mut m);
        self.store(&m)?;
        Ok(r)
    }
}

/// `<file>.vimp-saved`, or `.vimp-saved2`... if that is taken (never a name a layer loads: not .dll or .asi).
fn free_backup_name(dst: &Path) -> PathBuf {
    let base = dst.display().to_string();
    (1..)
        .map(|n| PathBuf::from(if n == 1 { format!("{base}.vimp-saved") } else { format!("{base}.vimp-saved{n}") }))
        .find(|p| !p.exists())
        .unwrap()
}

fn take_out_if_unused(m: &mut Manifest, alive: &dyn Fn(&Session) -> bool) -> Removed {
    m.sessions.retain(|s| alive(s));
    if m.sessions.is_empty() {
        take_out(m)
    } else {
        Removed::default()
    }
}

/// Removes each listed file and puts back what it replaced. One a program holds stays listed.
fn take_out(m: &mut Manifest) -> Removed {
    let mut r = Removed::default();
    let mut keep = Vec::new();
    for e in std::mem::take(&mut m.files) {
        let gone = match std::fs::remove_file(&e.dst) {
            Ok(()) => {
                r.removed.push(e.dst.clone());
                true
            }
            Err(err) if err.kind() == std::io::ErrorKind::NotFound => true,
            Err(_) => false,
        };
        if !gone {
            r.held.push(e.dst.clone());
            keep.push(e);
            continue;
        }
        if let Some(b) = &e.backup {
            if b.is_file() {
                if std::fs::rename(b, &e.dst).is_ok() {
                    r.restored.push(e.dst.clone());
                } else {
                    r.held.push(e.dst.clone());
                    keep.push(e);
                }
            }
        }
    }
    m.files = keep;
    r
}

// ---- following the game -------------------------------------------------------------------------

/// Programs a game's process tree may start that are not the game: they do not keep the client in.
const NOT_THE_GAME: &[&str] = &["vimp.exe", "conhost.exe", "werfault.exe", "werfaultsecure.exe"];

/// Waits until the process `root` and everything it started (a larp that hands the game on, VODKA's
/// injector...) are gone. `game_name` (game_scarlett_master.exe) is looked for too once they are, in case the
/// game was started and its parent ended between two looks.
pub fn wait_for_tree(root: Session, game_name: Option<&str>, since: u64) {
    let mut watched: Vec<Session> = vec![root];
    let mut idle_checks = 0;
    loop {
        let procs = sys::processes();
        // New children of what we watch (started after their parent, so not a reused pid).
        let mut added = true;
        while added {
            added = false;
            for p in &procs {
                if watched.iter().any(|w| w.pid == p.pid) || NOT_THE_GAME.contains(&p.name.to_ascii_lowercase().as_str()) {
                    continue;
                }
                if let Some(parent) = watched.iter().find(|w| w.pid == p.ppid) {
                    let s = Session::of(p.pid);
                    if s.created == 0 || parent.created == 0 || s.created >= parent.created {
                        watched.push(s);
                        added = true;
                    }
                }
            }
        }
        watched.retain(|w| procs.iter().any(|p| p.pid == w.pid) && alive(w));
        if watched.is_empty() {
            let late = game_name.and_then(|g| {
                procs.iter().find(|p| p.name.eq_ignore_ascii_case(g)).map(|p| Session::of(p.pid)).filter(|s| s.created >= since)
            });
            match late {
                Some(s) => watched.push(s),
                // Twice in a row, half a second apart: nothing of the game is left.
                None if idle_checks >= 1 => return,
                None => idle_checks += 1,
            }
        } else {
            idle_checks = 0;
        }
        std::thread::sleep(Duration::from_millis(500));
    }
}

/// A process in the system's list.
pub struct Proc {
    pub pid: u32,
    pub ppid: u32,
    pub name: String,
}

#[cfg(windows)]
mod sys {
    use super::Proc;
    use core::ffi::c_void;

    #[repr(C)]
    struct ProcessEntry32W {
        size: u32,
        usage: u32,
        pid: u32,
        heap: usize,
        module: u32,
        threads: u32,
        ppid: u32,
        prio: i32,
        flags: u32,
        exe: [u16; 260],
    }

    #[link(name = "kernel32")]
    extern "system" {
        fn OpenProcess(access: u32, inherit: i32, pid: u32) -> *mut c_void;
        fn CloseHandle(h: *mut c_void) -> i32;
        fn GetProcessTimes(h: *mut c_void, c: *mut u64, e: *mut u64, k: *mut u64, u: *mut u64) -> i32;
        fn GetExitCodeProcess(h: *mut c_void, code: *mut u32) -> i32;
        fn GetLastError() -> u32;
        fn CreateToolhelp32Snapshot(flags: u32, pid: u32) -> *mut c_void;
        fn Process32FirstW(snap: *mut c_void, e: *mut ProcessEntry32W) -> i32;
        fn Process32NextW(snap: *mut c_void, e: *mut ProcessEntry32W) -> i32;
    }

    const PROCESS_QUERY_LIMITED_INFORMATION: u32 = 0x1000;
    const STILL_ACTIVE: u32 = 259;
    const ERROR_ACCESS_DENIED: u32 = 5;

    pub fn created(pid: u32) -> Option<u64> {
        // SAFETY: plain Win32 calls on a handle we open and close here.
        unsafe {
            let h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, 0, pid);
            if h.is_null() {
                return None;
            }
            let (mut c, mut e, mut k, mut u) = (0u64, 0u64, 0u64, 0u64);
            let ok = GetProcessTimes(h, &mut c, &mut e, &mut k, &mut u) != 0;
            CloseHandle(h);
            ok.then_some(c)
        }
    }

    pub fn alive(pid: u32, created: u64) -> bool {
        if pid == 0 {
            return false;
        }
        // SAFETY: as above.
        unsafe {
            let h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, 0, pid);
            if h.is_null() {
                // A process we may not look at (an elevated game) is still a process.
                return GetLastError() == ERROR_ACCESS_DENIED;
            }
            let mut code = 0u32;
            let running = GetExitCodeProcess(h, &mut code) != 0 && code == STILL_ACTIVE;
            let (mut c, mut e, mut k, mut u) = (0u64, 0u64, 0u64, 0u64);
            let same = created == 0 || (GetProcessTimes(h, &mut c, &mut e, &mut k, &mut u) != 0 && c == created);
            CloseHandle(h);
            running && same
        }
    }

    pub fn processes() -> Vec<Proc> {
        let mut v = Vec::new();
        // SAFETY: a Toolhelp snapshot read with a correctly sized entry, then closed.
        unsafe {
            let snap = CreateToolhelp32Snapshot(2 /* TH32CS_SNAPPROCESS */, 0);
            if snap.is_null() || snap as isize == -1 {
                return v;
            }
            let mut e: ProcessEntry32W = std::mem::zeroed();
            e.size = std::mem::size_of::<ProcessEntry32W>() as u32;
            let mut ok = Process32FirstW(snap, &mut e) != 0;
            while ok {
                let n = e.exe.iter().position(|&c| c == 0).unwrap_or(e.exe.len());
                v.push(Proc { pid: e.pid, ppid: e.ppid, name: String::from_utf16_lossy(&e.exe[..n]) });
                ok = Process32NextW(snap, &mut e) != 0;
            }
            CloseHandle(snap);
        }
        v
    }
}

#[cfg(not(windows))]
mod sys {
    use super::Proc;
    pub fn created(_: u32) -> Option<u64> {
        None
    }
    pub fn alive(pid: u32, _: u64) -> bool {
        pid != 0 && std::path::Path::new(&format!("/proc/{pid}")).exists()
    }
    pub fn processes() -> Vec<Proc> {
        Vec::new()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn tmp(tag: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("vimp-modguard-{tag}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(d.join("mods")).unwrap();
        d
    }

    const A: Session = Session { pid: 101, created: 1 };
    const B: Session = Session { pid: 202, created: 2 };

    fn copy_in(dst: &Path, what: &[u8]) {
        std::fs::write(dst, what).unwrap();
    }

    #[test]
    fn manifest_round_trips() {
        let m = Manifest {
            files: vec![
                Entry { dst: "C:\\L\\mods\\vimp.asi".into(), backup: None },
                Entry { dst: "C:\\L\\mods\\ViceHook.dll".into(), backup: Some("C:\\L\\mods\\ViceHook.dll.vimp-saved".into()) },
            ],
            sessions: vec![A, B],
        };
        assert_eq!(Manifest::parse(&m.text()), m);
    }

    #[test]
    fn puts_in_then_takes_out_and_restores_what_was_there() {
        let d = tmp("cycle");
        let mods = d.join("mods");
        let g = Guard::new(d.join("mods-installed.txt"));
        // Someone else's ViceHook.dll is there already; vimp.ini (the player's settings) too.
        copy_in(&mods.join("ViceHook.dll"), b"another mod's vicehook");
        copy_in(&mods.join("vimp.ini"), b"[vimp]\nchat=1\n");
        let wants = [
            Want { dst: mods.join("ViceHook.dll"), existing_is_ours: false },
            Want { dst: mods.join("vimp.asi"), existing_is_ours: true },
        ];
        g.prepare(&wants, A, &|_| true).unwrap();
        assert!(!mods.join("ViceHook.dll").exists(), "set aside");
        assert!(mods.join("ViceHook.dll.vimp-saved").is_file());
        copy_in(&mods.join("ViceHook.dll"), b"ours");
        copy_in(&mods.join("vimp.asi"), b"vimp");
        assert!(g.records(&mods.join("vimp.asi")));

        // The game ends: ours out, theirs back, the settings stay, the manifest goes.
        let r = g.release(A, &|_| true).unwrap();
        assert_eq!(r.removed.len(), 2);
        assert_eq!(r.restored, vec![mods.join("ViceHook.dll")]);
        assert_eq!(std::fs::read(mods.join("ViceHook.dll")).unwrap(), b"another mod's vicehook");
        assert!(!mods.join("vimp.asi").exists());
        assert!(!mods.join("ViceHook.dll.vimp-saved").exists());
        assert!(mods.join("vimp.ini").is_file());
        assert!(!g.manifest.exists());
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn stays_while_another_game_of_vimp_runs() {
        let d = tmp("two");
        let mods = d.join("mods");
        let g = Guard::new(d.join("mods-installed.txt"));
        let wants = [Want { dst: mods.join("vimp.asi"), existing_is_ours: true }];
        g.prepare(&wants, A, &|_| true).unwrap();
        copy_in(&mods.join("vimp.asi"), b"vimp");
        g.prepare(&wants, B, &|_| true).unwrap();
        // The first ends while the second plays: nothing comes out.
        assert!(g.release(A, &|_| true).unwrap().is_empty());
        assert!(mods.join("vimp.asi").is_file());
        // The second ends.
        assert_eq!(g.release(B, &|_| true).unwrap().removed, vec![mods.join("vimp.asi")]);
        assert!(!mods.join("vimp.asi").exists());
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn a_gone_session_leaves_an_orphan_that_cleanup_takes_out() {
        let d = tmp("orphan");
        let mods = d.join("mods");
        let g = Guard::new(d.join("mods-installed.txt"));
        copy_in(&mods.join("ViceHook.dll"), b"theirs");
        let wants = [
            Want { dst: mods.join("ViceHook.dll"), existing_is_ours: false },
            Want { dst: mods.join("vimp.asi"), existing_is_ours: true },
        ];
        g.prepare(&wants, A, &|_| true).unwrap();
        copy_in(&mods.join("ViceHook.dll"), b"ours");
        copy_in(&mods.join("vimp.asi"), b"vimp");
        // While A lives, cleanup leaves it all.
        assert!(g.cleanup(&|_| true).unwrap().is_empty());
        assert!(mods.join("vimp.asi").is_file());
        // vimp.exe crashed: A is gone.
        let r = g.cleanup(&|_| false).unwrap();
        assert_eq!(r.restored, vec![mods.join("ViceHook.dll")]);
        assert!(!mods.join("vimp.asi").exists());
        assert_eq!(std::fs::read(mods.join("ViceHook.dll")).unwrap(), b"theirs");
        // And a next start cleans too before it puts in again.
        g.prepare(&wants[1..], A, &|_| true).unwrap();
        copy_in(&mods.join("vimp.asi"), b"vimp");
        let r = g.prepare(&wants[1..], B, &|s| *s == B).unwrap();
        assert_eq!(r.removed, vec![mods.join("vimp.asi")], "A's leftover goes first");
        assert!(g.records(&mods.join("vimp.asi")), "then it is listed again for B");
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn hand_over_keeps_it_in_for_the_new_owner() {
        let d = tmp("hand");
        let mods = d.join("mods");
        let g = Guard::new(d.join("mods-installed.txt"));
        g.prepare(&[Want { dst: mods.join("vimp.asi"), existing_is_ours: true }], A, &|_| true).unwrap();
        copy_in(&mods.join("vimp.asi"), b"vimp");
        g.hand_over(A, B).unwrap();
        // vimp play (A) has ended; the guard (B) lives.
        assert!(g.cleanup(&|s| *s == B).unwrap().is_empty());
        assert!(mods.join("vimp.asi").is_file());
        assert_eq!(g.release(B, &|_| false).unwrap().removed, vec![mods.join("vimp.asi")]);
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn an_old_install_of_ours_is_replaced_and_taken_out_not_kept() {
        let d = tmp("legacy");
        let mods = d.join("mods");
        let g = Guard::new(d.join("mods-installed.txt"));
        copy_in(&mods.join("vimp.asi"), b"old vimp");
        copy_in(&mods.join("ViceHook.dll"), b"old vicehook");
        let wants = [
            Want { dst: mods.join("ViceHook.dll"), existing_is_ours: true },
            Want { dst: mods.join("vimp.asi"), existing_is_ours: true },
        ];
        g.prepare(&wants, A, &|_| true).unwrap();
        let r = g.release(A, &|_| true).unwrap();
        assert_eq!(r.removed.len(), 2);
        assert!(r.restored.is_empty());
        assert!(std::fs::read_dir(&mods).unwrap().next().is_none(), "nothing of VI:MP is left");
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn a_backup_name_already_taken_gets_another() {
        let d = tmp("names");
        let mods = d.join("mods");
        copy_in(&mods.join("ViceHook.dll.vimp-saved"), b"someone's");
        assert_eq!(free_backup_name(&mods.join("ViceHook.dll")), mods.join("ViceHook.dll.vimp-saved2"));
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    #[cfg(windows)]
    fn a_held_file_stays_listed_until_it_is_free() {
        use std::os::windows::fs::OpenOptionsExt;
        let d = tmp("held");
        let mods = d.join("mods");
        let g = Guard::new(d.join("mods-installed.txt"));
        g.prepare(&[Want { dst: mods.join("vimp.asi"), existing_is_ours: true }], A, &|_| true).unwrap();
        copy_in(&mods.join("vimp.asi"), b"vimp");
        // Like a game that loaded it: open without FILE_SHARE_DELETE.
        let f = std::fs::OpenOptions::new().read(true).share_mode(1).open(mods.join("vimp.asi")).unwrap();
        let r = g.release(A, &|_| true).unwrap();
        assert_eq!(r.held, vec![mods.join("vimp.asi")]);
        assert!(g.records(&mods.join("vimp.asi")));
        drop(f);
        assert_eq!(g.cleanup(&|_| false).unwrap().removed, vec![mods.join("vimp.asi")]);
        assert!(!g.manifest.exists());
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    #[cfg(windows)]
    fn this_process_is_alive_and_a_wrong_creation_time_is_not() {
        let me = Session::this_process();
        assert!(me.created != 0);
        assert!(alive(&me));
        assert!(!alive(&Session { pid: me.pid, created: me.created + 1 }), "a reused pid is another process");
        assert!(!alive(&Session { pid: 0, created: 0 }));
        assert!(sys::processes().iter().any(|p| p.pid == me.pid));
    }

    #[test]
    #[cfg(windows)]
    fn waits_for_a_child_the_watched_process_hands_on_to() {
        use std::os::windows::process::CommandExt;
        // Like a larp that hands the game on: cmd (about 1 s) starts a second cmd that outlives it (about 4 s).
        let t0 = Instant::now();
        let mut c = std::process::Command::new("cmd")
            .raw_arg("/c \"start /b cmd /c ping -n 5 127.0.0.1 >nul & ping -n 2 127.0.0.1 >nul\"")
            .stdout(std::process::Stdio::null())
            .spawn()
            .unwrap();
        let root = Session::of(c.id());
        let waiter = std::thread::spawn(move || wait_for_tree(root, None, 0));
        let _ = c.wait();
        let parent_done = t0.elapsed();
        waiter.join().unwrap();
        assert!(t0.elapsed() >= parent_done + Duration::from_millis(1500), "parent {parent_done:?}, wait {:?}", t0.elapsed());
    }
}
