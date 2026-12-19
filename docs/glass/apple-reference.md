# What is known about Apple's Liquid Glass

Verified: 2026-12-17 · Covers: `crates/liquidglass/shaders/optics.wgsl`, `extensions/glass/tools/verify-glass-parity.py`

What is known about Apple's Liquid Glass (macOS 26 Tahoe, iOS 26), how sure we are of each part, and where Fluctus follows it. Apple publishes no equations or shader code; read every number here with its source.

## Confidence

| Level | Source |
| --- | --- |
| Dumped | Runtime dumps of Apple's private QuartzCore classes by third parties: [ShatteredGlass](https://github.com/AlexStrNik/ShatteredGlass), [CAFilterBuiltins](https://github.com/quentinfasquel/CAFilterBuiltins), [WholeWindowLiquidGlass](https://github.com/vientooscuro/WholeWindowLiquidGlass). Values are real but undocumented and may change between OS builds. |
| Documented | WWDC25 sessions 219 ("Meet Liquid Glass") and 323, the HIG Materials page, the SwiftUI `Glass` API. Prose only; the one number is the 35% dimming layer for clear glass over bright content. |
| Observed | Looking at real macOS 26 captures and Apple's Newsroom images. |
| Unknown | Everything else, settled only by side-by-side comparison (`just glass parity`). |

## Dumped

- A glass element is an SDF layer tree: one `CASDFElementLayer` defines the shape (union, `smoothness = 8`), a `CABackdropLayer` captures the backdrop at quarter resolution and runs `CAFilter("glassBackground")`, and two sibling layers draw the specular highlights.
- `glassBackground` has two refraction zones with opposite signs: inner amount −40 (height 12.5) and outer amount +10 (height 6.25), over SDF distance bands −1 to −0.5. Fluctus's inward bezel plus outer lip follows this.
- Its blur is progressive over five SDF distance bands; stock `.clear` uses a base radius around 7–8, and zeroing the band opacities with radius 2.5 gives the crisp system HUD look. That band blur is what makes Apple's glass look milky.
- It also holds interior colour lift (white 0.3, black 0.1, a 2% white fill), a faint colour bleed, and a shadow offset (0, 8) with radius 40 and opacity 0.4.
- Chromatic aberration lives in `glassForeground` and separate aberration filters, not in `glassBackground`.
- The rim is two `CASDFGlassHighlightEffect` passes at +45° and −135° (amount 0.5, curvature 1.7, spread 1.59), each through a `vibrantColorMatrix` with a strong diagonal and negative cross terms. Fluctus uses the same angles and matrix.
- `continuous` corners are drawn from Bézier segments, not an exact superellipse; Fluctus's superellipse exponent is a fit.

## Documented

- Liquid Glass bends content at its edges (lensing) instead of scattering it uniformly like older materials, and reflects light around it.
- `regular` diffuses more and adapts between light and dark with the backdrop; `clear` is more transparent and usually needs a dimming layer.
- Interactive glass brightens and flexes under touch or pointer; nearby glass shapes merge (`GlassEffectContainer`), and nested shapes use concentric radii.
- Larger elements refract more.

## Observed

- The interior is lightly blurred and nearly undistorted; a narrow rim band bends background lines sharply.
- The opposing corner highlights get brighter over saturated backdrops.

## Unknown

- How `glassBackground` computes its displacement (a height field with Snell's law and some IOR, or a direct curve over the SDF gradient).
- The dispersion's wavelength offsets, tap count and direction.
- The blur kernel behind the five bands.
- How the highlight blends, and the exact falloff from curvature, spread and angle.

## Reference images

The parity test compares against Apple's Newsroom captures from 9 June 2025 (macOS Tahoe Control Center, lock screen and hero; the Liquid Glass hero; iOS 26 home screens). They can't be redistributed: download them into `$FLUCTUS_PARITY_REFS`, under the file names `extensions/glass/tools/verify-glass-parity.py` expects.
