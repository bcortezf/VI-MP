//! vimp-server: the dedicated VI:MP server (protocol 2).
//!
//! The logic is in lib.rs (no socket, so the tests can drive it over a simulated network);
//! this is the UDP socket, the clock and the console around it.
//!
//! Std only, one thread, no game: runs on the host's PC or on a VPS.

use std::net::UdpSocket;
use std::time::{Duration, Instant};

use vimp_proto::{DEFAULT_PORT, VERSION};
use vimp_server::resources::{self, ServerCfg};
use vimp_proto::blob;
use vimp_server::script::{Out, Runtime};
use vimp_server::{ClientResource, Config, Core, ScriptIn, TICK_HZ};

const STATS_EVERY: Duration = Duration::from_secs(10);

fn usage() -> ! {
    eprintln!(
        "vimp-server [--bind 127.0.0.1:{DEFAULT_PORT}] [--max 32] [--range 300] [--name VI:MP] [--spawn x,y,z[,heading]]
                     [--cfg server.cfg] [--resources dir]
         --bind 0.0.0.0:{DEFAULT_PORT} accepts players from other PCs (open the UDP port in the firewall).
         --name: what the server list shows. --spawn: where freeroam players start.
         --cfg: a FiveM-style server.cfg (ensure/start, set/setr/sets, exec); resources come from
         --resources, by default the resources folder next to it."
    );
    std::process::exit(2)
}

struct Opts {
    cfg: Option<String>,
    resources: Option<String>,
}

fn config() -> (String, Config, Opts) {
    let mut o = Opts { cfg: None, resources: None };
    let mut bind = format!("127.0.0.1:{DEFAULT_PORT}");
    let mut c = Config::default();
    let mut a = std::env::args().skip(1);
    while let Some(k) = a.next() {
        let mut v = || a.next().unwrap_or_else(|| usage());
        match k.as_str() {
            "--bind" => bind = v(),
            "--cfg" => o.cfg = Some(v()),
            "--resources" => o.resources = Some(v()),
            "--max" => c.max = v().parse().unwrap_or_else(|_| usage()),
            "--range" => {
                c.range_in = v().parse().unwrap_or_else(|_| usage());
                c.range_out = c.range_in + 50.0;
            }
            "--name" => c.name = v(),
            "--spawn" => {
                let n: Vec<f32> = v().split(',').map(|x| x.trim().parse().unwrap_or_else(|_| usage())).collect();
                if n.len() < 3 || n.len() > 4 {
                    usage()
                }
                c.spawn = Some([n[0], n[1], n[2], n.get(3).copied().unwrap_or(0.0)]);
            }
            _ => usage(),
        }
    }
    (bind, c, o)
}

/// Reads server.cfg and the resources it starts; the client side goes to `core`.
/// Reads server.cfg and the resources it starts, and starts their server scripts. None: no --cfg.
fn load_resources(o: &Opts, core: &mut Core, public: &mut Vec<(String, String)>) -> Option<Runtime> {
    let Some(cfg_path) = &o.cfg else { return None };
    let cfg_path = std::path::Path::new(cfg_path);
    let cfg = match ServerCfg::load(cfg_path) {
        Ok(c) => c,
        Err(e) => {
            log(&format!("server.cfg: {e}"));
            return None;
        }
    };
    // The access lists' lines (add_ace, add_principal...) run as console commands once the runtime is up.
    let is_ace = |l: &str| l.split_whitespace().next().is_some_and(vimp_server::ace::Acl::is_command);
    for l in cfg.ignored.iter().filter(|l| !is_ace(l)) {
        log(&format!("server.cfg: ignored: {l}"));
    }
    *public = cfg.info.iter().filter_map(|k| cfg.convars.get(k).map(|v| (k.clone(), v.0.clone()))).collect();
    let root = match &o.resources {
        Some(r) => std::path::PathBuf::from(r),
        None => cfg_path.parent().unwrap_or(std::path::Path::new(".")).join("resources"),
    };
    let loaded = resources::load(&cfg, &root);
    for l in &loaded.log {
        log(l);
    }
    let mut client: Vec<ClientResource> = Vec::new();
    let mut bytes = 0usize;
    for r in &loaded.resources {
        let mut files = Vec::new();
        for f in r.client_files() {
            match std::fs::read(r.dir.join(&f)) {
                Ok(b) => {
                    bytes += b.len();
                    files.push((r.name.clone(), f, b));
                }
                Err(e) => log(&format!("resource {}: {f}: {e}", r.name)),
            }
        }
        let scripts = r.client_scripts().into_iter().filter(|s| s.ends_with(".lua")).collect();
        client.push(ClientResource { name: r.name.clone(), files, scripts });
    }
    log(&format!(
        "{} resource(s), {} convar(s); client files: {:.1} KB",
        loaded.resources.len(),
        loaded.convars.len(),
        bytes as f64 / 1024.0
    ));
    core.set_client_resources(client);
    let mut rt = Runtime::new(loaded.convars.clone());
    for l in cfg.ignored.iter().filter(|l| is_ace(l)) {
        rt.command(l, 0);
    }
    handle_out(&mut rt, core);
    for r in &loaded.resources {
        match rt.start(r) {
            Ok(()) => log(&format!("started {}", r.name)),
            Err(e) => log(&format!("cannot start {e}")),
        }
        handle_out(&mut rt, core);
    }
    Some(rt)
}

/// What scripts asked for: to the console, to clients.
fn handle_out(rt: &mut Runtime, core: &mut Core) {
    for o in rt.take_out() {
        match o {
            Out::Print(s) => log(&s),
            Out::ClientEvent { target, name, args } => core.trigger_client(target, &name, &args),
            Out::State { bag, key, value } => core.send_blob(-1, blob::KIND_STATE, &blob::state(&bag, &key, &value)),
            Out::Convar { name, value } => core.send_blob(-1, blob::KIND_CONVAR, &blob::convar(&name, &value)),
            Out::Drop { id, reason } => core.drop_player(id, &format!("dropped: {reason}")),
            Out::VoiceMuted { id, muted } => core.set_voice_muted(id, muted),
        }
    }
}

/// What players did, to the scripts.
fn handle_in(rt: Option<&mut Runtime>, core: &mut Core) {
    let ins = core.take_script_in();
    let Some(rt) = rt else {
        for i in ins {
            if let ScriptIn::ScriptsReady { id } = i {
                core.send_resources(id);
            }
        }
        return;
    };
    for i in ins {
        match i {
            ScriptIn::Joined { id, name } => {
                let ep = core.player_addr(id).map(|a| a.to_string()).unwrap_or_default();
                let lic = core.player_license(id).map(str::to_string);
                rt.player_joined(id, &name, &ep, lic.as_deref());
            }
            ScriptIn::Dropped { id, reason } => rt.player_dropped(id, &reason),
            ScriptIn::ScriptsReady { id } => {
                let t = id as i32;
                for (n, v) in rt.replicated_convars() {
                    core.send_blob(t, blob::KIND_CONVAR, &blob::convar(&n, &v));
                }
                for (bag, key, value) in rt.replicated_state() {
                    core.send_blob(t, blob::KIND_STATE, &blob::state(&bag, &key, &value));
                }
                core.send_resources(id);
            }
            ScriptIn::Event { from, name, args } => rt.net_event(from, &name, &args),
            ScriptIn::State { from, bag, key, value } => rt.client_state(from, &bag, &key, value),
        }
        handle_out(rt, core);
    }
}

fn log(s: &str) {
    let t = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap_or_default().as_secs();
    println!("[{:02}:{:02}:{:02}] {s}", (t / 3600) % 24, (t / 60) % 60, t % 60);
}

fn main() {
    let (bind, cfg, opts) = config();
    let sock = UdpSocket::bind(&bind).unwrap_or_else(|e| {
        eprintln!("cannot bind {bind}: {e}");
        std::process::exit(1)
    });
    sock.set_read_timeout(Some(Duration::from_millis(5))).expect("read timeout");
    log(&format!(
        "VI:MP server \"{}\" v{} on {bind} (protocol {VERSION}, {TICK_HZ} Hz, range {} m, max {})",
        cfg.name,
        env!("CARGO_PKG_VERSION"),
        cfg.range_in,
        cfg.max
    ));
    let start = Instant::now();
    let ms = || start.elapsed().as_millis() as u64;
    let cfg_max = cfg.max;
    let mut core = Core::new(cfg);
    let max = cfg_max;
    let mut public: Vec<(String, String)> = Vec::new();
    let mut rt = load_resources(&opts, &mut core, &mut public);
    // FXServer's info.json, players.json and dynamic.json, on the TCP port of the same number.
    let http = match vimp_server::http::Http::bind(&bind) {
        Ok(h) => Some(h),
        Err(e) => {
            log(&format!("http: cannot listen on tcp {bind}: {e} (no info.json)"));
            None
        }
    };
    // The console: lines typed into the server's window run as commands (RegisterCommand, source 0).
    let (con_tx, con_rx) = std::sync::mpsc::channel::<String>();
    std::thread::spawn(move || {
        let mut line = String::new();
        while std::io::stdin().read_line(&mut line).map(|n| n > 0).unwrap_or(false) {
            let _ = con_tx.send(std::mem::take(&mut line));
        }
    });
    let period = Duration::from_millis(1000 / TICK_HZ as u64);
    let mut next_tick = Instant::now() + period;
    let mut next_stats = Instant::now() + STATS_EVERY;
    let (mut pkts_in, mut pkts_out, mut bytes_out) = (0u64, 0u64, 0u64);
    let mut buf = [0u8; 1500];
    loop {
        match sock.recv_from(&mut buf) {
            Ok((n, from)) => {
                pkts_in += 1;
                core.on_datagram(from, &buf[..n], ms());
            }
            // Timeouts, and on Windows the ICMP "port unreachable" of an earlier send
            // (WSAECONNRESET): the peer is gone, the timeout drops it.
            Err(_) => {}
        }
        handle_in(rt.as_mut(), &mut core);
        if let Some(h) = &http {
            h.poll(|| vimp_server::http::Info {
                version: env!("CARGO_PKG_VERSION").to_string(),
                max,
                players: core.player_ids().into_iter().map(|id| (id, core.player_name(id).unwrap_or("").to_string())).collect(),
                resources: rt.as_ref().map(|r| r.resource_names()).unwrap_or_default(),
                vars: public.clone(),
            });
        }
        while let Ok(line) = con_rx.try_recv() {
            let line = line.trim();
            if line.is_empty() {
                continue;
            }
            // "say <text>": a chat line from the server to every player.
            if let Some(text) = line.strip_prefix("say ") {
                core.say(text);
                log(&format!("chat: (server): {}", text.trim()));
                continue;
            }
            let known = rt.as_mut().is_some_and(|r| r.command(line, 0));
            if !known {
                log(&format!("unknown command: {line}"));
            }
        }
        let now = Instant::now();
        if now >= next_tick {
            if let Some(r) = rt.as_mut() {
                for id in core.player_ids() {
                    r.set_player_pos(id, core.player_pos(id));
                }
                r.tick();
                handle_out(r, &mut core);
            }
            core.step(ms());
            next_tick += period;
            if next_tick < now {
                next_tick = now + period;
            }
        }
        for (to, b) in core.take_out() {
            if sock.send_to(&b, to).is_ok() {
                pkts_out += 1;
                bytes_out += b.len() as u64;
            }
        }
        for line in core.log.drain(..) {
            log(&line);
        }
        if now >= next_stats {
            let secs = STATS_EVERY.as_secs_f64();
            let names = core.player_names();
            log(&format!(
                "{} player(s) [{}], {} entities | in {:.0} pkt/s | out {:.0} pkt/s, {:.1} KB/s",
                names.len(),
                names.join(", "),
                core.entity_count(),
                pkts_in as f64 / secs,
                pkts_out as f64 / secs,
                bytes_out as f64 / secs / 1024.0
            ));
            (pkts_in, pkts_out, bytes_out) = (0, 0, 0);
            next_stats = now + STATS_EVERY;
        }
    }
}
