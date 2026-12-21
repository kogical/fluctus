// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Particle simulation and backend-agnostic GPU draw-list packing.
//
// Physics runs on a fixed tick no matter how many monitors there are or how fast they refresh.
// Between ticks the vertex shader moves flakes along their velocity (`lag_seconds`), so motion is
// smooth at any refresh rate without stepping or uploading anything.

use std::f32::consts::TAU;

use crate::air::Air;
use crate::core::{
    FlakeInstance, FpCollider, FpColliderKind, FpConfig, FpFrameInput, FpPickResult, FpRect,
    FpStats, HighlightVertex, MAX_PLASMOID_MASKS, SnowcapVertex,
};
use crate::occlusion::{
    ExposedSegment, extract_exposed_segments, pick_collider_at, usable_top_span,
};
use crate::rng::{Rng, fast_sin};
use crate::surface::{ColliderSurface, Debris, GRAVITY, Ledge, MIN_VISIBLE_SNOW, Powder, Stroke};

const TICK: f32 = 1.0 / 120.0;
const MAX_TICKS_PER_FRAME: u32 = 6;
const MAX_FLAKES: usize = 2400;
/// Room for flakes shaken out of collapsing drifts, on top of the falling ones.
const EXTRA_FLAKES: usize = 600;
/// Depth threshold separating background snow (drawn behind open windows) from foreground snow.
const BACKGROUND_DEPTH_SPLIT: f32 = 0.38;
/// Share of flakes that pass behind windows, panels and widgets instead of landing on them, so
/// there is falling snow to see through glass.
const PASS_BEHIND: f32 = 0.3;

#[derive(Debug, Clone, Copy)]
struct Flake {
    x: f32,
    y: f32,
    vx: f32,
    vy: f32,
    radius: f32,
    /// `0.0` = far background behind windows, `1.0` = close foreground.
    depth: f32,
    rotation: f32,
    spin: f32,
    base_spin: f32,
    phase: f32,
    flutter_freq: f32,
    flutter: f32,
    fall: f32,
    seed: f32,
    alpha: f32,
}

/// An exposed ledge resolved to its surface, ready for collision tests.
#[derive(Debug, Clone, Copy)]
struct Landing {
    surface: usize,
    x0: f32,
    x1: f32,
    /// Vertical range in which anything can touch this ledge.
    top: f32,
    bottom: f32,
    in_front: bool,
}

/// Vertex slice `[start, start + count)` inside `ParticleEngine::snowcap_vertices` for one collider.
#[derive(Debug, Clone, Copy)]
pub struct SnowcapRange {
    pub collider_id: u64,
    pub kind: FpColliderKind,
    /// Logical `x, y, width, height` the cap may draw into.
    pub bounds: [f32; 4],
    pub start: u32,
    pub count: u32,
}

/// Complete, GPU-API-agnostic particle engine.
/// Both the OpenGL backend (`gl_backend.rs`) and a future Vulkan backend read its packed slices.
pub struct ParticleEngine {
    config: FpConfig,
    rng: Rng,
    time_seconds: f32,
    bounds: [f32; 4], // x, y, w, h
    spawn_base_y: f32,
    seed_whole_sky: bool,
    /// Settings changed that decide where snow may land.
    layout_dirty: bool,

    /// Unsimulated time; also how far the GPU has to move packed flakes.
    lag: f32,
    ticks: u32,
    cursor_target: [f32; 2],
    cursor_pos: [f32; 2],
    cursor_vel: [f32; 2],
    cursor_valid: bool,

    air: Air,
    flakes: Vec<Flake>,
    debris: Debris,
    surfaces: Vec<ColliderSurface>,
    /// Drifts whose ledge is gone, crumbling in mid-air.
    falling: Vec<ColliderSurface>,

    // Per-frame scratch & occlusion state (reused, zero hot-loop allocations).
    frame_colliders: Vec<FpCollider>,
    next_colliders: Vec<FpCollider>,
    frozen: Vec<FpRect>,
    next_frozen: Vec<FpRect>,
    exposed: Vec<ExposedSegment>,
    landings: Vec<Landing>,
    scratch_a: Vec<(f32, f32)>,
    scratch_b: Vec<(f32, f32)>,

    // Packed GPU upload buffers (read directly by OpenGL or Vulkan backend). A backend only has
    // to re-upload a group when its generation changed.
    pub background_instances: Vec<FlakeInstance>,
    pub foreground_instances: Vec<FlakeInstance>,
    pub instances_generation: u64,
    pub snowcap_vertices: Vec<SnowcapVertex>,
    pub snowcap_ranges: Vec<SnowcapRange>,
    pub snowcaps_generation: u64,
    pub highlight_vertices: Vec<HighlightVertex>,
    pub plasmoid_mask_rects: [[f32; 4]; MAX_PLASMOID_MASKS],
    pub plasmoid_mask_radii: [[f32; 4]; MAX_PLASMOID_MASKS / 4],
    pub plasmoid_mask_count: u32,
    pub stats: FpStats,
}

impl Default for ParticleEngine {
    fn default() -> Self {
        Self::new(FpConfig::default())
    }
}

impl ParticleEngine {
    pub fn new(config: FpConfig) -> Self {
        Self {
            config,
            rng: Rng::new(0x5F10_C705_2026_1225),
            time_seconds: 0.0,
            bounds: [0.0; 4],
            spawn_base_y: 0.0,
            seed_whole_sky: true,
            layout_dirty: true,
            lag: 0.0,
            ticks: 0,
            cursor_target: [0.0; 2],
            cursor_pos: [0.0; 2],
            cursor_vel: [0.0; 2],
            cursor_valid: false,
            air: Air::default(),
            flakes: Vec::with_capacity(MAX_FLAKES),
            debris: Debris::default(),
            surfaces: Vec::with_capacity(32),
            falling: Vec::new(),
            frame_colliders: Vec::with_capacity(64),
            next_colliders: Vec::with_capacity(64),
            frozen: Vec::with_capacity(4),
            next_frozen: Vec::with_capacity(4),
            exposed: Vec::with_capacity(128),
            landings: Vec::with_capacity(128),
            scratch_a: Vec::with_capacity(32),
            scratch_b: Vec::with_capacity(32),
            background_instances: Vec::with_capacity(MAX_FLAKES),
            foreground_instances: Vec::with_capacity(MAX_FLAKES),
            instances_generation: 0,
            snowcap_vertices: Vec::with_capacity(8192),
            snowcap_ranges: Vec::with_capacity(64),
            snowcaps_generation: 0,
            highlight_vertices: Vec::with_capacity(6),
            plasmoid_mask_rects: [[0.0; 4]; MAX_PLASMOID_MASKS],
            plasmoid_mask_radii: [[0.0; 4]; MAX_PLASMOID_MASKS / 4],
            plasmoid_mask_count: 0,
            stats: FpStats::default(),
        }
    }

    pub fn config(&self) -> FpConfig {
        self.config
    }

    pub fn set_config(&mut self, config: FpConfig) {
        let min_size = config.min_flake_size.clamp(0.8, 8.0);
        let max_size = config.max_flake_size.clamp(1.5, 14.0).max(min_size);
        let size_changed = (min_size - self.config.min_flake_size).abs() > 1e-3
            || (max_size - self.config.max_flake_size).abs() > 1e-3;
        let old_fall_speed = self.config.fall_speed;
        self.config = FpConfig {
            intensity: config.intensity.clamp(0.1, 2.5),
            wind: config.wind.clamp(-180.0, 180.0),
            max_snow_height: config.max_snow_height.clamp(4.0, 36.0),
            accumulation_rate: config.accumulation_rate.clamp(0.2, 3.0),
            opacity: config.opacity.clamp(0.0, 1.0),
            spawn_top_fraction: config.spawn_top_fraction.clamp(0.0, 0.75),
            min_flake_size: min_size,
            max_flake_size: max_size,
            fall_speed: config.fall_speed.clamp(0.25, 2.5),
            turbulence: config.turbulence.clamp(0.0, 2.5),
            cursor_radius: config.cursor_radius.clamp(6.0, 48.0),
            melt_speed: config.melt_speed.clamp(0.0, 2.0),
            ..config
        };
        self.layout_dirty = true;
        // Immediately reflect tweaks on live flakes so Apply feels instant.
        let fall_ratio = self.config.fall_speed / old_fall_speed;
        for f in &mut self.flakes {
            f.fall *= fall_ratio;
            if size_changed {
                f.radius = flake_radius(f.depth, min_size, max_size);
            }
        }
    }

    /// Logical Y coordinate where snowflakes materialize (below any top bar + user sky height).
    #[inline]
    fn effective_spawn_y(&self) -> f32 {
        let bottom = self.bounds[1] + self.bounds[3];
        let base = self
            .spawn_base_y
            .clamp(self.bounds[1], (bottom - 32.0).max(self.bounds[1]));
        let span = (bottom - base).max(32.0);
        base + span * self.config.spawn_top_fraction
    }

    pub fn time_seconds(&self) -> f32 {
        self.time_seconds + self.lag
    }

    /// Seconds since the packed flakes were simulated.
    pub fn lag_seconds(&self) -> f32 {
        self.lag
    }

    pub fn cursor_pos(&self) -> [f32; 2] {
        self.cursor_pos
    }

    /// Returns true if the engine has visible flakes, debris, snowcaps, or pick highlight to draw.
    pub fn is_visually_active(&self) -> bool {
        self.config.enabled != 0
            || !self.flakes.is_empty()
            || !self.debris.clumps.is_empty()
            || !self.debris.powder.is_empty()
            || !self.snowcap_vertices.is_empty()
            || !self.highlight_vertices.is_empty()
    }

    /// Drops all settled snow.
    pub fn clear_accumulation(&mut self) {
        for i in 0..self.surfaces.len() {
            self.drop_snow(i, 1.0);
        }
        self.pack_snowcaps();
    }

    /// Drops the snow of one collider (called immediately when the user clicks to ignore it).
    pub fn burst_collider(&mut self, collider_id: u64) {
        if let Some(index) = self.surfaces.iter().position(|s| s.id == collider_id) {
            self.drop_snow(index, 1.0);
        }
        self.pack_snowcaps();
    }

    /// Lets `share` of a surface's snow fall as if its ledge had vanished.
    fn drop_snow(&mut self, index: usize, share: f32) {
        let surface = &mut self.surfaces[index];
        if surface.total_mass < MIN_VISIBLE_SNOW {
            return;
        }
        let drift = surface.shed(share, &mut self.rng);
        // Collapsing snow drags the air along in uneven eddies.
        let (y, end) = (drift.ledge.y, drift.ledge.x0 + drift.ledge.width);
        let mut x = drift.ledge.x0;
        while x < end {
            let gust = [self.rng.range(-85.0, 85.0), self.rng.range(20.0, 110.0)];
            let from = [x, y + self.rng.range(-10.0, 50.0)];
            let to = [x + gust[0] * 0.5, from[1] + gust[1] * 0.6];
            let radius = self.rng.range(60.0, 110.0);
            self.air.stir(from, to, gust, radius);
            x += self.rng.range(90.0, 230.0);
        }
        self.falling.push(drift);
    }

    /// Top-most pickable collider at `(x, y)` from the most recently stepped frame.
    pub fn pick_at(&self, x: f32, y: f32) -> FpPickResult {
        pick_collider_at(&self.frame_colliders, x, y)
            .map(|(_, res)| res)
            .unwrap_or_default()
    }

    /// Advances to the current frame. `colliders` and `frozen` replace the pointers in `input`.
    pub fn step(&mut self, input: &FpFrameInput, colliders: &[FpCollider], frozen: &[FpRect]) {
        self.update_bounds(input);
        self.update_cursor(input);
        let moved = self.update_colliders(colliders, frozen);

        self.build_highlight(input.pick_mode != 0);
        if input.paused != 0 {
            return;
        }

        self.lag += input.dt_seconds.clamp(0.0, 0.05);
        let due = ((self.lag / TICK) as u32).min(MAX_TICKS_PER_FRAME);
        for remaining in (1..=due).rev() {
            self.lag -= TICK;
            self.tick(remaining, input.pick_mode == 0);
        }
        self.lag = self.lag.clamp(0.0, TICK);

        if due > 0 {
            self.pack_instances();
        }
        if due > 0 || moved {
            self.pack_snowcaps();
        }
        self.update_stats();
    }

    fn update_bounds(&mut self, input: &FpFrameInput) {
        if input.bounds_width <= 1.0 || input.bounds_height <= 1.0 {
            return;
        }
        let bounds = [
            input.bounds_x,
            input.bounds_y,
            input.bounds_width,
            input.bounds_height,
        ];
        if bounds != self.bounds {
            self.bounds = bounds;
            self.seed_whole_sky = true;
            self.air.set_bounds(bounds);
        }
        self.spawn_base_y = input.spawn_base_y;
    }

    fn update_cursor(&mut self, input: &FpFrameInput) {
        let target = [input.cursor_x, input.cursor_y];
        if input.cursor_valid == 0 || !self.cursor_valid {
            self.cursor_pos = target;
            self.cursor_vel = [0.0; 2];
        }
        self.cursor_target = target;
        self.cursor_valid = input.cursor_valid != 0;
    }

    /// Takes over this frame's colliders and moves snow surfaces along with them. Everything
    /// derived from the collider list is only recomputed when the list changed.
    fn update_colliders(&mut self, colliders: &[FpCollider], frozen: &[FpRect]) -> bool {
        self.next_frozen.clear();
        self.next_frozen.extend_from_slice(frozen);
        self.next_colliders.clear();
        // A snowbank behind the windows is the lowest layer; otherwise it stays where the host
        // put it, on top of everything.
        let behind = self.config.screen_bottom_in_front == 0;
        let is_bottom = |c: &&FpCollider| c.kind == FpColliderKind::ScreenBottom;
        if behind {
            self.next_colliders
                .extend(colliders.iter().filter(is_bottom));
        }
        self.next_colliders
            .extend(colliders.iter().filter(|c| !behind || !is_bottom(c)));
        for c in &mut self.next_colliders {
            let allowed = match c.kind {
                FpColliderKind::Plasmoid => self.config.accumulate_plasmoids,
                FpColliderKind::Window => self.config.accumulate_windows,
                FpColliderKind::Panel => self.config.accumulate_panels,
                FpColliderKind::ScreenBottom => self.config.accumulate_screen_bottom,
            };
            if allowed == 0 {
                c.accumulates = 0;
            }
        }
        let dirty = std::mem::take(&mut self.layout_dirty);
        if !dirty && self.next_colliders == self.frame_colliders && self.next_frozen == self.frozen
        {
            return false;
        }
        std::mem::swap(&mut self.next_colliders, &mut self.frame_colliders);
        std::mem::swap(&mut self.next_frozen, &mut self.frozen);

        extract_exposed_segments(
            &self.frame_colliders,
            &mut self.exposed,
            &mut self.scratch_a,
            &mut self.scratch_b,
        );
        self.sync_surfaces();
        self.pack_plasmoid_masks();
        true
    }

    fn sync_surfaces(&mut self) {
        for surface in &mut self.surfaces {
            surface.seen_this_frame = false;
        }
        for index in 0..self.frame_colliders.len() {
            let c = self.frame_colliders[index];
            if c.ignored != 0 || c.accumulates == 0 {
                continue;
            }
            let slippery = c.kind == FpColliderKind::Plasmoid && self.config.slide_off_widgets != 0;
            let Some((x0, x1)) = usable_top_span(&c) else {
                continue;
            };
            let ledge = Ledge {
                x0,
                width: x1 - x0,
                y: c.y,
                rect_x: c.x,
                rect_width: c.width.max(1.0),
                rect_height: c.height.max(1.0),
                corner_radius: c.corner_radius.max(0.0),
            };
            if let Some(index) = self.surfaces.iter().position(|s| s.id == c.id) {
                if self.surfaces[index].jumps_to(&ledge) {
                    // The ledge vanished from under the snow: most of it stays behind and drops.
                    self.drop_snow(index, 0.65);
                }
                let surface = &mut self.surfaces[index];
                surface.kind = c.kind;
                surface.slippery = slippery;
                surface.set_ledge(ledge, &mut self.rng, &mut self.debris);
            } else {
                let mut surface = ColliderSurface::new(c.id, c.kind, ledge);
                surface.slippery = slippery;
                self.surfaces.push(surface);
            }
        }

        for i in (0..self.surfaces.len()).rev() {
            let s = &mut self.surfaces[i];
            let was_frozen = s.frozen;
            let (x, y) = (s.ledge.x0 + s.ledge.width * 0.5, s.ledge.y - 1.0);
            s.frozen = self.frozen.iter().any(|r| r.contains(x, y));
            // A window that itself went fullscreen gets its snow back afterwards.
            if s.seen_this_frame || s.frozen {
                continue;
            }
            if !was_frozen {
                self.drop_snow(i, 1.0);
            }
            self.surfaces.swap_remove(i);
        }

        let reach = self.config.max_snow_height * 2.2 + 8.0;
        self.landings.clear();
        for s in &mut self.surfaces {
            s.exposed = false;
        }
        for seg in &self.exposed {
            let Some(index) = self.surfaces.iter().position(|s| s.id == seg.collider_id) else {
                continue;
            };
            let surface = &mut self.surfaces[index];
            if surface.frozen {
                continue;
            }
            surface.exposed = true;
            self.landings.push(Landing {
                surface: index,
                x0: seg.x0,
                x1: seg.x1,
                top: seg.y - reach,
                bottom: seg.y + surface.ledge.corner_radius + 8.0,
                in_front: seg.kind != FpColliderKind::ScreenBottom,
            });
        }
    }

    fn tick(&mut self, remaining: u32, interactive: bool) {
        self.time_seconds += TICK;
        self.ticks = self.ticks.wrapping_add(1);

        // Spread this frame's pointer travel evenly over its ticks.
        let from = self.cursor_pos;
        for axis in 0..2 {
            let travel = (self.cursor_target[axis] - from[axis]) / remaining as f32;
            self.cursor_pos[axis] += travel;
            // Pointer events arrive in bursts; smooth over ~30 ms so the speed is steady.
            let blend = 1.0 - (-TICK / 0.03_f32).exp();
            self.cursor_vel[axis] += (travel / TICK - self.cursor_vel[axis]) * blend;
        }
        let stroke = Stroke {
            from,
            to: self.cursor_pos,
            velocity: self.cursor_vel,
            radius: self.config.cursor_radius,
        };
        let interact = interactive && self.cursor_valid && self.config.cursor_interaction != 0;

        if interact && from != self.cursor_pos {
            let speed = self.cursor_vel[0].hypot(self.cursor_vel[1]);
            // Air picks up part of the pointer's speed and never moves faster than a stiff breeze.
            let carried = 0.42 * speed.min(900.0) / speed.max(1.0);
            let velocity = [self.cursor_vel[0] * carried, self.cursor_vel[1] * carried];
            let radius = 30.0 + 2.2 * self.config.cursor_radius;
            self.air.stir(from, self.cursor_pos, velocity, radius);
        }
        if self.ticks.is_multiple_of(2) {
            self.air.step(TICK * 2.0);
        }

        self.release_loose_flakes();
        self.replenish_flakes();
        self.step_flakes();
        self.step_clumps();
        self.step_powder();

        let max_h = self.config.max_snow_height;
        let melt = if self.config.enabled == 0 {
            4.2_f32.max(self.config.melt_speed)
        } else {
            self.config.melt_speed
        };
        for i in (0..self.falling.len()).rev() {
            if !self.falling[i].fall_apart(TICK, &mut self.rng, &mut self.debris) {
                self.falling.swap_remove(i);
            }
        }
        let landings = &self.landings;
        let pointer = interact.then_some(self.cursor_pos);
        for (index, surface) in self.surfaces.iter_mut().enumerate() {
            if surface.frozen {
                continue;
            }
            surface.ride(TICK, &mut self.rng, &mut self.debris);
            if surface.slippery {
                surface.slide_off(TICK, self.time_seconds);
            } else if surface.kind == FpColliderKind::Panel {
                surface.heave(pointer, TICK, &mut self.rng, &mut self.debris);
            }
            surface.relax(TICK, max_h, melt, &mut self.rng, &mut self.debris);
            if interact && surface.exposed {
                let visible = |x: f32| {
                    landings
                        .iter()
                        .any(|l| l.surface == index && x >= l.x0 && x <= l.x1)
                };
                surface.brush(&stroke, visible, max_h, &mut self.rng, &mut self.debris);
            }
        }
    }

    fn target_flake_count(&self) -> usize {
        if self.config.enabled == 0 {
            return 0;
        }
        let area_mpix = (self.bounds[2] * self.bounds[3] / 1_000_000.0).clamp(0.5, 10.0);
        let base = (area_mpix * 360.0 * self.config.intensity).round() as usize;
        base.clamp(80, MAX_FLAKES)
    }

    fn replenish_flakes(&mut self) {
        let missing = self.target_flake_count().saturating_sub(self.flakes.len());
        if missing == 0 {
            return;
        }
        // Fill the whole sky when snow starts so it's immediately alive; trickle in afterwards.
        let anywhere = std::mem::take(&mut self.seed_whole_sky);
        let count = if anywhere { missing } else { missing.min(2) };
        for _ in 0..count {
            if let Some(f) = self.make_flake(anywhere) {
                self.flakes.push(f);
            }
        }
    }

    /// Turns flakes shaken out of a drift into falling ones. They come on top of the usual number
    /// and are gone once they land.
    fn release_loose_flakes(&mut self) {
        while let Some(loose) = self.debris.flakes.pop() {
            if self.flakes.len() >= MAX_FLAKES + EXTRA_FLAKES {
                self.debris.flakes.clear();
                break;
            }
            let Some(mut f) = self.make_flake(false) else {
                continue;
            };
            [f.x, f.y] = loose.pos;
            [f.vx, f.vy] = loose.vel;
            self.flakes.push(f);
        }
    }

    /// A new flake at the skyline, or anywhere below it. `None` if it would start out of sight.
    fn make_flake(&mut self, anywhere: bool) -> Option<Flake> {
        // Mostly distant specks with a few close hero flakes.
        let depth = self.rng.f32().powf(1.5);
        let radius = flake_radius(
            depth,
            self.config.min_flake_size,
            self.config.max_flake_size,
        ) * self.rng.range(0.9, 1.1);
        let [bx, by, bw, bh] = self.bounds;
        let spawn_y = self.effective_spawn_y();
        let mut x = self.rng.range(bx - 60.0, bx + bw + 60.0);
        let y = if anywhere {
            self.rng.range(spawn_y, by + bh)
        } else {
            spawn_y + self.rng.range(0.0, 16.0)
        };
        for _ in 0..4 {
            if !self.is_frozen(x, y) {
                break;
            }
            x = self.rng.range(bx, bx + bw);
        }
        if self.is_frozen(x, y) {
            return None;
        }
        let fall = (24.0 + 62.0 * depth) * self.rng.range(0.8, 1.2) * self.config.fall_speed;
        let base_spin = self.rng.range(-0.9, 0.9);
        Some(Flake {
            x,
            y,
            vx: self.config.wind * (0.4 + 0.7 * depth),
            vy: fall,
            radius,
            depth,
            rotation: self.rng.range(0.0, TAU),
            spin: base_spin,
            base_spin,
            phase: self.rng.range(0.0, TAU),
            flutter_freq: self.rng.range(0.7, 1.7),
            flutter: self.rng.range(4.0, 17.0) * (0.45 + 0.55 * depth),
            fall,
            seed: self.rng.f32(),
            alpha: (0.40 + 0.52 * depth).clamp(0.35, 0.94),
        })
    }

    #[inline]
    fn is_frozen(&self, x: f32, y: f32) -> bool {
        self.frozen.iter().any(|r| r.contains(x, y))
    }

    fn step_flakes(&mut self) {
        let [bx, by, bw, bh] = self.bounds;
        let left_limit = bx - 90.0;
        let right_limit = bx + bw + 90.0;
        let bottom_limit = by + bh + 16.0;
        let t = self.time_seconds;
        let wind = self.config.wind;
        let turbulence = self.config.turbulence;
        let target = self.target_flake_count();
        let stirred = self.air.is_moving();
        let any_frozen = !self.frozen.is_empty();
        let ease = 1.0 - (-2.6 * TICK).exp();

        let mut i = 0;
        while i < self.flakes.len() {
            let mut f = self.flakes[i];
            if any_frozen && self.is_frozen(f.x, f.y) {
                i += 1;
                continue;
            }

            // Moving by last tick's velocity first makes this land exactly where the vertex
            // shader has been drawing the flake.
            let prev_y = f.y;
            f.x += f.vx * TICK;
            f.y += f.vy * TICK;
            f.rotation += f.spin * TICK;

            // Broad gusts travel across the screen, so neighbours drift together; each flake
            // adds its own flutter, dipping as it swings like a falling leaf.
            let gust = fast_sin(f.x * 0.0023 + f.y * 0.0011 - t * 0.43) * 13.0
                + fast_sin(f.x * 0.0009 - f.y * 0.0019 + t * 0.21 + 1.3) * 10.0;
            let swing = f.phase + t * f.flutter_freq;
            let mut want_x = (wind + gust * turbulence) * (0.4 + 0.7 * f.depth)
                + fast_sin(swing) * f.flutter * turbulence;
            let mut want_y = f.fall + fast_sin(swing * 2.0 + 0.8) * f.flutter * 0.32 * turbulence;
            let mut follow = ease;
            if stirred {
                let air = self.air.sample(f.x, f.y);
                let strength = air[0].abs() + air[1].abs();
                if strength > 1.0 {
                    want_x += air[0];
                    want_y += air[1];
                    follow = (follow * (1.0 + strength * 0.03)).min(0.12);
                }
            }
            f.vx += (want_x - f.vx) * follow;
            f.vy += (want_y - f.vy) * follow;
            f.spin += (f.base_spin + f.vx * 0.012 - f.spin) * ease;

            // Wrap horizontally so wind never leaves an empty wedge on one side of the monitor.
            if f.x < left_limit {
                f.x = right_limit - 2.0;
            } else if f.x > right_limit {
                f.x = left_limit + 2.0;
            }

            let behind = f.seed < PASS_BEHIND
                || (self.config.foreground_layer != 0 && f.depth < BACKGROUND_DEPTH_SPLIT);
            let landed = if f.y > prev_y {
                self.find_landing(f.x, prev_y, f.y, behind)
            } else {
                None
            };
            if let Some((index, y)) = landed {
                let mass = (0.7 + f.radius * 0.55) * self.config.accumulation_rate;
                self.surfaces[index].deposit(f.x, mass, f.radius, &mut self.rng);
                self.settle(&f, y);
            }

            let gone =
                landed.is_some() || f.y > bottom_limit || (any_frozen && self.is_frozen(f.x, f.y));
            if !gone {
                self.flakes[i] = f;
                i += 1;
                continue;
            }
            match (self.flakes.len() <= target)
                .then(|| self.make_flake(false))
                .flatten()
            {
                Some(fresh) => {
                    self.flakes[i] = fresh;
                    i += 1;
                }
                None => {
                    self.flakes.swap_remove(i);
                }
            }
        }
    }

    /// First snow surface crossed while falling from `prev_y` to `y` at `x`.
    #[inline]
    fn find_landing(&self, x: f32, prev_y: f32, y: f32, behind: bool) -> Option<(usize, f32)> {
        for l in &self.landings {
            if y < l.top || prev_y > l.bottom || x < l.x0 || x > l.x1 || (behind && l.in_front) {
                continue;
            }
            let s = &self.surfaces[l.surface];
            if s.magnified {
                continue;
            }
            let crest = s.baseline_y_at(x) - s.height_at(x) * 0.85;
            if prev_y <= crest + 2.5 && y >= crest {
                return Some((l.surface, crest));
            }
        }
        None
    }

    /// Lets a landed flake melt into the drift instead of blinking out.
    fn settle(&mut self, f: &Flake, y: f32) {
        if self.debris.powder.len() >= crate::surface::MAX_POWDER {
            return;
        }
        self.debris.powder.push(Powder {
            x: f.x,
            y,
            vx: 0.0,
            vy: 0.0,
            radius: f.radius * 0.95,
            growth: 0.0,
            alpha: f.alpha * 0.8,
            life: 0.4,
            max_life: 0.4,
            seed: f.seed,
            background: f.depth < BACKGROUND_DEPTH_SPLIT,
        });
    }

    fn step_clumps(&mut self) {
        let [bx, by, bw, bh] = self.bounds;
        let bottom_limit = by + bh + 24.0;
        let wind = self.config.wind;
        let mut i = 0;
        while i < self.debris.clumps.len() {
            let mut c = self.debris.clumps[i];
            let prev_y = c.y;
            c.x += c.vx * TICK;
            c.y += c.vy * TICK;
            c.rotation += c.spin * TICK;
            // Bigger lumps fall faster before air drag balances gravity.
            let drag = GRAVITY / c.terminal_speed();
            let air = self.air.sample(c.x, c.y);
            c.vx += (wind * 0.5 + air[0] * 0.6 - c.vx) * drag * 0.6 * TICK;
            c.vy += (GRAVITY + air[1] * 0.6 - c.vy * drag) * TICK;

            // Lumps crumble a little on the way down.
            if self.rng.chance(1.6 * TICK) {
                let trail = [c.vx * 0.3, c.vy * 0.25];
                self.debris.puff(&mut self.rng, [c.x, c.y], trail, 0.6);
            }

            let landed = if c.vy > 0.0 {
                self.find_landing(c.x, prev_y, c.y, false)
            } else {
                None
            };
            if let Some((index, y)) = landed {
                self.surfaces[index].deposit(c.x, c.mass, c.radius * 1.3, &mut self.rng);
                if c.radius > 1.8 {
                    let push = [self.rng.range(-22.0, 22.0), self.rng.range(-20.0, -4.0)];
                    self.debris.puff(&mut self.rng, [c.x, y], push, 0.9);
                }
            }
            let gone = landed.is_some()
                || c.y > bottom_limit
                || c.x < bx - 200.0
                || c.x > bx + bw + 200.0
                || self.is_frozen(c.x, c.y);
            if gone {
                self.debris.clumps.swap_remove(i);
            } else {
                self.debris.clumps[i] = c;
                i += 1;
            }
        }
    }

    fn step_powder(&mut self) {
        let wind = self.config.wind;
        let air = &self.air;
        self.debris.powder.retain_mut(|p| {
            p.life -= TICK;
            if p.growth > 0.0 {
                let a = air.sample(p.x, p.y);
                p.vx += (wind * 0.6 + a[0] - p.vx) * 3.2 * TICK;
                p.vy += (16.0 + a[1] - p.vy) * 3.2 * TICK;
                p.x += p.vx * TICK;
                p.y += p.vy * TICK;
                p.radius += p.growth * TICK;
            }
            p.life > 0.0
        });
    }

    fn build_highlight(&mut self, pick_mode: bool) {
        self.highlight_vertices.clear();
        if !pick_mode || !self.cursor_valid {
            return;
        }
        let Some((idx, res)) = pick_collider_at(
            &self.frame_colliders,
            self.cursor_target[0],
            self.cursor_target[1],
        ) else {
            return;
        };
        let c = self.frame_colliders[idx];
        let pad = 4.0_f32;
        let cx = c.x + c.width * 0.5;
        let cy = c.y + c.height * 0.5;
        let hx = c.width * 0.5;
        let hy = c.height * 0.5;
        let qx = hx + pad;
        let qy = hy + pad;
        let params = [
            hx,
            hy,
            c.corner_radius.max(4.0),
            f32::from(res.already_ignored),
        ];

        let v = |lx: f32, ly: f32| HighlightVertex {
            pos_local: [cx + lx, cy + ly, lx, ly],
            box_params: params,
        };
        let tl = v(-qx, -qy);
        let tr = v(qx, -qy);
        let bl = v(-qx, qy);
        let br = v(qx, qy);
        self.highlight_vertices
            .extend_from_slice(&[tl, bl, br, tl, br, tr]);
    }

    fn pack_instances(&mut self) {
        self.background_instances.clear();
        self.foreground_instances.clear();
        self.instances_generation += 1;

        let draw_bg = self.config.background_layer != 0;
        let draw_fg = self.config.foreground_layer != 0;
        let spawn_y = self.effective_spawn_y();
        let frozen = &self.frozen;
        let (background, foreground) = (
            &mut self.background_instances,
            &mut self.foreground_instances,
        );
        let mut push = |behind: bool, inst: FlakeInstance| {
            let [x, y, ..] = inst.pos_radius_rot;
            if frozen.iter().any(|r| r.contains(x, y)) {
                return;
            }
            if !draw_fg || behind {
                if draw_bg {
                    background.push(inst);
                }
            } else {
                foreground.push(inst);
            }
        };

        for f in &self.flakes {
            // Fade in below the skyline so flakes never pop into existence.
            let t = ((f.y - spawn_y) / 40.0).clamp(0.0, 1.0);
            let alpha = f.alpha * t * t * (3.0 - 2.0 * t);
            if alpha >= 0.005 {
                push(
                    f.depth < BACKGROUND_DEPTH_SPLIT,
                    FlakeInstance {
                        pos_radius_rot: [f.x, f.y, f.radius, f.rotation],
                        motion: [f.vx, f.vy, f.spin, alpha],
                        style: [f.depth, f.seed, 0.0, 0.0],
                    },
                );
            }
        }
        for p in &self.debris.powder {
            let fade = (p.life / p.max_life).clamp(0.0, 1.0);
            push(
                p.background,
                FlakeInstance {
                    pos_radius_rot: [p.x, p.y, p.radius, 0.0],
                    motion: [p.vx, p.vy, 0.0, p.alpha * fade * fade * (3.0 - 2.0 * fade)],
                    style: [0.6, p.seed, 1.0, 0.0],
                },
            );
        }
        for c in &self.debris.clumps {
            push(
                false,
                FlakeInstance {
                    // The quad leaves room for the lump's uneven outline.
                    pos_radius_rot: [c.x, c.y, c.radius * 1.35, c.rotation],
                    motion: [c.vx, c.vy, c.spin, 0.96],
                    style: [0.9, c.seed, 2.0, 0.0],
                },
            );
        }
    }

    fn pack_plasmoid_masks(&mut self) {
        self.plasmoid_mask_rects = [[0.0; 4]; MAX_PLASMOID_MASKS];
        self.plasmoid_mask_radii = [[0.0; 4]; MAX_PLASMOID_MASKS / 4];
        let cards = self
            .frame_colliders
            .iter()
            .filter(|c| c.kind == FpColliderKind::Plasmoid && c.width > 8.0 && c.height > 8.0)
            .take(MAX_PLASMOID_MASKS);
        let mut count = 0;
        for c in cards {
            self.plasmoid_mask_rects[count] = [
                c.x + c.width * 0.5,
                c.y + c.height * 0.5,
                c.width * 0.5,
                c.height * 0.5,
            ];
            // Glass cards are marked by a negative radius.
            self.plasmoid_mask_radii[count / 4][count % 4] = if c.glass != 0 {
                -1.0 - c.corner_radius
            } else {
                c.corner_radius
            };
            count += 1;
        }
        self.plasmoid_mask_count = count as u32;
    }

    fn pack_snowcaps(&mut self) {
        self.snowcap_vertices.clear();
        self.snowcap_ranges.clear();
        self.snowcaps_generation += 1;
        let on_ledges = self.frame_colliders.iter().filter_map(|c| {
            let surface = self.surfaces.iter().find(|s| s.id == c.id)?;
            surface.exposed.then_some((c.id, c.kind, surface))
        });
        // Falling drifts belong to no window anymore; id 0 is never a collider, and the plasmoid
        // kind draws them right above the wallpaper.
        let falling = self
            .falling
            .iter()
            .map(|s| (0, FpColliderKind::Plasmoid, s));
        for (collider_id, kind, surface) in on_ledges.chain(falling) {
            if surface.total_mass < MIN_VISIBLE_SNOW {
                continue;
            }
            let (start, count) = surface.emit_vertices(&mut self.snowcap_vertices);
            if count > 0 {
                let l = &surface.ledge;
                let tallest = surface.cells.iter().fold(0.0_f32, |a, &h| a.max(h));
                self.snowcap_ranges.push(SnowcapRange {
                    collider_id,
                    kind,
                    bounds: [
                        l.x0 - 2.0,
                        l.y - tallest - 5.0,
                        l.width + 4.0,
                        tallest + l.corner_radius + 10.0,
                    ],
                    start,
                    count,
                });
            }
        }
    }

    /// Area a collider's snowcap may currently draw into.
    pub fn snowcap_bounds(&self, collider_id: u64) -> Option<[f32; 4]> {
        self.snowcap_ranges
            .iter()
            .find(|r| r.collider_id == collider_id)
            .map(|r| r.bounds)
    }

    fn update_stats(&mut self) {
        self.stats = FpStats {
            active_flakes: self.flakes.len() as u32,
            active_clumps: self.debris.clumps.len() as u32,
            active_puffs: self.debris.powder.len() as u32,
            active_surfaces: self.snowcap_ranges.len() as u32,
            exposed_segments: self.exposed.len() as u32,
            background_instances: self.background_instances.len() as u32,
            foreground_instances: self.foreground_instances.len() as u32,
            snowcap_vertices: self.snowcap_vertices.len() as u32,
            total_snow_mass: self.surfaces.iter().map(|s| s.total_mass).sum(),
        };
    }
}

fn flake_radius(depth: f32, min: f32, max: f32) -> f32 {
    min + depth.powf(1.25) * (max - min)
}

#[cfg(test)]
mod tests {
    use super::*;

    const HZ: f32 = 60.0;

    fn collider(id: u64, rect: [f32; 4], kind: FpColliderKind) -> FpCollider {
        FpCollider {
            id,
            x: rect[0],
            y: rect[1],
            width: rect[2],
            height: rect[3],
            corner_radius: 8.0,
            kind,
            ignored: 0,
            occludes: u8::from(kind != FpColliderKind::ScreenBottom),
            accumulates: 1,
            glass: 0,
        }
    }

    fn input(dt: f32) -> FpFrameInput {
        FpFrameInput {
            dt_seconds: dt,
            bounds_x: 0.0,
            bounds_y: 0.0,
            bounds_width: 1280.0,
            bounds_height: 720.0,
            spawn_base_y: 0.0,
            cursor_x: 20.0,
            cursor_y: 700.0,
            cursor_valid: 1,
            paused: 0,
            pick_mode: 0,
            _pad: 0,
            colliders: std::ptr::null(),
            collider_count: 0,
            frozen: std::ptr::null(),
            frozen_count: 0,
        }
    }

    fn run(engine: &mut ParticleEngine, colliders: &[FpCollider], seconds: f32) {
        for _ in 0..(seconds * HZ) as usize {
            engine.step(&input(1.0 / HZ), colliders, &[]);
        }
    }

    fn snow_on(engine: &ParticleEngine, id: u64) -> f32 {
        engine
            .surfaces
            .iter()
            .find(|s| s.id == id)
            .map_or(0.0, |s| s.total_mass)
    }

    #[test]
    fn snow_accumulates_and_drops_when_ignored() {
        let mut engine = ParticleEngine::default();
        let mut colliders = [
            collider(101, [100.0, 300.0, 300.0, 200.0], FpColliderKind::Plasmoid),
            collider(202, [500.0, 250.0, 500.0, 360.0], FpColliderKind::Window),
        ];
        run(&mut engine, &colliders, 8.0);
        assert!(engine.stats.active_flakes > 100);
        assert!(snow_on(&engine, 101) > 5.0 && snow_on(&engine, 202) > 5.0);
        assert_eq!(engine.stats.active_surfaces, 2);

        colliders[0].ignored = 1;
        let mut inp = input(1.0 / HZ);
        inp.pick_mode = 1;
        inp.cursor_x = 200.0;
        inp.cursor_y = 350.0;
        engine.step(&inp, &colliders, &[]);
        assert_eq!(engine.highlight_vertices.len(), 6);
        assert_eq!(snow_on(&engine, 101), 0.0);
        assert_eq!(engine.falling.len(), 1);
        let picked = engine.pick_at(200.0, 350.0);
        assert_eq!((picked.hit, picked.already_ignored), (1, 1));
        assert_eq!(picked.collider_id, 101);
        for _ in 0..80 {
            engine.step(&inp, &colliders, &[]);
        }
        assert!(engine.falling.is_empty() && !engine.debris.clumps.is_empty());
    }

    #[test]
    fn hovered_dock_knocks_snow_off_once() {
        let mut engine = ParticleEngine::default();
        let dock = |grow: f32| {
            let rect = [500.0 - grow, 640.0, 280.0 + 2.0 * grow, 52.0];
            [collider(1, rect, FpColliderKind::Panel)]
        };
        run(&mut engine, &dock(0.0), 60.0);
        assert!(snow_on(&engine, 1) > 100.0);

        let mut inp = input(1.0 / HZ);
        inp.cursor_x = 640.0;
        inp.cursor_y = 660.0;
        let mut late_kicks = 0;
        for i in 0..240 {
            engine.step(&inp, &dock((i as f32 * 2.0).min(30.0)), &[]);
            if i > 70 {
                let clumps = &engine.debris.clumps;
                late_kicks += clumps.iter().filter(|c| c.vy < 0.0).count();
            }
        }
        // A last straggler is fine; a fountain is not.
        assert!(late_kicks < 20, "{late_kicks}");

        // Snow settles again once the pointer has left.
        let before = snow_on(&engine, 1);
        run(&mut engine, &dock(0.0), 20.0);
        assert!(snow_on(&engine, 1) > before + 10.0);
    }

    #[test]
    fn some_flakes_fall_behind_windows() {
        let mut engine = ParticleEngine::default();
        let window = [collider(
            1,
            [0.0, 300.0, 1280.0, 420.0],
            FpColliderKind::Window,
        )];
        run(&mut engine, &window, 25.0);
        let behind = engine.flakes.iter().filter(|f| f.y > 360.0).count();
        let above = engine.flakes.iter().filter(|f| f.y < 300.0).count();
        assert!(behind > 30 && behind < above, "{behind} of {above}");
    }

    #[test]
    fn disabling_snow_melts_accumulation_cleanly() {
        let mut engine = ParticleEngine::default();
        let window = [collider(
            1,
            [0.0, 400.0, 1280.0, 200.0],
            FpColliderKind::Window,
        )];
        run(&mut engine, &window, 5.0);
        let peak = engine.stats.total_snow_mass;
        assert!(peak > 5.0);
        let mut cfg = engine.config();
        cfg.enabled = 0;
        engine.set_config(cfg);
        run(&mut engine, &window, 40.0);
        assert_eq!(engine.stats.total_snow_mass, 0.0);
        assert!(!engine.is_visually_active());
    }

    #[test]
    fn physics_does_not_depend_on_refresh_rate() {
        let window = [collider(
            1,
            [200.0, 300.0, 800.0, 200.0],
            FpColliderKind::Window,
        )];
        let mass_at = |hz: f32| {
            let mut engine = ParticleEngine::default();
            for _ in 0..(20.0 * hz) as usize {
                engine.step(&input(1.0 / hz), &window, &[]);
            }
            engine.stats.total_snow_mass
        };
        let (slow, fast) = (mass_at(60.0), mass_at(255.0));
        assert!((slow / fast - 1.0).abs() < 0.12, "{slow} vs {fast}");
    }

    #[test]
    fn packed_flakes_move_continuously_across_ticks() {
        let mut engine = ParticleEngine::default();
        engine.step(&input(TICK * 1.01), &[], &[]);
        // Where the GPU draws a flake just before a tick is where the tick puts it.
        let drawn: Vec<[f32; 2]> = engine
            .flakes
            .iter()
            .map(|f| [f.x + f.vx * TICK, f.y + f.vy * TICK])
            .collect();
        engine.step(&input(TICK), &[], &[]);
        let jumps = engine
            .flakes
            .iter()
            .zip(&drawn)
            .filter(|(f, d)| (f.x - d[0]).abs() + (f.y - d[1]).abs() > 0.01)
            .count();
        // Only flakes that left the screen and started over may jump.
        assert!(jumps < 10, "{jumps} flakes jumped");
    }

    #[test]
    fn swiping_the_cursor_sweeps_flakes_along_and_lets_them_settle() {
        let mut engine = ParticleEngine::default();
        engine.step(&input(1.0 / HZ), &[], &[]);
        let near = |e: &ParticleEngine| {
            let picked: Vec<f32> = e
                .flakes
                .iter()
                .filter(|f| (300.0..900.0).contains(&f.x) && (330.0..390.0).contains(&f.y))
                .map(|f| f.vx)
                .collect();
            picked.iter().sum::<f32>() / picked.len() as f32
        };
        let mut inp = input(1.0 / HZ);
        inp.cursor_x = 250.0;
        inp.cursor_y = 360.0;
        inp.cursor_valid = 0;
        engine.step(&inp, &[], &[]);
        inp.cursor_valid = 1;
        let calm = near(&engine);
        for _ in 0..45 {
            inp.cursor_x += 14.0;
            engine.step(&inp, &[], &[]);
        }
        assert!(near(&engine) > calm + 25.0, "{} vs {calm}", near(&engine));
        for _ in 0..(12.0 * HZ) as usize {
            engine.step(&inp, &[], &[]);
        }
        assert!(!engine.air.is_moving());
        assert!((near(&engine) - calm).abs() < 25.0);
    }

    #[test]
    fn frozen_outputs_keep_their_snow_untouched() {
        let mut engine = ParticleEngine::default();
        let windows = [
            collider(1, [100.0, 300.0, 400.0, 200.0], FpColliderKind::Window),
            collider(2, [740.0, 300.0, 400.0, 200.0], FpColliderKind::Window),
        ];
        run(&mut engine, &windows, 10.0);
        let kept = snow_on(&engine, 1);
        assert!(kept > 5.0);

        // Window 1 goes fullscreen on the left output: it stops being a collider there.
        let left = [FpRect {
            x: 0.0,
            y: 0.0,
            width: 640.0,
            height: 720.0,
        }];
        for _ in 0..600 {
            engine.step(&input(1.0 / HZ), &windows[1..], &left);
        }
        assert_eq!(snow_on(&engine, 1), kept);
        assert!(
            engine
                .background_instances
                .iter()
                .all(|f| !(0.0..639.0).contains(&f.pos_radius_rot[0]))
        );
        assert!(engine.snowcap_bounds(1).is_none());

        engine.step(&input(0.001), &windows, &[]);
        assert_eq!(snow_on(&engine, 1), kept);
        assert!(engine.snowcap_bounds(1).is_some());
    }

    #[test]
    fn bottom_snowbank_stays_behind_windows_unless_asked() {
        let mut engine = ParticleEngine::default();
        let colliders = [
            collider(1, [0.0, 0.0, 1280.0, 720.0], FpColliderKind::Window),
            collider(9, [0.0, 720.0, 1280.0, 4.0], FpColliderKind::ScreenBottom),
        ];
        engine.step(&input(1.0 / HZ), &colliders, &[]);
        assert!(!engine.exposed.iter().any(|s| s.collider_id == 9));

        let mut cfg = engine.config();
        cfg.screen_bottom_in_front = 1;
        engine.set_config(cfg);
        engine.step(&input(1.0 / HZ), &colliders, &[]);
        assert!(engine.exposed.iter().any(|s| s.collider_id == 9));
    }

    #[test]
    fn custom_flake_size_range_clamps_and_updates_live_flakes() {
        let mut engine = ParticleEngine::default();
        engine.step(&input(1.0 / HZ), &[], &[]);
        let mut cfg = engine.config();
        cfg.min_flake_size = 5.0;
        cfg.max_flake_size = 3.0; // inverted on purpose -> max clamped to min
        engine.set_config(cfg);
        assert_eq!(engine.config().min_flake_size, 5.0);
        assert_eq!(engine.config().max_flake_size, 5.0);
        assert!(!engine.flakes.is_empty());
        for f in &engine.flakes {
            assert!((f.radius - 5.0).abs() < 1e-4);
        }
    }
}
