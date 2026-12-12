//! Where a remote entity is, on the shared clock: the reference for the client's playback
//! (client/vimp.cpp does the same in C++), and what the tests measure.

use std::collections::VecDeque;

use crate::{tdiff, Pose};

/// The poses of one entity by the shared-clock time they were taken. A receiver plays them a
/// fixed delay behind the clock: between two samples it interpolates; past the last one it
/// carries it forward by its velocity, for at most `max_extrapolate_ms`.
#[derive(Debug, Clone)]
pub struct Timeline {
    samples: VecDeque<(u32, Pose)>,
    pub max_extrapolate_ms: u32,
    cap: usize,
}

impl Default for Timeline {
    fn default() -> Self {
        Timeline { samples: VecDeque::new(), max_extrapolate_ms: 250, cap: 64 }
    }
}

impl Timeline {
    /// Adds a pose taken at `t`, in time order whatever order it arrived in; a repeat is ignored.
    pub fn push(&mut self, t: u32, p: Pose) {
        let i = self.samples.partition_point(|(s, _)| tdiff(*s, t) < 0);
        if self.samples.get(i).is_some_and(|(s, _)| *s == t) {
            return;
        }
        // Older than everything kept and the buffer is full: of no use.
        if i == 0 && self.samples.len() >= self.cap {
            return;
        }
        self.samples.insert(i, (t, p));
        while self.samples.len() > self.cap {
            self.samples.pop_front();
        }
    }

    pub fn len(&self) -> usize {
        self.samples.len()
    }

    pub fn is_empty(&self) -> bool {
        self.samples.is_empty()
    }

    pub fn last_t(&self) -> Option<u32> {
        self.samples.back().map(|s| s.0)
    }

    /// The `i`-th pose kept, oldest first, with its time.
    pub fn nth(&self, i: usize) -> Option<(u32, Pose)> {
        self.samples.get(i).copied()
    }

    /// The pose at shared-clock time `t`.
    pub fn at(&self, t: u32) -> Option<Pose> {
        let (first_t, first) = *self.samples.front()?;
        let (last_t, last) = *self.samples.back()?;
        if tdiff(t, last_t) >= 0 {
            let dt = (tdiff(t, last_t) as u32).min(self.max_extrapolate_ms) as f32 / 1000.0;
            let mut out = last;
            for k in 0..3 {
                out.pos[k] += last.vel[k] * dt;
            }
            return Some(out);
        }
        if tdiff(t, first_t) <= 0 {
            return Some(first);
        }
        let i = self.samples.partition_point(|(s, _)| tdiff(*s, t) <= 0);
        let (ta, a) = self.samples[i - 1];
        let (tb, b) = self.samples[i];
        let f = tdiff(t, ta) as f32 / tdiff(tb, ta).max(1) as f32;
        let mut out = b;
        for k in 0..3 {
            out.pos[k] = a.pos[k] + (b.pos[k] - a.pos[k]) * f;
            out.vel[k] = a.vel[k] + (b.vel[k] - a.vel[k]) * f;
        }
        let d = (b.heading - a.heading + 540.0).rem_euclid(360.0) - 180.0;
        out.heading = (a.heading + d * f).rem_euclid(360.0);
        for k in 0..2 {
            out.rot[k] = a.rot[k] + (b.rot[k] - a.rot[k]) * f;
        }
        // A state (jumping, in a car) shows from the sample that has it.
        out.flags = if f < 0.5 { a.flags } else { b.flags };
        Some(out)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn at_x(x: f32, vx: f32) -> Pose {
        Pose { pos: [x, 0.0, 0.0], vel: [vx, 0.0, 0.0], ..Pose::default() }
    }

    #[test]
    fn interpolates_in_time_order_whatever_the_arrival_order() {
        let mut tl = Timeline::default();
        tl.push(100, at_x(1.0, 0.0));
        tl.push(0, at_x(0.0, 0.0));
        tl.push(100, at_x(9.0, 0.0)); // a repeat
        assert_eq!(tl.len(), 2);
        assert!((tl.at(50).unwrap().pos[0] - 0.5).abs() < 1e-5);
        assert_eq!(tl.at(0).unwrap().pos[0], 0.0);
    }

    #[test]
    fn extrapolates_a_little_past_the_last_sample() {
        let mut tl = Timeline::default();
        tl.push(1000, at_x(0.0, 2.0));
        assert!((tl.at(1100).unwrap().pos[0] - 0.2).abs() < 1e-5);
        assert!((tl.at(5000).unwrap().pos[0] - 0.5).abs() < 1e-5); // capped at 250 ms
    }

    #[test]
    fn heading_takes_the_short_way_round() {
        let mut tl = Timeline::default();
        tl.push(0, Pose { heading: 350.0, ..Pose::default() });
        tl.push(100, Pose { heading: 10.0, ..Pose::default() });
        let h = tl.at(50).unwrap().heading;
        assert!(h < 0.01 || h > 359.99, "{h}");
    }

    #[test]
    fn works_across_the_clock_wrap() {
        let mut tl = Timeline::default();
        tl.push(u32::MAX - 49, at_x(0.0, 0.0));
        tl.push(50, at_x(1.0, 0.0));
        assert!((tl.at(0).unwrap().pos[0] - 0.5).abs() < 0.02);
    }
}
