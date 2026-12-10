//! The protocol side of a client, with no socket and no game: what to send, and what is known
//! of the other entities. vimp-bot and the tests use it; client/vimp.cpp does the same in C++.

use std::collections::{BTreeMap, HashMap};

use crate::blob;
use crate::{newer16, ClockSync, Item, Moved, Msg, Pose, RelRecv, RelSend, Timeline, VERSION};

/// An entity of someone else's, as this client knows it.
#[derive(Debug, Default)]
pub struct Remote {
    pub owner: u16,
    pub kind: u8,
    /// node kind -> (version, data)
    pub nodes: BTreeMap<u8, (u16, Vec<u8>)>,
    pub timeline: Timeline,
}

/// An event from someone else: (entity, shared-clock time, kind, data).
pub type Event = (u16, u32, u8, Vec<u8>);

#[derive(Debug)]
pub struct Client {
    pub name: String,
    /// The install's key, said in HELLO (the server makes the `license:` identifier of it).
    pub key: Option<String>,
    pub id: Option<u16>,
    pub refused: Option<String>,
    pub clock: ClockSync,
    tx: RelSend,
    rx: RelRecv,
    pub remotes: BTreeMap<u16, Remote>,
    /// My entities other than my player: my number for it -> its network id.
    pub mine: BTreeMap<u16, u16>,
    /// Events received, for the caller to take.
    pub events: Vec<Event>,
    /// Whole blobs from the server (kind, body), for the caller to take.
    pub blobs: Vec<(u8, Vec<u8>)>,
    asm: blob::Asm,
    my_nodes: HashMap<(u16, u8), (u16, Vec<u8>)>,
    last_hello: Option<u64>,
    last_ping: Option<u64>,
    pings: u32,
    move_seq: u32,
    out: Vec<Vec<u8>>,
}

impl Client {
    pub fn new(name: &str) -> Client {
        Client {
            name: name.to_string(),
            id: None,
            refused: None,
            clock: ClockSync::default(),
            tx: RelSend::default(),
            rx: RelRecv::default(),
            remotes: BTreeMap::new(),
            mine: BTreeMap::new(),
            events: Vec::new(),
            blobs: Vec::new(),
            asm: blob::Asm::default(),
            my_nodes: HashMap::new(),
            last_hello: None,
            key: None,
            last_ping: None,
            pings: 0,
            move_seq: 0,
            out: Vec::new(),
        }
    }

    pub fn on_datagram(&mut self, b: &[u8], now: u64) {
        let Some(m) = Msg::decode(b) else { return };
        match m {
            Msg::Welcome { id, server_ms, .. } if self.id.is_none() => {
                self.id = Some(id);
                if self.clock.offset.is_none() {
                    self.clock.offset = Some(server_ms as i64 - now as i64);
                }
                // Everything already set goes again: the server is new to us.
                let nodes: Vec<_> = self.my_nodes.iter().map(|(k, v)| (*k, v.clone())).collect();
                for ((net, node), (version, data)) in nodes {
                    self.tx.push(Item::Node { net, node, version, data });
                }
            }
            Msg::Refuse { reason } => self.refused = Some(reason),
            Msg::Pong { t, server_ms } => self.clock.on_pong(t, server_ms, now),
            Msg::Snapshot { moved, .. } => {
                for Moved { net, t, pose } in moved {
                    if let Some(r) = self.remotes.get_mut(&net) {
                        r.timeline.push(t, pose);
                    }
                }
            }
            Msg::Ack { upto, mask } => self.tx.on_ack(upto, mask),
            Msg::Rel { seq, item } => {
                for it in self.rx.on_rel(seq, item) {
                    self.on_item(it);
                }
            }
            _ => {}
        }
    }

    fn on_item(&mut self, it: Item) {
        match it {
            Item::Entity { net, owner, kind, local } => {
                if Some(owner) == self.id && local != 0 {
                    self.mine.insert(local, net);
                    return;
                }
                let r = self.remotes.entry(net).or_default();
                r.owner = owner;
                r.kind = kind;
            }
            Item::Gone { net } => {
                self.remotes.remove(&net);
            }
            Item::Node { net, node, version, data } => {
                let r = self.remotes.entry(net).or_default();
                let take = r.nodes.get(&node).is_none_or(|(v, _)| newer16(version, *v));
                if take {
                    r.nodes.insert(node, (version, data));
                }
            }
            Item::Event { net, t, event, data } => self.events.push((net, t, event, data)),
            Item::Blob { kind, more, data } => {
                if let Some(b) = self.asm.push(kind, more, &data) {
                    self.blobs.push(b);
                }
            }
            Item::Claim { .. } => {}
        }
    }

    /// The shared clock now, once known.
    pub fn server_now(&self, now: u64) -> Option<u32> {
        self.clock.server_now(now)
    }

    /// My pose (or that of an entity of mine), stamped with the shared clock.
    pub fn send_move(&mut self, net: u16, pose: Pose, now: u64) {
        let (Some(_), Some(t)) = (self.id, self.server_now(now)) else { return };
        self.move_seq = self.move_seq.wrapping_add(1);
        self.out.push(Msg::Move { net, seq: self.move_seq, t, pose }.encode());
    }

    /// A state node of mine: sent (reliably) only when it changes, and again after a rejoin.
    pub fn set_node(&mut self, net: u16, node: u8, data: Vec<u8>) {
        let e = self.my_nodes.entry((net, node)).or_insert((0, Vec::new()));
        if e.0 != 0 && e.1 == data {
            return;
        }
        e.0 = e.0.wrapping_add(1).max(1);
        e.1 = data.clone();
        let version = e.0;
        if self.id.is_some() {
            self.tx.push(Item::Node { net, node, version, data });
        }
    }

    pub fn event(&mut self, net: u16, event: u8, data: Vec<u8>, now: u64) {
        let (Some(_), Some(t)) = (self.id, self.server_now(now)) else { return };
        self.tx.push(Item::Event { net, t, event, data });
    }

    /// A blob to the server (HELLO_SCRIPTS, a script event), reliably and in order.
    pub fn send_blob(&mut self, kind: u8, body: &[u8]) {
        for it in blob::split(kind, body) {
            self.tx.push(it);
        }
    }

    pub fn claim(&mut self, local: u16, kind: u8) {
        self.tx.push(Item::Claim { local, kind });
    }

    pub fn release(&mut self, local: u16) {
        if let Some(net) = self.mine.remove(&local) {
            self.tx.push(Item::Gone { net });
        }
    }

    /// Call often (every frame or tick): HELLO until welcomed, PINGs (4 quick ones, then one a
    /// second), reliable items due, the ACK. Returns the datagrams to send.
    pub fn tick(&mut self, now: u64) -> Vec<Vec<u8>> {
        if self.id.is_none() {
            if self.refused.is_none() && self.last_hello.is_none_or(|t| now.saturating_sub(t) >= 1000) {
                self.out.push(match &self.key {
                    Some(k) => Msg::hello_with_key(&self.name, k),
                    None => Msg::Hello { version: VERSION, name: self.name.clone() }.encode(),
                });
                self.last_hello = Some(now);
            }
        } else {
            let every = if self.pings < 4 { 250 } else { 1000 };
            if self.last_ping.is_none_or(|t| now.saturating_sub(t) >= every) {
                self.out.push(Msg::Ping { t: now }.encode());
                self.last_ping = Some(now);
                self.pings += 1;
            }
            for m in self.tx.due(now, 32) {
                self.out.push(m.encode());
            }
        }
        if let Some(a) = self.rx.take_ack() {
            self.out.push(a.encode());
        }
        std::mem::take(&mut self.out)
    }

    pub fn bye(&mut self) -> Vec<u8> {
        Msg::Bye.encode()
    }

    pub fn unacked(&self) -> usize {
        self.tx.unacked()
    }
}
