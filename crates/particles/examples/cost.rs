// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// CPU cost of the simulation on two 1080p monitors at 180 + 75 Hz.
// Run: cargo run --release -p particles --example cost
use particles::{core::*, sim::ParticleEngine};
use std::time::Instant;
fn c(id: u64, x: f32, y: f32, w: f32, h: f32, k: FpColliderKind) -> FpCollider {
    FpCollider {
        id,
        x,
        y,
        width: w,
        height: h,
        corner_radius: 10.0,
        kind: k,
        ignored: 0,
        occludes: (k != FpColliderKind::ScreenBottom) as u8,
        accumulates: 1,
        glass: 0,
    }
}
fn main() {
    let mut cs = vec![
        c(1, 16., 60., 240., 288., FpColliderKind::Plasmoid),
        c(2, 1376., 40., 544., 368., FpColliderKind::Plasmoid),
        c(3, 200., 300., 900., 600., FpColliderKind::Window),
        c(4, 900., 200., 800., 700., FpColliderKind::Window),
        c(5, 2100., 250., 1500., 700., FpColliderKind::Window),
        c(6, 600., 1010., 700., 60., FpColliderKind::Panel),
        c(7, 0., 1080., 1920., 4., FpColliderKind::ScreenBottom),
        c(8, 1920., 1080., 1920., 4., FpColliderKind::ScreenBottom),
    ];
    let mut e = ParticleEngine::default();
    let hz = 255.0f32;
    let mut run = |label: &str, secs: f32, mode: u8| {
        let n = (secs * hz) as usize;
        let mut worst = 0u128;
        let t0 = Instant::now();
        for i in 0..n {
            let t = i as f32 / hz;
            let (mut cx, mut cy) = (50.0, 700.0);
            if mode == 1 {
                cx = 1300.0 + 700.0 * (t * 5.0).sin();
                cy = 240.0 + 45.0 * (t * 9.0).cos();
            }
            if mode == 2 {
                cs[3].x = 900.0 + 500.0 * (t * 6.0).sin();
                cs[3].y = 260.0 + 120.0 * (t * 5.0).cos();
            }
            let input = FpFrameInput {
                dt_seconds: 1.0 / hz,
                bounds_x: 0.,
                bounds_y: 0.,
                bounds_width: 3840.,
                bounds_height: 1080.,
                spawn_base_y: 0.,
                cursor_x: cx,
                cursor_y: cy,
                cursor_valid: 1,
                paused: 0,
                pick_mode: 0,
                _pad: 0,
                colliders: cs.as_ptr(),
                collider_count: cs.len() as u32,
                frozen: std::ptr::null(),
                frozen_count: 0,
            };
            let s = Instant::now();
            e.step(&input, &cs, &[]);
            worst = worst.max(s.elapsed().as_nanos());
        }
        let el = t0.elapsed().as_secs_f64();
        println!(
            "{label:8} {:.1} us/frame  {:.2}% core  worst {} us  {:?}",
            el * 1e6 / n as f64,
            el / secs as f64 * 100.0,
            worst / 1000,
            e.stats
        );
    };
    run("settle", 120.0, 0);
    run("calm", 20.0, 0);
    run("plow", 20.0, 1);
    run("drag", 20.0, 2);
}
