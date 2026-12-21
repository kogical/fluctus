// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Occlusion-aware top-edge ledge extraction and top-most collider hit-testing.
// Pure math on flat slices — zero allocations once scratch buffers have warmed up.

use crate::core::{FpCollider, FpColliderKind, FpPickResult};

/// Minimum usable horizontal span of an exposed ledge in logical pixels.
const MIN_SEGMENT_WIDTH: f32 = 8.0;

/// One exposed horizontal ledge segment where particles can collide and accumulate.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ExposedSegment {
    pub collider_id: u64,
    pub kind: FpColliderKind,
    /// Index of the owning collider in the frame's bottom-to-top collider slice.
    pub z_index: usize,
    pub x0: f32,
    pub x1: f32,
    pub y: f32,
    /// Left origin of the collider's usable snow ledge (for mapping `x` into heightfield cells).
    pub ledge_origin_x: f32,
    /// Full usable width of the collider's snow ledge.
    pub ledge_width: f32,
}

/// Returns the usable horizontal `[x0, x1]` span of a collider's top ledge.
/// For rounded corners, stops around ~50° slope (`0.22 * r` inset from the outer edge) where snow
/// naturally slides off, while the curved corner shoulder (`0.22*r .. 1.0*r`) stays inside the
/// surface so snow drapes smoothly along the circular arc.
#[inline]
pub fn usable_top_span(c: &FpCollider) -> Option<(f32, f32)> {
    if c.width < MIN_SEGMENT_WIDTH {
        return None;
    }
    let max_inset = (c.width * 0.25).max(0.0);
    let r = c.corner_radius.min(c.width * 0.45).min(c.height * 0.45);
    let inset = if c.kind == FpColliderKind::ScreenBottom {
        0.0
    } else {
        (r * 0.22).clamp(0.0, max_inset)
    };
    let x0 = c.x + inset;
    let x1 = c.x + c.width - inset;
    if x1 - x0 < MIN_SEGMENT_WIDTH {
        None
    } else {
        Some((x0, x1))
    }
}

/// Extracts all exposed top-edge segments from bottom-to-top `colliders`, writing them into `out`
/// using `scratch_a` and `scratch_b` to avoid per-frame allocations.
pub fn extract_exposed_segments(
    colliders: &[FpCollider],
    out: &mut Vec<ExposedSegment>,
    scratch_a: &mut Vec<(f32, f32)>,
    scratch_b: &mut Vec<(f32, f32)>,
) {
    out.clear();
    for (z_index, c) in colliders.iter().enumerate() {
        if c.ignored != 0 || c.accumulates == 0 {
            continue;
        }
        let Some((ledge_x0, ledge_x1)) = usable_top_span(c) else {
            continue;
        };
        let y = c.y;
        scratch_a.clear();
        scratch_a.push((ledge_x0, ledge_x1));

        // Subtract horizontal intervals covered by any higher-z occluding collider whose vertical
        // body overlaps this top edge.
        for higher in &colliders[(z_index + 1)..] {
            if higher.occludes == 0 || higher.width <= 0.0 || higher.height <= 0.0 {
                continue;
            }
            if y < higher.y || y > higher.y + higher.height {
                continue;
            }
            let ox0 = higher.x;
            let ox1 = higher.x + higher.width;
            scratch_b.clear();
            for &(sx0, sx1) in scratch_a.iter() {
                if ox1 <= sx0 || ox0 >= sx1 {
                    scratch_b.push((sx0, sx1));
                } else {
                    if ox0 > sx0 && ox0 - sx0 >= MIN_SEGMENT_WIDTH {
                        scratch_b.push((sx0, ox0));
                    }
                    if ox1 < sx1 && sx1 - ox1 >= MIN_SEGMENT_WIDTH {
                        scratch_b.push((ox1, sx1));
                    }
                }
            }
            std::mem::swap(scratch_a, scratch_b);
            if scratch_a.is_empty() {
                break;
            }
        }

        let ledge_width = ledge_x1 - ledge_x0;
        for &(sx0, sx1) in scratch_a.iter() {
            out.push(ExposedSegment {
                collider_id: c.id,
                kind: c.kind,
                z_index,
                x0: sx0,
                x1: sx1,
                y,
                ledge_origin_x: ledge_x0,
                ledge_width,
            });
        }
    }
}

/// Top-most pickable collider under `(px, py)` for click-to-ignore mode.
/// Searches top-to-bottom and skips `ScreenBottom` (not an individual element).
pub fn pick_collider_at(
    colliders: &[FpCollider],
    px: f32,
    py: f32,
) -> Option<(usize, FpPickResult)> {
    for (idx, c) in colliders.iter().enumerate().rev() {
        if c.kind == FpColliderKind::ScreenBottom || c.width <= 0.0 || c.height <= 0.0 {
            continue;
        }
        if px >= c.x && px <= c.x + c.width && py >= c.y && py <= c.y + c.height {
            return Some((
                idx,
                FpPickResult {
                    hit: 1,
                    already_ignored: c.ignored,
                    _pad: [0; 2],
                    kind: c.kind as u32,
                    collider_id: c.id,
                },
            ));
        }
    }
    None
}

#[cfg(test)]
mod tests {
    use super::*;

    fn mk(id: u64, x: f32, y: f32, w: f32, h: f32, kind: FpColliderKind) -> FpCollider {
        FpCollider {
            id,
            x,
            y,
            width: w,
            height: h,
            corner_radius: 0.0,
            kind,
            ignored: 0,
            occludes: if kind == FpColliderKind::ScreenBottom {
                0
            } else {
                1
            },
            accumulates: 1,
            glass: 0,
        }
    }

    #[test]
    fn higher_window_splits_lower_ledge() {
        let lower = mk(1, 100.0, 200.0, 400.0, 300.0, FpColliderKind::Plasmoid);
        let upper = mk(2, 220.0, 150.0, 160.0, 200.0, FpColliderKind::Window);
        let mut out = Vec::new();
        let mut a = Vec::new();
        let mut b = Vec::new();
        extract_exposed_segments(&[lower, upper], &mut out, &mut a, &mut b);

        let lower_segs: Vec<_> = out.iter().filter(|s| s.collider_id == 1).collect();
        assert_eq!(lower_segs.len(), 2);
        assert_eq!((lower_segs[0].x0, lower_segs[0].x1), (100.0, 220.0));
        assert_eq!((lower_segs[1].x0, lower_segs[1].x1), (380.0, 500.0));

        let upper_segs: Vec<_> = out.iter().filter(|s| s.collider_id == 2).collect();
        assert_eq!(upper_segs.len(), 1);
        assert_eq!((upper_segs[0].x0, upper_segs[0].x1), (220.0, 380.0));
    }

    #[test]
    fn ignored_collider_produces_no_ledge_but_is_pickable() {
        let mut w = mk(42, 50.0, 50.0, 200.0, 150.0, FpColliderKind::Window);
        w.ignored = 1;
        let mut out = Vec::new();
        let mut a = Vec::new();
        let mut b = Vec::new();
        extract_exposed_segments(&[w], &mut out, &mut a, &mut b);
        assert!(out.is_empty());

        let (_, picked) = pick_collider_at(&[w], 120.0, 100.0).expect("should hit ignored window");
        assert_eq!(picked.collider_id, 42);
        assert_eq!(picked.already_ignored, 1);
    }

    #[test]
    fn corner_radius_insets_top_ledge() {
        let mut panel = mk(7, 100.0, 900.0, 300.0, 48.0, FpColliderKind::Panel);
        panel.corner_radius = 20.0;
        let (x0, x1) = usable_top_span(&panel).unwrap();
        assert!(x0 > 100.0 && x0 < 120.0);
        assert!(x1 < 400.0 && x1 > 380.0);
    }
}
