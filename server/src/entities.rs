//! Interest management helpers and script-visible entity summary (routing buckets, LOD).
//!
//! The server's authoritative entity list lives in [`crate::Core`]; this module holds shared
//! helpers and types scripts read through the runtime.

use std::collections::BTreeMap;

use vimp_proto::{ENTITY_PLAYER, ENTITY_VEHICLE};

pub const DEFAULT_BUCKET: i32 = 0;

/// Snapshot of one networked entity for server Lua (`GetEntityCoords`, routing buckets...).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct EntityView {
    pub net: u16,
    pub kind: u8,
    pub owner: u16,
    pub bucket: i32,
    pub pos: Option<[f32; 3]>,
}

/// Whether a snapshot tick should carry this entity's poses (LOD by distance).
///
/// Near entities update every tick; far ones skip some ticks to match FiveM-style sync delay bands.
pub fn pose_lod_skip(tick: u64, net: u16, dist_sq: f32) -> bool {
    let interval = if dist_sq <= 35.0 * 35.0 {
        1
    } else if dist_sq <= 125.0 * 125.0 {
        1
    } else if dist_sq <= 250.0 * 250.0 {
        2
    } else if dist_sq <= 500.0 * 500.0 {
        4
    } else {
        8
    };
    if interval <= 1 {
        return false;
    }
    (tick.wrapping_add(net as u64)) % interval as u64 != 0
}

pub fn entity_type_label(kind: u8) -> &'static str {
    match kind {
        ENTITY_PLAYER => "ped",
        ENTITY_VEHICLE => "vehicle",
        _ => "object",
    }
}

/// Maps `vimp_world_mode` to replicated client convars (`players_only`, `empty_world`).
pub fn world_mode_convars(mode: &str) -> (&'static str, &'static str) {
    match mode.trim().to_ascii_lowercase().as_str() {
        "local" => ("0", "0"),
        _ => ("1", "1"), // `empty` and anything else: players only, empty world sphere
    }
}

#[derive(Debug, Default)]
pub struct ScriptEntities(BTreeMap<u16, EntityView>);

impl ScriptEntities {
    pub fn replace(&mut self, rows: impl IntoIterator<Item = EntityView>) {
        self.0.clear();
        for r in rows {
            self.0.insert(r.net, r);
        }
    }

    pub fn get(&self, net: u16) -> Option<&EntityView> {
        self.0.get(&net)
    }

    pub fn nets(&self) -> impl Iterator<Item = u16> + '_ {
        self.0.keys().copied()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn lod_near_is_every_tick() {
        assert!(!pose_lod_skip(0, 1, 10.0 * 10.0));
        assert!(!pose_lod_skip(99, 5, 20.0 * 20.0));
    }

    #[test]
    fn lod_far_skips_some_ticks() {
        let d = 600.0 * 600.0;
        let mut skipped = 0;
        for t in 0..32 {
            if pose_lod_skip(t, 3, d) {
                skipped += 1;
            }
        }
        assert!(skipped >= 20, "far LOD should skip most ticks, got {skipped}/32");
    }

    #[test]
    fn world_mode_maps() {
        assert_eq!(world_mode_convars("empty"), ("1", "1"));
        assert_eq!(world_mode_convars("local"), ("0", "0"));
    }
}