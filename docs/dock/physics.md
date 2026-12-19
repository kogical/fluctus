# Magnification and bounce physics

Verified: 2026-12-17 · Covers: `extensions/dock/src/core`

The math behind the dock's motion: why the icon under the pointer never drifts, how springs settle, and how bounces stay inside the panel.

## Notation

`s0` resting icon size, `g` resting gap, `M ≥ 1` maximum scale, `R` influence radius (in resting pixels), `α ∈ [0, 1]` hover engagement, `p` pointer position measured against the resting layout, `u = min(|r − p| / R, 1)`.

## Curves

`MagnificationCurves.hpp` has three weights `w(u)` that are exactly 0 for `u ≥ 1`, each with a closed-form integral `W(u)`, so no numerical quadrature runs per frame:

| Curve | Continuity at the edge of the radius |
| --- | --- |
| Raised cosine (default) | C¹ |
| Quintic smootherstep | C² |
| Windowed Gaussian (`k = 4.5`) | C⁰, a slight slope kink |

## The resting-space integral

Every icon has a fixed resting interval `[aᵢ, bᵢ]`. Any resting coordinate `r` maps to a display coordinate

`X(r) = r + sign(r − p) · (M − 1) · α · R · W(u)`

- `X(p) = p`: the point under the pointer never moves, wherever it is on the dock. Laying out the magnified row and then mapping the pointer back into it is a feedback loop that drifts and oscillates; this formula has no loop.
- `X′(r) = 1 + σ(r) ≥ 1`, so icons can't overlap or swap, and gaps never shrink below `g`.
- Icon `i` spans `[X(aᵢ), X(bᵢ)]`, and its scale is that span over `s0`.
- When the pointer leaves, `p` freezes and `α` springs to 0, so the dock collapses in place instead of sliding sideways.
- Each side can grow by at most `(M − 1) · R · W(1)` (half of `(M − 1) · R` for the raised cosine). The dock reserves exactly that in its implicit size, so the panel surface never resizes during hover.

## Springs

- `DampedSpring.hpp` solves the damped spring exactly per step in three regimes: critical (`|ζ − 1| < 1e-4`, which avoids the cancellation of the overdamped formula near 1), underdamped and overdamped.
- Steps are capped at 1/30 s, so a long frame hitch slows one frame down instead of making the dock jump.
- The pointer itself is not smoothed; `α` and the insertion/removal weights are. They use `ζ ≥ 1`, because overshoot would shrink icons below resting size or open negative gaps. Underdamping is only for bounce-like effects.
- `DockPhysicsEngine::isSettled()` treats a spring as settled once it is within a quarter of a device pixel of its target; then the driver stops.

## Bounce

- Icons bounce along the cross axis while starting, demanding attention or marked urgent by a launcher entry.
- `BouncePhysics.hpp` latches the hop height at takeoff, clamped to the headroom left in the panel, so hovering mid-hop doesn't change the arc and the icon never clips the panel edge.
- The arc is `h(u) = 4H · u(1 − u)` with a short pause between hops; when the trigger clears, the current hop lands.
- `DockConfig::recommendedPanelThickness()` (via `requiredPanelThickness()`) adds edge padding, the magnified icon, the bounce height and the top margin. The settings page shows it against the real panel thickness.

## Rendering

- Delegates are sized once to `ceil(s0 · M)` and scaled down at rest, so magnifying never upsamples.
- `DockIconItem` fetches large artwork and downsamples it with a two-pass Lanczos-3 filter to the exact physical pixel size, which stays sharp at rest without mipmap blur.
- Each edge sets the delegate's `transformOrigin` so icons grow away from the screen edge.
