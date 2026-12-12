//! The public server list: the servers that announce themselves to the masterlist
//! (`GET https://masterlist.vimp.app/servers`, `{"servers":[...]}`). The window shows them under Servers >
//! Public and asks each one itself, as it does every other server, for the ping and the live player count.
//!
//! Each entry, as the masterlist gives it (only servers it could reach back, unless `?all=1`):
//! `{"name","ip","port","players","max_players","version","verified","locked"}`. `max_players` may be null,
//! `locked` missing counts as false. An entry without a usable IPv4 address and port is skipped (the window
//! asks servers over IPv4 only).
//!
//! Std only: Windows' own curl.exe fetches it (as for updates).

use std::time::Instant;

use crate::update::{self, Json};

pub const URL: &str = "https://masterlist.vimp.app/servers";
/// More than this many entries: the rest are not shown (and not asked).
const MAX: usize = 500;

#[derive(Debug, Clone, PartialEq, Default)]
pub struct Listed {
    /// host:port, as the list gives it.
    pub addr: String,
    pub name: String,
    pub players: u32,
    pub max: u32,
    pub locked: bool,
    /// The server's own version, as it announced it ("" when it did not say).
    pub version: String,
}

/// What the window knows of the masterlist: the last list it got, and how the last try went.
#[derive(Default)]
pub struct Public {
    pub servers: Vec<Listed>,
    /// When the last try ended (None: not tried yet).
    pub at: Option<Instant>,
    /// Why the last try failed (the list above is then the one before, if any).
    pub error: Option<String>,
}

/// The masterlist's address: `masterlist` in config.ini's [vimp] (a test list, or a file:// one), else URL.
pub fn url(configured: Option<String>) -> String {
    configured.map(|u| u.trim().to_string()).filter(|u| !u.is_empty()).unwrap_or_else(|| URL.to_string())
}

/// Downloads and reads the list (6 s at most).
pub fn fetch(url: &str) -> Result<Vec<Listed>, String> {
    let out = update::tool("curl")
        .args(["-fsSL", "--proto", "=https,file", "--max-time", "6", "-A"])
        .arg(format!("VI-MP-launcher/{}", update::current()))
        .arg(url)
        .output()
        .map_err(|e| format!("cannot run curl.exe ({e})"))?;
    if !out.status.success() {
        let err = String::from_utf8_lossy(&out.stderr).trim().trim_start_matches("curl: ").to_string();
        return Err(if err.is_empty() { "no answer".into() } else { err });
    }
    parse(&String::from_utf8_lossy(&out.stdout))
}

/// `{"servers":[...]}` (or a bare array) into the servers it lists.
pub fn parse(text: &str) -> Result<Vec<Listed>, String> {
    let json = Json::parse(text.trim_start_matches('\u{feff}')).ok_or("the list is not JSON")?;
    let list = match (&json, json.get("servers")) {
        (_, Some(Json::Arr(a))) => a,
        (Json::Arr(a), _) => a,
        _ => return Err("the list has no \"servers\"".into()),
    };
    let mut out: Vec<Listed> = Vec::new();
    for e in list.iter().filter_map(entry) {
        if out.len() >= MAX {
            break;
        }
        if !out.iter().any(|o| o.addr.eq_ignore_ascii_case(&e.addr)) {
            out.push(e);
        }
    }
    Ok(out)
}

fn num(e: &Json, key: &str) -> Option<u32> {
    e.num(key).filter(|n| n.is_finite() && *n >= 0.0 && n.fract() == 0.0).map(|n| n.min(1000.0) as u32)
}

fn entry(e: &Json) -> Option<Listed> {
    let ip: std::net::Ipv4Addr = e.str("ip")?.trim().parse().ok()?;
    let port = e.num("port").filter(|p| p.fract() == 0.0 && (1.0..=65535.0).contains(p))? as u16;
    let addr = format!("{ip}:{port}");
    let name: String = e.str("name").unwrap_or_default().chars().filter(|c| !c.is_control()).take(64).collect::<String>().trim().to_string();
    Some(Listed {
        name: if name.is_empty() { addr.clone() } else { name },
        players: num(e, "players").unwrap_or(0),
        max: num(e, "max_players").unwrap_or(0),
        locked: e.truthy("locked"),
        version: e.str("version").unwrap_or_default().chars().filter(|c| !c.is_control()).take(24).collect::<String>().trim().to_string(),
        addr,
        ..Default::default()
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reads_the_list() {
        assert_eq!(parse(r#"{"servers":[]}"#), Ok(vec![]));
        // As GET /servers gives it.
        let l = parse(
            r#"{"servers":[
              {"name":"Leonida RP","ip":"203.0.113.7","port":7790,"players":12,"max_players":64,"version":"0.2.5-beta.4","verified":true,"locked":true},
              {"name":"","ip":"198.51.100.2","port":30120,"players":0,"max_players":null,"version":"","verified":true},
              {"name":"duplicate","ip":"203.0.113.7","port":7790,"players":1,"max_players":8,"verified":true,"locked":false},
              {"name":"v6","ip":"2001:db8::1","port":7788,"players":0},
              {"name":"bad port","ip":"1.2.3.4","port":99999,"players":0},
              {"name":"no ip","port":7788,"players":0}, 7
            ]}"#,
        )
        .unwrap();
        assert_eq!(l.len(), 2);
        assert_eq!((l[0].addr.as_str(), l[0].name.as_str(), l[0].players, l[0].max, l[0].locked), ("203.0.113.7:7790", "Leonida RP", 12, 64, true));
        assert_eq!((l[0].version.as_str(), l[1].version.as_str()), ("0.2.5-beta.4", ""));
        // No name: the address; max_players null: 0; locked missing: false.
        assert_eq!((l[1].addr.as_str(), l[1].name.as_str(), l[1].max, l[1].locked), ("198.51.100.2:30120", "198.51.100.2:30120", 0, false));
        assert!(parse("<html>").is_err());
        assert!(parse(r#"{"error":"down"}"#).is_err());
    }

    #[test]
    fn the_url_can_be_changed() {
        assert_eq!(url(None), URL);
        assert_eq!(url(Some("  ".into())), URL);
        assert_eq!(url(Some("file:///C:/list.json".into())), "file:///C:/list.json");
    }
}
