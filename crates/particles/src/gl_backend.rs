// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Zero-copy OpenGL / OpenGL ES 3.0 backend (`glow`).
// Borrows KWin's active GL context and bound output FBO — zero offscreen framebuffers, zero
// texture allocations, zero framebuffer copies, and strict RAII GL state restoration.
//
// The GPU data layout (std140 FrameUniforms UBO + flat vertex/instance slices from ParticleEngine)
// is identical to what a future `ash` Vulkan backend will consume once KWin exposes a Vulkan
// compositor render target.

use std::ffi::CStr;
use std::num::NonZeroU32;

use glow::HasContext;

use crate::core::{
    FlakeInstance, FpColliderKind, FpRenderTarget, FpStatus, FrameUniforms, HighlightVertex,
    SnowcapVertex,
};
use crate::shaders::{gl_reflection, gles300, glsl330};
use crate::sim::{ParticleEngine, SnowcapRange};

/// Unit quad corners for instanced snowflake rendering.
const UNIT_QUAD: [[f32; 2]; 6] = [
    [-1.0, -1.0],
    [-1.0, 1.0],
    [1.0, 1.0],
    [-1.0, -1.0],
    [1.0, 1.0],
    [1.0, -1.0],
];

struct GlProgram {
    program: glow::Program,
}

impl GlProgram {
    unsafe fn compile(
        gl: &glow::Context,
        vert_src: &str,
        frag_src: &str,
        ubo_blocks: &[&str],
    ) -> Result<Self, FpStatus> {
        unsafe {
            let vert = compile_stage(gl, glow::VERTEX_SHADER, vert_src)?;
            let frag = match compile_stage(gl, glow::FRAGMENT_SHADER, frag_src) {
                Ok(s) => s,
                Err(err) => {
                    gl.delete_shader(vert);
                    return Err(err);
                }
            };
            let program = gl.create_program().map_err(|_| FpStatus::GlCompileError)?;
            gl.attach_shader(program, vert);
            gl.attach_shader(program, frag);
            gl.link_program(program);
            gl.delete_shader(vert);
            gl.delete_shader(frag);
            if !gl.get_program_link_status(program) {
                gl.delete_program(program);
                return Err(FpStatus::GlCompileError);
            }
            for block in ubo_blocks {
                if let Some(idx) = gl.get_uniform_block_index(program, block) {
                    gl.uniform_block_binding(program, idx, 0);
                }
            }
            Ok(Self { program })
        }
    }

    unsafe fn delete(self, gl: &glow::Context) {
        unsafe {
            gl.delete_program(self.program);
        }
    }
}

unsafe fn compile_stage(
    gl: &glow::Context,
    stage: u32,
    src: &str,
) -> Result<glow::Shader, FpStatus> {
    unsafe {
        let shader = gl
            .create_shader(stage)
            .map_err(|_| FpStatus::GlCompileError)?;
        gl.shader_source(shader, src);
        gl.compile_shader(shader);
        if !gl.get_shader_compile_status(shader) {
            gl.delete_shader(shader);
            return Err(FpStatus::GlCompileError);
        }
        Ok(shader)
    }
}

/// Snapshot of every GL state touched by `GlRenderer`, restored unconditionally on drop.
struct SavedGlState {
    blend_enabled: bool,
    blend_src_rgb: i32,
    blend_dst_rgb: i32,
    blend_src_alpha: i32,
    blend_dst_alpha: i32,
    blend_eq_rgb: i32,
    blend_eq_alpha: i32,
    cull_enabled: bool,
    depth_enabled: bool,
    stencil_enabled: bool,
    scissor_enabled: bool,
    scissor_box: [i32; 4],
    color_mask: [bool; 4],
    program: i32,
    vao: i32,
    array_buf: i32,
    ubo_binding: i32,
    ubo_binding0: i32,
}

impl SavedGlState {
    unsafe fn capture(gl: &glow::Context) -> Self {
        unsafe {
            let blend_enabled = gl.is_enabled(glow::BLEND);
            let blend_src_rgb = gl.get_parameter_i32(glow::BLEND_SRC_RGB);
            let blend_dst_rgb = gl.get_parameter_i32(glow::BLEND_DST_RGB);
            let blend_src_alpha = gl.get_parameter_i32(glow::BLEND_SRC_ALPHA);
            let blend_dst_alpha = gl.get_parameter_i32(glow::BLEND_DST_ALPHA);
            let blend_eq_rgb = gl.get_parameter_i32(glow::BLEND_EQUATION_RGB);
            let blend_eq_alpha = gl.get_parameter_i32(glow::BLEND_EQUATION_ALPHA);
            let cull_enabled = gl.is_enabled(glow::CULL_FACE);
            let depth_enabled = gl.is_enabled(glow::DEPTH_TEST);
            let stencil_enabled = gl.is_enabled(glow::STENCIL_TEST);
            let scissor_enabled = gl.is_enabled(glow::SCISSOR_TEST);
            let mut scissor_box = [0i32; 4];
            gl.get_parameter_i32_slice(glow::SCISSOR_BOX, &mut scissor_box);
            let mut cm = [1i32; 4];
            gl.get_parameter_i32_slice(glow::COLOR_WRITEMASK, &mut cm);
            let color_mask = [cm[0] != 0, cm[1] != 0, cm[2] != 0, cm[3] != 0];
            let program = gl.get_parameter_i32(glow::CURRENT_PROGRAM);
            let vao = gl.get_parameter_i32(glow::VERTEX_ARRAY_BINDING);
            let array_buf = gl.get_parameter_i32(glow::ARRAY_BUFFER_BINDING);
            let ubo_binding = gl.get_parameter_i32(glow::UNIFORM_BUFFER_BINDING);
            let ubo_binding0 = gl.get_parameter_indexed_i32(glow::UNIFORM_BUFFER_BINDING, 0);

            Self {
                blend_enabled,
                blend_src_rgb,
                blend_dst_rgb,
                blend_src_alpha,
                blend_dst_alpha,
                blend_eq_rgb,
                blend_eq_alpha,
                cull_enabled,
                depth_enabled,
                stencil_enabled,
                scissor_enabled,
                scissor_box,
                color_mask,
                program,
                vao,
                array_buf,
                ubo_binding,
                ubo_binding0,
            }
        }
    }

    unsafe fn restore(&self, gl: &glow::Context) {
        unsafe {
            set_cap(gl, glow::BLEND, self.blend_enabled);
            gl.blend_func_separate(
                self.blend_src_rgb as u32,
                self.blend_dst_rgb as u32,
                self.blend_src_alpha as u32,
                self.blend_dst_alpha as u32,
            );
            gl.blend_equation_separate(self.blend_eq_rgb as u32, self.blend_eq_alpha as u32);
            set_cap(gl, glow::CULL_FACE, self.cull_enabled);
            set_cap(gl, glow::DEPTH_TEST, self.depth_enabled);
            set_cap(gl, glow::STENCIL_TEST, self.stencil_enabled);
            set_cap(gl, glow::SCISSOR_TEST, self.scissor_enabled);
            let [x, y, width, height] = self.scissor_box;
            gl.scissor(x, y, width, height);
            gl.color_mask(
                self.color_mask[0],
                self.color_mask[1],
                self.color_mask[2],
                self.color_mask[3],
            );
            gl.use_program(NonZeroU32::new(self.program as u32).map(glow::NativeProgram));
            gl.bind_vertex_array(NonZeroU32::new(self.vao as u32).map(glow::NativeVertexArray));
            gl.bind_buffer(
                glow::ARRAY_BUFFER,
                NonZeroU32::new(self.array_buf as u32).map(glow::NativeBuffer),
            );
            gl.bind_buffer_base(
                glow::UNIFORM_BUFFER,
                0,
                NonZeroU32::new(self.ubo_binding0 as u32).map(glow::NativeBuffer),
            );
            gl.bind_buffer(
                glow::UNIFORM_BUFFER,
                NonZeroU32::new(self.ubo_binding as u32).map(glow::NativeBuffer),
            );
        }
    }
}

struct StateGuard<'a> {
    gl: &'a glow::Context,
    saved: SavedGlState,
}

impl<'a> StateGuard<'a> {
    unsafe fn new(gl: &'a glow::Context) -> Self {
        let saved = unsafe { SavedGlState::capture(gl) };
        unsafe {
            gl.disable(glow::CULL_FACE);
            gl.disable(glow::DEPTH_TEST);
            gl.disable(glow::STENCIL_TEST);
            gl.color_mask(true, true, true, true);
            gl.enable(glow::BLEND);
            gl.blend_equation_separate(glow::FUNC_ADD, glow::FUNC_ADD);
            gl.blend_func_separate(
                glow::ONE,
                glow::ONE_MINUS_SRC_ALPHA,
                glow::ONE,
                glow::ONE_MINUS_SRC_ALPHA,
            );
        }
        Self { gl, saved }
    }
}

impl Drop for StateGuard<'_> {
    fn drop(&mut self) {
        unsafe {
            self.saved.restore(self.gl);
        }
    }
}

unsafe fn set_cap(gl: &glow::Context, cap: u32, on: bool) {
    unsafe {
        if on {
            gl.enable(cap);
        } else {
            gl.disable(cap);
        }
    }
}

/// Persistent streaming vertex/instance buffer that only grows when a frame exceeds its high-water mark.
struct StreamingBuffer {
    handle: glow::Buffer,
    capacity_bytes: usize,
}

impl StreamingBuffer {
    unsafe fn new(gl: &glow::Context, initial_bytes: usize) -> Result<Self, FpStatus> {
        unsafe {
            let handle = gl.create_buffer().map_err(|_| FpStatus::GlError)?;
            gl.bind_buffer(glow::ARRAY_BUFFER, Some(handle));
            gl.buffer_data_size(glow::ARRAY_BUFFER, initial_bytes as i32, glow::STREAM_DRAW);
            Ok(Self {
                handle,
                capacity_bytes: initial_bytes,
            })
        }
    }

    unsafe fn upload(&mut self, gl: &glow::Context, bytes: &[u8]) {
        if bytes.is_empty() {
            return;
        }
        unsafe {
            gl.bind_buffer(glow::ARRAY_BUFFER, Some(self.handle));
            if bytes.len() > self.capacity_bytes {
                self.capacity_bytes = bytes.len().next_power_of_two();
            }
            // Orphan the old storage so the driver never waits for a frame still using it.
            gl.buffer_data_size(
                glow::ARRAY_BUFFER,
                self.capacity_bytes as i32,
                glow::STREAM_DRAW,
            );
            gl.buffer_sub_data_u8_slice(glow::ARRAY_BUFFER, 0, bytes);
        }
    }

    unsafe fn delete(self, gl: &glow::Context) {
        unsafe {
            gl.delete_buffer(self.handle);
        }
    }
}

/// Instanced flakes of one layer.
struct FlakeLayer {
    vao: glow::VertexArray,
    instances: StreamingBuffer,
    count: i32,
}

impl FlakeLayer {
    unsafe fn new(gl: &glow::Context, quad_vbo: glow::Buffer) -> Result<Self, FpStatus> {
        unsafe {
            let instances = StreamingBuffer::new(gl, 2048 * size_of::<FlakeInstance>())?;
            let vao = gl.create_vertex_array().map_err(|_| FpStatus::GlError)?;
            gl.bind_vertex_array(Some(vao));
            // loc 0 = quad corner (per vertex), loc 1..=3 = FlakeInstance (per instance).
            gl.bind_buffer(glow::ARRAY_BUFFER, Some(quad_vbo));
            gl.enable_vertex_attrib_array(0);
            gl.vertex_attrib_pointer_f32(0, 2, glow::FLOAT, false, 8, 0);
            gl.bind_buffer(glow::ARRAY_BUFFER, Some(instances.handle));
            let stride = size_of::<FlakeInstance>() as i32;
            for location in 1..=3 {
                let offset = (location as i32 - 1) * 16;
                gl.enable_vertex_attrib_array(location);
                gl.vertex_attrib_pointer_f32(location, 4, glow::FLOAT, false, stride, offset);
                gl.vertex_attrib_divisor(location, 1);
            }
            Ok(Self {
                vao,
                instances,
                count: 0,
            })
        }
    }

    unsafe fn upload(&mut self, gl: &glow::Context, instances: &[FlakeInstance]) {
        self.count = instances.len() as i32;
        unsafe { self.instances.upload(gl, bytemuck::cast_slice(instances)) };
    }

    unsafe fn delete(self, gl: &glow::Context) {
        unsafe {
            gl.delete_vertex_array(self.vao);
            self.instances.delete(gl);
        }
    }
}

/// Runs `draw` once per clip rect of `target`, or once unclipped when it has none.
unsafe fn draw_clipped(gl: &glow::Context, target: &FpRenderTarget, draw: impl Fn()) {
    unsafe {
        if target.clip.is_null() {
            gl.disable(glow::SCISSOR_TEST);
            draw();
            return;
        }
        gl.enable(glow::SCISSOR_TEST);
        for r in core::slice::from_raw_parts(target.clip, target.clip_count as usize) {
            gl.scissor(r.x, r.y, r.width, r.height);
            draw();
        }
    }
}

/// Zero-copy OpenGL / GLES 3.0 renderer for `ParticleEngine`.
pub struct GlRenderer {
    gl: glow::Context,
    flakes_prog: GlProgram,
    snowcap_prog: GlProgram,
    highlight_prog: GlProgram,
    ubo: glow::Buffer,

    quad_vbo: glow::Buffer,
    background: FlakeLayer,
    foreground: FlakeLayer,
    instances_generation: u64,

    snowcap_vao: glow::VertexArray,
    snowcap_vbo: StreamingBuffer,
    snowcaps_generation: u64,

    highlight_vao: glow::VertexArray,
    highlight_vbo: StreamingBuffer,
}

impl GlRenderer {
    /// Creates the renderer inside the caller's currently active OpenGL / OpenGL ES 3.0 context.
    ///
    /// # Safety
    /// A valid OpenGL 3.3+ or OpenGL ES 3.0+ context must be current on the calling thread.
    pub unsafe fn new<F>(loader: F) -> Result<Self, FpStatus>
    where
        F: FnMut(&CStr) -> *const core::ffi::c_void,
    {
        let gl = unsafe { glow::Context::from_loader_function_cstr(loader) };
        let _guard = unsafe { StateGuard::new(&gl) };

        let version_str = unsafe { gl.get_parameter_string(glow::VERSION) };
        let is_gles = version_str.contains("OpenGL ES");

        let (flakes_v, flakes_f, snow_v, snow_f, hi_v, hi_f) = if is_gles {
            (
                gles300::FLAKES_VERT,
                gles300::FLAKES_FRAG,
                gles300::SNOWCAP_VERT,
                gles300::SNOWCAP_FRAG,
                gles300::HIGHLIGHT_VERT,
                gles300::HIGHLIGHT_FRAG,
            )
        } else {
            (
                glsl330::FLAKES_VERT,
                glsl330::FLAKES_FRAG,
                glsl330::SNOWCAP_VERT,
                glsl330::SNOWCAP_FRAG,
                glsl330::HIGHLIGHT_VERT,
                glsl330::HIGHLIGHT_FRAG,
            )
        };

        let flakes_prog = unsafe {
            GlProgram::compile(&gl, flakes_v, flakes_f, gl_reflection::FLAKES_UBO_BLOCKS)?
        };
        let snowcap_prog = match unsafe {
            GlProgram::compile(&gl, snow_v, snow_f, gl_reflection::SNOWCAP_UBO_BLOCKS)
        } {
            Ok(p) => p,
            Err(err) => {
                unsafe { flakes_prog.delete(&gl) };
                return Err(err);
            }
        };
        let highlight_prog = match unsafe {
            GlProgram::compile(&gl, hi_v, hi_f, gl_reflection::HIGHLIGHT_UBO_BLOCKS)
        } {
            Ok(p) => p,
            Err(err) => {
                unsafe {
                    flakes_prog.delete(&gl);
                    snowcap_prog.delete(&gl);
                }
                return Err(err);
            }
        };

        unsafe {
            let ubo = gl.create_buffer().map_err(|_| FpStatus::GlError)?;
            gl.bind_buffer(glow::UNIFORM_BUFFER, Some(ubo));
            gl.buffer_data_size(
                glow::UNIFORM_BUFFER,
                size_of::<FrameUniforms>() as i32,
                glow::STREAM_DRAW,
            );

            let quad_vbo = gl.create_buffer().map_err(|_| FpStatus::GlError)?;
            gl.bind_buffer(glow::ARRAY_BUFFER, Some(quad_vbo));
            gl.buffer_data_u8_slice(
                glow::ARRAY_BUFFER,
                bytemuck::cast_slice(&UNIT_QUAD),
                glow::STATIC_DRAW,
            );

            let background = FlakeLayer::new(&gl, quad_vbo)?;
            let foreground = FlakeLayer::new(&gl, quad_vbo)?;

            // Snowcap triangle-strip VAO: loc 0 = column, loc 1 = shape.
            let snowcap_vbo = StreamingBuffer::new(&gl, 8192 * size_of::<SnowcapVertex>())?;
            let snowcap_vao = gl.create_vertex_array().map_err(|_| FpStatus::GlError)?;
            gl.bind_vertex_array(Some(snowcap_vao));
            gl.bind_buffer(glow::ARRAY_BUFFER, Some(snowcap_vbo.handle));
            let snow_stride = size_of::<SnowcapVertex>() as i32;
            gl.enable_vertex_attrib_array(0);
            gl.vertex_attrib_pointer_f32(0, 4, glow::FLOAT, false, snow_stride, 0);
            gl.enable_vertex_attrib_array(1);
            gl.vertex_attrib_pointer_f32(1, 2, glow::FLOAT, false, snow_stride, 16);

            // Pick highlight VAO: loc 0 = pos_local, loc 1 = box_params.
            let highlight_vbo = StreamingBuffer::new(&gl, 64 * size_of::<HighlightVertex>())?;
            let highlight_vao = gl.create_vertex_array().map_err(|_| FpStatus::GlError)?;
            gl.bind_vertex_array(Some(highlight_vao));
            gl.bind_buffer(glow::ARRAY_BUFFER, Some(highlight_vbo.handle));
            let hi_stride = size_of::<HighlightVertex>() as i32;
            gl.enable_vertex_attrib_array(0);
            gl.vertex_attrib_pointer_f32(0, 4, glow::FLOAT, false, hi_stride, 0);
            gl.enable_vertex_attrib_array(1);
            gl.vertex_attrib_pointer_f32(1, 4, glow::FLOAT, false, hi_stride, 16);

            drop(_guard);
            Ok(Self {
                gl,
                flakes_prog,
                snowcap_prog,
                highlight_prog,
                ubo,
                quad_vbo,
                background,
                foreground,
                instances_generation: 0,
                snowcap_vao,
                snowcap_vbo,
                snowcaps_generation: 0,
                highlight_vao,
                highlight_vbo,
            })
        }
    }

    /// Uploads whatever geometry changed since the last call. Call it before drawing a frame;
    /// frames without a simulation tick upload nothing.
    ///
    /// # Safety
    /// Must be called on the GL context that created this renderer.
    pub unsafe fn upload_frame(&mut self, engine: &ParticleEngine) {
        let flakes_changed = self.instances_generation != engine.instances_generation;
        let snowcaps_changed = self.snowcaps_generation != engine.snowcaps_generation;
        if !flakes_changed && !snowcaps_changed {
            return;
        }
        let _guard = unsafe { StateGuard::new(&self.gl) };
        if flakes_changed {
            self.instances_generation = engine.instances_generation;
            unsafe {
                self.background
                    .upload(&self.gl, &engine.background_instances);
                self.foreground
                    .upload(&self.gl, &engine.foreground_instances);
            }
        }
        if snowcaps_changed {
            self.snowcaps_generation = engine.snowcaps_generation;
            unsafe {
                self.snowcap_vbo
                    .upload(&self.gl, bytemuck::cast_slice(&engine.snowcap_vertices));
            }
        }
    }

    unsafe fn bind_uniforms(
        &self,
        engine: &ParticleEngine,
        target: &FpRenderTarget,
        apply_plasmoid_mask: bool,
    ) {
        let cursor = engine.cursor_pos();
        let mask_count = if apply_plasmoid_mask {
            engine.plasmoid_mask_count
        } else {
            0
        };
        let uniforms = FrameUniforms {
            projection: target.projection,
            reference_white_time: [
                target.reference_white[0],
                target.reference_white[1],
                target.reference_white[2],
                engine.time_seconds(),
            ],
            cursor_scale_opacity: [
                cursor[0],
                cursor[1],
                target.scale,
                engine.config().opacity * target.opacity,
            ],
            mask_meta: [mask_count as f32, engine.lag_seconds(), 0.0, 0.0],
            mask_rects: engine.plasmoid_mask_rects,
            mask_radii: engine.plasmoid_mask_radii,
        };
        unsafe {
            self.gl.bind_buffer(glow::UNIFORM_BUFFER, Some(self.ubo));
            self.gl.buffer_sub_data_u8_slice(
                glow::UNIFORM_BUFFER,
                0,
                bytemuck::bytes_of(&uniforms),
            );
            self.gl
                .bind_buffer_base(glow::UNIFORM_BUFFER, 0, Some(self.ubo));
        }
    }

    unsafe fn draw_flakes(&self, layer: &FlakeLayer, target: &FpRenderTarget) {
        if layer.count == 0 {
            return;
        }
        unsafe {
            self.gl.use_program(Some(self.flakes_prog.program));
            self.gl.bind_vertex_array(Some(layer.vao));
            draw_clipped(&self.gl, target, || {
                self.gl
                    .draw_arrays_instanced(glow::TRIANGLES, 0, 6, layer.count);
            });
        }
    }

    /// Draws every uploaded snowcap on this output that matches `wanted`.
    unsafe fn draw_snowcaps(
        &self,
        engine: &ParticleEngine,
        target: &FpRenderTarget,
        wanted: impl Fn(&SnowcapRange) -> bool,
    ) {
        if self.snowcaps_generation != engine.snowcaps_generation {
            return;
        }
        unsafe {
            self.gl.use_program(Some(self.snowcap_prog.program));
            self.gl.bind_vertex_array(Some(self.snowcap_vao));
            for range in &engine.snowcap_ranges {
                if wanted(range) {
                    draw_clipped(&self.gl, target, || {
                        self.gl.draw_arrays(
                            glow::TRIANGLE_STRIP,
                            range.start as i32,
                            range.count as i32,
                        );
                    });
                }
            }
        }
    }

    /// Draws the desktop layer (right after `DesktopView` paints): background snow behind open
    /// windows, snowcaps on desktop plasmoids and normally the screen-bottom snowbank.
    ///
    /// # Safety
    /// Must be called with the host's output FBO bound on the owning GL context.
    pub unsafe fn render_desktop_layer(
        &mut self,
        engine: &ParticleEngine,
        target: &FpRenderTarget,
    ) {
        let bottom_here = engine.config().screen_bottom_in_front == 0;
        let wanted = |r: &SnowcapRange| match r.kind {
            FpColliderKind::Plasmoid => true,
            FpColliderKind::ScreenBottom => bottom_here,
            _ => false,
        };
        if self.background.count == 0 && !engine.snowcap_ranges.iter().any(wanted) {
            return;
        }

        let _guard = unsafe { StateGuard::new(&self.gl) };
        unsafe {
            self.bind_uniforms(engine, target, true);
            self.draw_flakes(&self.background, target);
            self.draw_snowcaps(engine, target, wanted);
        }
    }

    /// Draws one window or panel's snowcap right after that window paints in KWin's z-order.
    ///
    /// # Safety
    /// Must be called with the host's output FBO bound on the owning GL context.
    pub unsafe fn render_collider(
        &mut self,
        engine: &ParticleEngine,
        collider_id: u64,
        target: &FpRenderTarget,
    ) {
        let wanted = |r: &SnowcapRange| r.collider_id == collider_id;
        if !engine.snowcap_ranges.iter().any(wanted) {
            return;
        }
        let _guard = unsafe { StateGuard::new(&self.gl) };
        unsafe {
            self.bind_uniforms(engine, target, false);
            self.draw_snowcaps(engine, target, wanted);
        }
    }

    /// Draws the foreground layer at the end of the screen pass: screen-bottom snowbank (if
    /// it belongs in front of windows), foreground flakes, and the click-to-ignore outline.
    ///
    /// # Safety
    /// Must be called with the host's output FBO bound on the owning GL context.
    pub unsafe fn render_foreground_layer(
        &mut self,
        engine: &ParticleEngine,
        target: &FpRenderTarget,
    ) {
        let bottom_here = engine.config().screen_bottom_in_front != 0;
        let wanted = |r: &SnowcapRange| bottom_here && r.kind == FpColliderKind::ScreenBottom;
        let has_highlight = !engine.highlight_vertices.is_empty();
        if self.foreground.count == 0 && !engine.snowcap_ranges.iter().any(wanted) && !has_highlight
        {
            return;
        }

        let _guard = unsafe { StateGuard::new(&self.gl) };
        unsafe {
            self.bind_uniforms(engine, target, false);
            self.draw_snowcaps(engine, target, wanted);
            self.draw_flakes(&self.foreground, target);

            if has_highlight {
                self.highlight_vbo
                    .upload(&self.gl, bytemuck::cast_slice(&engine.highlight_vertices));
                self.gl.use_program(Some(self.highlight_prog.program));
                self.gl.bind_vertex_array(Some(self.highlight_vao));
                draw_clipped(&self.gl, target, || {
                    self.gl
                        .draw_arrays(glow::TRIANGLES, 0, engine.highlight_vertices.len() as i32);
                });
            }
        }
    }

    /// Releases all GL objects owned by this renderer.
    ///
    /// # Safety
    /// Must be called on the GL context that created this renderer.
    pub unsafe fn destroy(self) {
        unsafe {
            self.flakes_prog.delete(&self.gl);
            self.snowcap_prog.delete(&self.gl);
            self.highlight_prog.delete(&self.gl);
            self.gl.delete_buffer(self.ubo);
            self.gl.delete_buffer(self.quad_vbo);
            self.background.delete(&self.gl);
            self.foreground.delete(&self.gl);
            self.gl.delete_vertex_array(self.snowcap_vao);
            self.snowcap_vbo.delete(&self.gl);
            self.gl.delete_vertex_array(self.highlight_vao);
            self.highlight_vbo.delete(&self.gl);
        }
    }
}
