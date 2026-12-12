//! How many events a client may send (TriggerServerEvent), with FiveM's limiters, defaults, convars
//! and drop messages.
//!
//! Ported from FiveM (https://github.com/citizenfx/fivem), commit 3853323:
//! code/components/citizen-server-instance/include/KeyedRateLimiter.h (the keyed token buckets), and
//! the limits of code/components/citizen-server-impl/src/packethandlers/ServerEventPacketHandler.cpp
//! and src/ServerResources.cpp (LimitEvent).
//! Copyright (c) the CitizenFX contributors. FiveM publishes these files under the GNU Library General
//! Public License, version 2; they are taken here, as its section 3 allows, under the GNU General
//! Public License, version 3 or later.
//!
//! Modified for VI:MP: written in Rust; the token bucket (folly::TokenBucket there) is VI:MP's own;
//! the cooldown mode, the key mangling of addresses and the LRU of 4000 keys are left out (a key is
//! a player here, forgotten when it leaves).

use std::collections::HashMap;
use std::hash::Hash;

/// Tokens a second and the most saved up.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Rate {
    pub rate: f64,
    pub burst: f64,
}

#[derive(Debug)]
struct Bucket {
    tokens: f64,
    /// When `tokens` was last added to, in ms.
    at: u64,
}

/// One token bucket per key, all at the same rate.
#[derive(Debug)]
pub struct KeyedRateLimiter<K> {
    rate: Rate,
    buckets: HashMap<K, Bucket>,
}

impl<K: Hash + Eq + Copy> KeyedRateLimiter<K> {
    pub fn new(rate: f64, burst: f64) -> Self {
        KeyedRateLimiter { rate: Rate { rate, burst }, buckets: HashMap::new() }
    }

    pub fn rate(&self) -> Rate {
        self.rate
    }

    /// A new rate and burst (the convars): 0.01 or less is ignored; a change starts every bucket full.
    pub fn update(&mut self, rate: f64, burst: f64) {
        if !(rate > 0.01 && burst > 0.01) || (Rate { rate, burst }) == self.rate {
            return;
        }
        self.rate = Rate { rate, burst };
        self.buckets.clear();
    }

    /// Takes `n` tokens of `key`'s bucket; false (and nothing taken) when it holds fewer.
    pub fn consume(&mut self, key: K, n: f64, now: u64) -> bool {
        let r = self.rate;
        // A bucket starts full.
        let b = self.buckets.entry(key).or_insert(Bucket { tokens: r.burst, at: now });
        b.tokens = (b.tokens + now.saturating_sub(b.at) as f64 / 1000.0 * r.rate).min(r.burst);
        b.at = now;
        if b.tokens < n {
            return false;
        }
        b.tokens -= n;
        true
    }

    pub fn forget(&mut self, key: K) {
        self.buckets.remove(&key);
    }
}

/// What to do with an event a client sent.
#[derive(Debug, Clone, PartialEq)]
pub enum Verdict {
    Take,
    /// Over its rate: this event is thrown away.
    Ignore,
    /// Far over it: the client is put out with this reason.
    Drop(String),
}

/// FiveM's three limiters of events from clients: `netEvent`, `netEventFlood` and `netEventSize`
/// (bytes of name and arguments). Each is set with `rateLimiter_<name>_rate` and `_burst`.
#[derive(Debug)]
pub struct EventLimits {
    event: KeyedRateLimiter<u16>,
    flood: KeyedRateLimiter<u16>,
    size: KeyedRateLimiter<u16>,
}

impl Default for EventLimits {
    fn default() -> Self {
        EventLimits {
            event: KeyedRateLimiter::new(50.0, 200.0),
            flood: KeyedRateLimiter::new(75.0, 300.0),
            size: KeyedRateLimiter::new(128.0 * 1024.0, 384.0 * 1024.0),
        }
    }
}

impl EventLimits {
    /// Applies a convar when it is one of the limiters'; false when it is not.
    pub fn set_convar(&mut self, name: &str, value: &str) -> bool {
        let Some((which, what)) = name.strip_prefix("rateLimiter_").and_then(|n| n.rsplit_once('_')) else { return false };
        let limiter = match which {
            "netEvent" => &mut self.event,
            "netEventFlood" => &mut self.flood,
            "netEventSize" => &mut self.size,
            _ => return false,
        };
        let Ok(v) = value.trim().parse::<f64>() else { return false };
        let now = limiter.rate();
        match what {
            "rate" => limiter.update(v, now.burst),
            "burst" => limiter.update(now.rate, v),
            _ => return false,
        }
        true
    }

    /// The event limits of one that came whole (TriggerServerEvent): its number, then its size.
    pub fn event(&mut self, from: u16, name: &str, args: usize, now: u64) -> Verdict {
        if !self.event.consume(from, 1.0, now) {
            return if self.flood.consume(from, 1.0, now) { Verdict::Ignore } else { Verdict::Drop("Reliable network event overflow.".into()) };
        }
        if !self.size.consume(from, (name.len() + args) as f64, now) {
            return Verdict::Drop(format!("Reliable network event size overflow: {name}"));
        }
        Verdict::Take
    }

    /// The limits of a latent one once it is whole: its number only (FiveM's LimitEvent).
    pub fn latent_event(&mut self, from: u16, now: u64) -> Verdict {
        if !self.event.consume(from, 1.0, now) {
            return if self.flood.consume(from, 1.0, now) { Verdict::Ignore } else { Verdict::Drop("Unreliable network event overflow.".into()) };
        }
        Verdict::Take
    }

    pub fn forget(&mut self, id: u16) {
        self.event.forget(id);
        self.flood.forget(id);
        self.size.forget(id);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_bucket_holds_its_burst_and_fills_at_its_rate() {
        let mut l = KeyedRateLimiter::new(10.0, 5.0);
        for _ in 0..5 {
            assert!(l.consume(1, 1.0, 1000));
        }
        assert!(!l.consume(1, 1.0, 1000));
        assert!(l.consume(2, 5.0, 1000), "each key its own");
        assert!(!l.consume(1, 1.0, 1099));
        assert!(l.consume(1, 1.0, 1100));
        assert!(!l.consume(1, 6.0, 60_000), "never more than the burst");
        assert!(l.consume(1, 5.0, 60_000));
        l.update(0.0, 100.0);
        assert!(!l.consume(1, 1.0, 60_000), "a rate of 0 is ignored");
        l.update(10.0, 100.0);
        assert!(l.consume(1, 100.0, 60_000));
    }

    #[test]
    fn events_over_the_rate_are_ignored_and_far_over_it_drop_the_client() {
        let mut l = EventLimits::default();
        for _ in 0..200 {
            assert_eq!(l.event(1, "a", 10, 0), Verdict::Take);
        }
        // The next 300 are thrown away (the flood bucket), then the client goes.
        for _ in 0..300 {
            assert_eq!(l.event(1, "a", 10, 0), Verdict::Ignore);
        }
        assert_eq!(l.event(1, "a", 10, 0), Verdict::Drop("Reliable network event overflow.".into()));
        assert_eq!(l.latent_event(1, 0), Verdict::Drop("Unreliable network event overflow.".into()));
        assert_eq!(l.event(2, "a", 10, 0), Verdict::Take);
        l.forget(1);
        assert_eq!(l.event(1, "a", 10, 0), Verdict::Take);
    }

    #[test]
    fn too_many_bytes_drop_the_client_and_convars_change_the_limits() {
        let mut l = EventLimits::default();
        assert_eq!(l.event(1, "big", 384 * 1024 - 3, 0), Verdict::Take);
        assert_eq!(l.event(1, "big", 1, 0), Verdict::Drop("Reliable network event size overflow: big".into()));
        assert!(l.set_convar("rateLimiter_netEventSize_burst", "1000000"));
        assert_eq!(l.event(1, "big", 900_000, 0), Verdict::Take);
        assert!(l.set_convar("rateLimiter_netEvent_burst", "1"));
        assert_eq!(l.event(3, "a", 0, 0), Verdict::Take);
        assert_eq!(l.event(3, "a", 0, 0), Verdict::Ignore);
        assert!(!l.set_convar("rateLimiter_stateBag_rate", "1"));
        assert!(!l.set_convar("sv_hostname", "x"));
    }
}
