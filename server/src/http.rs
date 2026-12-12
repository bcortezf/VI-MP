//! The server's information over HTTP, in the shape FXServer gives it: `/info.json`,
//! `/players.json` and `/dynamic.json`, on the TCP port of the same number as the game's UDP port.
//! Server lists, launchers and bots written for FiveM read these.
//!
//! Std only and polled from the server's one thread: a request is answered and closed at once.

use std::io::{Read, Write};
use std::net::TcpListener;
use std::time::Duration;

/// What the answers are made of, taken from the server when a request comes.
#[derive(Debug, Default, Clone)]
pub struct Info {
    pub version: String,
    pub max: usize,
    /// (id, name)
    pub players: Vec<(u16, String)>,
    pub resources: Vec<String>,
    /// The convars set with `sets` (public by definition), in order.
    pub vars: Vec<(String, String)>,
}

pub(crate) fn esc(s: &str) -> String {
    let mut o = String::with_capacity(s.len() + 2);
    o.push('"');
    for c in s.chars() {
        match c {
            '"' => o.push_str("\\\""),
            '\\' => o.push_str("\\\\"),
            '\n' => o.push_str("\\n"),
            '\r' => o.push_str("\\r"),
            '\t' => o.push_str("\\t"),
            c if (c as u32) < 0x20 => o.push_str(&format!("\\u{:04x}", c as u32)),
            c => o.push(c),
        }
    }
    o.push('"');
    o
}

impl Info {
    fn var(&self, name: &str) -> Option<&str> {
        self.vars.iter().find(|(k, _)| k == name).map(|(_, v)| v.as_str())
    }

    /// The JSON for a request path, or None (404).
    pub fn respond(&self, path: &str) -> Option<String> {
        let path = path.split('?').next().unwrap_or("");
        match path {
            "/info.json" => {
                let res: Vec<String> = self.resources.iter().map(|r| esc(r)).collect();
                let mut vars: Vec<String> = self.vars.iter().map(|(k, v)| format!("{}:{}", esc(k), esc(v))).collect();
                if self.var("sv_maxClients").is_none() {
                    vars.push(format!("\"sv_maxClients\":{}", esc(&self.max.to_string())));
                }
                Some(format!(
                    "{{\"enhancedHostSupport\":false,\"resources\":[{}],\"server\":{},\"vars\":{{{}}},\"version\":0}}",
                    res.join(","),
                    esc(&format!("VI:MP {}", self.version)),
                    vars.join(",")
                ))
            }
            // The players' addresses are not given out: FXServer also answers a fixed one.
            "/players.json" => {
                let p: Vec<String> = self
                    .players
                    .iter()
                    .map(|(id, name)| {
                        format!(
                            "{{\"endpoint\":\"127.0.0.1\",\"id\":{id},\"identifiers\":[{}],\"name\":{},\"ping\":0}}",
                            esc(&format!("vimp:{name}")),
                            esc(name)
                        )
                    })
                    .collect();
                Some(format!("[{}]", p.join(",")))
            }
            "/dynamic.json" => Some(format!(
                "{{\"clients\":{},\"gametype\":{},\"hostname\":{},\"iv\":\"0\",\"mapname\":{},\"sv_maxclients\":{}}}",
                self.players.len(),
                esc(self.var("gametype").unwrap_or("")),
                esc(self.var("sv_hostname").unwrap_or("VI:MP")),
                esc(self.var("mapname").unwrap_or("")),
                esc(&self.max.to_string())
            )),
            _ => None,
        }
    }
}

pub struct Http {
    listener: TcpListener,
}

impl Http {
    pub fn bind(addr: &str) -> std::io::Result<Http> {
        let listener = TcpListener::bind(addr)?;
        listener.set_nonblocking(true)?;
        Ok(Http { listener })
    }

    /// Answers the requests that are waiting (a few at most, so a flood cannot hold the game's tick).
    pub fn poll(&self, info: impl Fn() -> Info) {
        for _ in 0..4 {
            let Ok((mut s, _)) = self.listener.accept() else { return };
            let _ = s.set_nonblocking(false);
            let _ = s.set_read_timeout(Some(Duration::from_millis(30)));
            let _ = s.set_write_timeout(Some(Duration::from_millis(30)));
            let mut buf = [0u8; 1024];
            let n = s.read(&mut buf).unwrap_or(0);
            let req = String::from_utf8_lossy(&buf[..n]);
            let mut first = req.lines().next().unwrap_or("").split_whitespace();
            let (method, path) = (first.next().unwrap_or(""), first.next().unwrap_or(""));
            let body = if method == "GET" { info().respond(path) } else { None };
            let (status, body) = match body {
                Some(b) => ("200 OK", b),
                None => ("404 Not Found", "{\"error\":\"not found\"}".to_string()),
            };
            let _ = s.write_all(
                format!(
                    "HTTP/1.1 {status}\r\nContent-Type: application/json; charset=utf-8\r\nContent-Length: {}\r\nAccess-Control-Allow-Origin: *\r\nConnection: close\r\n\r\n{body}",
                    body.len()
                )
                .as_bytes(),
            );
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_three_documents() {
        let i = Info {
            version: "0.1.0".into(),
            max: 32,
            players: vec![(1, "Ana".into()), (2, "Eva \"the boss\"".into())],
            resources: vec!["pma-voice".into(), "hello".into()],
            vars: vec![("sv_hostname".into(), "My server".into()), ("tags".into(), "rp, en".into())],
        };
        assert_eq!(
            i.respond("/info.json").unwrap(),
            r#"{"enhancedHostSupport":false,"resources":["pma-voice","hello"],"server":"VI:MP 0.1.0","vars":{"sv_hostname":"My server","tags":"rp, en","sv_maxClients":"32"},"version":0}"#
        );
        assert_eq!(
            i.respond("/players.json?x=1").unwrap(),
            r#"[{"endpoint":"127.0.0.1","id":1,"identifiers":["vimp:Ana"],"name":"Ana","ping":0},{"endpoint":"127.0.0.1","id":2,"identifiers":["vimp:Eva \"the boss\""],"name":"Eva \"the boss\"","ping":0}]"#
        );
        assert_eq!(
            i.respond("/dynamic.json").unwrap(),
            r#"{"clients":2,"gametype":"","hostname":"My server","iv":"0","mapname":"","sv_maxclients":"32"}"#
        );
        assert!(i.respond("/server.cfg").is_none());
    }

    #[test]
    fn over_a_socket() {
        let h = Http::bind("127.0.0.1:0").unwrap();
        let addr = h.listener.local_addr().unwrap();
        let t = std::thread::spawn(move || {
            let mut s = std::net::TcpStream::connect(addr).unwrap();
            s.write_all(b"GET /dynamic.json HTTP/1.1\r\nHost: x\r\n\r\n").unwrap();
            let mut out = String::new();
            s.read_to_string(&mut out).unwrap();
            out
        });
        let mut out = None;
        for _ in 0..200 {
            h.poll(|| Info { max: 8, ..Default::default() });
            if t.is_finished() {
                out = Some(t.join().unwrap());
                break;
            }
            std::thread::sleep(Duration::from_millis(5));
        }
        let out = out.expect("no answer");
        assert!(out.starts_with("HTTP/1.1 200 OK"), "{out}");
        assert!(out.ends_with(r#""sv_maxclients":"8"}"#), "{out}");
    }
}
