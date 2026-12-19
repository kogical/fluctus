# The Liquid Glass optics

Verified: 2026-12-19 · Covers: `crates/liquidglass/shaders/optics.wgsl`, `crates/liquidglass/shaders/liquidglass.wgsl`, `crates/liquidglass/src/core.rs`

The optical model every Fluctus glass surface renders with, and the reasoning behind it. The formulas live in `optics.wgsl`; this file explains them.

## One source

`crates/liquidglass/shaders/optics.wgsl` holds the whole look as pure functions over one parameter struct, `LgParams`. The engine splices it into `liquidglass.wgsl` (KWin, wgpu), and the Qt Quick material uses a GLSL translation of it; see [liquidglass/engine.md](../liquidglass/engine.md). Change the look there and nowhere else.

## The pipeline

1. **Shape.** A rounded rectangle whose corners are a superellipse (exponent 2.2, relaxing to 2.0 for capsules and circles), which gives the continuous-curvature corners of Apple's `.continuous` style. `sd_round_rect` returns a signed distance; its gradient is the surface normal.
2. **Lensing.** The centre is a flat slab with a gentle convex dome (`magnify`); a flat slab at normal incidence doesn't shift what's behind it, so the centre stays sharp. Nearly all bending happens in the bezel: an inner zone refracts inward with Snell's law at IOR 1.5 over a circular profile (`snell_bezel`), and an outer lip folds the other way, as in Apple's dumped values (see [apple-reference.md](apple-reference.md)). Both profiles are C¹-smooth, so straight lines curve into the bezel without a seam.
3. **Dispersion.** Five taps with a Cauchy-style spread (blue bends most) and only where the bezel curves, so colour fringes appear at the rim and never in the flat centre.
4. **Clarity.** The interior shows the blurred backdrop (frost) and the outer rim the sharp one; the blur comes from the Dual Kawase chain the host supplies.
5. **Grading.** Saturation and brightness of the backdrop, then the tint.
6. **Light.** Two opposite specular rims at −135° and +45°, coloured through Apple's `vibrantColorMatrix` and scaled by backdrop luminance, plus sheen, an edge shade band inside the bezel, optional inner and outer hairlines and film grain.
7. **Outside.** A soft shadow drawn only outside the shape.
8. **Interaction.** A light and a lens bulge that follow the pointer, an orbiting shimmer (updates in progress) and a one-shot ripple (an update finished).

## Units

Every length is in one pixel space with y pointing down: logical pixels in Qt Quick, device pixels in KWin. `px` is one device pixel in that space, used for anti-aliasing and hairlines.

## Presets

`crates/liquidglass/src/core.rs` defines the engine's materials: `LgMaterial::default()` (liquid) and `LgMaterial::crystal()`, a sharp thick slab with no interior blur. `libs/liquidglass-qml/GlassMaterials.qml` has the Qt Quick recipes (`liquid`, `frosted`, `acrylic`, `clear`, `solid`, `crystal`).

## Gotchas

- Avoid identifiers ending in a digit or matching GLSL keywords in `optics.wgsl`: naga renames them in its GLSL output, and the Qt Quick host calls these functions by name.
- After editing it, run `just liquidglass qt-core`; `cargo test` fails while the committed GLSL is stale.
- The look is judged against Apple's reference renders with `just glass parity`; numbers alone don't settle it.
