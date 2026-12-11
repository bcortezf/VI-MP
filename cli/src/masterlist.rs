//! The public server list: the servers that announce themselves to the masterlist
//! (`GET https://masterlist.vimp.app/servers`, `{"servers":[...]}`). The window shows them under Servers >
//! Public and asks each one itself, as it does every other server, for the ping and the live player count.
//!
//! Std only: Windows' own curl.exe fetches it (as for updates). The entries are read loosely: the masterlist
//! is young, so a few spellings of each field are taken, and an entry without a usable address is skipped.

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
    pub mode: String,
    pub locked: bool,
    pub description: String,
    pub resources: Vec<String>,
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

fn first_str<'a>(e: &'a Json, keys: &[&str]) -> Option<&'a str> {
    keys.iter().find_map(|k| e.str(k)).map(str::trim).filter(|s| !s.is_empty())
}

fn first_num(e: &Json, keys: &[&str]) -> Option<f64> {
    keys.iter().find_map(|k| match e.get(k)? {
        Json::Num(n) => Some(*n),
        Json::Str(s) => s.trim().parse().ok(),
        // A list of the players: how many.
        Json::Arr(a) => Some(a.len() as f64),
        _ => None,
    })
}

/// A host:port that config.ini and an INFO request can take: host or IP (letters, digits, - _ .) and a port.
fn clean_addr(host: &str, port: Option<f64>) -> Option<String> {
    let host = host.trim();
    let (h, p) = match host.rsplit_once(':') {
        Some((h, p)) if !h.contains(':') => (h, p.parse::<f64>().ok()),
        _ => (host, port.or(Some(vimp_proto::DEFAULT_PORT as f64))),
    };
    let p = p.filter(|p| p.fract() == 0.0 && (1.0..=65535.0).contains(p))? as u16;
    (!h.is_empty() && h.len() <= 253 && h.chars().all(|c| c.is_ascii_alphanumeric() || "-_.".contains(c))).then(|| format!("{h}:{p}"))
}

fn entry(e: &Json) -> Option<Listed> {
    let port = first_num(e, &["port", "udpPort", "udp_port"]);
    let addr = first_str(e, &["addr", "address", "endpoint", "ip", "host"]).and_then(|h| clean_addr(h, port))?;
    let text = |keys: &[&str], max: usize| -> String {
        first_str(e, keys).unwrap_or_default().chars().filter(|c| !c.is_control()).take(max).collect()
    };
    let count = |keys: &[&str]| first_num(e, keys).filter(|n| n.is_finite() && *n >= 0.0).map_or(0, |n| n.min(1000.0) as u32);
    let resources = match e.get("resources") {
        Some(Json::Arr(a)) => a.iter().filter_map(|r| if let Json::Str(s) = r { Some(s.chars().take(64).collect()) } else { None }).take(200).collect(),
        _ => Vec::new(),
    };
    Some(Listed {
        name: Some(text(&["name", "hostname", "sv_hostname"], 64)).filter(|n| !n.is_empty()).unwrap_or_else(|| addr.clone()),
        players: count(&["players", "clients", "playerCount"]),
        max: count(&["max", "maxPlayers", "max_players", "maxClients", "sv_maxclients", "slots"]),
        mode: text(&["mode", "gametype", "gameType"], 32),
        locked: e.truthy("locked") || e.truthy("password") || e.truthy("private"),
        description: text(&["description", "desc"], 400),
        resources,
        addr,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reads_the_list() {
        assert_eq!(parse(r#"{"servers":[]}"#), Ok(vec![]));
        let l = parse(
            r#"{"servers":[
              {"addr":"203.0.113.7:7790","name":"Leonida RP","players":12,"max":64,"mode":"rp","locked":false,"resources":["chat","jobs"]},
              {"ip":"198.51.100.2","port":7788,"hostname":"Swamp","clients":["a","b"],"maxClients":"40","password":true},
              {"endpoint":"play.example.com"},
              {"addr":"203.0.113.7:7790","name":"duplicate"},
              {"addr":"bad host:7788"}, {"addr":"1.2.3.4:99999"}, {"name":"no address"}, 7
            ]}"#,
        )
        .unwrap();
        assert_eq!(l.len(), 3);
        assert_eq!((l[0].addr.as_str(), l[0].name.as_str(), l[0].players, l[0].max, l[0].mode.as_str()), ("203.0.113.7:7790", "Leonida RP", 12, 64, "rp"));
        assert_eq!(l[0].resources, ["chat", "jobs"]);
        assert_eq!((l[1].addr.as_str(), l[1].name.as_str(), l[1].players, l[1].max, l[1].locked), ("198.51.100.2:7788", "Swamp", 2, 40, true));
        assert_eq!((l[2].addr.as_str(), l[2].name.as_str()), ("play.example.com:7788", "play.example.com:7788"));
        assert!(parse("<html>").is_err());
        assert!(parse(r#"{"error":"down"}"#).is_err());
        assert_eq!(parse(r#"[{"addr":"10.0.0.2:7788"}]"#).unwrap().len(), 1);
    }

    #[test]
    fn the_url_can_be_changed() {
        assert_eq!(url(None), URL);
        assert_eq!(url(Some("  ".into())), URL);
        assert_eq!(url(Some("file:///C:/list.json".into())), "file:///C:/list.json");
    }
}
