// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Flat, panic-safe C ABI for plugging `particles` into KWin C++ (or any C-compatible host).
// `cbindgen` emits `include/particles.h` from this file and `src/core.rs`.

use core::ffi::{c_char, c_void};
use std::panic::{AssertUnwindSafe, catch_unwind};

#[cfg(feature = "gl")]
use crate::core::FpRenderTarget;
use crate::core::{FpCollider, FpConfig, FpFrameInput, FpPickResult, FpRect, FpStats, FpStatus};
use crate::sim::ParticleEngine;

#[cfg(feature = "gl")]
use crate::gl_backend::GlRenderer;

/// Turns a Rust panic into `FpStatus::Internal`: unwinding across `extern "C"` would abort KWin.
fn guarded(f: impl FnOnce() -> FpStatus) -> FpStatus {
    catch_unwind(AssertUnwindSafe(f)).unwrap_or(FpStatus::Internal)
}

/// Opaque handle to the particle simulation engine.
#[repr(C)]
pub struct FpEngine {
    _private: [u8; 0],
}

/// Opaque handle to the zero-copy OpenGL / OpenGL ES renderer.
#[repr(C)]
pub struct FpGlRenderer {
    _private: [u8; 0],
}

/// Host callback resolving OpenGL function pointers by null-terminated symbol name.
pub type FpGlProcAddr =
    Option<unsafe extern "C" fn(name: *const c_char, user_data: *mut c_void) -> *const c_void>;

/// Returns the default Snow configuration.
#[unsafe(no_mangle)]
pub extern "C" fn fp_config_default() -> FpConfig {
    FpConfig::default()
}

/// Allocates a new particle engine initialized with `config` (or defaults if null).
///
/// # Safety
/// `config` must be null or point to a valid `FpConfig`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fp_engine_new(config: *const FpConfig) -> *mut FpEngine {
    let cfg = if config.is_null() {
        FpConfig::default()
    } else {
        unsafe { *config }
    };
    match catch_unwind(AssertUnwindSafe(|| Box::new(ParticleEngine::new(cfg)))) {
        Ok(boxed) => Box::into_raw(boxed).cast::<FpEngine>(),
        Err(_) => core::ptr::null_mut(),
    }
}

/// Frees an engine created by `fp_engine_new`.
///
/// # Safety
/// `engine` must be null or a pointer returned by `fp_engine_new` that has not been freed yet.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fp_engine_destroy(engine: *mut FpEngine) {
    if engine.is_null() {
        return;
    }
    let _ = catch_unwind(AssertUnwindSafe(|| unsafe {
        drop(Box::from_raw(engine.cast::<ParticleEngine>()));
    }));
}

/// Updates live simulation configuration.
///
/// # Safety
/// `engine` and `config` must be valid non-null pointers.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fp_engine_set_config(
    engine: *mut FpEngine,
    config: *const FpConfig,
) -> FpStatus {
    if engine.is_null() || config.is_null() {
        return FpStatus::InvalidArg;
    }
    guarded(|| unsafe {
        (*engine.cast::<ParticleEngine>()).set_config(*config);
        FpStatus::Ok
    })
}

/// Steps the simulation by one frame and packs flat GPU vertex/instance slices.
///
/// # Safety
/// `engine` and `input` must be valid non-null pointers; when `input->collider_count > 0`,
/// `input->colliders` must point to at least `collider_count` valid `FpCollider` structs, and
/// likewise for `input->frozen`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fp_engine_step(
    engine: *mut FpEngine,
    input: *const FpFrameInput,
) -> FpStatus {
    if engine.is_null() || input.is_null() {
        return FpStatus::InvalidArg;
    }
    guarded(|| unsafe {
        let inp = *input;
        let colliders: &[FpCollider] = if inp.collider_count == 0 {
            &[]
        } else if inp.colliders.is_null() {
            return FpStatus::InvalidArg;
        } else {
            core::slice::from_raw_parts(inp.colliders, inp.collider_count as usize)
        };
        let frozen: &[FpRect] = if inp.frozen_count == 0 || inp.frozen.is_null() {
            &[]
        } else {
            core::slice::from_raw_parts(inp.frozen, inp.frozen_count as usize)
        };
        (*engine.cast::<ParticleEngine>()).step(&inp, colliders, frozen);
        FpStatus::Ok
    })
}

/// Returns non-zero while the engine has visible flakes, snowcaps, or pick highlight to render.
///
/// # Safety
/// `engine` must be null or a valid pointer.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fp_engine_is_active(engine: *const FpEngine) -> u8 {
    if engine.is_null() {
        return 0;
    }
    catch_unwind(AssertUnwindSafe(|| unsafe {
        u8::from((*engine.cast::<ParticleEngine>()).is_visually_active())
    }))
    .unwrap_or(0)
}

/// Logical area one collider's snowcap may draw into; empty when it has none to draw.
/// The host has to repaint this area for changes to the snowcap to show up.
///
/// # Safety
/// `engine` must be null or a valid pointer.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fp_engine_snowcap_rect(
    engine: *const FpEngine,
    collider_id: u64,
) -> FpRect {
    if engine.is_null() {
        return FpRect::default();
    }
    catch_unwind(AssertUnwindSafe(|| unsafe {
        (*engine.cast::<ParticleEngine>())
            .snowcap_bounds(collider_id)
            .map(|[x, y, width, height]| FpRect {
                x,
                y,
                width,
                height,
            })
            .unwrap_or_default()
    }))
    .unwrap_or_default()
}

/// Bursts all accumulated snow into falling flakes.
///
/// # Safety
/// `engine` must be null or a valid pointer.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fp_engine_clear_accumulation(engine: *mut FpEngine) -> FpStatus {
    if engine.is_null() {
        return FpStatus::InvalidArg;
    }
    guarded(|| unsafe {
        (*engine.cast::<ParticleEngine>()).clear_accumulation();
        FpStatus::Ok
    })
}

/// Bursts accumulated snow off one collider (e.g. immediately after clicking to ignore it).
///
/// # Safety
/// `engine` must be null or a valid pointer.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fp_engine_burst_collider(
    engine: *mut FpEngine,
    collider_id: u64,
) -> FpStatus {
    if engine.is_null() {
        return FpStatus::InvalidArg;
    }
    guarded(|| unsafe {
        (*engine.cast::<ParticleEngine>()).burst_collider(collider_id);
        FpStatus::Ok
    })
}

/// Hit-tests the top-most pickable collider at logical coordinates `(x, y)`.
///
/// # Safety
/// `engine` must be null or a valid pointer.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fp_engine_pick_at(
    engine: *const FpEngine,
    x: f32,
    y: f32,
) -> FpPickResult {
    if engine.is_null() {
        return FpPickResult::default();
    }
    catch_unwind(AssertUnwindSafe(|| unsafe {
        (*engine.cast::<ParticleEngine>()).pick_at(x, y)
    }))
    .unwrap_or_default()
}

/// Returns the latest frame telemetry snapshot.
///
/// # Safety
/// `engine` must be null or a valid pointer.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fp_engine_stats(engine: *const FpEngine) -> FpStats {
    if engine.is_null() {
        return FpStats::default();
    }
    catch_unwind(AssertUnwindSafe(|| unsafe {
        (*engine.cast::<ParticleEngine>()).stats
    }))
    .unwrap_or_default()
}

/// Creates a zero-copy OpenGL / GLES 3.0 renderer on the current GL context.
///
/// # Safety
/// A valid OpenGL 3.3+ or OpenGL ES 3.0+ context must be current on this thread.
#[cfg(feature = "gl")]
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fp_gl_renderer_new(
    get_proc_address: FpGlProcAddr,
    user_data: *mut c_void,
    out_renderer: *mut *mut FpGlRenderer,
) -> FpStatus {
    if out_renderer.is_null() {
        return FpStatus::InvalidArg;
    }
    let Some(loader) = get_proc_address else {
        return FpStatus::InvalidArg;
    };
    guarded(|| unsafe {
        match GlRenderer::new(|name| loader(name.as_ptr(), user_data)) {
            Ok(renderer) => {
                *out_renderer = Box::into_raw(Box::new(renderer)).cast::<FpGlRenderer>();
                FpStatus::Ok
            }
            Err(status) => {
                *out_renderer = core::ptr::null_mut();
                status
            }
        }
    })
}

/// Releases a GL renderer created by `fp_gl_renderer_new` (owning GL context must be current).
///
/// # Safety
/// `renderer` must be null or a pointer returned by `fp_gl_renderer_new`, freed on the owning GL context.
#[cfg(feature = "gl")]
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fp_gl_renderer_destroy(renderer: *mut FpGlRenderer) {
    if renderer.is_null() {
        return;
    }
    let _ = catch_unwind(AssertUnwindSafe(|| unsafe {
        let boxed = Box::from_raw(renderer.cast::<GlRenderer>());
        boxed.destroy();
    }));
}

/// Uploads the frame's snowcap geometry once before per-window draws.
///
/// # Safety
/// `renderer` and `engine` must be valid non-null pointers on the owning GL context.
#[cfg(feature = "gl")]
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fp_gl_upload_frame(
    renderer: *mut FpGlRenderer,
    engine: *const FpEngine,
) -> FpStatus {
    if renderer.is_null() || engine.is_null() {
        return FpStatus::InvalidArg;
    }
    guarded(|| unsafe {
        (*renderer.cast::<GlRenderer>()).upload_frame(&*engine.cast::<ParticleEngine>());
        FpStatus::Ok
    })
}

/// Renders the desktop layer (background snow + desktop-plasmoid snowcaps) directly to KWin's FBO.
///
/// # Safety
/// `renderer`, `engine` and `target` must be valid non-null pointers on the owning GL context.
#[cfg(feature = "gl")]
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fp_gl_render_desktop(
    renderer: *mut FpGlRenderer,
    engine: *const FpEngine,
    target: *const FpRenderTarget,
) -> FpStatus {
    if renderer.is_null() || engine.is_null() || target.is_null() {
        return FpStatus::InvalidArg;
    }
    guarded(|| unsafe {
        (*renderer.cast::<GlRenderer>())
            .render_desktop_layer(&*engine.cast::<ParticleEngine>(), &*target);
        FpStatus::Ok
    })
}

/// Renders one window or panel's snowcap directly to KWin's FBO.
///
/// # Safety
/// `renderer`, `engine` and `target` must be valid non-null pointers on the owning GL context.
#[cfg(feature = "gl")]
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fp_gl_render_collider(
    renderer: *mut FpGlRenderer,
    engine: *const FpEngine,
    collider_id: u64,
    target: *const FpRenderTarget,
) -> FpStatus {
    if renderer.is_null() || engine.is_null() || target.is_null() {
        return FpStatus::InvalidArg;
    }
    guarded(|| unsafe {
        (*renderer.cast::<GlRenderer>()).render_collider(
            &*engine.cast::<ParticleEngine>(),
            collider_id,
            &*target,
        );
        FpStatus::Ok
    })
}

/// Renders the foreground layer (screen-bottom snowbank, foreground snow, pick-mode highlight).
///
/// # Safety
/// `renderer`, `engine` and `target` must be valid non-null pointers on the owning GL context.
#[cfg(feature = "gl")]
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fp_gl_render_foreground(
    renderer: *mut FpGlRenderer,
    engine: *const FpEngine,
    target: *const FpRenderTarget,
) -> FpStatus {
    if renderer.is_null() || engine.is_null() || target.is_null() {
        return FpStatus::InvalidArg;
    }
    guarded(|| unsafe {
        (*renderer.cast::<GlRenderer>())
            .render_foreground_layer(&*engine.cast::<ParticleEngine>(), &*target);
        FpStatus::Ok
    })
}
