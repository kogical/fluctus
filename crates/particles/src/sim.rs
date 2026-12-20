// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Core particle simulation and backend-agnostic GPU draw-list packing.
// Fixed-capacity pools and reused scratch vectors guarantee zero heap allocations per frame.

use std::collections::HashMap;
use std::f32::consts::TAU;

use crate::core::{
    FlakeInstance, FpCollider, FpColliderKind, FpConfig, FpFrameInput, FpPickResult, FpStats,
    HighlightVertex, MAX_PLASMOID_MASKS, SnowcapVertex,
};
use crate::occlusion::{
    ExposedSegment, extract_exposed_segments, pick_collider_at, usable_top_span,
};
use crate::surface::{ColliderSurface, MIN_VISIBLE_SNOW, ShedFlake};

const MAX_FLAKES: usize = 2400;
const MAX_PUFFS: usize = 320;
/// Depth threshold separating background snow (drawn behind open windows) from foreground snow.
const BACKGROUND_DEPTH_SPLIT: f32 = 0.38;

/// Fast, tiny, deterministic PRNG (Xoshiro128++).
#[derive(Debug, Clone)]
struct Rng {
    s: [u32; 4],
}

impl Rng {
    fn new(seed: u64) -> Self {
        let mut z = seed;
        let mut next_u32 = || {
            z = z.wrapping_add(0x9E37_79B9_7F4A_7C15);
            let mut x = z;
            x = (x ^ (x >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
            x = (x ^ (x >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
            ((x ^ (x >> 31)) >> 32) as u32
        };
        Self {
            s: [next_u32(), next_u32(), next_u32(), next_u32()],
        }
    }

    #[inline]
    fn next_u32(&mut self) -> u32 {
        let result = self.s[0]
            .wrapping_add(self.s[3])
            .rotate_left(7)
            .wrapping_add(self.s[0]);
        let t = self.s[1] << 9;
        self.s[2] ^= self.s[0];
        self.s[3] ^= self.s[1];
        self.s[1] ^= self.s[2];
        self.s[0] ^= self.s[3];
        self.s[2] ^= t;
        self.s[3] = self.s[3].rotate_left(11);
        result
    }

    /// Uniform float in `[0.0, 1.0)`.
    #[inline]
    fn f32(&mut self) -> f32 {
        ((self.next_u32() >> 8) as f32) * (1.0 / 16_777_216.0)
    }

    #[inline]
    fn range(&mut self, lo: f32, hi: f32) -> f32 {
        lo + (hi - lo) * self.f32()
    }
}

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
    sway_freq: f32,
    sway_amp: f32,
    seed: f32,
    alpha: f32,
    /// Short grace period after shedding from a ledge so it doesn't immediately re-stick.
    no_collide_timer: f32,
    /// Decaying dust-kick burst (`1.0 -> 0.0` over ~0.35 s) for rapid air-drag & spin damping.
    kick: f32,
}

#[derive(Debug, Clone, Copy)]
struct Puff {
    x: f32,
    y: f32,
    vx: f32,
    vy: f32,
    radius: f32,
    life: f32,
    max_life: f32,
    seed: f32,
    background: bool,
}

/// Vertex slice `[start, start + count)` inside `ParticleEngine::snowcap_vertices` for one collider.
#[derive(Debug, Clone, Copy)]
pub struct SnowcapRange {
    pub collider_id: u64,
    pub kind: FpColliderKind,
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
    prev_cursor_pos: [f32; 2],
    cursor_pos: [f32; 2],
    cursor_vel: [f32; 2],
    cursor_valid: bool,
    initialized_bounds: bool,

    flakes: Vec<Flake>,
    puffs: Vec<Puff>,
    surfaces: HashMap<u64, ColliderSurface>,

    // Per-frame scratch & occlusion state (reused, zero hot-loop allocations).
    frame_colliders: Vec<FpCollider>,
    exposed: Vec<ExposedSegment>,
    scratch_a: Vec<(f32, f32)>,
    scratch_b: Vec<(f32, f32)>,
    shed_queue: Vec<ShedFlake>,
    stale_ids: Vec<u64>,

    // Packed GPU upload buffers (read directly by OpenGL or Vulkan backend).
    pub background_instances: Vec<FlakeInstance>,
    pub foreground_instances: Vec<FlakeInstance>,
    pub snowcap_vertices: Vec<SnowcapVertex>,
    pub snowcap_ranges: Vec<SnowcapRange>,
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
            bounds: [0.0, 0.0, 1920.0, 1080.0],
            spawn_base_y: 0.0,
            prev_cursor_pos: [0.0, 0.0],
            cursor_pos: [0.0, 0.0],
            cursor_vel: [0.0, 0.0],
            cursor_valid: false,
            initialized_bounds: false,
            flakes: Vec::with_capacity(MAX_FLAKES),
            puffs: Vec::with_capacity(MAX_PUFFS),
            surfaces: HashMap::with_capacity(32),
            frame_colliders: Vec::with_capacity(64),
            exposed: Vec::with_capacity(128),
            scratch_a: Vec::with_capacity(32),
            scratch_b: Vec::with_capacity(32),
            shed_queue: Vec::with_capacity(256),
            stale_ids: Vec::with_capacity(32),
            background_instances: Vec::with_capacity(MAX_FLAKES),
            foreground_instances: Vec::with_capacity(MAX_FLAKES),
            snowcap_vertices: Vec::with_capacity(8192),
            snowcap_ranges: Vec::with_capacity(64),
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
        if size_changed {
            // Immediately reflect min/max size tweaks on live flakes so Apply feels instant.
            let span = max_size - min_size;
            for f in &mut self.flakes {
                f.radius = (min_size + f.depth * span).clamp(min_size, max_size);
            }
        }
    }

    /// Logical Y coordinate where snowflakes materialize (below any top bar + user sky height).
    #[inline]
    fn effective_spawn_y(&self) -> f32 {
        let bottom = self.bounds[1] + self.bounds[3];
        let base = self.spawn_base_y.clamp(self.bounds[1], bottom - 32.0);
        let span = (bottom - base).max(32.0);
        base + span * self.config.spawn_top_fraction
    }

    pub fn time_seconds(&self) -> f32 {
        self.time_seconds
    }

    pub fn cursor_pos(&self) -> [f32; 2] {
        self.cursor_pos
    }

    /// Returns true if the engine has visible flakes, puffs, snowcaps, or pick highlight to draw.
    pub fn is_visually_active(&self) -> bool {
        self.config.enabled != 0
            || !self.flakes.is_empty()
            || !self.puffs.is_empty()
            || !self.snowcap_vertices.is_empty()
            || !self.highlight_vertices.is_empty()
    }

    /// Immediately bursts all settled snow into falling flakes.
    pub fn clear_accumulation(&mut self) {
        self.shed_queue.clear();
        for surface in self.surfaces.values_mut() {
            surface.burst_all(&mut self.shed_queue);
        }
        self.spawn_shed_flakes();
    }

    /// Bursts snow off one specific collider (called immediately when the user clicks to ignore it).
    pub fn burst_collider(&mut self, collider_id: u64) {
        self.shed_queue.clear();
        if let Some(surface) = self.surfaces.get_mut(&collider_id) {
            surface.burst_all(&mut self.shed_queue);
        }
        self.spawn_shed_flakes();
    }

    /// Top-most pickable collider at `(x, y)` from the most recently stepped frame.
    pub fn pick_at(&self, x: f32, y: f32) -> FpPickResult {
        pick_collider_at(&self.frame_colliders, x, y)
            .map(|(_, res)| res)
            .unwrap_or_default()
    }

    /// Steps the simulation by one frame and packs flat GPU vertex/instance slices.
    pub fn step(&mut self, input: &FpFrameInput, colliders: &[FpCollider]) {
        let dt = input.dt_seconds.clamp(0.0, 0.05);
        if input.bounds_width > 1.0 && input.bounds_height > 1.0 {
            self.bounds = [
                input.bounds_x,
                input.bounds_y,
                input.bounds_width,
                input.bounds_height,
            ];
            self.spawn_base_y = input
                .spawn_base_y
                .clamp(input.bounds_y, input.bounds_y + input.bounds_height - 32.0);
        }

        // Update cursor velocity smoothly and preserve previous position for swept brushing.
        if input.cursor_valid != 0 {
            if self.cursor_valid && dt > 1e-4 {
                self.prev_cursor_pos = self.cursor_pos;
                let raw_vx = (input.cursor_x - self.cursor_pos[0]) / dt;
                let raw_vy = (input.cursor_y - self.cursor_pos[1]) / dt;
                let blend = (dt * 18.0).clamp(0.0, 1.0);
                self.cursor_vel[0] += (raw_vx - self.cursor_vel[0]) * blend;
                self.cursor_vel[1] += (raw_vy - self.cursor_vel[1]) * blend;
            } else {
                self.prev_cursor_pos = [input.cursor_x, input.cursor_y];
                self.cursor_vel = [0.0, 0.0];
            }
            self.cursor_pos = [input.cursor_x, input.cursor_y];
            self.cursor_valid = true;
        } else {
            self.cursor_valid = false;
            self.cursor_vel = [0.0, 0.0];
        }

        // Copy colliders into our persistent slice, applying per-kind accumulation switches.
        self.frame_colliders.clear();
        self.frame_colliders.reserve(colliders.len());
        for &c in colliders {
            let mut adjusted = c;
            let allowed = match c.kind {
                FpColliderKind::Plasmoid => self.config.accumulate_plasmoids != 0,
                FpColliderKind::Window => self.config.accumulate_windows != 0,
                FpColliderKind::Panel => self.config.accumulate_panels != 0,
                FpColliderKind::ScreenBottom => self.config.accumulate_screen_bottom != 0,
            };
            if !allowed {
                adjusted.accumulates = 0;
            }
            self.frame_colliders.push(adjusted);
        }

        extract_exposed_segments(
            &self.frame_colliders,
            &mut self.exposed,
            &mut self.scratch_a,
            &mut self.scratch_b,
        );

        // Update hover highlight for click-to-ignore pick mode even while paused.
        self.build_highlight(input.pick_mode != 0);

        if input.paused != 0 {
            self.pack_gpu_buffers();
            return;
        }

        self.time_seconds += dt;

        // First active frame: seed flakes evenly across the screen so snow is immediately alive.
        let target_flakes = self.target_flake_count();
        if !self.initialized_bounds && self.config.enabled != 0 {
            self.initialized_bounds = true;
            for _ in 0..target_flakes {
                let f = self.make_flake(true);
                self.flakes.push(f);
            }
        }

        // Sync per-collider accumulation surfaces (track drags, shed on disappear/ignore).
        self.sync_surfaces(dt);

        // Maintain flake population smoothly when enabled.
        if self.config.enabled != 0 {
            let missing = target_flakes.saturating_sub(self.flakes.len());
            let spawn_this_frame = missing.min(((dt * 240.0).ceil() as usize).max(1));
            for _ in 0..spawn_this_frame {
                let f = self.make_flake(false);
                self.flakes.push(f);
            }
        }

        // Step falling flakes + collisions + cursor wake.
        self.step_flakes(dt, target_flakes);

        // Step micro powder puffs.
        self.step_puffs(dt);

        // Relax snow heightfields (angle of repose + steady or disable melt) and apply
        // cursor plowing / hover-deformation across every surface.
        let melt_rate = if self.config.enabled == 0 {
            4.2_f32.max(self.config.melt_speed)
        } else {
            self.config.melt_speed
        };
        let max_h = self.config.max_snow_height;
        let brush_radius = self.config.cursor_radius;
        self.shed_queue.clear();
        for surface in self.surfaces.values_mut() {
            surface.relax(dt, max_h, melt_rate, &mut self.shed_queue);
            if self.config.cursor_interaction != 0 && self.cursor_valid && input.pick_mode == 0 {
                surface.brush(
                    self.prev_cursor_pos[0],
                    self.prev_cursor_pos[1],
                    self.cursor_pos[0],
                    self.cursor_pos[1],
                    self.cursor_vel[0],
                    self.cursor_vel[1],
                    brush_radius,
                    max_h,
                    dt,
                    &mut self.shed_queue,
                );
            }
        }
        // Spawn soft powder puffs alongside kicked-up brush clumps for crisp snow-spray feel.
        let puff_bg = self.config.foreground_layer == 0;
        let brush_spawns = self.shed_queue.len().min(12);
        for i in 0..brush_spawns {
            let s = self.shed_queue[i];
            if self.puffs.len() < MAX_PUFFS {
                let max_life = self.rng.range(0.22, 0.42);
                self.puffs.push(Puff {
                    x: s.x,
                    y: s.y,
                    vx: s.vx * 0.45 + self.rng.range(-18.0, 18.0),
                    vy: s.vy * 0.45 - self.rng.range(8.0, 24.0),
                    radius: self.rng.range(1.6, 3.0),
                    life: max_life,
                    max_life,
                    seed: self.rng.f32(),
                    background: puff_bg,
                });
            }
        }
        self.spawn_shed_flakes();

        // Pack all GPU vertex/instance slices (zero allocations).
        self.pack_gpu_buffers();
    }

    fn target_flake_count(&self) -> usize {
        if self.config.enabled == 0 {
            return 0;
        }
        let area_mpix = (self.bounds[2] * self.bounds[3] / 1_000_000.0).clamp(0.5, 10.0);
        let base = (area_mpix * 360.0 * self.config.intensity).round() as usize;
        base.clamp(80, MAX_FLAKES)
    }

    fn make_flake(&mut self, random_y: bool) -> Flake {
        // Biased depth distribution: rich distant layer + crisp foreground hero flakes.
        let u = self.rng.f32();
        let depth = u.powf(1.25);
        let min_r = self.config.min_flake_size;
        let max_r = self.config.max_flake_size.max(min_r);
        let jitter = (max_r - min_r) * 0.08;
        let radius =
            (min_r + depth * (max_r - min_r) + self.rng.range(-jitter, jitter)).clamp(min_r, max_r);
        let fall_speed =
            (26.0 + depth * 72.0 + self.rng.range(-8.0, 12.0)) * self.config.fall_speed;
        let pad = 120.0;
        let x = self
            .rng
            .range(self.bounds[0] - pad, self.bounds[0] + self.bounds[2] + pad);
        let spawn_y = self.effective_spawn_y();
        let bottom_y = self.bounds[1] + self.bounds[3];
        let y = if random_y {
            self.rng.range(spawn_y, bottom_y)
        } else {
            spawn_y + self.rng.range(0.0, 16.0)
        };
        let base_spin = self.rng.range(-1.4, 1.4);
        Flake {
            x,
            y,
            vx: self.config.wind * (0.45 + 0.65 * depth),
            vy: fall_speed,
            radius: radius.max(1.1),
            depth,
            rotation: self.rng.range(0.0, TAU),
            spin: base_spin,
            base_spin,
            phase: self.rng.range(0.0, TAU),
            sway_freq: self.rng.range(0.7, 1.9),
            sway_amp: self.rng.range(10.0, 32.0) * (0.4 + 0.6 * depth),
            seed: self.rng.f32(),
            alpha: (0.42 + 0.54 * depth).clamp(0.35, 0.96),
            no_collide_timer: 0.0,
            kick: 0.0,
        }
    }

    fn sync_surfaces(&mut self, dt: f32) {
        for surface in self.surfaces.values_mut() {
            surface.seen_this_frame = false;
        }
        self.shed_queue.clear();

        for c in &self.frame_colliders {
            if c.ignored != 0 || c.accumulates == 0 {
                continue;
            }
            let Some((x0, x1)) = usable_top_span(c) else {
                continue;
            };
            let width = x1 - x0;
            if let Some(surface) = self.surfaces.get_mut(&c.id) {
                surface.kind = c.kind;
                surface.track_geometry(
                    x0,
                    width,
                    c.y,
                    c.x,
                    c.width,
                    c.corner_radius,
                    dt,
                    &mut self.shed_queue,
                );
            } else {
                self.surfaces.insert(
                    c.id,
                    ColliderSurface::new(
                        c.id,
                        c.kind,
                        x0,
                        width,
                        c.y,
                        c.x,
                        c.width,
                        c.corner_radius,
                    ),
                );
            }
        }

        // Any collider that vanished, minimized, or became ignored bursts its snow into flakes.
        self.stale_ids.clear();
        for (&id, surface) in &self.surfaces {
            if !surface.seen_this_frame {
                self.stale_ids.push(id);
            }
        }
        for i in 0..self.stale_ids.len() {
            let id = self.stale_ids[i];
            if let Some(mut surface) = self.surfaces.remove(&id) {
                surface.burst_all(&mut self.shed_queue);
            }
        }
        self.spawn_shed_flakes();
    }

    fn spawn_shed_flakes(&mut self) {
        let count = self.shed_queue.len();
        for i in 0..count {
            if self.flakes.len() >= MAX_FLAKES {
                break;
            }
            let s = self.shed_queue[i];
            // Kick shed snow outward with a brief dust-like velocity & angular spin burst that
            // rapidly brakes under air drag into the exact same weightless falling-snow state.
            let u = self.rng.f32();
            let depth = u.powf(1.25);
            let min_r = self.config.min_flake_size;
            let max_r = self.config.max_flake_size.max(min_r);
            let radius = (min_r + depth * (max_r - min_r)).clamp(min_r, max_r);
            let base_spin = self.rng.range(-1.4, 1.4);
            let spin_dir = if s.vx.abs() > 8.0 {
                s.vx.signum()
            } else if self.rng.f32() < 0.5 {
                -1.0
            } else {
                1.0
            };
            let kick_spin = spin_dir * self.rng.range(6.0, 13.0);
            self.flakes.push(Flake {
                x: s.x + self.rng.range(-8.0, 8.0),
                y: s.y + self.rng.range(-7.0, 3.0),
                vx: (s.vx + self.rng.range(-65.0, 65.0)).clamp(-210.0, 210.0),
                vy: (s.vy + self.rng.range(-52.0, 34.0)).clamp(-155.0, 55.0),
                radius,
                depth,
                rotation: self.rng.range(0.0, TAU),
                spin: kick_spin,
                base_spin,
                phase: self.rng.range(0.0, TAU),
                sway_freq: self.rng.range(0.7, 1.9),
                sway_amp: self.rng.range(10.0, 32.0) * (0.4 + 0.6 * depth),
                seed: self.rng.f32(),
                alpha: (0.42 + 0.54 * depth).clamp(0.35, 0.96),
                no_collide_timer: self.rng.range(0.34, 0.58),
                kick: self.rng.range(0.55, 1.35),
            });
        }
        self.shed_queue.clear();
    }

    fn step_flakes(&mut self, dt: f32, target_flakes: usize) {
        let [bx, by, bw, bh] = self.bounds;
        let pad = 140.0;
        let left_limit = bx - pad;
        let right_limit = bx + bw + pad;
        let bottom_limit = by + bh + 20.0;
        let t = self.time_seconds;
        let turb = self.config.turbulence;
        let gust = ((t * 0.42).sin() * 14.0 + (t * 0.17 + 1.3).sin() * 9.0) * turb;
        let cursor_active = self.config.cursor_interaction != 0 && self.cursor_valid;
        let seg_dx = self.cursor_pos[0] - self.prev_cursor_pos[0];
        let seg_dy = self.cursor_pos[1] - self.prev_cursor_pos[1];
        let seg_len_sq = seg_dx * seg_dx + seg_dy * seg_dy;
        let cursor_speed = (self.cursor_vel[0] * self.cursor_vel[0]
            + self.cursor_vel[1] * self.cursor_vel[1])
            .sqrt();
        // Tight gentle poke radius when hovering still; expands smoothly into a fluid air-wake
        // when you whip or swirl the mouse through falling snow.
        let speed_t = (cursor_speed / 700.0).clamp(0.0, 1.0);
        let radius_scale = (self.config.cursor_radius / 14.0).clamp(0.45, 3.5);
        let wake_radius = (24.0 + 42.0 * speed_t) * radius_scale;
        let wake_radius_sq = wake_radius * wake_radius;

        let mut i = 0;
        while i < self.flakes.len() {
            let mut f = self.flakes[i];
            let prev_y = f.y;
            if f.no_collide_timer > 0.0 {
                f.no_collide_timer = (f.no_collide_timer - dt).max(0.0);
            }

            // Unified falling-snow physics: kicked-up flakes experience strong dust-like air drag
            // and spin damping for ~0.35 s so they puff outward, brake smoothly into weightless
            // float, and continue drifting like normal falling snow.
            let target_vx = (self.config.wind + gust) * (0.45 + 0.65 * f.depth)
                + (t * f.sway_freq + f.phase).sin() * f.sway_amp * turb;
            let target_vy = (26.0 + f.depth * 74.0) * self.config.fall_speed;
            if f.kick > 0.0 {
                f.kick = (f.kick - dt * 2.8).max(0.0);
                // Strong air resistance brakes the dust puff quickly (no heavy pebble arc).
                let dust_drag = 1.0 - (-6.2 * dt).exp();
                f.vx += (target_vx - f.vx) * dust_drag;
                f.vy += (target_vy - f.vy) * dust_drag;
                let spin_damp = 1.0 - (-5.5 * dt).exp();
                f.spin += (f.base_spin - f.spin) * spin_damp;
            } else {
                let drag = (dt * 2.6).clamp(0.0, 1.0);
                f.vx += (target_vx - f.vx) * drag;
                f.vy += (target_vy - f.vy) * drag;
            }

            // Continuous swept-cursor fluid wake: lets you poke individual flakes, bat them across
            // the screen, or whip up trailing snow vortices by drawing circles with the mouse.
            if cursor_active {
                let seg_t = if seg_len_sq > 1e-4 {
                    (((f.x - self.prev_cursor_pos[0]) * seg_dx
                        + (f.y - self.prev_cursor_pos[1]) * seg_dy)
                        / seg_len_sq)
                        .clamp(0.0, 1.0)
                } else {
                    1.0
                };
                let cx = self.prev_cursor_pos[0] + seg_dx * seg_t;
                let cy = self.prev_cursor_pos[1] + seg_dy * seg_t;
                let dx = f.x - cx;
                let dy = f.y - cy;
                let dist_sq = dx * dx + dy * dy;
                if dist_sq < wake_radius_sq {
                    let dist = dist_sq.sqrt().max(0.5);
                    let falloff = 1.0 - dist / wake_radius;
                    let w = falloff * falloff;
                    let inv_d = 1.0 / dist;
                    let nx = dx * inv_d;
                    let ny = dy * inv_d;

                    // 1. Direct air-wake carry (pulls flakes cleanly in the direction of your swipe).
                    let carry = (0.55 + 0.35 * f.depth) * w * (dt * 26.0).clamp(0.18, 0.72);
                    let push_vx = self.cursor_vel[0].clamp(-900.0, 900.0) * carry;
                    let push_vy = self.cursor_vel[1].clamp(-900.0, 900.0) * carry;

                    // 2. Radial parting away from the pointer tip (lets you poke & scatter flakes).
                    let repel = (75.0 + 185.0 * speed_t) * w * (dt * 12.0).clamp(0.08, 0.45);

                    // 3. Tangential vortex swirl curling around the wake edges.
                    let cross = nx * self.cursor_vel[1] - ny * self.cursor_vel[0];
                    let swirl_sign = if cross.abs() > 1.0 {
                        cross.signum()
                    } else {
                        0.0
                    };
                    let swirl = swirl_sign
                        * (cursor_speed * 0.24).min(190.0)
                        * falloff
                        * (1.0 - falloff)
                        * 4.0
                        * (dt * 16.0).clamp(0.1, 0.45);
                    let tx = -ny;
                    let ty = nx;

                    f.vx = (f.vx + push_vx + nx * repel + tx * swirl).clamp(-420.0, 420.0);
                    f.vy = (f.vy + push_vy + ny * repel + ty * swirl).clamp(-380.0, 380.0);

                    // Impart spin & dust-kick damping so swatted flakes tumble briefly and brake
                    // back into weightless drifting snow.
                    let impulse = (w * (0.35 + 0.9 * speed_t)).clamp(0.0, 1.0);
                    if impulse > 0.12 {
                        f.kick = f.kick.max(impulse);
                        let spin_kick = if swirl_sign != 0.0 {
                            swirl_sign * (4.0 + 8.0 * speed_t) * falloff
                        } else {
                            nx.signum() * 4.5 * falloff
                        };
                        f.spin = (f.spin + spin_kick).clamp(-14.0, 14.0);
                    }
                }
            }

            f.x += f.vx * dt;
            f.y += f.vy * dt;
            f.rotation = (f.rotation + f.spin * dt).rem_euclid(TAU);

            // Wrap horizontally so wind never leaves an empty wedge on one side of the monitor.
            if f.x < left_limit {
                f.x = right_limit - 2.0;
            } else if f.x > right_limit {
                f.x = left_limit + 2.0;
            }

            // Check continuous collision against exposed top-edge ledges.
            let mut hit_ledge: Option<(u64, f32, bool)> = None;
            if f.no_collide_timer <= 0.0 && f.vy > 0.0 {
                let desktop_only = self.config.foreground_layer == 0;
                let is_bg = desktop_only || f.depth < BACKGROUND_DEPTH_SPLIT;
                for seg in &self.exposed {
                    // When both layers are enabled, distant background flakes pass behind windows
                    // & panels for 3D parallax. When snow is behind-windows-only (`desktop_only`),
                    // flakes fall cleanly behind window interiors while still landing and piling
                    // up on exposed window titlebars, docks, panels, plasmoids and screen bottom.
                    if !desktop_only
                        && is_bg
                        && (seg.kind == FpColliderKind::Window || seg.kind == FpColliderKind::Panel)
                    {
                        continue;
                    }
                    if f.x < seg.x0 || f.x > seg.x1 {
                        continue;
                    }
                    let (base_y, surface_h) = self
                        .surfaces
                        .get(&seg.collider_id)
                        .map(|s| {
                            let idx = (((f.x - s.x0) / s.cell_width()).floor() as isize)
                                .clamp(0, s.cells.len().saturating_sub(1) as isize)
                                as usize;
                            let h = s.cells.get(idx).map_or(0.0, |c| c.snow);
                            (s.baseline_y_at(f.x), h)
                        })
                        .unwrap_or((seg.y, 0.0));
                    let impact_y = base_y - surface_h * 0.75;
                    if prev_y <= impact_y + 2.5 && f.y >= impact_y {
                        hit_ledge = Some((seg.collider_id, impact_y, is_bg));
                        break;
                    }
                }
            }

            if let Some((collider_id, impact_y, is_bg)) = hit_ledge {
                let deposit = (0.36 + f.radius * 0.24) * self.config.accumulation_rate;
                let max_h = self.config.max_snow_height;
                if let Some(surface) = self.surfaces.get_mut(&collider_id) {
                    surface.deposit(f.x, deposit, max_h);
                }
                self.spawn_impact_puff(f.x, impact_y, is_bg);

                if self.config.enabled != 0 && self.flakes.len() <= target_flakes {
                    self.flakes[i] = self.make_flake(false);
                    i += 1;
                } else {
                    self.flakes.swap_remove(i);
                }
                continue;
            }

            if f.y > bottom_limit {
                if self.config.enabled != 0 && self.flakes.len() <= target_flakes {
                    self.flakes[i] = self.make_flake(false);
                    i += 1;
                } else {
                    self.flakes.swap_remove(i);
                }
                continue;
            }

            self.flakes[i] = f;
            i += 1;
        }
    }

    fn spawn_impact_puff(&mut self, x: f32, y: f32, background: bool) {
        for _ in 0..2 {
            if self.puffs.len() >= MAX_PUFFS {
                break;
            }
            let max_life = self.rng.range(0.18, 0.34);
            self.puffs.push(Puff {
                x: x + self.rng.range(-2.0, 2.0),
                y: y - 1.0,
                vx: self.rng.range(-26.0, 26.0),
                vy: self.rng.range(-28.0, -8.0),
                radius: self.rng.range(1.2, 2.4),
                life: max_life,
                max_life,
                seed: self.rng.f32(),
                background,
            });
        }
    }

    fn step_puffs(&mut self, dt: f32) {
        let mut i = 0;
        while i < self.puffs.len() {
            let p = &mut self.puffs[i];
            p.life -= dt;
            if p.life <= 0.0 {
                self.puffs.swap_remove(i);
                continue;
            }
            p.vy += 65.0 * dt;
            p.x += p.vx * dt;
            p.y += p.vy * dt;
            i += 1;
        }
    }

    fn build_highlight(&mut self, pick_mode: bool) {
        self.highlight_vertices.clear();
        if !pick_mode || !self.cursor_valid {
            return;
        }
        let Some((idx, res)) = pick_collider_at(
            &self.frame_colliders,
            self.cursor_pos[0],
            self.cursor_pos[1],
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

    fn pack_gpu_buffers(&mut self) {
        self.background_instances.clear();
        self.foreground_instances.clear();
        self.snowcap_vertices.clear();
        self.snowcap_ranges.clear();

        let draw_bg = self.config.background_layer != 0;
        let draw_fg = self.config.foreground_layer != 0;
        let desktop_only = !draw_fg;
        let spawn_y = self.effective_spawn_y();

        for f in &self.flakes {
            // Soft sky fade-in over the first 36 px below the spawn skyline so flakes drift in
            // smoothly from beneath top bars or a custom horizon without ever popping in.
            let fade_t = ((f.y - spawn_y) / 36.0).clamp(0.0, 1.0);
            let spawn_fade = fade_t * fade_t * (3.0 - 2.0 * fade_t);
            let alpha = f.alpha * spawn_fade;
            if alpha < 0.005 {
                continue;
            }
            let inst = FlakeInstance {
                pos_radius_rot: [f.x, f.y, f.radius, f.rotation],
                style: [f.depth, alpha, f.seed, 0.0],
            };
            if desktop_only || f.depth < BACKGROUND_DEPTH_SPLIT {
                if draw_bg {
                    self.background_instances.push(inst);
                }
            } else if draw_fg {
                self.foreground_instances.push(inst);
            }
        }

        for p in &self.puffs {
            let fade = (p.life / p.max_life).clamp(0.0, 1.0);
            let inst = FlakeInstance {
                pos_radius_rot: [p.x, p.y, p.radius * (0.7 + 0.6 * (1.0 - fade)), 0.0],
                style: [0.6, fade * 0.55, p.seed, 1.0],
            };
            if desktop_only || p.background {
                if draw_bg {
                    self.background_instances.push(inst);
                }
            } else if draw_fg {
                self.foreground_instances.push(inst);
            }
        }

        let mut total_mass = 0.0_f32;
        let mut active_surfaces = 0u32;
        let mut mask_count = 0usize;
        self.plasmoid_mask_rects = [[0.0; 4]; MAX_PLASMOID_MASKS];
        self.plasmoid_mask_radii = [[0.0; 4]; MAX_PLASMOID_MASKS / 4];

        for c in &self.frame_colliders {
            if c.kind == FpColliderKind::Plasmoid
                && c.width > 8.0
                && c.height > 8.0
                && mask_count < MAX_PLASMOID_MASKS
            {
                self.plasmoid_mask_rects[mask_count] = [
                    c.x + c.width * 0.5,
                    c.y + c.height * 0.5,
                    c.width * 0.5,
                    c.height * 0.5,
                ];
                self.plasmoid_mask_radii[mask_count / 4][mask_count % 4] = c.corner_radius;
                mask_count += 1;
            }
            if let Some(surface) = self.surfaces.get(&c.id)
                && surface.total_mass >= MIN_VISIBLE_SNOW
            {
                let (start, count) = surface.emit_vertices(&mut self.snowcap_vertices);
                if count > 0 {
                    self.snowcap_ranges.push(SnowcapRange {
                        collider_id: c.id,
                        kind: c.kind,
                        start,
                        count,
                    });
                    active_surfaces += 1;
                    total_mass += surface.total_mass;
                }
            }
        }
        self.plasmoid_mask_count = mask_count as u32;

        self.stats = FpStats {
            active_flakes: self.flakes.len() as u32,
            active_puffs: self.puffs.len() as u32,
            active_surfaces,
            exposed_segments: self.exposed.len() as u32,
            background_instances: self.background_instances.len() as u32,
            foreground_instances: self.foreground_instances.len() as u32,
            snowcap_vertices: self.snowcap_vertices.len() as u32,
            total_snow_mass: total_mass,
        };
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn test_input(colliders: &[FpCollider]) -> FpFrameInput {
        FpFrameInput {
            dt_seconds: 1.0 / 60.0,
            bounds_x: 0.0,
            bounds_y: 0.0,
            bounds_width: 1280.0,
            bounds_height: 720.0,
            spawn_base_y: 0.0,
            cursor_x: 300.0,
            cursor_y: 350.0,
            cursor_valid: 1,
            paused: 0,
            pick_mode: 0,
            _pad: 0,
            colliders: colliders.as_ptr(),
            collider_count: colliders.len() as u32,
        }
    }

    #[test]
    fn snow_accumulates_on_window_and_plasmoid_and_bursts_when_ignored() {
        let mut engine = ParticleEngine::default();
        let colliders = [
            FpCollider {
                id: 101,
                x: 100.0,
                y: 300.0,
                width: 300.0,
                height: 200.0,
                corner_radius: 8.0,
                kind: FpColliderKind::Plasmoid,
                ignored: 0,
                occludes: 1,
                accumulates: 1,
                _pad: 0,
            },
            FpCollider {
                id: 202,
                x: 500.0,
                y: 250.0,
                width: 500.0,
                height: 360.0,
                corner_radius: 10.0,
                kind: FpColliderKind::Window,
                ignored: 0,
                occludes: 1,
                accumulates: 1,
                _pad: 0,
            },
        ];

        for _ in 0..240 {
            let input = test_input(&colliders);
            engine.step(&input, &colliders);
        }

        assert!(engine.stats.active_flakes > 100);
        assert!(engine.stats.total_snow_mass > 10.0);
        assert!(engine.stats.snowcap_vertices > 0);
        assert!(engine.stats.active_surfaces >= 1);

        // Now mark the plasmoid ignored -> its snow bursts and it no longer accumulates.
        let mut ignored = colliders;
        ignored[0].ignored = 1;
        let mut input = test_input(&ignored);
        input.pick_mode = 1;
        input.cursor_x = 200.0;
        input.cursor_y = 350.0;
        engine.step(&input, &ignored);

        assert_eq!(engine.highlight_vertices.len(), 6);
        let picked = engine.pick_at(200.0, 350.0);
        assert_eq!(picked.hit, 1);
        assert_eq!(picked.collider_id, 101);
        assert_eq!(picked.already_ignored, 1);
    }

    #[test]
    fn disabling_snow_melts_accumulation_cleanly() {
        let mut engine = ParticleEngine::default();
        let mut cfg = engine.config();
        cfg.foreground_layer = 1;
        engine.set_config(cfg);
        let colliders = [FpCollider {
            id: 1,
            x: 0.0,
            y: 400.0,
            width: 1280.0,
            height: 200.0,
            corner_radius: 0.0,
            kind: FpColliderKind::Window,
            ignored: 0,
            occludes: 1,
            accumulates: 1,
            _pad: 0,
        }];
        for _ in 0..180 {
            let input = test_input(&colliders);
            engine.step(&input, &colliders);
        }
        let peak = engine.stats.total_snow_mass;
        assert!(peak > 5.0);

        let mut cfg = engine.config();
        cfg.enabled = 0;
        engine.set_config(cfg);
        for _ in 0..300 {
            let input = test_input(&colliders);
            engine.step(&input, &colliders);
        }
        assert!(engine.stats.total_snow_mass < peak * 0.2);
    }

    #[test]
    fn swiping_cursor_swirls_and_bats_falling_flakes() {
        let mut engine = ParticleEngine::default();
        let mut input = test_input(&[]);
        input.cursor_x = 400.0;
        input.cursor_y = 300.0;
        engine.step(&input, &[]);

        // Place a falling flake right in the middle of a fast horizontal cursor swipe.
        engine.flakes[0].x = 460.0;
        engine.flakes[0].y = 304.0;
        engine.flakes[0].vx = 0.0;
        engine.flakes[0].vy = 40.0;
        engine.flakes[0].kick = 0.0;

        input.cursor_x = 520.0;
        input.cursor_y = 300.0;
        engine.step(&input, &[]);

        assert!(engine.flakes[0].vx > 20.0);
        assert!(engine.flakes[0].kick > 0.1);
    }

    #[test]
    fn custom_flake_size_range_clamps_and_updates_live_flakes() {
        let mut engine = ParticleEngine::default();
        let input = test_input(&[]);
        engine.step(&input, &[]);

        let mut cfg = engine.config();
        cfg.min_flake_size = 5.0;
        cfg.max_flake_size = 3.0; // inverted on purpose -> max clamped to min
        engine.set_config(cfg);

        assert_eq!(engine.config().min_flake_size, 5.0);
        assert_eq!(engine.config().max_flake_size, 5.0);
        for f in &engine.flakes {
            assert!((f.radius - 5.0).abs() < 1e-4);
        }
    }
}
