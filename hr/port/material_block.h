// Verified against 0x8009b7b0 .. 0x8009b89c, 0x814f2c80 .. 0x814f2df0, 0x800a8df0 .. 0x800a8e00, 0x800a9510 .. 0x800a952c, 0x80021a00 by line on 2026-11-27: 0 deviations fixed
//   (hygiene, no behaviour change: ubo_material_copy_write's words * copy products done in uint32 so they wrap as
//   mul w does instead of being signed-overflow UB.) Checked: f_83c62360 / f_83c62370 are libc_memset / libc_memcpy;
//   the converter's size (0xc0000000 + (x0 << 30)) asr 30 & ~3 equals the port's for a w0 result (upper x0 bits zero);
//   the guest's converter scratch is 0x40 bytes (sp+0x20..0x60), the port's 0x80.
// The material block writer (c5, the material's uniform block): one copy of a material's per-copy NVN buffer is
// brought up to date from the material's value store.
//
//   ubo_material_copy_write  0x8009b7b0..0x8009b89c  (copy = w1): spreads the shared dirty mask, maps the copy's
//                                                      buffer, writes its dirty params, clears its mask, flushes
//   ubo_param_dirty_write    0x814f2c80..0x814f2df0  each param whose bit is set in (copy mask | the shading's
//                                                      mask), from the highest bit of each word down, through its
//                                                      converter (param_convert.h) or the plain copy (param_copy_plain.h)
//
// Callers of ubo_material_copy_write: cull_cpu_shapes 0x8009bb80 (bl at 0x800a2728, the copy from the model's +0x14
// low bits), f_800ac5d0 (tail b at 0x800ac6d0, every copy), f_814ff480 (+0x38), f_835b8550 (+0x860).
// ubo_param_dirty_write's only caller is ubo_material_copy_write (0x8009b834).
//
// Fields read (offset, owner):
//   mat+0x00 q   M, the material's shading data                                         file (bfres + archive)
//   mat+0x10..+0x2d the dirty state (param_dirty_spread.h)                               game: model_unit_material_param_set
//   mat+0x40 q   the per-copy buffers, 0x48 bytes each: b+0x01 bit 1 (CPU cached:       engine (model setup)
//                flush), q+0x08 the NVNbuffer
//   mat+0x48 q   the value store: the bfres param data, then the game's writes          file, then game logic
//                (model_unit_material_param_set 0x80513400: the per-actor wind words,
//                f_809856a0 by name; material animations: U, not traced here)
//   mat+0x60 q   non-zero: the material has buffers; also the flush size                engine (model setup)
//   mat+0x68 q   passed to each converter as x3 (the standard ones ignore it)           U
//   M+0x10 q → q X: X+0x20 the param records (0x18 bytes), h X+0x4a their count          file (ResShaderParam table)
//     record +0x00 q the converter (f_814ec300 fills it for type >= 0x1c), +0x10 h the
//     value's offset in the store, +0x12 b the type
//   M+0x60 q     s32 per param: its offset in the block (ldrsw; not checked here)        file (archive reflection)
//   M+0x80 q     the shading's own dirty mask (ORed with every copy's, never cleared     U (who sets it)
//                here)
//   M+0xa4 h     non-zero: write the copy even when its dirty bit (+0x2d) is clear        U
//
// Hooks: nvnBufferMap (f_800a8df0 0x800a8df0 through pfn_nvnBufferMap), nvnBufferFlushMappedRange (f_800a9510
// 0x800a9510 through pfn_nvnBufferFlushMappedRange, gated on b+0x01 bit 1), an unknown converter (param_convert.h).
// f_80021a00 (the tail call at 0x8009b88c) is a bare ret: nothing to port.
//
// What each word of c5 is, and why hr differs (the comparator report, mirror_draw_48 frame 1500):
//   c5 +0x20..+0x34 (ns_tex_mtx1, texsrt, the material's param at store +0x300): param_texsrt_mode0 of the stored
//     (mode, sx, sy, rotate, tx, ty). Billboard_A_01 (Obj_Tree_A_01, HrlField_Tree_A_01): (0, 14.8, 14.8,
//     4.5727625 = 262 deg, 0, 0) gives c003d25e 416a7d39 c16a7d39 c003d25e 417c1f4f c14b2ab7, the game's words
//     (the port, checked); Mt_Billboard (LakeHrl_Tree_B_02) the same with scale 8: bf8e828f. hr's srt_matrix
//     (hr/model.cpp 82..90, called at 112) takes std::sin / std::cos (c003d32d, bf8e836f, the report's hr words) and rounds
//     0.5 s - 0.5 and sy (...) + 1 twice. The inputs are the bfres values on both sides: no game-logic input.
//   c5 +0x35c (p_world_wind_affect_ratio, store +0x160): the bfres value (0) until model_component_calc 0x82dfa8a0
//     writes the actor's ratio through f_809856a0 (model_wind_params.h); the game's 1.0 is ChemicalParam's
//     GlobalWindAffectRatio default. hr keeps the bfres value (hr/model.cpp 92, STOPGAP(world-wind-affect-ratio);
//     hr/scene_inputs.cpp 246 takes it from a capture only under --captured-material; the report's hr 0 says that was off).
#pragma once

#include <cstdint>

#include "port/param_dirty_spread.h"

namespace hr::port {

/// One shader param record (0x18 bytes) of the shading's table
struct MatParamRecord {
    uint64_t q00_convert = 0;   // the converter's guest address, or 0 (param_convert.h)
    uint16_t h10_src = 0;       // the value's offset in the material's store
    uint8_t b12_type = 0;       // the ResShaderParam type (bfres PARAM_TYPE)
};

/// X = [[M+0x10]]
struct MatParamTable {
    const MatParamRecord* q20_records = nullptr;
    uint16_t h4a_count = 0;
};

/// M = [mat+0]
struct MatShading {
    const MatParamTable* const* q10 = nullptr;   // a pointer to X's pointer
    const int32_t* q60_dst = nullptr;            // the block offset of each param
    const uint32_t* q80_mask = nullptr;          // the shading's mask, (count + 31) / 32 words
    uint16_t ha4 = 0;
};

/// One copy's buffer (0x48 bytes in the engine)
struct MatBuffer {
    uint8_t b01 = 0;            // bit 1: the memory is CPU cached (flushed after the write)
    uint64_t q08_nvn = 0;       // the NVNbuffer (opaque to the port)
};

/// The material (0x80 bytes: ModelUnit +0x108 + 0x80 i, or [[ModelUnit+0x110] + 8 i])
struct Material {
    const MatShading* q00 = nullptr;
    MatDirty s10;                         // +0x10..+0x2d
    const MatBuffer* q40_buffers = nullptr;
    uint8_t* q48_values = nullptr;        // written by model_unit_material_param_set (material_param_set.h)
    uint64_t q60 = 0;
    uint64_t q68 = 0;
};

/// HOOK pfn_nvnBufferMap (through f_800a8df0): the CPU address of the buffer's memory
uint8_t* hook_nvn_buffer_map(uint64_t nvn_buffer);

/// HOOK pfn_nvnBufferFlushMappedRange (through f_800a9510, only when b+0x01 bit 1)
void hook_nvn_buffer_flush_mapped_range(uint64_t nvn_buffer, uint64_t offset, uint64_t size);

/// ubo_param_dirty_write 0x814f2c80: the params set in copy_mask | M+0x80 into dst
void ubo_param_dirty_write(const Material& mat, uint8_t* dst, const uint32_t* copy_mask);

/// ubo_material_copy_write 0x8009b7b0
void ubo_material_copy_write(Material& mat, uint32_t copy);

}  // namespace hr::port
