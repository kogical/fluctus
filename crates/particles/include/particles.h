#ifndef FLUCTUS_PARTICLES_H
#define FLUCTUS_PARTICLES_H

#pragma once

/* Generated automatically by cbindgen from crates/particles — do not edit by hand. */

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

/**
 * Maximum desktop widget rounded-rect masks passed in `FrameUniforms` so desktop snow falls
 * seamlessly behind every desktop plasmoid with zero extra framebuffers or copies.
 */
#define MAX_PLASMOID_MASKS 24

/**
 * Snow thinner than this is treated as visually empty.
 */
#define MIN_VISIBLE_SNOW 0.08

/**
 * Loose snow is light: it speeds up gently (px/s²) and soon reaches its `terminal_speed`.
 */
#define GRAVITY 420.0

#define MAX_CLUMPS 900

#define MAX_POWDER 512

/**
 * Active particle preset. Snow is implemented in v1; future presets reuse the same surface model.
 */
typedef enum FpPreset {
  FP_PRESET_SNOW = 0,
} FpPreset;

/**
 * Result code returned across the C FFI.
 */
typedef enum FpStatus {
  FP_STATUS_OK = 0,
  FP_STATUS_INVALID_ARG = 1,
  FP_STATUS_GL_COMPILE_ERROR = 2,
  FP_STATUS_GL_ERROR = 3,
  FP_STATUS_INTERNAL = 4,
} FpStatus;

/**
 * Classification of a screen collider in bottom-to-top paint order.
 */
typedef enum FpColliderKind {
  /**
   * Desktop plasmoid living inside `DesktopView` (covered by open app windows).
   */
  FP_COLLIDER_KIND_PLASMOID = 0,
  /**
   * Normal application window or dialog.
   */
  FP_COLLIDER_KIND_WINDOW = 1,
  /**
   * Plasma panel or dock (e.g. Fluctus Dock).
   */
  FP_COLLIDER_KIND_PANEL = 2,
  /**
   * Screen bottom edge.
   */
  FP_COLLIDER_KIND_SCREEN_BOTTOM = 3,
} FpColliderKind;

/**
 * User-tunable simulation configuration.
 */
typedef struct FpConfig {
  enum FpPreset preset;
  /**
   * Master enable flag (when 0, spawning stops and existing snow gently melts out).
   */
  uint8_t enabled;
  /**
   * Allow snow accumulation on normal windows.
   */
  uint8_t accumulate_windows;
  /**
   * Allow snow accumulation on panels / docks.
   */
  uint8_t accumulate_panels;
  /**
   * Allow snow accumulation on desktop plasmoids.
   */
  uint8_t accumulate_plasmoids;
  /**
   * Allow a gentle snowbank along the bottom edge of each screen.
   */
  uint8_t accumulate_screen_bottom;
  /**
   * Draw the screen-bottom snowbank in front of windows instead of behind them.
   */
  uint8_t screen_bottom_in_front;
  /**
   * Snow on desktop widgets keeps creeping outward and pours off their sides.
   */
  uint8_t slide_off_widgets;
  /**
   * Enable cursor air-wake and snow-brushing interaction.
   */
  uint8_t cursor_interaction;
  /**
   * Draw distant snow behind windows (desktop layer).
   */
  uint8_t background_layer;
  /**
   * Draw closer snow above windows (foreground layer).
   */
  uint8_t foreground_layer;
  /**
   * Particle density multiplier (`0.1..=2.5`, default `1.0`).
   */
  float intensity;
  /**
   * Horizontal wind velocity in logical px/s (`-180..=180`, default `18.0`).
   */
  float wind;
  /**
   * Maximum snowcap height in logical px (`4.0..=36.0`, default `18.0`).
   */
  float max_snow_height;
  /**
   * Snow build-up speed multiplier (`0.2..=3.0`, default `1.0`).
   */
  float accumulation_rate;
  /**
   * Global opacity multiplier (`0.0..=1.0`, default `1.0`).
   */
  float opacity;
  /**
   * Normalized vertical spawn height below the top work area (`0.0..=0.75`, default `0.0`).
   * Flakes smoothly fade in along this skyline (useful to start snow below top bars or a wallpaper horizon).
   */
  float spawn_top_fraction;
  /**
   * Minimum flake radius in logical px (`0.8..=8.0`, default `1.4`).
   */
  float min_flake_size;
  /**
   * Maximum flake radius in logical px (`1.5..=14.0`, default `6.4`).
   */
  float max_flake_size;
  /**
   * Fall speed multiplier (`0.25..=2.5`, default `1.0`).
   */
  float fall_speed;
  /**
   * Wind gusts and horizontal sway multiplier (`0.0..=2.5`, default `1.0`).
   */
  float turbulence;
  /**
   * Mouse brush radius on snowcaps in logical px (`6.0..=48.0`, default `18.0`);
   * also scales the falling-flake cursor air-wake.
   */
  float cursor_radius;
  /**
   * Steady natural snow melt rate in logical px/s (`0.0..=2.0`, default `0.0` = no melt while active).
   */
  float melt_speed;
} FpConfig;

/**
 * Opaque handle to the particle simulation engine.
 */
typedef struct FpEngine {
  uint8_t _private[0];
} FpEngine;

/**
 * One rectangular collider in logical screen coordinates, ordered bottom-to-top.
 */
typedef struct FpCollider {
  /**
   * Stable 64-bit identifier (hashed window UUID or Plasma applet id).
   */
  uint64_t id;
  /**
   * Logical left edge.
   */
  float x;
  /**
   * Logical top edge.
   */
  float y;
  /**
   * Logical width.
   */
  float width;
  /**
   * Logical height.
   */
  float height;
  /**
   * Top corner radius in logical px (snow insets by this so drifts don't float past curves).
   */
  float corner_radius;
  /**
   * Layer kind.
   */
  enum FpColliderKind kind;
  /**
   * Non-zero if this element is ignored by snow (still shown to the click-to-ignore picker).
   */
  uint8_t ignored;
  /**
   * Non-zero if this element visually occludes colliders beneath it (typically 1 for windows/panels).
   */
  uint8_t occludes;
  /**
   * Non-zero if snow may accumulate on this collider's top edge.
   */
  uint8_t accumulates;
  /**
   * Non-zero for a desktop widget with a see-through card: snow behind it shows, frosted.
   */
  uint8_t glass;
} FpCollider;

/**
 * Axis-aligned rectangle. Logical screen coordinates unless stated otherwise.
 */
typedef struct FpRect {
  float x;
  float y;
  float width;
  float height;
} FpRect;

/**
 * Per-frame host inputs passed from KWin into `fp_engine_step`.
 */
typedef struct FpFrameInput {
  /**
   * Elapsed frame time in seconds (clamped internally to prevent huge jumps).
   */
  float dt_seconds;
  /**
   * Bounding union of active outputs in logical screen coordinates.
   */
  float bounds_x;
  float bounds_y;
  float bounds_width;
  float bounds_height;
  /**
   * Logical Y coordinate where the desktop sky starts (typically right below any top panel).
   */
  float spawn_base_y;
  /**
   * Current pointer position in logical screen coordinates.
   */
  float cursor_x;
  float cursor_y;
  /**
   * Non-zero when pointer coordinates are valid.
   */
  uint8_t cursor_valid;
  /**
   * Non-zero when paused (fullscreen app, lock screen, etc.).
   */
  uint8_t paused;
  /**
   * Non-zero when click-to-ignore pick mode is active.
   */
  uint8_t pick_mode;
  uint8_t _pad;
  /**
   * Bottom-to-top list of visible colliders for this frame.
   */
  const struct FpCollider *colliders;
  uint32_t collider_count;
  /**
   * Screen areas nobody can see (an output covered by a fullscreen app). Snow inside them is
   * kept exactly as it is and costs nothing until the area is visible again.
   */
  const struct FpRect *frozen;
  uint32_t frozen_count;
} FpFrameInput;

/**
 * Result of hit-testing colliders at a pointer coordinate during click-to-ignore pick mode.
 */
typedef struct FpPickResult {
  uint8_t hit;
  uint8_t already_ignored;
  uint8_t _pad[2];
  uint32_t kind;
  uint64_t collider_id;
} FpPickResult;

/**
 * Lightweight telemetry snapshot for `debug("stats")` and tests.
 */
typedef struct FpStats {
  uint32_t active_flakes;
  uint32_t active_clumps;
  uint32_t active_puffs;
  uint32_t active_surfaces;
  uint32_t exposed_segments;
  uint32_t background_instances;
  uint32_t foreground_instances;
  uint32_t snowcap_vertices;
  float total_snow_mass;
} FpStats;

/**
 * Host callback resolving OpenGL function pointers by null-terminated symbol name.
 */
typedef const void *(*FpGlProcAddr)(const char *name, void *user_data);

/**
 * Opaque handle to the zero-copy OpenGL / OpenGL ES renderer.
 */
typedef struct FpGlRenderer {
  uint8_t _private[0];
} FpGlRenderer;

/**
 * Integer scissor rectangle in GL window coordinates (origin at the bottom left).
 */
typedef struct FpClipRect {
  int32_t x;
  int32_t y;
  int32_t width;
  int32_t height;
} FpClipRect;

/**
 * Host render-target description for one output pass (borrowed directly, zero FBO copies).
 */
typedef struct FpRenderTarget {
  /**
   * Column-major 4x4 projection mapping logical screen pixels directly to clip space.
   */
  float projection[16];
  /**
   * HDR reference white in target color space (sRGB = `[1, 1, 1]`).
   */
  float reference_white[3];
  /**
   * Output scale factor (e.g. `1.0`, `1.5`, `2.0`).
   */
  float scale;
  /**
   * Logical rect of the currently painted output (used to skip off-screen colliders).
   */
  float output_x;
  float output_y;
  float output_width;
  float output_height;
  /**
   * Extra opacity multiplier for this pass (fades, window animations).
   */
  float opacity;
  /**
   * Scissor rects limiting drawing to the repainted region. Null draws unclipped; non-null
   * with a zero count draws nothing.
   */
  const struct FpClipRect *clip;
  uint32_t clip_count;
} FpRenderTarget;

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

/**
 * Returns the default Snow configuration.
 */
struct FpConfig fp_config_default(void);

/**
 * Allocates a new particle engine initialized with `config` (or defaults if null).
 *
 * # Safety
 * `config` must be null or point to a valid `FpConfig`.
 */
struct FpEngine *fp_engine_new(const struct FpConfig *config);

/**
 * Frees an engine created by `fp_engine_new`.
 *
 * # Safety
 * `engine` must be null or a pointer returned by `fp_engine_new` that has not been freed yet.
 */
void fp_engine_destroy(struct FpEngine *engine);

/**
 * Updates live simulation configuration.
 *
 * # Safety
 * `engine` and `config` must be valid non-null pointers.
 */
enum FpStatus fp_engine_set_config(struct FpEngine *engine, const struct FpConfig *config);

/**
 * Steps the simulation by one frame and packs flat GPU vertex/instance slices.
 *
 * # Safety
 * `engine` and `input` must be valid non-null pointers; when `input->collider_count > 0`,
 * `input->colliders` must point to at least `collider_count` valid `FpCollider` structs, and
 * likewise for `input->frozen`.
 */
enum FpStatus fp_engine_step(struct FpEngine *engine, const struct FpFrameInput *input);

/**
 * Returns non-zero while the engine has visible flakes, snowcaps, or pick highlight to render.
 *
 * # Safety
 * `engine` must be null or a valid pointer.
 */
uint8_t fp_engine_is_active(const struct FpEngine *engine);

/**
 * Logical area one collider's snowcap may draw into; empty when it has none to draw.
 * The host has to repaint this area for changes to the snowcap to show up.
 *
 * # Safety
 * `engine` must be null or a valid pointer.
 */
struct FpRect fp_engine_snowcap_rect(const struct FpEngine *engine, uint64_t collider_id);

/**
 * Bursts all accumulated snow into falling flakes.
 *
 * # Safety
 * `engine` must be null or a valid pointer.
 */
enum FpStatus fp_engine_clear_accumulation(struct FpEngine *engine);

/**
 * Bursts accumulated snow off one collider (e.g. immediately after clicking to ignore it).
 *
 * # Safety
 * `engine` must be null or a valid pointer.
 */
enum FpStatus fp_engine_burst_collider(struct FpEngine *engine, uint64_t collider_id);

/**
 * Hit-tests the top-most pickable collider at logical coordinates `(x, y)`.
 *
 * # Safety
 * `engine` must be null or a valid pointer.
 */
struct FpPickResult fp_engine_pick_at(const struct FpEngine *engine, float x, float y);

/**
 * Returns the latest frame telemetry snapshot.
 *
 * # Safety
 * `engine` must be null or a valid pointer.
 */
struct FpStats fp_engine_stats(const struct FpEngine *engine);

/**
 * Creates a zero-copy OpenGL / GLES 3.0 renderer on the current GL context.
 *
 * # Safety
 * A valid OpenGL 3.3+ or OpenGL ES 3.0+ context must be current on this thread.
 */
enum FpStatus fp_gl_renderer_new(FpGlProcAddr get_proc_address,
                                 void *user_data,
                                 struct FpGlRenderer **out_renderer);

/**
 * Releases a GL renderer created by `fp_gl_renderer_new` (owning GL context must be current).
 *
 * # Safety
 * `renderer` must be null or a pointer returned by `fp_gl_renderer_new`, freed on the owning GL context.
 */
void fp_gl_renderer_destroy(struct FpGlRenderer *renderer);

/**
 * Uploads the frame's snowcap geometry once before per-window draws.
 *
 * # Safety
 * `renderer` and `engine` must be valid non-null pointers on the owning GL context.
 */
enum FpStatus fp_gl_upload_frame(struct FpGlRenderer *renderer, const struct FpEngine *engine);

/**
 * Renders the desktop layer (background snow + desktop-plasmoid snowcaps) directly to KWin's FBO.
 *
 * # Safety
 * `renderer`, `engine` and `target` must be valid non-null pointers on the owning GL context.
 */
enum FpStatus fp_gl_render_desktop(struct FpGlRenderer *renderer,
                                   const struct FpEngine *engine,
                                   const struct FpRenderTarget *target);

/**
 * Renders one window or panel's snowcap directly to KWin's FBO.
 *
 * # Safety
 * `renderer`, `engine` and `target` must be valid non-null pointers on the owning GL context.
 */
enum FpStatus fp_gl_render_collider(struct FpGlRenderer *renderer,
                                    const struct FpEngine *engine,
                                    uint64_t collider_id,
                                    const struct FpRenderTarget *target);

/**
 * Renders the foreground layer (screen-bottom snowbank, foreground snow, pick-mode highlight).
 *
 * # Safety
 * `renderer`, `engine` and `target` must be valid non-null pointers on the owning GL context.
 */
enum FpStatus fp_gl_render_foreground(struct FpGlRenderer *renderer,
                                      const struct FpEngine *engine,
                                      const struct FpRenderTarget *target);

#ifdef __cplusplus
}  // extern "C"
#endif  // __cplusplus

#endif  /* FLUCTUS_PARTICLES_H */
