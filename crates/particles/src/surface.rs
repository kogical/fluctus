// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Per-collider 1D snow heightfield that behaves like granular snow rather than a fluid: slopes
// hold until they are too steep and then slide, displaced snow goes somewhere instead of
// vanishing, and nothing ever smooths a resting surface.

use crate::core::{FpColliderKind, SnowcapVertex};
use crate::rng::{Rng, hash01, noise1};

/// Logical width of one heightfield cell.
const CELL_WIDTH_PX: f32 = 3.0;
/// Hard cap on cells per surface; wider ledges get wider cells.
const MAX_CELLS: usize = 1400;
/// Snow thinner than this is treated as visually empty.
pub const MIN_VISIBLE_SNOW: f32 = 0.08;

/// Rise over run at which resting snow starts to slide, and at which sliding snow stops. The gap
/// between the two is what keeps small ridges and carved edges alive.
const SLOPE_START: f32 = 1.15;
const SLOPE_STOP: f32 = 0.72;
/// Snow above the local carrying capacity packs down at this rate (1/s).
const COMPACTION: f32 = 0.09;
/// Seconds for the drift shape to wander from one random profile to the next.
const PROFILE_PERIOD: f32 = 170.0;
/// Seconds a surface keeps relaxing at the fast rate after it was disturbed.
const AGITATION: f32 = 0.9;
/// Ledge acceleration (px/s²) that static friction can hold.
const FRICTION: f32 = 2600.0;
/// Moving further than this in one tick is a jump (maximize, tile), not a drag.
const JUMP_PX: f32 = 140.0;
/// Longest a drift hangs together after its ledge is gone. It falls the whole time.
const CRUMBLE_SECONDS: f32 = 0.38;
/// Speed (px/s) a drift starts falling at, so it never seems to hover.
const DROP_SPEED: f32 = 85.0;
/// Loose snow is light: it speeds up gently (px/s²) and soon reaches its `terminal_speed`.
pub const GRAVITY: f32 = 420.0;

pub const MAX_CLUMPS: usize = 900;
pub const MAX_POWDER: usize = 512;

/// A lump of snow falling under gravity. `mass` is in cell-pixels and is deposited where it lands.
#[derive(Debug, Clone, Copy)]
pub struct Clump {
    pub x: f32,
    pub y: f32,
    pub vx: f32,
    pub vy: f32,
    pub radius: f32,
    pub mass: f32,
    pub rotation: f32,
    pub spin: f32,
    pub seed: f32,
}

/// Fine snow dust that drifts with the air and fades out.
#[derive(Debug, Clone, Copy)]
pub struct Powder {
    pub x: f32,
    pub y: f32,
    pub vx: f32,
    pub vy: f32,
    pub radius: f32,
    pub growth: f32,
    pub alpha: f32,
    pub life: f32,
    pub max_life: f32,
    pub seed: f32,
    pub background: bool,
}

impl Clump {
    /// Speed at which air drag balances gravity: a bit faster than the falling flakes, and
    /// different for every lump because some are fluffier than others.
    #[inline]
    pub fn terminal_speed(&self) -> f32 {
        (60.0 + 24.0 * self.radius) * (0.55 + 0.9 * self.seed)
    }
}

/// A snowflake shaken out of a drift, to join the falling ones.
#[derive(Debug, Clone, Copy)]
pub struct Loose {
    pub pos: [f32; 2],
    pub vel: [f32; 2],
}

/// Particles thrown off surfaces, bounded so a burst can never grow the pools.
#[derive(Debug)]
pub struct Debris {
    pub clumps: Vec<Clump>,
    pub powder: Vec<Powder>,
    pub flakes: Vec<Loose>,
}

impl Default for Debris {
    fn default() -> Self {
        Self {
            clumps: Vec::with_capacity(MAX_CLUMPS),
            powder: Vec::with_capacity(MAX_POWDER),
            flakes: Vec::new(),
        }
    }
}

impl Debris {
    pub fn clump(&mut self, rng: &mut Rng, pos: [f32; 2], vel: [f32; 2], mass: f32) {
        if self.clumps.len() >= MAX_CLUMPS || mass <= 0.05 {
            return;
        }
        self.clumps.push(Clump {
            x: pos[0],
            y: pos[1],
            vx: vel[0],
            vy: vel[1],
            radius: (mass * 1.15).sqrt().clamp(0.9, 5.2),
            mass,
            rotation: rng.range(0.0, std::f32::consts::TAU),
            spin: rng.range(-3.0, 3.0),
            seed: rng.f32(),
        });
    }

    pub fn puff(&mut self, rng: &mut Rng, pos: [f32; 2], vel: [f32; 2], strength: f32) {
        if self.powder.len() >= MAX_POWDER {
            return;
        }
        let life = rng.range(0.45, 1.0);
        self.powder.push(Powder {
            x: pos[0],
            y: pos[1],
            vx: vel[0],
            vy: vel[1],
            radius: rng.range(2.0, 4.2),
            growth: rng.range(5.0, 11.0),
            alpha: 0.34 * strength,
            life,
            max_life: life,
            seed: rng.f32(),
            background: false,
        });
    }
}

/// Where a surface sits this frame.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Ledge {
    pub x0: f32,
    pub width: f32,
    pub y: f32,
    /// Full un-inset collider bounds and top corner radius, for the curved shoulders.
    pub rect_x: f32,
    pub rect_width: f32,
    pub rect_height: f32,
    pub corner_radius: f32,
}

/// The cursor's path during one tick.
#[derive(Debug, Clone, Copy)]
pub struct Stroke {
    pub from: [f32; 2],
    pub to: [f32; 2],
    pub velocity: [f32; 2],
    pub radius: f32,
}

/// A slab of an overfull drift that is currently sliding off.
#[derive(Debug, Clone, Copy)]
struct Slough {
    center: f32,
    half_width: f32,
    /// Fraction of the local height removed per second at the center.
    rate: f32,
    skew: f32,
    remaining: f32,
}

/// Accumulated snow on a single collider (window, panel, desktop plasmoid, or screen bottom).
#[derive(Debug, Clone)]
pub struct ColliderSurface {
    pub id: u64,
    pub kind: FpColliderKind,
    pub ledge: Ledge,
    pub cells: Vec<f32>,
    /// How much snow each column can carry before it starts to pack down.
    capacity: Vec<f32>,
    sliding: Vec<bool>,
    cell_width: f32,
    pub total_mass: f32,
    capacity_mass: f32,
    pub seen_this_frame: bool,
    /// Some part of the ledge is visible, so it needs simulating and drawing.
    pub exposed: bool,
    /// The ledge lies on a covered output; its snow waits there untouched.
    pub frozen: bool,
    /// Snow keeps creeping outward here and pours off both sides.
    pub slippery: bool,

    noise_seed: u32,
    profile_time: f32,
    profile_age: f32,
    agitation: f32,
    relax_debt: f32,
    slough: Option<Slough>,

    tick_pos: [f32; 2],
    velocity: [f32; 2],
    slip: f32,
    slip_px: f32,
    /// World x of the first cell's left edge: at most one cell left of the ledge, so snow stays
    /// exactly where it is while an edge moves by fractions of a cell.
    origin: f32,
    /// Cells added or removed on the left so far; keeps noise attached to the snow.
    first_cell: i32,
    /// Resizing since the last tick (px), and whether a panel has grown under the pointer.
    stretch: f32,
    /// It is magnified right now, so nothing lands on it.
    pub magnified: bool,
    /// Seconds since the ledge disappeared, for snow that is falling apart in mid-air.
    crumble: f32,
    /// How far that snow has fallen on average (px).
    dropped: f32,
    airborne: f32,
    spill: [f32; 2],
}

impl ColliderSurface {
    pub fn new(id: u64, kind: FpColliderKind, ledge: Ledge) -> Self {
        let noise_seed = (id ^ (id >> 32)) as u32;
        let mut surface = Self {
            id,
            kind,
            ledge,
            cells: Vec::new(),
            capacity: Vec::new(),
            sliding: Vec::new(),
            cell_width: cell_width_for(ledge.width),
            total_mass: 0.0,
            capacity_mass: 0.0,
            seen_this_frame: true,
            exposed: true,
            frozen: false,
            slippery: false,
            noise_seed,
            profile_time: hash01(7, noise_seed) * PROFILE_PERIOD,
            profile_age: f32::INFINITY,
            agitation: 0.0,
            relax_debt: 0.0,
            slough: None,
            tick_pos: [ledge.x0, ledge.y],
            velocity: [0.0; 2],
            slip: 0.0,
            slip_px: 0.0,
            origin: ledge.x0,
            first_cell: 0,
            stretch: 0.0,
            magnified: false,
            crumble: 0.0,
            dropped: 0.0,
            airborne: 0.0,
            spill: [0.0; 2],
        };
        surface.resize_cells(cell_count(ledge.width, surface.cell_width));
        surface
    }

    fn resize_cells(&mut self, count: usize) {
        self.cells.resize(count, 0.0);
        self.capacity.resize(count, 0.0);
        self.sliding.resize(count, false);
        self.profile_age = f32::INFINITY;
        self.recompute_mass();
    }

    /// Exact logical Y of the rounded-rectangle top contour at `world_x`.
    #[inline]
    pub fn baseline_y_at(&self, world_x: f32) -> f32 {
        let mut y = self.ledge.y;
        if self.dropped > 0.0 {
            // A falling drift sags and tears unevenly.
            y += self.dropped * (0.35 + 1.3 * noise1(world_x / 60.0, self.noise_seed ^ 0xD40));
        }
        let Some((dx, r)) = self.shoulder(world_x) else {
            return y;
        };
        let clamped = dx.min(r * 0.96);
        y + r - (r * r - clamped * clamped).max(0.0).sqrt()
    }

    /// Share of snow that clings at `world_x`: `1` on the flat, `0` where the corner gets steep.
    #[inline]
    pub fn corner_capacity_at(&self, world_x: f32) -> f32 {
        let Some((dx, r)) = self.shoulder(world_x) else {
            return 1.0;
        };
        let t = (dx / (r * 0.78)).clamp(0.0, 1.0);
        (1.0 - t * t).powf(1.35)
    }

    /// Distance into a rounded corner and its radius, or `None` on the flat part.
    #[inline]
    fn shoulder(&self, world_x: f32) -> Option<(f32, f32)> {
        let l = &self.ledge;
        if self.kind == FpColliderKind::ScreenBottom || l.corner_radius <= 0.5 {
            return None;
        }
        let r = l.corner_radius.min(l.rect_width * 0.45);
        let dx = (l.rect_x + r - world_x).max(world_x - (l.rect_x + l.rect_width - r));
        (dx > 0.0).then_some((dx, r))
    }

    #[inline]
    pub fn cell_width(&self) -> f32 {
        self.cell_width
    }

    #[inline]
    fn cell_x(&self, i: usize) -> f32 {
        self.origin + (i as f32 + 0.5) * self.cell_width
    }

    #[inline]
    pub fn height_at(&self, world_x: f32) -> f32 {
        let i = ((world_x - self.origin) / self.cell_width).max(0.0) as usize;
        self.cells.get(i).copied().unwrap_or(0.0)
    }

    /// Whether moving to `ledge` pulls it out from under the snow (maximize, tile).
    pub fn jumps_to(&self, ledge: &Ledge) -> bool {
        !self.frozen && (ledge.x0 - self.ledge.x0).abs() + (ledge.y - self.ledge.y).abs() > JUMP_PX
    }

    /// Follows the collider. Moving carries the snow along; resizing keeps it in place on screen
    /// and lets whatever no longer has a ledge under it fall.
    pub fn set_ledge(&mut self, ledge: Ledge, rng: &mut Rng, out: &mut Debris) {
        self.seen_this_frame = true;
        let old = self.ledge;
        if ledge == old {
            return;
        }
        let jumped = self.jumps_to(&ledge);
        if jumped {
            self.tick_pos = [ledge.x0, ledge.y];
            self.velocity = [0.0; 2];
            self.slip = 0.0;
        }
        self.ledge = ledge;

        let width_change = ledge.width - old.width;
        if width_change.abs() <= 0.01 {
            self.origin += ledge.x0 - old.x0;
            if ledge.corner_radius != old.corner_radius {
                self.profile_age = f32::INFINITY;
            }
            return;
        }

        self.profile_age = f32::INFINITY;
        let cell_width = cell_width_for(ledge.width);
        if jumped || cell_width != self.cell_width {
            self.cell_width = cell_width;
            self.origin = ledge.x0;
            self.resample(cell_count(ledge.width, cell_width));
            return;
        }

        self.stretch += width_change.abs();
        // The snow itself doesn't move, so a moving left edge must not count as speed.
        self.tick_pos[0] += ledge.x0 - old.x0;
        let shift = ((ledge.x0 - self.origin) / cell_width).floor() as i32;
        self.origin += shift as f32 * cell_width;
        self.first_cell = self.first_cell.wrapping_add(shift);
        let count = cell_count(ledge.x0 + ledge.width - self.origin, cell_width);
        // Make room before shifting right, so nothing is pushed off the far end.
        let room = count.max(self.cells.len()).max(
            self.cells
                .len()
                .saturating_add(usize::try_from(-shift).unwrap_or(0))
                .min(MAX_CELLS * 2),
        );
        self.resize_cells(room);
        self.shift_cells(-(shift as isize), rng, out);
        if count < self.cells.len() {
            self.spill[1] += self.cells[count..].iter().sum::<f32>();
            self.resize_cells(count);
        }
        self.flush_spill(rng, out);
    }

    fn resample(&mut self, count: usize) {
        let old = std::mem::take(&mut self.cells);
        let last = old.len().saturating_sub(1);
        let step = last as f32 / count.saturating_sub(1).max(1) as f32;
        self.cells = (0..count)
            .map(|i| {
                let s = i as f32 * step;
                let k = (s as usize).min(last);
                let f = s - k as f32;
                old[k] * (1.0 - f) + old[(k + 1).min(last)] * f
            })
            .collect();
        self.resize_cells(count);
    }

    /// Moves the snow along the ledge by whole cells; what passes an end spills off it.
    fn shift_cells(&mut self, shift: isize, rng: &mut Rng, out: &mut Debris) {
        let len = self.cells.len();
        let n = shift.unsigned_abs().min(len);
        if n == 0 {
            return;
        }
        if shift > 0 {
            self.spill[1] += self.cells[len - n..].iter().sum::<f32>();
            self.cells.copy_within(..len - n, n);
            self.cells[..n].fill(0.0);
        } else {
            self.spill[0] += self.cells[..n].iter().sum::<f32>();
            self.cells.copy_within(n.., 0);
            self.cells[len - n..].fill(0.0);
        }
        self.agitation = AGITATION;
        self.flush_spill(rng, out);
        self.recompute_mass();
    }

    /// Adds a landed flake or clump as a small uneven heap.
    pub fn deposit(&mut self, world_x: f32, mass: f32, radius: f32, rng: &mut Rng) {
        let len = self.cells.len() as isize;
        let center = (world_x - self.origin) / self.cell_width;
        let reach = (0.8 + radius * 0.42) * rng.range(0.8, 1.25);
        let first = (center - reach).floor() as isize;
        let last = (center + reach).ceil() as isize;
        let mut weights = [0.0_f32; 12];
        let mut sum = 0.0;
        for (w, i) in weights.iter_mut().zip(first..=last) {
            let u = (i as f32 + 0.5 - center) / (reach + 0.5);
            *w = (1.0 - u * u).max(0.0) * rng.range(0.6, 1.4);
            sum += *w;
        }
        if sum <= 1e-4 {
            return;
        }
        for (w, i) in weights.iter().zip(first..=last) {
            if i >= 0 && i < len {
                let add = mass * w / sum;
                self.cells[i as usize] += add;
                self.total_mass += add;
            }
        }
    }

    /// Reacts to how the ledge moved since the last tick: snow slides when a window is yanked
    /// sideways, lofts when it drops away, and blows off at speed. Gentle drags keep all of it.
    pub fn ride(&mut self, dt: f32, rng: &mut Rng, out: &mut Debris) {
        let pos = [self.ledge.x0, self.ledge.y];
        let blend = 1.0 - (-dt / 0.045).exp();
        let mut accel = [0.0_f32; 2];
        for axis in 0..2 {
            let raw = (pos[axis] - self.tick_pos[axis]) / dt;
            let step = (raw - self.velocity[axis]) * blend;
            self.velocity[axis] += step;
            accel[axis] = step / dt;
        }
        self.tick_pos = pos;
        if self.total_mass < 0.5 {
            self.slip = 0.0;
            return;
        }

        // Coulomb friction between the snow and its ledge.
        if self.slip != 0.0 || accel[0].abs() > FRICTION {
            let pushed = self.slip - accel[0] * dt;
            self.slip = pushed.signum() * (pushed.abs() - FRICTION * dt).clamp(0.0, 520.0);
            self.slip_px += self.slip * dt;
            let cells = (self.slip_px / self.cell_width) as isize;
            if cells != 0 {
                self.slip_px -= cells as f32 * self.cell_width;
                self.shift_cells(cells, rng, out);
            }
        }

        let speed = self.velocity[0].hypot(self.velocity[1]);
        let blown = ((speed - 750.0) / 1400.0).clamp(0.0, 1.0) * 1.3;
        let lofted = ((accel[1].abs() - 4200.0) / 12_000.0).clamp(0.0, 1.0) * 4.0;
        let share = (blown + lofted) * dt;
        if share > 0.0 {
            let carried = [self.velocity[0] * 0.35, self.velocity[1] * 0.35 - 20.0];
            self.release(share, carried, rng, out);
        }
    }

    /// Lets slopes slide, overfull drifts pack down or break off, and snow melt.
    /// Resting snow only needs this a few times a second.
    pub fn relax(
        &mut self,
        dt: f32,
        max_height: f32,
        melt_rate: f32,
        rng: &mut Rng,
        out: &mut Debris,
    ) -> bool {
        self.agitation = (self.agitation - dt).max(0.0);
        self.relax_debt += dt;
        let busy = self.agitation > 0.0 || self.slough.is_some() || melt_rate > 1.0;
        if self.relax_debt < if busy { 1.0 / 60.0 } else { 1.0 / 12.0 } - 1e-4 {
            return false;
        }
        let dt = std::mem::take(&mut self.relax_debt).min(0.1);
        self.profile_time += dt;
        self.profile_age += dt;
        if self.profile_age > 1.5 {
            self.rebuild_capacity(max_height);
        }
        if self.total_mass <= 0.001 {
            return false;
        }

        self.slide(rng.chance(0.5));
        self.step_slough(dt, rng, out);

        let melt = melt_rate * dt;
        let pack = 1.0 - (-COMPACTION * dt).exp();
        let ceiling = max_height * 2.2;
        for (h, &cap) in self.cells.iter_mut().zip(&self.capacity) {
            let over = (*h - cap).max(0.0);
            *h = (*h - over * pack - melt).clamp(0.0, ceiling);
        }
        self.recompute_mass();
        self.flush_spill(rng, out);
        true
    }

    /// One avalanche sweep. Pairs steeper than `SLOPE_START` begin to slide and keep sliding
    /// until they are below `SLOPE_STOP`; everything else is left exactly as it is.
    fn slide(&mut self, forward: bool) {
        let len = self.cells.len();
        let stop = SLOPE_STOP * self.cell_width;
        for n in 0..len - 1 {
            let i = if forward { n } else { len - 2 - n };
            let diff = self.cells[i] - self.cells[i + 1];
            // Uneven grip: no two spots let go at the same angle.
            let grip = 0.82 + 0.4 * hash01(i as i32, self.noise_seed ^ 0x51DE);
            let limit = if self.sliding[i] {
                stop
            } else {
                SLOPE_START * grip * self.cell_width
            };
            let steep = diff.abs() > limit;
            self.sliding[i] = steep;
            if steep {
                let moved = (diff.abs() - stop) * 0.3 * diff.signum();
                self.cells[i] -= moved;
                self.cells[i + 1] += moved;
            }
        }
        if self.kind != FpColliderKind::ScreenBottom {
            let limit = SLOPE_START * self.cell_width;
            for (side, i) in [(0, 0), (1, len - 1)] {
                let over = (self.cells[i] - limit).max(0.0) * 0.3;
                self.cells[i] -= over;
                self.spill[side] += over;
            }
        }
    }

    /// Overfull drifts now and then lose a slab, so a full ledge keeps changing shape.
    fn step_slough(&mut self, dt: f32, rng: &mut Rng, out: &mut Debris) {
        if self.kind == FpColliderKind::ScreenBottom || self.slippery {
            return;
        }
        let Some(mut s) = self.slough else {
            let fill = self.total_mass / self.capacity_mass.max(1.0);
            let per_second = (fill - 0.72).max(0.0) * 0.2 * (self.ledge.width / 700.0).min(2.0);
            if rng.chance(per_second * dt) {
                let i = rng.range(0.0, self.cells.len() as f32) as usize;
                if self.cells[i] > self.capacity[i] * 0.8 && self.cells[i] > 4.0 {
                    self.slough = Some(Slough {
                        center: i as f32,
                        half_width: rng.range(16.0, 52.0) / self.cell_width,
                        rate: rng.range(1.6, 3.4),
                        skew: rng.range(0.55, 1.8),
                        remaining: rng.range(0.35, 0.6),
                    });
                }
            }
            return;
        };
        let first = (s.center - s.half_width * s.skew).max(0.0) as usize;
        let last = ((s.center + s.half_width) as usize).min(self.cells.len() - 1);
        for i in first..=last {
            let off = i as f32 - s.center;
            let reach = if off < 0.0 {
                s.half_width * s.skew
            } else {
                s.half_width
            };
            let u = off / reach;
            let bite = (1.0 - u * u).max(0.0).sqrt() * (0.7 + 0.6 * hash01(i as i32, 0xB17E));
            let removed = self.cells[i] * (s.rate * bite * dt).min(0.9);
            self.cells[i] -= removed;
            let at = [
                self.cell_x(i),
                self.baseline_y_at(self.cell_x(i)) - self.cells[i],
            ];
            self.shake_loose(removed, at, [0.0, -8.0], 5.0, rng, out);
        }
        s.remaining -= dt;
        self.agitation = AGITATION;
        self.slough = (s.remaining > 0.0).then_some(s);
    }

    /// Plows snow along the cursor's path. The effect depends on the distance swept, never on
    /// time, so resting the pointer on a drift does nothing.
    pub fn brush(
        &mut self,
        stroke: &Stroke,
        visible: impl Fn(f32) -> bool,
        max_height: f32,
        rng: &mut Rng,
        out: &mut Debris,
    ) -> bool {
        let Stroke {
            from,
            to,
            velocity,
            radius,
        } = *stroke;
        let travel = [to[0] - from[0], to[1] - from[1]];
        let distance = travel[0].hypot(travel[1]);
        let l = self.ledge;
        let left = from[0].min(to[0]) - radius;
        let right = from[0].max(to[0]) + radius;
        if distance < 0.2
            || self.total_mass < 0.1
            || right < l.x0
            || left > l.x0 + l.width
            || from[1].min(to[1]) > l.y + l.corner_radius + 4.0
            || from[1].max(to[1]) < l.y - max_height * 2.2 - radius
        {
            return false;
        }

        let cw = self.cell_width;
        let len = self.cells.len();
        let strength = 1.0 - (-distance / (radius * 0.55)).exp();
        let speed = velocity[0].hypot(velocity[1]);
        let fast = ((speed - 260.0) / 1200.0).clamp(0.0, 1.0);
        let airborne_share = 0.10 + 0.5 * fast;
        let first = ((left - self.origin) / cw).max(0.0) as usize;
        let last = (((right - self.origin) / cw).max(0.0) as usize).min(len - 1);
        let throw = [
            (velocity[0] * 0.32).clamp(-330.0, 330.0),
            (velocity[1] * 0.22).clamp(-240.0, 60.0) - 30.0 - 95.0 * fast,
        ];

        let mut plowed = 0.0;
        for i in first..=last {
            let h = self.cells[i];
            let cx = self.cell_x(i);
            if h < MIN_VISIBLE_SNOW || !visible(cx) {
                continue;
            }
            let t = if travel[0].abs() > 0.5 {
                ((cx - from[0]) / travel[0]).clamp(0.0, 1.0)
            } else {
                1.0
            };
            let u = (cx - from[0] - travel[0] * t) / radius;
            let base = self.baseline_y_at(cx);
            let tip = from[1] + travel[1] * t;
            if u.abs() >= 1.0 || tip > base + 3.0 {
                continue;
            }
            let bottom = tip + radius * 0.7 * (1.0 - u * u).sqrt();
            let excess = (h - (base - bottom).max(0.0)) * strength;
            if excess <= 0.02 {
                continue;
            }
            self.cells[i] = h - excess;
            let thrown = excess * airborne_share;
            plowed += excess - thrown;
            self.shake_loose(thrown, [cx, base - h], throw, 40.0 + 60.0 * fast, rng, out);
        }
        if plowed <= 0.0 {
            return false;
        }

        // Pile the plowed snow up ahead of the cursor, or on both sides of a vertical poke.
        let ahead = travel[0] / distance;
        let shares = if ahead.abs() < 0.35 {
            [0.5, 0.5]
        } else if ahead < 0.0 {
            [0.92, 0.08]
        } else {
            [0.08, 0.92]
        };
        let ceiling = max_height * 2.2;
        for (side, share) in shares.into_iter().enumerate() {
            let dir = if side == 0 { -1.0 } else { 1.0 };
            for (step, weight) in [0.3, 0.27, 0.2, 0.14, 0.09].into_iter().enumerate() {
                let x = to[0] + dir * (radius * 0.85 + step as f32 * cw);
                let mass = plowed * share * weight;
                let cell = ((x - self.origin) / cw).floor();
                if cell < 0.0 {
                    self.spill[0] += mass;
                } else if cell as usize >= len {
                    self.spill[1] += mass;
                } else {
                    let h = &mut self.cells[cell as usize];
                    *h += mass;
                    let over = (*h - ceiling).max(0.0);
                    *h -= over;
                    let at = [x, l.y - ceiling];
                    self.shake_loose(over, at, throw, 40.0, rng, out);
                }
            }
        }
        self.agitation = AGITATION;
        self.flush_spill(rng, out);
        self.recompute_mass();
        true
    }

    /// Takes `share` of the snow off this ledge as a drift of its own that is about to
    /// `fall_apart`.
    pub fn shed(&mut self, share: f32, rng: &mut Rng) -> Self {
        let mut falling = self.clone();
        for (kept, lost) in self.cells.iter_mut().zip(&mut falling.cells) {
            *lost *= share;
            *kept -= *lost;
        }
        self.recompute_mass();
        falling.recompute_mass();
        falling.noise_seed = rng.next_u32();
        falling.crumble = 0.0;
        falling
    }

    /// Crumbles a drift that lost its ledge. Neighbouring snow lets go together but the drift as a
    /// whole doesn't, and lumps of all sizes fall at their own speed, so it never drops as one
    /// line. Returns `false` when nothing is left.
    pub fn fall_apart(&mut self, dt: f32, rng: &mut Rng, out: &mut Debris) -> bool {
        self.crumble += dt;
        let progress = self.crumble / CRUMBLE_SECONDS;
        let speed = DROP_SPEED + GRAVITY * self.crumble;
        self.dropped += speed * dt;
        for i in 0..self.cells.len() {
            let h = self.cells[i];
            if h <= 0.0 {
                continue;
            }
            let x = self.cell_x(i);
            let slab = noise1(x / 130.0, self.noise_seed);
            let hold = (1.3 * slab - 0.35
                + 0.4 * noise1(x / 24.0, self.noise_seed ^ 0x77)
                + 0.15 * hash01(i as i32, self.noise_seed))
            .min(1.0);
            // The underside goes first; what is left keeps thinning until it lets go.
            let loose = if progress >= hold {
                h
            } else {
                h * (1.6 * dt).min(1.0)
            };
            self.cells[i] = if loose >= h || h < MIN_VISIBLE_SNOW {
                0.0
            } else {
                h - loose
            };
            let base = self.baseline_y_at(x);
            let at = [x, base - h * rng.f32()];
            // Some stays in lumps; the rest breaks up into flakes and dust.
            let push = speed * (0.5 + 0.8 * rng.f32());
            self.shake_loose(loose * 0.4, at, [0.0, push], 40.0, rng, out);
            if progress >= hold {
                let vel = [rng.range(-60.0, 60.0), speed * rng.range(0.2, 1.1)];
                if rng.chance(0.45) {
                    out.flakes.push(Loose { pos: at, vel });
                } else if rng.chance(0.4) {
                    out.puff(rng, at, vel, 1.1);
                }
            }
        }
        self.recompute_mass();
        self.total_mass > 0.0
    }

    /// Carries snow from a wandering ridge outward over both ends. It moves in small rafts rather
    /// than as a sheet. Deep snow moves much faster than a dusting, so a widget keeps a modest
    /// drift while new snow and anything pushed onto it trickles over the sides.
    pub fn slide_off(&mut self, dt: f32, time: f32) {
        if self.total_mass <= 0.0 {
            return;
        }
        let len = self.cells.len();
        let ridge = (0.5 + 0.3 * (noise1(time / 9.0, self.noise_seed) - 0.5)) * len as f32;
        let split = (ridge as usize).clamp(1, len - 1);
        let seed = self.noise_seed ^ 0x511D;
        let share = |i: usize, height: f32| {
            let away = (i as f32 + 0.5 - ridge).abs() * self.cell_width;
            // Rafts drift along with the snow, so they stay together on the way out.
            let raft = noise1((away - time * 9.0) / 34.0, seed);
            let deep = height / 8.0;
            let speed = (5.0 * deep * deep).min(18.0) * (0.3 + 1.6 * raft * raft);
            (speed * dt / self.cell_width).min(0.5)
        };
        let mut poured = [0.0; 2];
        // From the ends inward, so nothing moves twice in one tick.
        for i in 0..split {
            let moved = self.cells[i] * share(i, self.cells[i]);
            self.cells[i] -= moved;
            *(if i == 0 {
                &mut poured[0]
            } else {
                &mut self.cells[i - 1]
            }) += moved;
        }
        for i in (split..len).rev() {
            let moved = self.cells[i] * share(i, self.cells[i]);
            self.cells[i] -= moved;
            *(if i + 1 == len {
                &mut poured[1]
            } else {
                &mut self.cells[i + 1]
            }) += moved;
        }
        self.spill[0] += poured[0];
        self.spill[1] += poured[1];
        self.agitation = AGITATION;
    }

    /// Reacts to a panel that magnifies under the pointer, like a dock: rising icons push the snow
    /// above them off, and the rest is shaken a little by every change of size.
    pub fn heave(
        &mut self,
        pointer: Option<[f32; 2]>,
        dt: f32,
        rng: &mut Rng,
        out: &mut Debris,
    ) -> bool {
        let stretch = std::mem::take(&mut self.stretch);
        let l = self.ledge;
        let over = pointer.filter(|p| {
            // Icons rise above the panel, and the pointer may rest on the edge gap below it.
            (l.rect_x..l.rect_x + l.rect_width).contains(&p[0])
                && (l.y - l.rect_height..l.y + l.rect_height + 24.0).contains(&p[1])
        });
        let Some([px, _]) = over else {
            self.magnified = false;
            return false;
        };
        self.magnified |= stretch > 0.2;
        if !self.magnified || self.total_mass <= 0.0 {
            return false;
        }

        let shaken = (0.35 * stretch / l.width.max(1.0)).min(0.1);
        let reach = (l.rect_height * 1.6).max(70.0);
        for i in 0..self.cells.len() {
            let h = self.cells[i];
            if h <= 0.0 {
                continue;
            }
            let x = self.cell_x(i);
            let u = (x - px) / reach;
            let dome = (1.0 - u * u).max(0.0);
            let share = (1.0 - (-11.0 * dome * dt).exp()).max(shaken);
            let loose = if h < MIN_VISIBLE_SNOW { h } else { h * share };
            self.cells[i] = h - loose;
            let at = [x, self.baseline_y_at(x) - h];
            let side = if u < 0.0 { -1.0 } else { 1.0 };
            let throw = [side * (35.0 + 70.0 * u.abs().min(1.0)), -20.0 - 35.0 * dome];
            self.shake_loose(loose, at, throw, 34.0, rng, out);
        }
        self.agitation = AGITATION;
        self.recompute_mass();
        true
    }

    /// Detaches `share` of the snow everywhere at once as clumps moving at `velocity`.
    fn release(&mut self, share: f32, velocity: [f32; 2], rng: &mut Rng, out: &mut Debris) {
        let share = share.min(1.0);
        let len = self.cells.len();
        if share <= 0.0 || self.total_mass <= 0.1 {
            return;
        }
        for i in 0..len {
            let removed = self.cells[i] * share;
            self.cells[i] -= removed;
            let x = self.cell_x(i);
            let at = [x, self.baseline_y_at(x) - self.cells[i]];
            self.shake_loose(removed, at, velocity, 45.0, rng, out);
        }
        self.recompute_mass();
    }

    /// Collects loosened snow and throws it as a clump whenever there is enough for one.
    fn shake_loose(
        &mut self,
        mass: f32,
        at: [f32; 2],
        velocity: [f32; 2],
        spread: f32,
        rng: &mut Rng,
        out: &mut Debris,
    ) {
        self.airborne += mass;
        while self.airborne > 5.0 {
            // Many crumbs, few big lumps.
            let size = rng.f32();
            let lump = (1.5 + 17.0 * size * size).min(self.airborne);
            self.airborne -= lump;
            let vel = [
                velocity[0] * rng.range(0.55, 1.2) + rng.range(-spread, spread),
                velocity[1] * rng.range(0.55, 1.2) + rng.range(-spread, spread) * 0.5,
            ];
            let from = [at[0] + rng.range(-5.0, 5.0), at[1] - rng.range(0.0, 3.0)];
            out.clump(rng, from, vel, lump);
            if rng.chance(0.55) {
                out.puff(rng, from, [vel[0] * 0.5, vel[1] * 0.5], 1.0);
            }
        }
    }

    /// Turns snow pushed past either end into clumps tumbling down beside the collider.
    fn flush_spill(&mut self, rng: &mut Rng, out: &mut Debris) {
        for side in 0..2 {
            let dir = if side == 0 { -1.0 } else { 1.0 };
            let end = [self.ledge.rect_x, self.ledge.rect_x + self.ledge.rect_width][side];
            // Sliding off a widget is a detail at the edge of view: a crumb now and then, never a
            // waterfall. Whatever is more than that quietly melts away.
            let mut budget = if self.slippery {
                self.spill[side] = self.spill[side].min(24.0);
                u32::from(rng.chance(0.05))
            } else {
                14
            };
            while self.spill[side] > 2.0 && budget > 0 {
                budget -= 1;
                let lump = rng
                    .range(2.0, if self.slippery { 5.0 } else { 12.0 })
                    .min(self.spill[side]);
                self.spill[side] -= lump;
                let at = [
                    end + dir * rng.range(2.0, 9.0),
                    self.ledge.y + rng.range(-5.0, 6.0),
                ];
                let vel = [
                    dir * rng.range(6.0, 34.0) + self.velocity[0] * 0.5,
                    rng.range(-6.0, 24.0),
                ];
                out.clump(rng, at, vel, lump);
            }
        }
    }

    /// Rebuilds the carrying capacity from a random profile that slowly wanders over minutes, so
    /// a full drift has no final shape to settle into.
    fn rebuild_capacity(&mut self, max_height: f32) {
        self.profile_age = 0.0;
        let period = self.profile_time / PROFILE_PERIOD;
        let epoch = period.floor();
        let f = period - epoch;
        let blend = f * f * (3.0 - 2.0 * f);
        let seed = |n: f32| {
            self.noise_seed
                .wrapping_add((n as u32).wrapping_mul(0x9E37_79B9))
        };
        let (a, b) = (seed(epoch), seed(epoch + 1.0));
        let profile = |x: f32, seed: u32| {
            0.5 * noise1(x / 150.0, seed)
                + 0.32 * noise1(x / 47.0, seed ^ 0xA5A5)
                + 0.18 * noise1(x / 17.0, seed ^ 0x3C3C)
        };
        let mut sum = 0.0;
        for i in 0..self.capacity.len() {
            let world_x = self.cell_x(i);
            let along = world_x - self.ledge.x0;
            let grid = (self.first_cell as f32 + i as f32 + 0.5) * self.cell_width;
            let n = profile(grid, a) * (1.0 - blend) + profile(grid, b) * blend;
            // Pillowy ends instead of a cliff at the edge of the ledge.
            let end = if self.kind == FpColliderKind::ScreenBottom {
                1.0
            } else {
                let d = (along.min(self.ledge.width - along) / 26.0).clamp(0.0, 1.0);
                0.12 + 0.88 * (d * (2.0 - d)).sqrt()
            };
            let cap = max_height * (0.22 + 0.86 * n) * end * self.corner_capacity_at(world_x);
            self.capacity[i] = cap;
            sum += cap;
        }
        self.capacity_mass = sum;
    }

    /// Appends this snowcap's triangle strip to `out` and returns `(start_vertex, vertex_count)`.
    pub fn emit_vertices(&self, out: &mut Vec<SnowcapVertex>) -> (u32, u32) {
        let start = out.len() as u32;
        let covered = |h: &f32| *h >= MIN_VISIBLE_SNOW;
        let (Some(first), Some(last)) = (
            self.cells.iter().position(covered),
            self.cells.iter().rposition(covered),
        ) else {
            return (start, 0);
        };
        let right = self.ledge.x0 + self.ledge.width;
        let grain = hash01(3, self.noise_seed) * 512.0;
        let cell = |i: isize| -> f32 {
            usize::try_from(i)
                .ok()
                .and_then(|i| self.cells.get(i))
                .copied()
                .unwrap_or(0.0)
        };
        for i in first..=last + 1 {
            let (a, b) = (cell(i as isize - 1), cell(i as isize));
            // At the screen edges the snowbank simply continues out of view.
            let h =
                if self.kind == FpColliderKind::ScreenBottom && (i == 0 || i == self.cells.len()) {
                    a.max(b)
                } else {
                    0.5 * (a + b)
                };
            let along = (self.first_cell as f32 + i as f32) * self.cell_width;
            let x = (self.origin + i as f32 * self.cell_width).clamp(self.ledge.x0, right);
            let vertex = SnowcapVertex {
                column: [x, self.baseline_y_at(x), h, along],
                shape: [(b - a) / self.cell_width, grain],
            };
            out.push(vertex);
            out.push(vertex);
        }
        (start, out.len() as u32 - start)
    }

    fn recompute_mass(&mut self) {
        self.total_mass = self.cells.iter().sum();
    }
}

fn cell_width_for(width: f32) -> f32 {
    CELL_WIDTH_PX.max(width / MAX_CELLS as f32)
}

fn cell_count(width: f32, cell_width: f32) -> usize {
    ((width / cell_width - 0.01).ceil() as usize).clamp(4, MAX_CELLS)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn ledge(x0: f32, width: f32, y: f32) -> Ledge {
        Ledge {
            x0,
            width,
            y,
            rect_x: x0,
            rect_width: width,
            rect_height: 60.0,
            corner_radius: 0.0,
        }
    }

    fn snowy(height: f32) -> (ColliderSurface, Rng, Debris) {
        let mut s = ColliderSurface::new(3, FpColliderKind::Window, ledge(100.0, 600.0, 300.0));
        s.cells.fill(height);
        s.recompute_mass();
        (s, Rng::new(1), Debris::default())
    }

    fn debris_mass(out: &Debris) -> f32 {
        out.clumps.iter().map(|c| c.mass).sum()
    }

    /// Mean absolute second difference: zero for a straight line, small for a smooth curve.
    fn roughness(cells: &[f32]) -> f32 {
        let bends = cells
            .windows(3)
            .map(|w| (w[0] - 2.0 * w[1] + w[2]).abs())
            .sum::<f32>();
        bends / (cells.len() - 2) as f32
    }

    /// Lets snow fall on a ledge for `seconds`.
    fn snow_on(s: &mut ColliderSurface, seconds: u32, rng: &mut Rng, out: &mut Debris) {
        for _ in 0..seconds * 60 {
            if rng.chance(0.25) {
                let x = rng.range(100.0, 700.0);
                s.deposit(x, rng.range(1.5, 4.5), rng.range(1.4, 5.0), rng);
            }
            s.relax(1.0 / 60.0, 18.0, 0.0, rng, out);
            out.clumps.clear();
            out.powder.clear();
        }
    }

    #[test]
    fn long_settled_snow_stays_rough_and_keeps_changing() {
        let (mut s, mut rng, mut out) = snowy(0.0);
        snow_on(&mut s, 1200, &mut rng, &mut out);
        let after_20_min = s.cells.clone();
        let mean = s.total_mass / s.cells.len() as f32;
        assert!(mean > 5.0 && mean < 18.0, "mean height {mean}");
        assert!(roughness(&s.cells) > 0.12, "{}", roughness(&s.cells));

        snow_on(&mut s, 300, &mut rng, &mut out);
        let moved: f32 = s
            .cells
            .iter()
            .zip(&after_20_min)
            .map(|(a, b)| (a - b).abs())
            .sum::<f32>()
            / s.cells.len() as f32;
        assert!(moved > 0.8, "drift converged: {moved}");
    }

    #[test]
    fn resting_snow_is_not_smoothed() {
        let (mut s, _, _) = snowy(4.0);
        for (i, h) in s.cells.iter_mut().enumerate() {
            *h += if i % 2 == 0 { 0.5 } else { -0.5 };
        }
        s.recompute_mass();
        s.rebuild_capacity(60.0);
        s.capacity.fill(60.0);
        let before = s.cells.clone();
        s.slide(true);
        // Only the two open ends may lose snow.
        let inner = 1..s.cells.len() - 1;
        assert_eq!(s.cells[inner.clone()], before[inner]);
    }

    #[test]
    fn steep_walls_slide_to_a_stable_slope() {
        let (mut s, _, _) = snowy(0.0);
        s.cells[95..105].fill(30.0);
        s.recompute_mass();
        let before = s.total_mass;
        for i in 0..400 {
            s.slide(i % 2 == 0);
        }
        s.recompute_mass();
        assert!((s.total_mass - before).abs() < 0.5);
        let limit = SLOPE_START * 1.25 * s.cell_width;
        assert!(s.cells.windows(2).all(|w| (w[0] - w[1]).abs() < limit));
    }

    #[test]
    fn brushing_conserves_snow_and_ignores_a_resting_cursor() {
        let (mut s, mut rng, mut out) = snowy(12.0);
        let before = s.total_mass;
        let mut stroke = Stroke {
            from: [400.0, 296.0],
            to: [400.0, 296.0],
            velocity: [0.0, 0.0],
            radius: 14.0,
        };
        assert!(!s.brush(&stroke, |_| true, 18.0, &mut rng, &mut out));
        assert_eq!(s.total_mass, before);

        for _ in 0..12 {
            stroke.from = stroke.to;
            stroke.to[0] += 5.0;
            stroke.velocity = [600.0, 0.0];
            s.brush(&stroke, |_| true, 18.0, &mut rng, &mut out);
        }
        assert!(s.height_at(420.0) < 4.0);
        assert!(s.height_at(stroke.to[0] + 14.0) > 14.0);
        let total = s.total_mass + debris_mass(&out) + s.airborne + s.spill[0] + s.spill[1];
        assert!((total - before).abs() < 1.0, "{total} vs {before}");
    }

    #[test]
    fn covered_parts_of_a_ledge_cannot_be_brushed() {
        let (mut s, mut rng, mut out) = snowy(12.0);
        let stroke = Stroke {
            from: [400.0, 296.0],
            to: [430.0, 296.0],
            velocity: [900.0, 0.0],
            radius: 14.0,
        };
        assert!(!s.brush(&stroke, |x| x < 300.0, 18.0, &mut rng, &mut out));
        assert!(out.clumps.is_empty());
    }

    #[test]
    fn gentle_drags_keep_snow_and_yanks_throw_it_off() {
        let dt = 1.0 / 120.0;
        let drag = |top_speed: f32| {
            let (mut s, mut rng, mut out) = snowy(10.0);
            let before = s.total_mass;
            for i in 0..120 {
                let speed = top_speed * (i as f32 / 30.0).min(1.0);
                let mut l = s.ledge;
                l.x0 += speed * dt;
                l.rect_x += speed * dt;
                s.set_ledge(l, &mut rng, &mut out);
                s.ride(dt, &mut rng, &mut out);
            }
            s.total_mass / before
        };
        assert!(drag(300.0) > 0.999);
        assert!(drag(2600.0) < 0.75);
    }

    #[test]
    fn resizing_keeps_snow_in_place_on_screen() {
        let (mut s, mut rng, mut out) = snowy(0.0);
        s.cells[100] = 9.0; // world x 400..403
        s.recompute_mass();
        // Drag the right edge, then the left edge.
        s.set_ledge(ledge(100.0, 660.0, 300.0), &mut rng, &mut out);
        assert_eq!(s.height_at(401.5), 9.0);
        s.set_ledge(ledge(130.0, 630.0, 300.0), &mut rng, &mut out);
        assert_eq!(s.height_at(401.5), 9.0);
        s.set_ledge(ledge(130.0, 200.0, 300.0), &mut rng, &mut out);
        assert_eq!(s.total_mass, 0.0);
    }

    #[test]
    fn magnifying_dock_leaves_snow_in_place_and_knocks_it_off_near_the_pointer() {
        let dt = 1.0 / 120.0;
        let (mut s, mut rng, mut out) = snowy(0.0);
        s.kind = FpColliderKind::Panel;
        s.cells[100] = 9.0; // world x 400..403
        s.recompute_mass();
        // Grows on both sides at once, by fractions of a cell.
        for i in 1..=60 {
            let grow = i as f32 * 0.7;
            s.set_ledge(
                ledge(100.0 - grow, 600.0 + 1.6 * grow, 300.0),
                &mut rng,
                &mut out,
            );
            assert_eq!(s.height_at(401.5), 9.0);
            assert!(s.origin <= s.ledge.x0 && s.origin > s.ledge.x0 - s.cell_width);
            s.ride(dt, &mut rng, &mut out);
        }
        assert!(out.clumps.is_empty());

        s.cells.fill(10.0);
        s.recompute_mass();
        for _ in 0..90 {
            s.heave(Some([400.0, 330.0]), dt, &mut rng, &mut out);
        }
        assert!(s.height_at(400.0) < 0.2, "{}", s.height_at(400.0));
        assert!(s.height_at(150.0) > 7.0);
        assert!(!out.clumps.is_empty());

        // A panel that never changes size keeps its snow.
        let (mut s, mut rng, mut out) = snowy(10.0);
        for _ in 0..90 {
            s.heave(Some([400.0, 330.0]), dt, &mut rng, &mut out);
        }
        assert_eq!(s.height_at(400.0), 10.0);
    }

    #[test]
    fn snow_without_a_ledge_falls_apart_unevenly() {
        let dt = 1.0 / 120.0;
        let (mut s, mut rng, mut out) = snowy(10.0);
        let mut falling = s.shed(1.0, &mut rng);
        assert_eq!(s.total_mass, 0.0);
        let mut halfway = 0;
        let mut ticks = 0;
        while falling.fall_apart(dt, &mut rng, &mut out) {
            ticks += 1;
            if ticks == 18 {
                halfway = falling.cells.iter().filter(|h| **h > 0.0).count();
            }
            for c in &mut out.clumps {
                c.vy += GRAVITY * (1.0 - c.vy / c.terminal_speed()) * dt;
                c.y += c.vy * dt;
            }
            assert!(ticks < 60);
        }
        // Give the last lumps a moment to get going too.
        for c in &mut out.clumps {
            for _ in 0..40 {
                c.vy += GRAVITY * (1.0 - c.vy / c.terminal_speed()) * dt;
                c.y += c.vy * dt;
            }
        }
        assert!(halfway > 30 && halfway < 170, "{halfway}");
        assert!(out.clumps.len() > 60 && out.flakes.len() > 40);
        // Nothing like a line: the lumps are spread over far more than the drift's height.
        let mean = out.clumps.iter().map(|c| c.y).sum::<f32>() / out.clumps.len() as f32;
        let spread =
            out.clumps.iter().map(|c| (c.y - mean).powi(2)).sum::<f32>() / out.clumps.len() as f32;
        assert!(spread.sqrt() > 14.0, "{}", spread.sqrt());
    }

    #[test]
    fn slippery_ledges_pour_snow_off_both_sides() {
        let dt = 1.0 / 120.0;
        let (mut s, mut rng, mut out) = snowy(8.0);
        s.slippery = true;
        let before = s.total_mass;
        for i in 0..120 * 30 {
            s.slide_off(dt, i as f32 * dt);
            s.relax(dt, 18.0, 0.0, &mut rng, &mut out);
            if i == 120 {
                assert!(s.total_mass > before * 0.8, "slides, doesn't vanish");
            }
        }
        assert!(s.total_mass < before * 0.9, "{}", s.total_mass);
        // About three crumbs a second and side at most.
        assert!(out.clumps.len() < 240, "{}", out.clumps.len());
        assert!(out.clumps.iter().any(|c| c.x < 100.0));
        assert!(out.clumps.iter().any(|c| c.x > 700.0));
        assert!(out.clumps.iter().all(|c| c.x < 100.0 || c.x > 700.0));
    }

    #[test]
    fn curved_corners_follow_arc_and_taper_smoothly() {
        let l = Ledge {
            x0: 106.0,
            width: 228.0,
            y: 100.0,
            rect_x: 100.0,
            rect_width: 240.0,
            rect_height: 80.0,
            corner_radius: 26.0,
        };
        let s = ColliderSurface::new(4, FpColliderKind::Plasmoid, l);
        assert!((s.baseline_y_at(220.0) - 100.0).abs() < 1e-4);
        assert!(s.baseline_y_at(108.0) > 104.0);
        assert!(s.baseline_y_at(332.0) > 104.0);
        assert!((s.corner_capacity_at(220.0) - 1.0).abs() < 1e-4);
        assert!(s.corner_capacity_at(108.0) < 0.45);
    }

    #[test]
    fn strip_has_two_vertices_per_column() {
        let (s, _, _) = snowy(8.0);
        let mut verts = Vec::new();
        let (start, count) = s.emit_vertices(&mut verts);
        assert_eq!((start, count as usize), (0, 2 * (s.cells.len() + 1)));
    }
}
