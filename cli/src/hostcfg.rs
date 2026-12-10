//! The server the window hosts: its settings as a FiveM-style server.cfg, which vimp-server reads with
//! `--cfg`. The window's Host server screen edits it; the file can also be edited by hand (lines this
//! does not know, such as `add_ace` or `setr`, are kept as they are).

use std::path::{Path, PathBuf};

use vimp_proto::{DEFAULT_PORT, DEFAULT_RANGE, DEFAULT_TICK_HZ, MAX_RANGE, MAX_TICK_HZ, MIN_RANGE, MIN_TICK_HZ};

/// Where a hosted server puts freeroam players unless told otherwise: a beach in Vice City.
pub const DEFAULT_SPAWN: &str = "-2283.9,-5936.5,2.9,0";
/// The protocol carries the player count in one byte.
pub const MAX_PLAYERS: u32 = 255;

#[derive(Debug, Clone, PartialEq)]
pub struct HostCfg {
    pub name: String,
    pub port: u16,
    /// 0.0.0.0 (other PCs may join: the firewall asks once) instead of 127.0.0.1.
    pub lan: bool,
    pub max: u32,
    pub password: String,
    /// x,y,z[,heading]
    pub spawn: String,
    /// vimp_tick_hz: snapshots a second (Advanced).
    pub tick_hz: u16,
    /// vimp_range: metres within which players see each other (Advanced).
    pub range: u32,
    /// The resources folder; empty: `resources` beside server.cfg.
    pub resources: String,
    /// `ensure` lines, in order.
    pub ensure: Vec<String>,
    /// `set key value` lines.
    pub convars: Vec<(String, String)>,
    /// Lines kept as they were (setr, sets, add_ace, exec...).
    pub extra: Vec<String>,
}

impl HostCfg {
    pub fn new(name: &str) -> HostCfg {
        HostCfg {
            name: name.to_string(),
            port: DEFAULT_PORT,
            lan: false,
            max: 32,
            password: String::new(),
            spawn: DEFAULT_SPAWN.to_string(),
            tick_hz: DEFAULT_TICK_HZ,
            range: DEFAULT_RANGE as u32,
            resources: String::new(),
            ensure: Vec::new(),
            convars: Vec::new(),
            extra: Vec::new(),
        }
    }

    /// Reads a server.cfg; what is missing keeps `defaults`.
    pub fn parse(text: &str, defaults: HostCfg) -> HostCfg {
        let mut c = HostCfg { ensure: Vec::new(), convars: Vec::new(), extra: Vec::new(), ..defaults };
        for raw in text.lines() {
            let line = raw.trim();
            if line.is_empty() || line.starts_with('#') || line.starts_with("//") {
                continue;
            }
            let w = words(line);
            let cmd = w[0].to_ascii_lowercase();
            // `set sv_hostname x` and `sv_hostname x` are the same convar.
            let (key, val) = match (cmd.as_str(), w.len()) {
                ("set", n) if n >= 3 => (w[1].to_ascii_lowercase(), w[2..].join(" ")),
                (k, n) if n >= 2 && k.starts_with("sv_") => (k.to_string(), w[1..].join(" ")),
                _ => (String::new(), String::new()),
            };
            match (cmd.as_str(), key.as_str()) {
                (_, "sv_hostname") => c.name = val,
                (_, "sv_maxclients") => c.max = val.trim().parse().unwrap_or(c.max),
                (_, "sv_password") => c.password = val,
                (_, "vimp_spawn") => c.spawn = val,
                (_, "vimp_resources") => c.resources = val,
                (_, "vimp_tick_hz") => c.tick_hz = val.trim().parse().unwrap_or(c.tick_hz),
                (_, "vimp_range") => c.range = val.trim().parse::<f32>().map(|r| r.round() as u32).unwrap_or(c.range),
                ("set", _) => c.convars.push((w[1].clone(), val)),
                ("ensure" | "start", _) if w.len() >= 2 => {
                    if !c.ensure.contains(&w[1]) {
                        c.ensure.push(w[1].clone());
                    }
                }
                ("endpoint_add_udp", _) if w.len() >= 2 => {
                    if let Some((ip, port)) = w[1].rsplit_once(':') {
                        c.port = port.parse().unwrap_or(c.port);
                        c.lan = ip != "127.0.0.1" && ip != "localhost";
                    }
                }
                ("endpoint_add_tcp", _) => {}
                _ => c.extra.push(line.to_string()),
            }
        }
        c
    }

    /// The problems that would stop it from being saved, for the screen.
    pub fn check(&self) -> Vec<String> {
        let mut bad = Vec::new();
        if self.name.trim().is_empty() {
            bad.push("Server name: it needs one".to_string());
        }
        if self.name.chars().count() > 64 {
            bad.push("Server name: 64 characters at most".to_string());
        }
        if self.port == 0 {
            bad.push("Port: 1 to 65535".to_string());
        }
        if self.max == 0 || self.max > MAX_PLAYERS {
            bad.push(format!("Max players: 1 to {MAX_PLAYERS}"));
        }
        if self.password.len() > vimp_proto::MAX_PASSWORD {
            bad.push(format!("Password: {} bytes at most", vimp_proto::MAX_PASSWORD));
        }
        if spawn(&self.spawn).is_none() {
            bad.push("Spawn: x, y, z and an optional heading, as numbers".to_string());
        }
        if !(MIN_TICK_HZ..=MAX_TICK_HZ).contains(&self.tick_hz) {
            bad.push(format!("Tick rate: {MIN_TICK_HZ} to {MAX_TICK_HZ} Hz"));
        }
        if !(MIN_RANGE as u32..=MAX_RANGE as u32).contains(&self.range) {
            bad.push(format!("Range: {MIN_RANGE} to {MAX_RANGE} m"));
        }
        if !self.resources.trim().is_empty() && !Path::new(self.resources.trim()).is_dir() {
            bad.push(format!("Resources folder: {} does not exist", self.resources.trim()));
        }
        for r in &self.ensure {
            if !is_word(r) {
                bad.push(format!("Resource \"{r}\": letters, digits, - _ . only"));
            }
        }
        for (k, _) in &self.convars {
            if !is_word(k) {
                bad.push(format!("Convar \"{k}\": letters, digits, - _ . : only"));
            }
        }
        bad
    }

    pub fn to_cfg(&self) -> String {
        let ip = if self.lan { "0.0.0.0" } else { "127.0.0.1" };
        let q = |s: &str| format!("\"{}\"", s.replace('"', "'").replace(['\r', '\n'], " "));
        let mut o = String::new();
        o.push_str("# VI:MP server, written by the window's Host server screen (it keeps lines it does not know).\n");
        o.push_str("# Start it with: vimp host --cfg <this file>, or vimp-server --cfg <this file>\n\n");
        o.push_str(&format!("endpoint_add_tcp \"{ip}:{}\"\nendpoint_add_udp \"{ip}:{}\"\n\n", self.port, self.port));
        o.push_str(&format!("sv_hostname {}\nsv_maxclients {}\n", q(self.name.trim()), self.max));
        if !self.password.is_empty() {
            o.push_str(&format!("set sv_password {}\n", q(&self.password)));
        }
        o.push_str(&format!("set vimp_spawn {}\n", q(self.spawn.trim())));
        // Advanced: only when not the default, so a server.cfg follows a newer default.
        if self.tick_hz != DEFAULT_TICK_HZ {
            o.push_str(&format!("set vimp_tick_hz {}\n", self.tick_hz));
        }
        if self.range != DEFAULT_RANGE as u32 {
            o.push_str(&format!("set vimp_range {}\n", self.range));
        }
        if !self.resources.trim().is_empty() {
            o.push_str(&format!("set vimp_resources {}\n", q(self.resources.trim())));
        }
        if !self.convars.is_empty() {
            o.push('\n');
            for (k, v) in &self.convars {
                o.push_str(&format!("set {k} {}\n", q(v)));
            }
        }
        if !self.extra.is_empty() {
            o.push('\n');
            for l in &self.extra {
                o.push_str(l);
                o.push('\n');
            }
        }
        if !self.ensure.is_empty() {
            o.push('\n');
            for r in &self.ensure {
                o.push_str(&format!("ensure {r}\n"));
            }
        }
        o
    }

    /// The resources folder the server will use.
    pub fn resources_dir(&self, cfg: &Path) -> PathBuf {
        match self.resources.trim() {
            "" => cfg.parent().unwrap_or(Path::new(".")).join("resources"),
            r => PathBuf::from(r),
        }
    }
}

fn is_word(s: &str) -> bool {
    !s.is_empty() && s.chars().all(|c| c.is_ascii_alphanumeric() || "-_.:".contains(c))
}

/// x,y,z[,heading]
pub fn spawn(s: &str) -> Option<[f32; 4]> {
    let n: Vec<f32> = s.split(',').map(|x| x.trim().parse().ok()).collect::<Option<_>>()?;
    if n.len() < 3 || n.len() > 4 || n.iter().any(|v| !v.is_finite()) {
        return None;
    }
    Some([n[0], n[1], n[2], n.get(3).copied().unwrap_or(0.0)])
}

/// A cfg line's words; quotes group words (as vimp-server reads them).
pub fn words(line: &str) -> Vec<String> {
    let mut out = Vec::new();
    let mut cur = String::new();
    let mut quote: Option<char> = None;
    let mut had = false;
    for c in line.chars() {
        match quote {
            Some(q) if c == q => quote = None,
            Some(_) => cur.push(c),
            None if c == '"' || c == '\'' => {
                quote = Some(c);
                had = true;
            }
            None if c.is_whitespace() => {
                if had || !cur.is_empty() {
                    out.push(std::mem::take(&mut cur));
                    had = false;
                }
            }
            None => cur.push(c),
        }
    }
    if had || !cur.is_empty() {
        out.push(cur);
    }
    out
}

/// The resources in a folder: folders with an fxmanifest.lua (or __resource.lua), also inside
/// `[category]` folders, sorted by name.
pub fn available(root: &Path) -> Vec<String> {
    fn walk(dir: &Path, depth: u32, out: &mut Vec<String>) {
        let Ok(rd) = std::fs::read_dir(dir) else { return };
        for e in rd.flatten() {
            let p = e.path();
            if !p.is_dir() {
                continue;
            }
            let n = e.file_name().to_string_lossy().to_string();
            if n.starts_with('[') && n.ends_with(']') {
                if depth < 4 {
                    walk(&p, depth + 1, out);
                }
            } else if p.join("fxmanifest.lua").is_file() || p.join("__resource.lua").is_file() {
                out.push(n);
            }
        }
    }
    let mut out = Vec::new();
    walk(root, 0, &mut out);
    out.sort_by_key(|s| s.to_lowercase());
    out.dedup();
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn round_trips_through_server_cfg() {
        let mut c = HostCfg::new("Alex's server");
        c.port = 7790;
        c.lan = true;
        c.max = 12;
        c.password = "hunter \"2\"".into();
        c.tick_hz = 30;
        c.range = 500;
        c.ensure = vec!["chat".into(), "hello".into()];
        c.convars = vec![("game_mode".into(), "freeroam race".into())];
        c.extra = vec!["setr voice_enableUi 0".into(), "add_ace group.admin command allow".into()];
        let text = c.to_cfg();
        assert!(text.contains("endpoint_add_udp \"0.0.0.0:7790\""), "{text}");
        assert!(text.contains("sv_maxclients 12"));
        assert!(text.contains("set vimp_tick_hz 30") && text.contains("set vimp_range 500"), "{text}");
        assert!(!HostCfg::new("x").to_cfg().contains("vimp_tick_hz"), "defaults are not written");
        let back = HostCfg::parse(&text, HostCfg::new("x"));
        assert_eq!(back, HostCfg { password: "hunter '2'".into(), ..c });
    }

    #[test]
    fn reads_a_hand_written_fivem_cfg() {
        let text = "endpoint_add_tcp \"127.0.0.1:30120\"\nendpoint_add_udp \"127.0.0.1:30120\"\nset sv_hostname \"Leonida RP\"\nsv_maxclients 48\nstart chat\nensure chat\nsets tags \"rp\"\n";
        let c = HostCfg::parse(text, HostCfg::new("x"));
        assert_eq!((c.name.as_str(), c.port, c.lan, c.max), ("Leonida RP", 30120, false, 48));
        assert_eq!(c.ensure, vec!["chat"]);
        assert_eq!(c.extra, vec!["sets tags \"rp\""]);
        assert_eq!(c.spawn, DEFAULT_SPAWN);
    }

    #[test]
    fn bad_settings_are_named() {
        let mut c = HostCfg::new(" ");
        c.port = 0;
        c.max = 0;
        c.spawn = "1,2".into();
        c.ensure = vec!["two words".into()];
        c.tick_hz = 5;
        c.range = 5000;
        let bad = c.check().join("; ");
        for w in ["Server name", "Port", "Max players", "Spawn", "two words", "Tick rate", "Range"] {
            assert!(bad.contains(w), "{bad}");
        }
        assert!(HostCfg::new("ok").check().is_empty());
        assert_eq!(spawn("1, 2.5, -3"), Some([1.0, 2.5, -3.0, 0.0]));
    }

    #[test]
    fn finds_resources_in_categories() {
        let root = std::env::temp_dir().join(format!("vimp-hostcfg-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        for (p, f) in [("chat", "fxmanifest.lua"), ("[voice]/pma-voice", "fxmanifest.lua"), ("old", "__resource.lua"), ("notone", "readme.txt")] {
            std::fs::create_dir_all(root.join(p)).unwrap();
            std::fs::write(root.join(p).join(f), "").unwrap();
        }
        assert_eq!(available(&root), vec!["chat", "old", "pma-voice"]);
        let _ = std::fs::remove_dir_all(&root);
    }
}
