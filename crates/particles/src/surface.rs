// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Per-collider 1D accumulation heightfield.
// Each cell stores snow height today and reserves `water` for future melting / rain puddles.

use crate::core::{FpColliderKind, SnowcapVertex};

/// Nominal logical width of one heightfield cell in logical pixels.
const CELL_WIDTH_PX: f32 = 3.0;
/// Hard cap on cells per surface (keeps memory and GPU vertex count bounded even on 4K+ ultrawides).
const MAX_CELLS: usize = 768;
/// Snow thinner than this is treated as visually empty.
pub const MIN_VISIBLE_SNOW: f32 = 0.08;

/// One heightfield column along a collider's top ledge.
#[derive(Debug, Clone, Copy, Default)]
pub struct SurfaceCell {
    pub snow: f32,
    /// Reserved for future meltwater / rain puddle simulation (0.0 in v1 Snow).
    pub water: f32,
}

/// An ejected snow clump shed when a surface is shaken, brushed, resized, closed, or overflows.
#[derive(Debug, Clone, Copy)]
pub struct ShedFlake {
    pub x: f32,
    pub y: f32,
    pub vx: f32,
    pub vy: f32,
    pub radius: f32,
}

/// Accumulation state for a single collider (window, panel, desktop plasmoid, or screen bottom).
#[derive(Debug, Clone)]
pub struct ColliderSurface {
    pub id: u64,
    pub kind: FpColliderKind,
    pub x0: f32,
    pub width: f32,
    pub y: f32,
    /// Full un-inset collider bounds & top corner radius for exact curved-corner arc baselines.
    pub rect_x: f32,
    pub rect_width: f32,
    pub corner_radius: f32,
    pub cells: Vec<SurfaceCell>,
    scratch: Vec<f32>,
    /// True if this collider was seen in the current frame.
    pub seen_this_frame: bool,
    /// Cached sum of snow heights across cells.
    pub total_mass: f32,
}

impl ColliderSurface {
    #[allow(clippy::too_many_arguments)]
    pub fn new(
        id: u64,
        kind: FpColliderKind,
        x0: f32,
        width: f32,
        y: f32,
        rect_x: f32,
        rect_width: f32,
        corner_radius: f32,
    ) -> Self {
        let count = cell_count_for_width(width);
        Self {
            id,
            kind,
            x0,
            width: width.max(1.0),
            y,
            rect_x,
            rect_width: rect_width.max(1.0),
            corner_radius: corner_radius.max(0.0),
            cells: vec![SurfaceCell::default(); count],
            scratch: vec![0.0; count],
            seen_this_frame: true,
            total_mass: 0.0,
        }
    }

    /// Exact logical Y coordinate of the rounded-rectangle top contour at `world_x`.
    /// Flat across `[rect_x + r, rect_x + rect_width - r]` and follows the circular corner arc
    /// `y + r - sqrt(r^2 - dx^2)` on both shoulders so snow hugs rounded corners seamlessly.
    #[inline]
    pub fn baseline_y_at(&self, world_x: f32) -> f32 {
        if self.kind == FpColliderKind::ScreenBottom || self.corner_radius <= 0.5 {
            return self.y;
        }
        let r = self.corner_radius.min(self.rect_width * 0.45);
        let left_t = self.rect_x + r;
        let right_t = self.rect_x + self.rect_width - r;
        let dx = if world_x < left_t {
            left_t - world_x
        } else if world_x > right_t {
            world_x - right_t
        } else {
            return self.y;
        };
        let clamped = dx.min(r * 0.96);
        let drop = r - (r * r - clamped * clamped).max(0.0).sqrt();
        self.y + drop
    }

    /// Smooth snow-clinging multiplier (`1.0` on flat middle, tapering cleanly to `0.0` as the
    /// rounded corner shoulder steepens toward ~50° where real snow slides off).
    #[inline]
    pub fn corner_capacity_at(&self, world_x: f32) -> f32 {
        if self.kind == FpColliderKind::ScreenBottom || self.corner_radius <= 0.5 {
            return 1.0;
        }
        let r = self.corner_radius.min(self.rect_width * 0.45);
        let left_t = self.rect_x + r;
        let right_t = self.rect_x + self.rect_width - r;
        let dx = if world_x < left_t {
            left_t - world_x
        } else if world_x > right_t {
            world_x - right_t
        } else {
            return 1.0;
        };
        let t = (dx / (r * 0.78)).clamp(0.0, 1.0);
        (1.0 - t * t).powf(1.35)
    }

    #[inline]
    pub fn cell_width(&self) -> f32 {
        self.width / (self.cells.len().max(1) as f32)
    }

    /// Updates surface geometry for a new frame.
    /// Gentle drags carry the snow smoothly; fast drags shear snow off into `shed`.
    #[allow(clippy::too_many_arguments)]
    pub fn track_geometry(
        &mut self,
        x0: f32,
        width: f32,
        y: f32,
        rect_x: f32,
        rect_width: f32,
        corner_radius: f32,
        dt: f32,
        shed: &mut Vec<ShedFlake>,
    ) {
        let dx = x0 - self.x0;
        let dy = y - self.y;
        let speed = if dt > 1e-4 {
            (dx * dx + dy * dy).sqrt() / dt
        } else {
            0.0
        };

        // Fast window/plasmoid drag sheds a fluffy trailing plume of snow along the swept path.
        if speed > 340.0 && self.total_mass > 1.0 {
            let frac = ((speed - 340.0) / 1400.0).clamp(0.06, 0.45);
            // Snow lags behind the window's sudden motion (inertia) with slight carry and lift.
            let vx_hint = -(dx / dt.max(1e-3)).clamp(-260.0, 260.0) * 0.18;
            let vy_hint = (dy / dt.max(1e-3)).clamp(-160.0, 160.0) * 0.12 - 22.0;
            self.shed_fraction(frac, dx, dy, vx_hint, vy_hint, shed);
        }

        // Resize heightfield smoothly when width changes noticeably.
        if (width - self.width).abs() > 6.0 {
            let new_count = cell_count_for_width(width);
            if new_count != self.cells.len() {
                let mut resized = vec![SurfaceCell::default(); new_count];
                let old_len = self.cells.len();
                for (i, dst) in resized.iter_mut().enumerate() {
                    let t = if new_count > 1 {
                        (i as f32) / ((new_count - 1) as f32)
                    } else {
                        0.0
                    };
                    let src_f = t * ((old_len.saturating_sub(1)) as f32);
                    let i0 = (src_f.floor() as usize).min(old_len.saturating_sub(1));
                    let i1 = (i0 + 1).min(old_len.saturating_sub(1));
                    let f = src_f - (i0 as f32);
                    dst.snow = self.cells[i0].snow * (1.0 - f) + self.cells[i1].snow * f;
                    dst.water = self.cells[i0].water * (1.0 - f) + self.cells[i1].water * f;
                }
                self.cells = resized;
                self.scratch.resize(new_count, 0.0);
            }
        }

        self.x0 = x0;
        self.width = width.max(1.0);
        self.y = y;
        self.rect_x = rect_x;
        self.rect_width = rect_width.max(1.0);
        self.corner_radius = corner_radius.max(0.0);
        self.seen_this_frame = true;
    }

    /// Deposits snow at logical coordinate `world_x`, creating a small smooth Gaussian bump.
    /// Returns true if the deposit overflowed `max_height` (caller may spill a flake off the pile).
    pub fn deposit(&mut self, world_x: f32, amount: f32, max_height: f32) -> bool {
        let len = self.cells.len();
        if len == 0 || amount <= 0.0 {
            return false;
        }
        let cw = self.cell_width();
        let center = ((world_x - self.x0) / cw) as isize;
        if center < -2 || center >= (len as isize) + 2 {
            return false;
        }

        // 9-cell smooth Gaussian kernel so snow builds soft, pillowy rolling mounds instead of spikes.
        const WEIGHTS: [(isize, f32); 9] = [
            (-4, 0.08),
            (-3, 0.18),
            (-2, 0.36),
            (-1, 0.56),
            (0, 0.68),
            (1, 0.56),
            (2, 0.36),
            (3, 0.18),
            (4, 0.08),
        ];
        // Soft asymptotic cap with gentle spatial wave + curved-corner slope tapering so drifts
        // never clip into a flat plateau and drape seamlessly down rounded corners.
        let mut overflowed = false;
        for (offset, w) in WEIGHTS {
            let idx = center + offset;
            if idx >= 0 && (idx as usize) < len {
                let wx = self.x0 + (idx as f32 + 0.5) * cw;
                let corner_cap = self.corner_capacity_at(wx);
                if corner_cap <= 0.02 {
                    overflowed = true;
                    continue;
                }
                let natural_cap = max_height
                    * corner_cap
                    * (0.82 + 0.14 * (wx * 0.023).sin() + 0.08 * (wx * 0.057 + 1.4).cos());
                let c = &mut self.cells[idx as usize];
                let headroom = (1.0 - c.snow / natural_cap.max(0.2)).clamp(0.0, 1.0);
                if headroom <= 0.03 {
                    overflowed = true;
                } else {
                    c.snow = (c.snow + amount * w * headroom.powf(0.65)).min(natural_cap);
                }
            }
        }
        self.recompute_mass();
        overflowed
    }

    /// Runs a lightweight angle-of-repose relaxation pass so snow forms pillowy drifts, gently
    /// tapers at the ends, and melts when `melt_rate > 0`.
    pub fn relax(&mut self, dt: f32, max_height: f32, melt_rate: f32, shed: &mut Vec<ShedFlake>) {
        let len = self.cells.len();
        if len == 0 || self.total_mass <= 0.001 {
            self.total_mass = 0.0;
            return;
        }

        if self.scratch.len() != len {
            self.scratch.resize(len, 0.0);
        }
        for (dst, src) in self.scratch.iter_mut().zip(self.cells.iter()) {
            *dst = src.snow;
        }

        // Granular snow angle-of-repose slumping (~34 deg = ~2.0 px per 3 px cell):
        // 2 quick avalanche passes turn sharp carved cliffs into soft, natural rounded snowbanks
        // without erasing broad hills or troughs.
        let max_slope = 1.65_f32;
        let slump = (dt * 24.0).clamp(0.12, 0.45);
        let micro_smooth = (dt * 1.4).clamp(0.0, 0.08);

        for _ in 0..2 {
            for (dst, src) in self.scratch.iter_mut().zip(self.cells.iter()) {
                *dst = src.snow;
            }
            for i in 0..len {
                let h = self.cells[i].snow;
                if h < MIN_VISIBLE_SNOW {
                    continue;
                }
                if i > 0 && i + 1 < len {
                    let avg = 0.5 * (self.cells[i - 1].snow + self.cells[i + 1].snow);
                    self.scratch[i] += (avg - h) * micro_smooth;
                }
                if i > 0 {
                    let diff = h - self.cells[i - 1].snow;
                    if diff > max_slope {
                        let transfer = (diff - max_slope) * slump;
                        self.scratch[i] -= transfer;
                        self.scratch[i - 1] += transfer;
                    }
                }
                if i + 1 < len {
                    let diff = h - self.cells[i + 1].snow;
                    if diff > max_slope {
                        let transfer = (diff - max_slope) * slump;
                        self.scratch[i] -= transfer;
                        self.scratch[i + 1] += transfer;
                    }
                }
            }
            for (cell, &h) in self.cells.iter_mut().zip(self.scratch.iter()) {
                cell.snow = h.max(0.0);
            }
        }
        for (dst, src) in self.scratch.iter_mut().zip(self.cells.iter()) {
            *dst = src.snow;
        }

        // Spill excess off the left/right edges when drifts reach the corners (except screen bottom).
        if self.kind != FpColliderKind::ScreenBottom && len >= 4 {
            let edge_cap = (max_height * 0.35).max(3.0);
            if self.scratch[0] > edge_cap {
                let excess = self.scratch[0] - edge_cap;
                self.scratch[0] = edge_cap;
                if excess > 0.35 {
                    shed.push(ShedFlake {
                        x: self.x0 - 2.0,
                        y: self.y - edge_cap * 0.5,
                        vx: -24.0,
                        vy: 15.0,
                        radius: (1.8 + excess * 0.35).min(4.2),
                    });
                }
            }
            if self.scratch[len - 1] > edge_cap {
                let excess = self.scratch[len - 1] - edge_cap;
                self.scratch[len - 1] = edge_cap;
                if excess > 0.35 {
                    shed.push(ShedFlake {
                        x: self.x0 + self.width + 2.0,
                        y: self.y - edge_cap * 0.5,
                        vx: 24.0,
                        vy: 15.0,
                        radius: (1.8 + excess * 0.35).min(4.2),
                    });
                }
            }
        }

        let melt = (melt_rate * dt).max(0.0);
        let hard_cap = (max_height * 1.35).min(46.0);
        let cw = self.cell_width();
        let mut mass = 0.0_f32;
        for (i, &h) in self.scratch.iter().enumerate() {
            let wx = self.x0 + (i as f32 + 0.5) * cw;
            let local_cap = hard_cap * self.corner_capacity_at(wx);
            let next = (h.min(local_cap) - melt).max(0.0);
            self.cells[i].snow = if next < 0.02 { 0.0 } else { next };
            mass += self.cells[i].snow;
        }
        self.total_mass = mass;
    }

    /// Deforms and plows settled snow along the cursor segment `(prev -> curr)`:
    /// - Hovering gently presses a smooth curved dimple into the snowcap and pushes displaced
    ///   snow sideways into raised berms (biased toward the cursor's movement direction).
    /// - Faster sweeps shear snow airborne into a flurry of falling clumps along the cursor wake.
    #[allow(clippy::too_many_arguments)]
    pub fn brush(
        &mut self,
        prev_x: f32,
        prev_y: f32,
        cursor_x: f32,
        cursor_y: f32,
        vx: f32,
        vy: f32,
        radius: f32,
        max_height: f32,
        dt: f32,
        shed: &mut Vec<ShedFlake>,
    ) {
        let len = self.cells.len();
        if len == 0 || self.total_mass <= 0.1 {
            return;
        }
        let min_y = prev_y.min(cursor_y);
        let max_y = prev_y.max(cursor_y);
        if min_y > self.y + radius || max_y < self.y - max_height - radius - 8.0 {
            return;
        }
        let min_x = prev_x.min(cursor_x) - radius * 2.0;
        let max_x = prev_x.max(cursor_x) + radius * 2.0;
        if max_x < self.x0 || min_x > self.x0 + self.width {
            return;
        }

        let cw = self.cell_width();
        let speed = (vx * vx + vy * vy).sqrt();
        let fast_factor = ((speed - 60.0) / 520.0).clamp(0.0, 1.0);
        // More snow gets pushed into side berms on gentle hover/drag; fast swipes spray more airborne.
        let berm_fraction = 0.72 - 0.36 * fast_factor;
        let push_bias = (vx / 260.0).clamp(-0.75, 0.75);
        let seg_dx = cursor_x - prev_x;
        let seg_dy = cursor_y - prev_y;
        let seg_len_sq = seg_dx * seg_dx + seg_dy * seg_dy;

        if self.scratch.len() != len {
            self.scratch.resize(len, 0.0);
        }
        self.scratch.fill(0.0);

        let berm_cap = (max_height * 1.28).min(42.0);
        let hover_rate = (dt * 10.0).clamp(0.10, 0.48);
        let mut touched = false;
        let mut spray_budget = 0usize;

        for i in 0..len {
            let h = self.cells[i].snow;
            if h < MIN_VISIBLE_SNOW {
                continue;
            }
            let cx = self.x0 + (i as f32 + 0.5) * cw;
            let base_y = self.baseline_y_at(cx);
            // Closest point on the swept cursor segment `(prev -> curr)` to this snow column.
            let snow_top_y = base_y - h;
            let sample_y = cursor_y.clamp(snow_top_y, base_y);
            let t = if seg_len_sq > 1e-4 {
                (((cx - prev_x) * seg_dx + (sample_y - prev_y) * seg_dy) / seg_len_sq)
                    .clamp(0.0, 1.0)
            } else {
                1.0
            };
            let px = prev_x + seg_dx * t;
            let py = prev_y + seg_dy * t;

            let dx = cx - px;
            if dx.abs() >= radius {
                continue;
            }
            // Soft curved indentation: gently compresses & parts snow instead of slicing a hard gap.
            let u = dx / radius;
            let arc = (1.0 - u * u).max(0.0).sqrt();
            let scoop_bottom_y = py + radius * 0.55 * arc;
            if scoop_bottom_y <= snow_top_y {
                continue;
            }
            if py > base_y + radius * 0.55 {
                continue;
            }

            let target_h = (base_y - scoop_bottom_y).max(0.0);
            let excess = h - target_h;
            if excess <= 0.05 {
                continue;
            }

            let carve_strength = (hover_rate + fast_factor * 0.42).clamp(0.12, 0.65);
            let removed = (excess * carve_strength).min(h);
            self.cells[i].snow = (h - removed).max(0.0);
            touched = true;

            // Plow displaced snow sideways onto soft shoulders outside the cursor.
            let to_berms = removed * berm_fraction;
            let right_weight =
                (0.5 + 0.45 * push_bias + if dx > 0.0 { 0.15 } else { -0.15 }).clamp(0.1, 0.9);
            let left_weight = 1.0 - right_weight;
            let reach_cells = ((radius * 1.15) / cw).ceil() as isize;
            let center_idx = ((px - self.x0) / cw).round() as isize;

            for (side, weight) in [(-1_isize, left_weight), (1_isize, right_weight)] {
                let deposit = to_berms * weight;
                if deposit <= 0.01 {
                    continue;
                }
                for (step, w) in [(0_isize, 0.40_f32), (1, 0.35), (2, 0.25)] {
                    let target_idx = center_idx + side * (reach_cells + step);
                    if target_idx >= 0 && (target_idx as usize) < len {
                        self.scratch[target_idx as usize] += deposit * w;
                    }
                }
            }

            // Stochastically sample an organic snow spray (never a lockstep dotted ribbon).
            let airborne = removed * (1.0 - berm_fraction);
            let hash = ((i as u32).wrapping_mul(2_654_435_761)
                ^ (cx.to_bits().wrapping_mul(2_246_822_519))
                ^ (py.to_bits().wrapping_mul(3_266_489_917)))
                % 100;
            let spawn_thresh = if speed > 140.0 { 0.22 } else { 0.65 };
            if airborne > spawn_thresh && spray_budget < 6 && hash < 42 && shed.len() < 36 {
                spray_budget += 1;
                let jx = ((hash as f32) / 42.0 - 0.5) * 12.0;
                let jy = (((hash.wrapping_mul(17)) % 42) as f32 / 42.0) * 5.0;
                // Outward surface-normal kick (upward + fanned away from cursor center) plus
                // a gentle tangential push from the cursor's sweep.
                let nx = (dx / radius.max(1.0)).clamp(-1.0, 1.0);
                let ny = -(1.0 - nx * nx * 0.5).max(0.45).sqrt();
                let burst = (55.0 + 75.0 * fast_factor)
                    * (0.65 + 0.7 * (((hash.wrapping_mul(53)) % 100) as f32 / 100.0));
                let fan = (((hash.wrapping_mul(31)) % 100) as f32 / 100.0 - 0.5) * 42.0;
                shed.push(ShedFlake {
                    x: cx + jx,
                    y: snow_top_y.min(py) - 2.0 - jy,
                    vx: (nx * burst + vx * 0.20 + fan).clamp(-150.0, 150.0),
                    vy: (ny * burst + vy * 0.10).clamp(-125.0, -18.0),
                    radius: (1.4 + (((hash.wrapping_mul(7)) % 100) as f32 / 100.0) * 3.0).min(4.6),
                });
            }
        }

        if touched {
            for (cell, &added) in self.cells.iter_mut().zip(self.scratch.iter()) {
                if added > 0.0 {
                    cell.snow = (cell.snow + added).min(berm_cap);
                }
            }
            self.recompute_mass();
        }
    }

    /// Bursts all snow on this surface into falling flakes (when closed, minimized, or ignored).
    pub fn burst_all(&mut self, shed: &mut Vec<ShedFlake>) {
        self.shed_fraction(1.0, 0.0, 0.0, 0.0, -28.0, shed);
    }

    fn shed_fraction(
        &mut self,
        frac: f32,
        drag_dx: f32,
        drag_dy: f32,
        vx_hint: f32,
        vy_hint: f32,
        shed: &mut Vec<ShedFlake>,
    ) {
        let cw = self.cell_width();
        let len = self.cells.len();
        if len == 0 {
            return;
        }
        // Frame-varying seed so consecutive drag frames never pick the same evenly-spaced cells.
        let frame_seed = self.x0.to_bits().wrapping_mul(2_246_822_519)
            ^ self.y.to_bits().wrapping_mul(3_266_489_917)
            ^ (self.id as u32).wrapping_mul(668_265_263);
        let max_spawns = if frac >= 0.99 { 96 } else { 22 };
        let mut spawned = 0usize;

        for (i, cell) in self.cells.iter_mut().enumerate() {
            let before = cell.snow;
            let removed = before * frac;
            cell.snow -= removed;
            if removed <= 0.25 || spawned >= max_spawns || shed.len() >= 192 {
                continue;
            }
            let h = frame_seed ^ ((i as u32).wrapping_mul(2_654_435_761));
            let h1 = h.wrapping_mul(1_597_334_677);
            let h2 = h1.wrapping_mul(2_246_822_519);
            let r0 = (h & 0xFFFF) as f32 / 65535.0;
            let r1 = (h1 & 0xFFFF) as f32 / 65535.0;
            let r2 = (h2 & 0xFFFF) as f32 / 65535.0;

            // Stochastic thinning proportional to ledge length so flakes scatter organically.
            let keep_prob = (max_spawns as f32 / (len as f32).max(1.0)).clamp(0.12, 0.85);
            if r0 > keep_prob {
                continue;
            }
            spawned += 1;

            // Distribute along the swept drag trail and throughout the snow thickness so flakes
            // billow out as a natural cloud rather than a horizontal line.
            let trail_t = r1;
            let cx = self.x0 + (i as f32 + r2) * cw - drag_dx * trail_t;
            let cy = self.y - before * (0.15 + 0.85 * r0) - drag_dy * trail_t;
            let spread_vx = (r1 - 0.5) * 140.0;
            let spread_vy = (r2 - 0.5) * 95.0;
            shed.push(ShedFlake {
                x: cx,
                y: cy,
                vx: (vx_hint * (0.4 + 1.1 * r0) + spread_vx).clamp(-200.0, 200.0),
                vy: (vy_hint + spread_vy - (removed * 2.5).min(30.0)).clamp(-135.0, 45.0),
                radius: (1.3 + r0 * 2.8).min(4.4),
            });
        }
        self.recompute_mass();
    }

    /// Appends triangle-list vertices for this snowcap into `out` (zero heap allocations once
    /// `out` has capacity). Returns `(start_vertex, vertex_count)`.
    pub fn emit_vertices(&self, out: &mut Vec<SnowcapVertex>) -> (u32, u32) {
        let len = self.cells.len();
        if len < 2 || self.total_mass < MIN_VISIBLE_SNOW {
            return (out.len() as u32, 0);
        }
        let start = out.len() as u32;
        let cw = self.cell_width();
        let inv_n = 1.0 / ((len - 1) as f32);
        let is_bottom = self.kind == FpColliderKind::ScreenBottom;

        let sample_taper = |idx: usize| -> f32 {
            if is_bottom {
                return 1.0;
            }
            let edge_dist = idx.min(len - 1 - idx) as f32;
            (edge_dist / 2.0).clamp(0.15, 1.0)
        };

        for i in 0..(len - 1) {
            let h0 = self.cells[i].snow;
            let h1 = self.cells[i + 1].snow;
            if h0 < MIN_VISIBLE_SNOW && h1 < MIN_VISIBLE_SNOW {
                continue;
            }

            let x0 = self.x0 + (i as f32) * cw;
            let x1 = self.x0 + ((i + 1) as f32) * cw;
            let by0 = self.baseline_y_at(x0);
            let by1 = self.baseline_y_at(x1);
            let u0 = (i as f32) * inv_n;
            let u1 = ((i + 1) as f32) * inv_n;
            let t0 = sample_taper(i);
            let t1 = sample_taper(i + 1);
            let w0 = self.cells[i].water;
            let w1 = self.cells[i + 1].water;

            // Gentle overhanging bottom lip hugs the curved top contour of windows/widgets so snow
            // feels physically seated rather than floating above a 1px gap.
            let lip0 = if is_bottom { 0.0 } else { (h0 * 0.35).min(1.2) };
            let lip1 = if is_bottom { 0.0 } else { (h1 * 0.35).min(1.2) };

            let bl = SnowcapVertex {
                pos_uv: [x0, by0 + lip0, u0, 0.0],
                metrics: [h0, x0, t0, w0],
            };
            let tl = SnowcapVertex {
                pos_uv: [x0, by0 - h0, u0, 1.0],
                metrics: [h0, x0, t0, w0],
            };
            let br = SnowcapVertex {
                pos_uv: [x1, by1 + lip1, u1, 0.0],
                metrics: [h1, x1, t1, w1],
            };
            let tr = SnowcapVertex {
                pos_uv: [x1, by1 - h1, u1, 1.0],
                metrics: [h1, x1, t1, w1],
            };

            out.push(bl);
            out.push(tl);
            out.push(br);
            out.push(tl);
            out.push(tr);
            out.push(br);
        }

        let count = (out.len() as u32) - start;
        (start, count)
    }

    fn recompute_mass(&mut self) {
        let mut mass = 0.0_f32;
        for c in &self.cells {
            mass += c.snow;
        }
        self.total_mass = mass;
    }
}

fn cell_count_for_width(width: f32) -> usize {
    ((width / CELL_WIDTH_PX).ceil() as usize).clamp(4, MAX_CELLS)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn deposit_and_relax_create_visible_smooth_drift() {
        let mut s = ColliderSurface::new(
            1,
            FpColliderKind::Window,
            100.0,
            200.0,
            300.0,
            100.0,
            200.0,
            0.0,
        );
        s.deposit(200.0, 6.0, 18.0);
        assert!(s.total_mass > 5.0);

        let mut shed = Vec::new();
        for _ in 0..10 {
            s.relax(0.016, 18.0, 0.0, &mut shed);
        }

        let mut verts = Vec::new();
        let (_, count) = s.emit_vertices(&mut verts);
        assert!(count >= 6);
        assert_eq!(count % 6, 0);
    }

    #[test]
    fn fast_drag_sheds_snow_and_burst_clears_surface() {
        let mut s = ColliderSurface::new(
            2,
            FpColliderKind::Plasmoid,
            50.0,
            160.0,
            200.0,
            50.0,
            160.0,
            10.0,
        );
        for x in (60..200).step_by(8) {
            s.deposit(x as f32, 8.0, 18.0);
        }
        let before = s.total_mass;
        let mut shed = Vec::new();
        // Move 30px in 16ms (~1875 px/s) -> should shed flakes.
        s.track_geometry(80.0, 160.0, 200.0, 80.0, 160.0, 10.0, 0.016, &mut shed);
        assert!(s.total_mass < before);
        assert!(!shed.is_empty());

        shed.clear();
        s.burst_all(&mut shed);
        assert!(s.total_mass < 0.01);
        assert!(!shed.is_empty());
    }

    #[test]
    fn hover_brush_carves_dimple_and_pushes_side_berms() {
        let mut s = ColliderSurface::new(
            3,
            FpColliderKind::Window,
            100.0,
            240.0,
            300.0,
            100.0,
            240.0,
            0.0,
        );
        for c in &mut s.cells {
            c.snow = 12.0;
        }
        s.recompute_mass();

        let center_idx = s.cells.len() / 2;
        let shoulder_idx = center_idx + 5;
        let center_before = s.cells[center_idx].snow;
        let shoulder_before = s.cells[shoulder_idx].snow;

        let mut shed = Vec::new();
        // Even gentle hover/push into the drift carves a dimple and raises side berms.
        for _ in 0..6 {
            s.brush(
                220.0, 294.0, 220.0, 294.0, 25.0, 0.0, 11.0, 18.0, 0.016, &mut shed,
            );
        }

        assert!(s.cells[center_idx].snow < center_before - 3.0);
        assert!(s.cells[shoulder_idx].snow > shoulder_before + 0.5);
    }

    #[test]
    fn curved_corners_follow_arc_and_taper_smoothly() {
        let s = ColliderSurface::new(
            4,
            FpColliderKind::Plasmoid,
            106.0,
            228.0,
            100.0,
            100.0,
            240.0,
            26.0,
        );
        // Flat middle stays at exact y=100; rounded corner shoulder curves downward cleanly.
        assert!((s.baseline_y_at(220.0) - 100.0).abs() < 1e-4);
        assert!(s.baseline_y_at(108.0) > 104.0);
        assert!(s.baseline_y_at(332.0) > 104.0);
        assert!((s.corner_capacity_at(220.0) - 1.0).abs() < 1e-4);
        assert!(s.corner_capacity_at(108.0) < 0.45);
    }
}
