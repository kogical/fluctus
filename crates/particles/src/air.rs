// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Coarse incompressible air simulation stirred by the cursor (Stam-style stable fluid).
// Only the box of cells that still moves is simulated, so still air costs nothing.

const CELL_PX: f32 = 32.0;
const MAX_DIM: usize = 160;
const PRESSURE_ITERATIONS: usize = 8;
/// Air slower than this (logical px/s) counts as still.
const STILL_SPEED: f32 = 1.5;
/// How quickly a stirred-up swirl dies down (1/s).
const DISSIPATION: f32 = 1.5;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
struct CellBox {
    x0: usize,
    y0: usize,
    x1: usize,
    y1: usize,
}

#[derive(Debug, Default)]
pub struct Air {
    origin: [f32; 2],
    cell: f32,
    inv_cell: f32,
    nx: usize,
    ny: usize,
    vel: Vec<[f32; 2]>,
    prev: Vec<[f32; 2]>,
    pressure: Vec<f32>,
    divergence: Vec<f32>,
    active: Option<CellBox>,
}

impl Air {
    /// Resizes the grid to cover `bounds` (`x, y, w, h`), dropping all motion if they changed.
    pub fn set_bounds(&mut self, bounds: [f32; 4]) {
        let [x, y, w, h] = bounds;
        let cell = CELL_PX.max(w / MAX_DIM as f32).max(h / MAX_DIM as f32);
        // One border cell on every side stays at rest.
        let nx = (w / cell).ceil() as usize + 3;
        let ny = (h / cell).ceil() as usize + 3;
        let origin = [x - cell, y - cell];
        if nx == self.nx && ny == self.ny && origin == self.origin {
            return;
        }
        let len = nx * ny;
        self.origin = origin;
        self.cell = cell;
        self.inv_cell = 1.0 / cell;
        self.nx = nx;
        self.ny = ny;
        self.active = None;
        self.vel = vec![[0.0; 2]; len];
        self.prev = vec![[0.0; 2]; len];
        self.pressure = vec![0.0; len];
        self.divergence = vec![0.0; len];
    }

    pub fn is_moving(&self) -> bool {
        self.active.is_some()
    }

    pub fn calm(&mut self) {
        self.vel.fill([0.0; 2]);
        self.active = None;
    }

    /// Drags the air near the segment `from -> to` toward `velocity`.
    pub fn stir(&mut self, from: [f32; 2], to: [f32; 2], velocity: [f32; 2], radius: f32) {
        if self.nx < 4 || self.ny < 4 {
            return;
        }
        let radius = radius.max(self.cell * 0.9);
        let to_cell = |v: f32, axis: usize, max: usize| -> usize {
            (((v - self.origin[axis]) * self.inv_cell).max(1.0) as usize).min(max)
        };
        let area = CellBox {
            x0: to_cell(from[0].min(to[0]) - radius, 0, self.nx - 2),
            y0: to_cell(from[1].min(to[1]) - radius, 1, self.ny - 2),
            x1: to_cell(from[0].max(to[0]) + radius + self.cell, 0, self.nx - 2),
            y1: to_cell(from[1].max(to[1]) + radius + self.cell, 1, self.ny - 2),
        };
        let (dx, dy) = (to[0] - from[0], to[1] - from[1]);
        let inv_len_sq = 1.0 / (dx * dx + dy * dy).max(1e-4);
        let inv_r_sq = 1.0 / (radius * radius);
        for j in area.y0..=area.y1 {
            for i in area.x0..=area.x1 {
                let px = self.origin[0] + i as f32 * self.cell - from[0];
                let py = self.origin[1] + j as f32 * self.cell - from[1];
                let t = ((px * dx + py * dy) * inv_len_sq).clamp(0.0, 1.0);
                let (ex, ey) = (px - dx * t, py - dy * t);
                let q = 1.0 - (ex * ex + ey * ey) * inv_r_sq;
                if q > 0.0 {
                    let blend = q * q * 0.45;
                    let v = &mut self.vel[j * self.nx + i];
                    v[0] += (velocity[0] - v[0]) * blend;
                    v[1] += (velocity[1] - v[1]) * blend;
                }
            }
        }
        self.active = Some(match self.active {
            None => area,
            Some(b) => CellBox {
                x0: b.x0.min(area.x0),
                y0: b.y0.min(area.y0),
                x1: b.x1.max(area.x1),
                y1: b.y1.max(area.y1),
            },
        });
    }

    /// Advects and dissipates the moving air, then removes divergence so it curls into eddies.
    pub fn step(&mut self, dt: f32) {
        let Some(b) = self.active else {
            return;
        };
        let nx = self.nx;
        let b = CellBox {
            x0: b.x0.saturating_sub(2).max(1),
            y0: b.y0.saturating_sub(2).max(1),
            x1: (b.x1 + 2).min(nx - 2),
            y1: (b.y1 + 2).min(self.ny - 2),
        };

        // Semi-Lagrangian advection.
        for j in (b.y0 - 1)..=(b.y1 + 1) {
            let row = j * nx;
            self.prev[row + b.x0 - 1..=row + b.x1 + 1]
                .copy_from_slice(&self.vel[row + b.x0 - 1..=row + b.x1 + 1]);
        }
        let keep = (-DISSIPATION * dt).exp();
        let back = dt * self.inv_cell;
        let (min_x, max_x) = ((b.x0 - 1) as f32, b.x1 as f32 + 0.999);
        let (min_y, max_y) = ((b.y0 - 1) as f32, b.y1 as f32 + 0.999);
        for j in b.y0..=b.y1 {
            for i in b.x0..=b.x1 {
                let v = self.prev[j * nx + i];
                let sx = (i as f32 - v[0] * back).clamp(min_x, max_x);
                let sy = (j as f32 - v[1] * back).clamp(min_y, max_y);
                let s = bilinear(&self.prev, nx, sx, sy);
                self.vel[j * nx + i] = [s[0] * keep, s[1] * keep];
            }
        }

        // Pressure projection (Gauss-Seidel, warm-started from the previous step).
        for j in b.y0..=b.y1 {
            for i in b.x0..=b.x1 {
                let k = j * nx + i;
                self.divergence[k] = 0.5
                    * (self.vel[k + 1][0] - self.vel[k - 1][0] + self.vel[k + nx][1]
                        - self.vel[k - nx][1]);
            }
        }
        for _ in 0..PRESSURE_ITERATIONS {
            for j in b.y0..=b.y1 {
                for i in b.x0..=b.x1 {
                    let k = j * nx + i;
                    self.pressure[k] = 0.25
                        * (self.pressure[k - 1]
                            + self.pressure[k + 1]
                            + self.pressure[k - nx]
                            + self.pressure[k + nx]
                            - self.divergence[k]);
                }
            }
        }
        let mut next: Option<CellBox> = None;
        for j in b.y0..=b.y1 {
            for i in b.x0..=b.x1 {
                let k = j * nx + i;
                let px = 0.5 * (self.pressure[k + 1] - self.pressure[k - 1]);
                let py = 0.5 * (self.pressure[k + nx] - self.pressure[k - nx]);
                let v = &mut self.vel[k];
                v[0] -= px;
                v[1] -= py;
                if v[0] * v[0] + v[1] * v[1] < STILL_SPEED * STILL_SPEED {
                    continue;
                }
                next = Some(match next {
                    None => CellBox {
                        x0: i,
                        y0: j,
                        x1: i,
                        y1: j,
                    },
                    Some(n) => CellBox {
                        x0: n.x0.min(i),
                        y0: n.y0.min(j),
                        x1: n.x1.max(i),
                        y1: n.y1.max(j),
                    },
                });
            }
        }
        // Cells outside the next box are never visited again, so leave them exactly at rest.
        for j in b.y0..=b.y1 {
            for i in b.x0..=b.x1 {
                let inside = next.is_some_and(|n| i >= n.x0 && i <= n.x1 && j >= n.y0 && j <= n.y1);
                if !inside {
                    self.vel[j * nx + i] = [0.0; 2];
                    self.pressure[j * nx + i] = 0.0;
                }
            }
        }
        self.active = next;
    }

    /// Air velocity at a logical position; zero outside the moving region.
    #[inline]
    pub fn sample(&self, x: f32, y: f32) -> [f32; 2] {
        let Some(b) = self.active else {
            return [0.0; 2];
        };
        let gx = (x - self.origin[0]) * self.inv_cell;
        let gy = (y - self.origin[1]) * self.inv_cell;
        if gx < b.x0 as f32 - 1.0
            || gy < b.y0 as f32 - 1.0
            || gx >= b.x1 as f32 + 1.0
            || gy >= b.y1 as f32 + 1.0
        {
            return [0.0; 2];
        }
        bilinear(&self.vel, self.nx, gx, gy)
    }
}

#[inline]
fn bilinear(field: &[[f32; 2]], nx: usize, x: f32, y: f32) -> [f32; 2] {
    let (i, j) = (x as usize, y as usize);
    let (fx, fy) = (x - i as f32, y - j as f32);
    let k = j * nx + i;
    let (a, b, c, d) = (field[k], field[k + 1], field[k + nx], field[k + nx + 1]);
    let mix = |axis: usize| {
        let top = a[axis] + (b[axis] - a[axis]) * fx;
        let bottom = c[axis] + (d[axis] - c[axis]) * fx;
        top + (bottom - top) * fy
    };
    [mix(0), mix(1)]
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn stirring_moves_air_curls_and_comes_to_rest() {
        let mut air = Air::default();
        air.set_bounds([0.0, 0.0, 1280.0, 720.0]);
        assert_eq!(air.sample(600.0, 300.0), [0.0, 0.0]);

        air.stir([560.0, 300.0], [620.0, 300.0], [400.0, 0.0], 60.0);
        air.step(1.0 / 60.0);
        assert!(air.sample(600.0, 300.0)[0] > 20.0);
        // Incompressible flow has to return around the jet: that's the visible swirl.
        assert!(air.sample(600.0, 420.0)[0] < 0.0 || air.sample(600.0, 180.0)[0] < 0.0);

        for _ in 0..1200 {
            air.step(1.0 / 60.0);
        }
        assert!(!air.is_moving());
    }

    #[test]
    fn stirring_at_and_beyond_the_edges_is_safe() {
        let mut air = Air::default();
        air.set_bounds([-1920.0, 0.0, 3840.0, 1080.0]);
        for (a, b) in [
            ([-2500.0, -400.0], [-1900.0, 5.0]),
            ([1910.0, 1079.0], [5000.0, 3000.0]),
        ] {
            air.stir(a, b, [900.0, 900.0], 80.0);
            for _ in 0..90 {
                air.step(1.0 / 60.0);
            }
        }
        assert!(air.sample(1919.0, 1079.0)[0].is_finite());
        assert_eq!(air.sample(-9000.0, 9000.0), [0.0, 0.0]);
    }
}
