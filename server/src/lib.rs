//! The VI:MP server's logic, with no socket: datagrams in, datagrams out. main.rs puts it on a
//! UDP socket; the tests put it on a simulated network.
//!
//! It knows the entities (players and what they claim), keeps the latest pose and the latest
//! version of every node of each, and gives each player what is in range: SNAPSHOTs of poses
//! tick_hz times a second (20 by default), and, reliably, the entities coming into range with all their nodes, the
//! nodes that change and the events that happen. It simulates nothing.

pub mod ace;
pub mod http;
pub mod ident;
pub mod luaval;
pub mod manager;
pub mod resources;
pub mod script;

use std::collections::{BTreeMap, HashMap, HashSet, VecDeque};
use std::net::SocketAddr;

use vimp_proto::blob;
use vimp_proto::{
    newer16, read_info_request, Item, Moved, Msg, Pose, RelRecv, RelSend, ServerInfo, DEFAULT_RANGE, DEFAULT_TICK_HZ,
    ENTITY_PLAYER, MAX_RANGE, MAX_TICK_HZ, MIN_RANGE, MIN_TICK_HZ, NODE_IDENTITY, RANGE_HYSTERESIS, VA_MUTED, VERSION,
    VF_PROXIMITY,
};

pub const TICK_HZ: u16 = DEFAULT_TICK_HZ;
/// Long enough for a game that stalls while it loads or makes a ped (the client pings from its own thread).
pub const TIMEOUT_MS: u64 = 20_000;
/// Entries per snapshot datagram (43 bytes each: under 1200 bytes).
pub const PER_PACKET: usize = 27;
/// Entities a player may claim besides its own.
pub const MAX_CLAIMS: usize = 16;
/// Chat: at most this many lines from one player in `CHAT_WINDOW_MS`.
pub const CHAT_BURST: usize = 5;
pub const CHAT_WINDOW_MS: u64 = 5_000;
/// Voice: the farthest a VF_PROXIMITY frame reaches, whatever the speaker asks (metres).
pub const MAX_VOICE_RANGE: f32 = 100.0;
/// Voice: frames a player may send in one second (50 is 20 ms frames; the rest is slack).
pub const MAX_VOICE_PER_S: u32 = 75;
/// Voice: how often a speaker is told what became of its frames (VOICE_ACK), in milliseconds.
pub const VOICE_ACK_MS: u64 = 250;

#[derive(Debug, Clone)]
pub struct Config {
    pub max: usize,
    /// Ticks (snapshots) per second, MIN_TICK_HZ to MAX_TICK_HZ (`Config::set_tick_hz`).
    pub tick_hz: u16,
    /// Seen within range_in metres, until beyond range_out (`Config::set_range`).
    pub range_in: f32,
    pub range_out: f32,
    /// The name the server list shows.
    pub name: String,
    /// Where freeroam players start (x, y, z, heading); None: where their game puts them.
    pub spawn: Option<[f32; 4]>,
    /// sv_password: players must send it in their HELLO to join. None or empty: anyone joins.
    pub password: Option<String>,
}

impl Default for Config {
    fn default() -> Self {
        Config {
            max: 32,
            tick_hz: DEFAULT_TICK_HZ,
            range_in: DEFAULT_RANGE,
            range_out: DEFAULT_RANGE + RANGE_HYSTERESIS,
            name: "VI:MP".into(),
            spawn: None,
            password: None,
        }
    }
}

impl Config {
    /// Sets the tick rate within MIN_TICK_HZ..=MAX_TICK_HZ; returns what it set.
    pub fn set_tick_hz(&mut self, hz: u16) -> u16 {
        self.tick_hz = hz.clamp(MIN_TICK_HZ, MAX_TICK_HZ);
        self.tick_hz
    }

    /// Sets the range within MIN_RANGE..=MAX_RANGE (and the leaving range above it); returns what it set.
    pub fn set_range(&mut self, metres: f32) -> f32 {
        let r = if metres.is_finite() { metres.clamp(MIN_RANGE, MAX_RANGE) } else { DEFAULT_RANGE };
        self.range_in = r;
        self.range_out = r + RANGE_HYSTERESIS;
        r
    }

    fn locked(&self) -> bool {
        self.password.as_deref().is_some_and(|p| !p.is_empty())
    }
}

struct Player {
    addr: SocketAddr,
    name: String,
    last_seen: u64,
    tx: RelSend,
    rx: RelRecv,
    /// The entities this player has been told about and still sees.
    sees: HashSet<u16>,
    /// Pieces of the blob this player is sending.
    asm: blob::Asm,
    /// It said it runs scripts (HELLO_SCRIPTS): it may be sent blobs.
    scripts: bool,
    /// It said it shows chat (HELLO_CHAT): it is sent chat lines.
    chat: bool,
    /// When its last chat lines arrived (for the rate limit).
    said: VecDeque<u64>,
    /// Voice: the channel this player is in (0: none), the ones they listen to, and the rate limit
    /// (the second it counts, frames in it).
    voice_channel: i32,
    voice_listens: HashSet<i32>,
    voice_window: (u64, u32),
    /// Muted by a server script (MumbleSetPlayerMuted): their voice goes to no one.
    voice_muted: bool,
    /// When this player was last told what became of its voice (VOICE_ACK).
    voice_ack_at: u64,
    /// What goes after `license:` in its identifiers, if its HELLO had an install's key.
    license: Option<String>,
}

/// What happened, for the script runtime to take (`Core::take_script_in`).
#[derive(Debug, Clone, PartialEq)]
pub enum ScriptIn {
    /// A player joined (FiveM: playerJoining).
    Joined { id: u16, name: String },
    /// A player left (FiveM: playerDropped).
    Dropped { id: u16, reason: String },
    /// A player's vimp.asi runs scripts: send it the replicated convars and state, then
    /// `Core::send_resources`.
    ScriptsReady { id: u16 },
    /// TriggerServerEvent from a player's scripts: name and msgpack arguments.
    Event { from: u16, name: String, args: Vec<u8> },
    /// A player set a state bag key (LocalPlayer.state:set(k, v, true)).
    State { from: u16, bag: String, key: String, value: Vec<u8> },
}

/// One file each client gets: (resource, path, bytes).
pub type ClientFile = (String, String, Vec<u8>);

/// The client side of a started resource: its files, and which of them are scripts, in order.
#[derive(Debug, Clone, Default)]
pub struct ClientResource {
    pub name: String,
    pub files: Vec<ClientFile>,
    pub scripts: Vec<String>,
}

/// A resource's client files, then its START, onto a player's reliable lane.
fn push_resource(p: &mut Player, cr: &ClientResource) {
    for (r, path, bytes) in &cr.files {
        for it in blob::split(blob::KIND_FILE, &blob::file(r, path, bytes)) {
            p.tx.push(it);
        }
    }
    for it in blob::split(blob::KIND_START, &blob::start(&cr.name, &cr.scripts)) {
        p.tx.push(it);
    }
}

struct Entity {
    owner: u16,
    kind: u8,
    pose: Option<(u32, Pose)>,
    seq: u32,
    nodes: BTreeMap<u8, (u16, Vec<u8>)>,
}

pub struct Core {
    pub cfg: Config,
    players: BTreeMap<u16, Player>,
    by_addr: HashMap<SocketAddr, u16>,
    entities: BTreeMap<u16, Entity>,
    next_id: u16,
    tick: u32,
    out: Vec<(SocketAddr, Vec<u8>)>,
    /// Lines for the console, for the caller to take.
    pub log: Vec<String>,
    /// The client side of the started resources, in start order: their files, then they start.
    client_resources: Vec<ClientResource>,
    script_in: Vec<ScriptIn>,
    /// The time of the datagram or tick being handled.
    now: u64,
}

impl Core {
    pub fn new(cfg: Config) -> Core {
        Core {
            cfg,
            players: BTreeMap::new(),
            by_addr: HashMap::new(),
            entities: BTreeMap::new(),
            next_id: 0,
            tick: 0,
            out: Vec::new(),
            log: Vec::new(),
            client_resources: Vec::new(),
            script_in: Vec::new(),
            now: 0,
        }
    }

    fn send(&mut self, to: SocketAddr, m: &Msg) {
        self.out.push((to, m.encode()));
    }

    /// The datagrams to send, for the caller to take.
    pub fn take_out(&mut self) -> Vec<(SocketAddr, Vec<u8>)> {
        std::mem::take(&mut self.out)
    }

    pub fn player_names(&self) -> Vec<String> {
        self.players.iter().map(|(id, p)| format!("{}#{id}", p.name)).collect()
    }

    /// The client side of every started resource: (resource, its files). Players that run scripts
    /// get them when they say so, and those already in get them now.
    pub fn set_client_resources(&mut self, res: Vec<ClientResource>) {
        self.client_resources = res;
        let ids: Vec<u16> = self.players.iter().filter(|(_, p)| p.scripts).map(|(&id, _)| id).collect();
        for id in ids {
            self.send_resources(id);
        }
    }

    /// Every client file of the started resources, each resource followed by its START.
    pub fn send_resources(&mut self, id: u16) {
        let Some(p) = self.players.get_mut(&id) else { return };
        for cr in &self.client_resources {
            push_resource(p, cr);
        }
    }

    /// A resource started (or started again) while the server runs: it takes the place of the
    /// one of the same name, or goes last, and every player that runs scripts gets its files and
    /// START now. Players who join later get this version.
    pub fn start_client_resource(&mut self, cr: ClientResource) {
        for p in self.players.values_mut().filter(|p| p.scripts) {
            push_resource(p, &cr);
        }
        match self.client_resources.iter_mut().find(|c| c.name == cr.name) {
            Some(c) => *c = cr,
            None => self.client_resources.push(cr),
        }
    }

    /// A resource stopped: players that run scripts get its STOP, and players who join later do
    /// not get it. False if it was not there.
    pub fn stop_client_resource(&mut self, name: &str) -> bool {
        let Some(i) = self.client_resources.iter().position(|c| c.name == name) else { return false };
        self.client_resources.remove(i);
        self.send_blob(-1, blob::KIND_STOP, &blob::stop(name));
        true
    }

    /// The names of the resources clients get, in start order.
    pub fn client_resource_names(&self) -> Vec<String> {
        self.client_resources.iter().map(|c| c.name.clone()).collect()
    }

    /// TriggerClientEvent: to player `target`, or to every player that runs scripts with -1.
    pub fn trigger_client(&mut self, target: i32, name: &str, args: &[u8]) {
        self.send_blob(target, blob::KIND_EVENT, &blob::event(name, args));
    }

    /// A blob to player `target` (-1: every player that runs scripts), if it runs scripts.
    pub fn send_blob(&mut self, target: i32, kind: u8, body: &[u8]) {
        for (&id, p) in self.players.iter_mut() {
            if p.scripts && (target < 0 || target == id as i32) {
                for it in blob::split(kind, body) {
                    p.tx.push(it);
                }
            }
        }
    }

    pub fn player_addr(&self, id: u16) -> Option<SocketAddr> {
        self.players.get(&id).map(|p| p.addr)
    }

    /// What players did that scripts listen to, for the caller to take.
    pub fn take_script_in(&mut self) -> Vec<ScriptIn> {
        std::mem::take(&mut self.script_in)
    }

    pub fn player_name(&self, id: u16) -> Option<&str> {
        self.players.get(&id).map(|p| p.name.as_str())
    }

    /// What goes after `license:` in a player's identifiers (None: its client sent no key).
    pub fn player_license(&self, id: u16) -> Option<&str> {
        self.players.get(&id).and_then(|p| p.license.as_deref())
    }

    pub fn player_ids(&self) -> Vec<u16> {
        self.players.keys().copied().collect()
    }

    /// A player's last known position (GetEntityCoords(GetPlayerPed(id)) on the server).
    pub fn player_pos(&self, id: u16) -> Option<[f32; 3]> {
        self.entities.get(&id).and_then(|e| e.pose).map(|(_, p)| p.pos)
    }

    pub fn entity_count(&self) -> usize {
        self.entities.len()
    }

    /// Network ids are shared by players and entities: a player's entity has its id.
    fn free_id(&mut self) -> u16 {
        loop {
            self.next_id = self.next_id.wrapping_add(1).max(1);
            if !self.entities.contains_key(&self.next_id) && !self.players.contains_key(&self.next_id) {
                return self.next_id;
            }
        }
    }

    /// `now`: the server's clock, in milliseconds (the shared clock).
    pub fn on_datagram(&mut self, from: SocketAddr, b: &[u8], now: u64) {
        self.now = now;
        // The server list and freeroam ask what we are, outside any session.
        if let Some(t) = read_info_request(b) {
            let info = ServerInfo {
                t,
                version: VERSION,
                name: self.cfg.name.clone(),
                players: self.players.len().min(255) as u8,
                max: self.cfg.max.min(255) as u8,
                spawn: self.cfg.spawn,
                locked: self.cfg.locked(),
            };
            self.out.push((from, info.encode()));
            return;
        }
        if let Some(v) = Msg::hello_version(b) {
            if v != VERSION && !self.by_addr.contains_key(&from) {
                let reason = format!("protocol {v}, server speaks {VERSION}: update vimp.asi");
                self.send(from, &Msg::Refuse { reason });
                return;
            }
        }
        let Some(m) = Msg::decode(b) else { return };
        let key = Msg::hello_key(b);
        let id = self.by_addr.get(&from).copied();
        if let Some(p) = id.and_then(|id| self.players.get_mut(&id)) {
            p.last_seen = now;
        }
        match (m, id) {
            (Msg::Hello { name, .. }, None) => {
                if self.cfg.locked() && Msg::hello_password(b).as_deref() != self.cfg.password.as_deref() {
                    let why = if Msg::hello_password(b).is_some() { "wrong password" } else { "this server needs a password" };
                    self.log.push(format!("refused {from} ({name}): {why}"));
                    self.send(from, &Msg::Refuse { reason: why.into() });
                    return;
                }
                self.join(from, name, key, now)
            }
            // Our welcome was lost: say it again.
            (Msg::Hello { .. }, Some(id)) => {
                self.send(from, &Msg::Welcome { id, tick_hz: self.cfg.tick_hz, server_ms: now })
            }
            (Msg::Ping { t }, _) => self.send(from, &Msg::Pong { t, server_ms: now }),
            (Msg::Move { net, seq, t, pose }, Some(id)) => {
                let Some(e) = self.entities.get_mut(&net) else { return };
                if e.owner != id {
                    return;
                }
                // Late or repeated datagrams are older than what we hold.
                if e.pose.is_some() && seq.wrapping_sub(e.seq) as i32 <= 0 {
                    return;
                }
                if e.pose.is_none() && net == id {
                    let name = self.players[&id].name.clone();
                    self.log.push(format!("{name} (id {id}) first pose {:.1} {:.1} {:.1}", pose.pos[0], pose.pos[1], pose.pos[2]));
                }
                let e = self.entities.get_mut(&net).unwrap();
                e.seq = seq;
                e.pose = Some((t, pose));
            }
            (Msg::Rel { seq, item }, Some(id)) => {
                let items = self.players.get_mut(&id).unwrap().rx.on_rel(seq, item);
                for it in items {
                    self.on_item(id, it);
                }
            }
            (Msg::Ack { upto, mask }, Some(id)) => self.players.get_mut(&id).unwrap().tx.on_ack(upto, mask),
            (Msg::Bye, Some(id)) => self.drop_player(id, "left"),
            (Msg::VoiceState { channel, listens }, Some(id)) => {
                let p = self.players.get_mut(&id).unwrap();
                p.voice_channel = channel;
                p.voice_listens = listens.into_iter().filter(|&c| c != 0).collect();
            }
            (Msg::Voice { seq, flags, range, channels, players, data }, Some(id)) => {
                self.voice(id, now, seq, flags, range, &channels, &players, data)
            }
            _ => {}
        }
    }

    /// A frame of `id`'s voice, to the members of `channels` and those listening to them, to
    /// `players`, and with VF_PROXIMITY to everyone within `range` metres.
    #[allow(clippy::too_many_arguments)]
    fn voice(&mut self, id: u16, now: u64, seq: u16, flags: u8, range: f32, channels: &[i32], players: &[u16], data: Vec<u8>) {
        let p = self.players.get_mut(&id).unwrap();
        let second = now / 1000;
        if p.voice_window.0 != second {
            p.voice_window = (second, 0);
        }
        p.voice_window.1 += 1;
        if p.voice_window.1 > MAX_VOICE_PER_S || data.is_empty() {
            return;
        }
        if p.voice_muted {
            self.voice_ack(id, now, seq, 0, VA_MUTED);
            return;
        }
        let range = range.clamp(0.0, MAX_VOICE_RANGE);
        let here = self.player_pos(id);
        let mut to = Vec::new();
        for (&rid, r) in &self.players {
            if rid == id {
                continue;
            }
            let by_channel = channels.iter().any(|&c| c != 0 && (r.voice_channel == c || r.voice_listens.contains(&c)));
            let near = flags & VF_PROXIMITY != 0
                && match (here, self.player_pos(rid)) {
                    (Some(a), Some(b)) => {
                        let d = [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
                        d[0] * d[0] + d[1] * d[1] + d[2] * d[2] <= range * range
                    }
                    _ => false,
                };
            if by_channel || players.contains(&rid) || near {
                to.push(r.addr);
            }
        }
        let heard_by = to.len().min(u16::MAX as usize) as u16;
        let m = Msg::VoiceFrom { from: id, seq, range, data }.encode();
        for addr in to {
            self.out.push((addr, m.clone()));
        }
        self.voice_ack(id, now, seq, heard_by, 0);
    }

    /// Tells a speaker that its voice arrives and how many players it went to, four times a second
    /// while it talks: its client shows it, so the speaker knows they are heard.
    fn voice_ack(&mut self, id: u16, now: u64, seq: u16, heard_by: u16, flags: u8) {
        let Some(p) = self.players.get_mut(&id) else { return };
        if now.saturating_sub(p.voice_ack_at) < VOICE_ACK_MS && p.voice_ack_at != 0 {
            return;
        }
        p.voice_ack_at = now;
        let addr = p.addr;
        self.out.push((addr, Msg::VoiceAck { seq, heard_by, flags }.encode()));
    }

    /// Server scripts mute a player's voice for everyone (MumbleSetPlayerMuted).
    pub fn set_voice_muted(&mut self, id: u16, muted: bool) {
        if let Some(p) = self.players.get_mut(&id) {
            p.voice_muted = muted;
        }
    }

    fn join(&mut self, from: SocketAddr, name: String, key: Option<String>, now: u64) {
        if self.players.len() >= self.cfg.max {
            self.send(from, &Msg::Refuse { reason: "server full".into() });
            return;
        }
        let name = if name.trim().is_empty() { "player".to_string() } else { name.trim().to_string() };
        let id = self.free_id();
        self.log.push(format!("join: {name} (id {id}) from {from}"));
        let mut nodes = BTreeMap::new();
        // The name, as a node of the player's entity: whoever sees it gets it with the rest.
        nodes.insert(NODE_IDENTITY, (1, name.as_bytes().to_vec()));
        self.entities.insert(id, Entity { owner: id, kind: ENTITY_PLAYER, pose: None, seq: 0, nodes });
        self.players.insert(
            id,
            Player {
                addr: from,
                name: name.clone(),
                last_seen: now,
                tx: RelSend::default(),
                rx: RelRecv::default(),
                sees: HashSet::new(),
                asm: blob::Asm::default(),
                scripts: false,
                chat: false,
                said: VecDeque::new(),
                voice_channel: 0,
                voice_listens: HashSet::new(),
                voice_window: (0, 0),
                voice_muted: false,
            voice_ack_at: 0,
                license: key.map(|k| ident::license(&k)),
            },
        );
        self.say(&format!("{name} joined"));
        self.script_in.push(ScriptIn::Joined { id, name });
        self.by_addr.insert(from, id);
        self.send(from, &Msg::Welcome { id, tick_hz: self.cfg.tick_hz, server_ms: now });
    }

    /// Something to every player who sees entity `net`, but its owner.
    fn to_seers(&mut self, net: u16, item: Item) {
        for p in self.players.values_mut() {
            if p.sees.contains(&net) {
                p.tx.push(item.clone());
            }
        }
    }

    fn on_item(&mut self, id: u16, it: Item) {
        match it {
            Item::Node { net, node, version, data } => {
                let Some(e) = self.entities.get_mut(&net) else { return };
                // A player's name is the server's: it is what HELLO said.
                if e.owner != id || (node == NODE_IDENTITY && e.kind == ENTITY_PLAYER) {
                    return;
                }
                if e.nodes.get(&node).is_some_and(|(v, _)| !newer16(version, *v)) {
                    return;
                }
                e.nodes.insert(node, (version, data.clone()));
                self.to_seers(net, Item::Node { net, node, version, data });
            }
            Item::Event { net, t, event, data } => {
                if self.entities.get(&net).is_some_and(|e| e.owner == id) {
                    self.to_seers(net, Item::Event { net, t, event, data });
                }
            }
            Item::Claim { local, kind } => {
                let claimed = self.entities.values().filter(|e| e.owner == id).count() - 1;
                if kind == ENTITY_PLAYER || claimed >= MAX_CLAIMS {
                    return;
                }
                let net = self.free_id();
                self.entities.insert(net, Entity { owner: id, kind, pose: None, seq: 0, nodes: BTreeMap::new() });
                self.players.get_mut(&id).unwrap().tx.push(Item::Entity { net, owner: id, kind, local });
            }
            Item::Gone { net } => {
                if net != id && self.entities.get(&net).is_some_and(|e| e.owner == id) {
                    self.remove_entity(net);
                }
            }
            Item::Blob { kind, more, data } => {
                let Some(p) = self.players.get_mut(&id) else { return };
                let Some((kind, body)) = p.asm.push(kind, more, &data) else { return };
                match kind {
                    blob::KIND_HELLO_SCRIPTS if !p.scripts => {
                        p.scripts = true;
                        // The caller sends the replicated convars and state, then the resources
                        // (send_resources): scripts start with them in place.
                        self.script_in.push(ScriptIn::ScriptsReady { id });
                    }
                    blob::KIND_EVENT => {
                        if let Some((name, args)) = blob::read_event(&body) {
                            self.script_in.push(ScriptIn::Event { from: id, name, args });
                        }
                    }
                    blob::KIND_HELLO_CHAT if !p.chat => {
                        p.chat = true;
                        let hi = format!("Welcome to {}. T to chat.", self.cfg.name);
                        self.chat_to(id, 0, "", &hi);
                    }
                    blob::KIND_CHAT => self.on_chat(id, &body),
                    blob::KIND_STATE => {
                        if let Some((bag, key, value)) = blob::read_state(&body) {
                            self.script_in.push(ScriptIn::State { from: id, bag, key, value });
                        }
                    }
                    _ => {}
                }
            }
            Item::Entity { .. } => {}
        }
    }

    /// A chat line from player id: cleaned, rate limited, then to every player that shows chat (the
    /// sender too: that is how it sees its line went through).
    fn on_chat(&mut self, id: u16, body: &[u8]) {
        let Some(line) = blob::clean_chat(body) else { return };
        let now = self.now;
        let Some(p) = self.players.get_mut(&id) else { return };
        while p.said.front().is_some_and(|&t| now.saturating_sub(t) >= CHAT_WINDOW_MS) {
            p.said.pop_front();
        }
        if p.said.len() >= CHAT_BURST {
            self.chat_to(id, 0, "", "Slow down: wait a moment before the next line.");
            return;
        }
        p.said.push_back(now);
        let name = p.name.clone();
        self.log.push(format!("chat: {name}: {line}"));
        let body = blob::chat(id, &name, &line);
        let to: Vec<u16> = self.players.iter().filter(|(_, p)| p.chat).map(|(&i, _)| i).collect();
        for i in to {
            self.blob_to(i, blob::KIND_CHAT, &body);
        }
    }

    /// A line from the server itself (joins, leaves, the console) to every player that shows chat.
    pub fn say(&mut self, line: &str) {
        let Some(line) = blob::clean_chat(line.as_bytes()) else { return };
        let body = blob::chat(0, "", &line);
        let to: Vec<u16> = self.players.iter().filter(|(_, p)| p.chat).map(|(&i, _)| i).collect();
        for i in to {
            self.blob_to(i, blob::KIND_CHAT, &body);
        }
    }

    fn chat_to(&mut self, id: u16, from: u16, name: &str, line: &str) {
        if self.players.get(&id).is_some_and(|p| p.chat) {
            self.blob_to(id, blob::KIND_CHAT, &blob::chat(from, name, line));
        }
    }

    fn blob_to(&mut self, id: u16, kind: u8, body: &[u8]) {
        if let Some(p) = self.players.get_mut(&id) {
            for it in blob::split(kind, body) {
                p.tx.push(it);
            }
        }
    }

    fn remove_entity(&mut self, net: u16) {
        self.entities.remove(&net);
        for p in self.players.values_mut() {
            if p.sees.remove(&net) {
                p.tx.push(Item::Gone { net });
            }
        }
    }

    pub fn drop_player(&mut self, id: u16, why: &str) {
        let Some(p) = self.players.remove(&id) else { return };
        self.by_addr.remove(&p.addr);
        self.log.push(format!("leave: {} (id {id}): {why}", p.name));
        self.say(&format!("{} {}", p.name, if why == "timed out" { "lost connection" } else { "left" }));
        self.script_in.push(ScriptIn::Dropped { id, reason: why.to_string() });
        let owned: Vec<u16> = self.entities.iter().filter(|(_, e)| e.owner == id).map(|(&n, _)| n).collect();
        for net in owned {
            self.remove_entity(net);
        }
    }

    /// One tick (`Config::tick_hz`, 20 a second by default): timeouts, who sees what, snapshots, reliable items due, acks.
    pub fn step(&mut self, now: u64) {
        self.now = now;
        self.tick = self.tick.wrapping_add(1);
        let gone: Vec<u16> =
            self.players.iter().filter(|(_, p)| now.saturating_sub(p.last_seen) > TIMEOUT_MS).map(|(&id, _)| id).collect();
        for id in gone {
            self.drop_player(id, "timed out");
        }

        let (rin, rout) = (self.cfg.range_in * self.cfg.range_in, self.cfg.range_out * self.cfg.range_out);
        let ids: Vec<u16> = self.players.keys().copied().collect();
        for id in ids {
            let me = self.entities.get(&id).and_then(|e| e.pose).map(|p| p.1);
            let p = self.players.get_mut(&id).unwrap();
            let mut moved = Vec::new();
            let mut sees = HashSet::new();
            for (&net, e) in &self.entities {
                let Some((t, pose)) = e.pose else { continue };
                if e.owner == id {
                    continue;
                }
                // A player with no pose yet sees everyone; then within range, with hysteresis.
                let keep = me.is_none_or(|me| me.dist2(&pose) <= if p.sees.contains(&net) { rout } else { rin });
                if !keep {
                    continue;
                }
                sees.insert(net);
                moved.push(Moved { net, t, pose });
                if !p.sees.contains(&net) {
                    // Coming into range: the entity and everything known of it, in that order.
                    p.tx.push(Item::Entity { net, owner: e.owner, kind: e.kind, local: 0 });
                    for (&node, (version, data)) in &e.nodes {
                        p.tx.push(Item::Node { net, node, version: *version, data: data.clone() });
                    }
                }
            }
            for &net in p.sees.difference(&sees) {
                p.tx.push(Item::Gone { net });
            }
            p.sees = sees;
            let addr = p.addr;
            let mut out: Vec<Msg> = Vec::new();
            if moved.is_empty() {
                out.push(Msg::Snapshot { tick: self.tick, moved: vec![] });
            }
            for chunk in moved.chunks(PER_PACKET) {
                out.push(Msg::Snapshot { tick: self.tick, moved: chunk.to_vec() });
            }
            out.extend(p.tx.due(now, 64));
            out.extend(p.rx.take_ack());
            for m in out {
                self.send(addr, &m);
            }
        }
    }
}
