// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Core #[repr(C)] types shared by the Rust simulation, GPU backends (OpenGL today, Vulkan later),
// and the C FFI (`include/particles.h`).

use bytemuck::{Pod, Zeroable};

/// Result code returned across the C FFI.
#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum FpStatus {
    Ok = 0,
    InvalidArg = 1,
    GlCompileError = 2,
    GlError = 3,
    Internal = 4,
}

/// Active particle preset. Snow is implemented in v1; future presets reuse the same surface model.
#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum FpPreset {
    Snow = 0,
}

/// Classification of a screen collider in bottom-to-top paint order.
#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum FpColliderKind {
    /// Desktop plasmoid living inside `DesktopView` (covered by open app windows).
    Plasmoid = 0,
    /// Normal application window or dialog.
    Window = 1,
    /// Plasma panel or dock (e.g. Fluctus Dock).
    Panel = 2,
    /// Screen bottom edge.
    ScreenBottom = 3,
}

/// One rectangular collider in logical screen coordinates, ordered bottom-to-top.
#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct FpCollider {
    /// Stable 64-bit identifier (hashed window UUID or Plasma applet id).
    pub id: u64,
    /// Logical left edge.
    pub x: f32,
    /// Logical top edge.
    pub y: f32,
    /// Logical width.
    pub width: f32,
    /// Logical height.
    pub height: f32,
    /// Top corner radius in logical px (snow insets by this so drifts don't float past curves).
    pub corner_radius: f32,
    /// Layer kind.
    pub kind: FpColliderKind,
    /// Non-zero if this element is ignored by snow (still shown to the click-to-ignore picker).
    pub ignored: u8,
    /// Non-zero if this element visually occludes colliders beneath it (typically 1 for windows/panels).
    pub occludes: u8,
    /// Non-zero if snow may accumulate on this collider's top edge.
    pub accumulates: u8,
    /// Non-zero for a desktop widget with a see-through card: snow behind it shows, frosted.
    pub glass: u8,
}

/// User-tunable simulation configuration.
#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct FpConfig {
    pub preset: FpPreset,
    /// Master enable flag (when 0, spawning stops and existing snow gently melts out).
    pub enabled: u8,
    /// Allow snow accumulation on normal windows.
    pub accumulate_windows: u8,
    /// Allow snow accumulation on panels / docks.
    pub accumulate_panels: u8,
    /// Allow snow accumulation on desktop plasmoids.
    pub accumulate_plasmoids: u8,
    /// Allow a gentle snowbank along the bottom edge of each screen.
    pub accumulate_screen_bottom: u8,
    /// Draw the screen-bottom snowbank in front of windows instead of behind them.
    pub screen_bottom_in_front: u8,
    /// Snow on desktop widgets keeps creeping outward and pours off their sides.
    pub slide_off_widgets: u8,
    /// Enable cursor air-wake and snow-brushing interaction.
    pub cursor_interaction: u8,
    /// Draw distant snow behind windows (desktop layer).
    pub background_layer: u8,
    /// Draw closer snow above windows (foreground layer).
    pub foreground_layer: u8,
    /// Particle density multiplier (`0.1..=2.5`, default `1.0`).
    pub intensity: f32,
    /// Horizontal wind velocity in logical px/s (`-180..=180`, default `18.0`).
    pub wind: f32,
    /// Maximum snowcap height in logical px (`4.0..=36.0`, default `18.0`).
    pub max_snow_height: f32,
    /// Snow build-up speed multiplier (`0.2..=3.0`, default `1.0`).
    pub accumulation_rate: f32,
    /// Global opacity multiplier (`0.0..=1.0`, default `1.0`).
    pub opacity: f32,
    /// Normalized vertical spawn height below the top work area (`0.0..=0.75`, default `0.0`).
    /// Flakes smoothly fade in along this skyline (useful to start snow below top bars or a wallpaper horizon).
    pub spawn_top_fraction: f32,
    /// Minimum flake radius in logical px (`0.8..=8.0`, default `1.4`).
    pub min_flake_size: f32,
    /// Maximum flake radius in logical px (`1.5..=14.0`, default `6.4`).
    pub max_flake_size: f32,
    /// Fall speed multiplier (`0.25..=2.5`, default `1.0`).
    pub fall_speed: f32,
    /// Wind gusts and horizontal sway multiplier (`0.0..=2.5`, default `1.0`).
    pub turbulence: f32,
    /// Mouse brush radius on snowcaps in logical px (`6.0..=48.0`, default `18.0`);
    /// also scales the falling-flake cursor air-wake.
    pub cursor_radius: f32,
    /// Steady natural snow melt rate in logical px/s (`0.0..=2.0`, default `0.0` = no melt while active).
    pub melt_speed: f32,
}

impl Default for FpConfig {
    fn default() -> Self {
        Self {
            preset: FpPreset::Snow,
            enabled: 1,
            accumulate_windows: 1,
            accumulate_panels: 1,
            accumulate_plasmoids: 1,
            accumulate_screen_bottom: 1,
            screen_bottom_in_front: 0,
            slide_off_widgets: 1,
            cursor_interaction: 1,
            background_layer: 1,
            foreground_layer: 0,
            intensity: 1.0,
            wind: 18.0,
            max_snow_height: 18.0,
            accumulation_rate: 1.0,
            opacity: 1.0,
            spawn_top_fraction: 0.0,
            min_flake_size: 1.4,
            max_flake_size: 6.4,
            fall_speed: 1.0,
            turbulence: 1.0,
            cursor_radius: 18.0,
            melt_speed: 0.0,
        }
    }
}

/// Axis-aligned rectangle. Logical screen coordinates unless stated otherwise.
#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct FpRect {
    pub x: f32,
    pub y: f32,
    pub width: f32,
    pub height: f32,
}

impl FpRect {
    #[inline]
    pub fn contains(&self, x: f32, y: f32) -> bool {
        x >= self.x && y >= self.y && x < self.x + self.width && y < self.y + self.height
    }
}

/// Integer scissor rectangle in GL window coordinates (origin at the bottom left).
#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct FpClipRect {
    pub x: i32,
    pub y: i32,
    pub width: i32,
    pub height: i32,
}

/// Per-frame host inputs passed from KWin into `fp_engine_step`.
#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct FpFrameInput {
    /// Elapsed frame time in seconds (clamped internally to prevent huge jumps).
    pub dt_seconds: f32,
    /// Bounding union of active outputs in logical screen coordinates.
    pub bounds_x: f32,
    pub bounds_y: f32,
    pub bounds_width: f32,
    pub bounds_height: f32,
    /// Logical Y coordinate where the desktop sky starts (typically right below any top panel).
    pub spawn_base_y: f32,
    /// Current pointer position in logical screen coordinates.
    pub cursor_x: f32,
    pub cursor_y: f32,
    /// Non-zero when pointer coordinates are valid.
    pub cursor_valid: u8,
    /// Non-zero when paused (fullscreen app, lock screen, etc.).
    pub paused: u8,
    /// Non-zero when click-to-ignore pick mode is active.
    pub pick_mode: u8,
    pub _pad: u8,
    /// Bottom-to-top list of visible colliders for this frame.
    pub colliders: *const FpCollider,
    pub collider_count: u32,
    /// Screen areas nobody can see (an output covered by a fullscreen app). Snow inside them is
    /// kept exactly as it is and costs nothing until the area is visible again.
    pub frozen: *const FpRect,
    pub frozen_count: u32,
}

/// Host render-target description for one output pass (borrowed directly, zero FBO copies).
#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct FpRenderTarget {
    /// Column-major 4x4 projection mapping logical screen pixels directly to clip space.
    pub projection: [f32; 16],
    /// HDR reference white in target color space (sRGB = `[1, 1, 1]`).
    pub reference_white: [f32; 3],
    /// Output scale factor (e.g. `1.0`, `1.5`, `2.0`).
    pub scale: f32,
    /// Logical rect of the currently painted output (used to skip off-screen colliders).
    pub output_x: f32,
    pub output_y: f32,
    pub output_width: f32,
    pub output_height: f32,
    /// Extra opacity multiplier for this pass (fades, window animations).
    pub opacity: f32,
    /// Scissor rects limiting drawing to the repainted region. Null draws unclipped; non-null
    /// with a zero count draws nothing.
    pub clip: *const FpClipRect,
    pub clip_count: u32,
}

/// Result of hit-testing colliders at a pointer coordinate during click-to-ignore pick mode.
#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct FpPickResult {
    pub hit: u8,
    pub already_ignored: u8,
    pub _pad: [u8; 2],
    pub kind: u32,
    pub collider_id: u64,
}

/// Lightweight telemetry snapshot for `debug("stats")` and tests.
#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct FpStats {
    pub active_flakes: u32,
    pub active_clumps: u32,
    pub active_puffs: u32,
    pub active_surfaces: u32,
    pub exposed_segments: u32,
    pub background_instances: u32,
    pub foreground_instances: u32,
    pub snowcap_vertices: u32,
    pub total_snow_mass: f32,
}

/// Maximum desktop widget rounded-rect masks passed in `FrameUniforms` so desktop snow falls
/// seamlessly behind every desktop plasmoid with zero extra framebuffers or copies.
pub const MAX_PLASMOID_MASKS: usize = 24;

/// std140-aligned uniform block shared by all three shaders (OpenGL UBO and Vulkan UBO identical).
#[repr(C)]
#[derive(Debug, Clone, Copy, Pod, Zeroable)]
pub struct FrameUniforms {
    pub projection: [f32; 16],
    pub reference_white_time: [f32; 4],
    pub cursor_scale_opacity: [f32; 4],
    /// x = active plasmoid mask count (as f32; 0 when unmasked), y = seconds since the flakes
    /// were packed (the vertex shader moves them on by that much), zw = reserved.
    pub mask_meta: [f32; 4],
    /// Desktop plasmoid rounded-rect cutouts: xy = logical center, zw = half-size.
    pub mask_rects: [[f32; 4]; MAX_PLASMOID_MASKS],
    /// Corner radii packed 4 per vec4 (`mask_radii[i / 4][i % 4]`).
    pub mask_radii: [[f32; 4]; MAX_PLASMOID_MASKS / 4],
}

/// Per-instance GPU data for `flakes.wgsl` (48 bytes, 16-byte aligned).
#[repr(C)]
#[derive(Debug, Clone, Copy, Pod, Zeroable)]
pub struct FlakeInstance {
    /// xy = logical pos, z = radius (logical px), w = rotation (rad).
    pub pos_radius_rot: [f32; 4],
    /// xy = velocity (logical px/s), z = spin (rad/s), w = alpha (0..1).
    pub motion: [f32; 4],
    /// x = depth (0..1), y = seed (0..1), z = kind (0 = flake, 1 = powder, 2 = clump), w unused.
    pub style: [f32; 4],
}

/// Per-vertex GPU data for `snowcap.wgsl` (24 bytes). Drawn as a triangle strip with two
/// vertices per column; even vertices are the bottom lip, odd ones the crest.
#[repr(C)]
#[derive(Debug, Clone, Copy, Pod, Zeroable)]
pub struct SnowcapVertex {
    /// x = logical x, y = logical y of the ledge, z = snow height (px), w = x along the ledge.
    pub column: [f32; 4],
    /// x = crest slope (px/px), y = per-surface noise offset.
    pub shape: [f32; 2],
}

/// Per-vertex GPU data for `highlight.wgsl` (32 bytes, 16-byte aligned).
#[repr(C)]
#[derive(Debug, Clone, Copy, Pod, Zeroable)]
pub struct HighlightVertex {
    /// xy = logical screen pos, zw = local coords centered at box center.
    pub pos_local: [f32; 4],
    /// xy = half-size, z = corner radius, w = 1.0 if already ignored.
    pub box_params: [f32; 4],
}
