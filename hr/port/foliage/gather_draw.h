// The foliage gather drawer class (vtable 0x84b424b0; draw_shape 0x8008f8e0 reaches it through draw_delegate_gate_slot58's
// gate): its +0x20 slot foliage_gather_gate 0x82c03980 and its +0x58 slot mesh_drawer_gather_a 0x82c039c0. Whole
// functions. Every object is read on guest memory (GuestMemory, render/env_cube_capture.h); the draw context is the
// recorder's (DrawContext; its +0x64, the cascade, given apart: StateBindContext::cascade).
//
// foliage_gather_gate (this) (C, `re asm 0x82c03980 14`): F = [g_84e42540]: b[F+0x31] bit 1 set and b[F+0x2b1] bit 0
// clear: b[[[this+0x18]+0x338]+0xc10] & 1, else 0.
//
// mesh_drawer_gather_a (this, record, w2) (C, `re fn mesh_drawer_gather_a`): U = [this+0x18], O = [U+0x338], P = [U+0x340],
// F = [g_84e42540]:
//   b[F+0x31] bit 1 clear: nothing; the record r = w2 below w[U+0x298], else 0;
//   the pass byte 8 or 1 with the cascade 0 / 1 / 2: the slot s = 1 / 2 / 3 (a shadow pass), else s = 0 (any pass);
//   b[O+0xc10] != 1: nothing; a shadow pass with b[this+0xc] bit 2 clear: nothing;
//   T = (pass 0) & w[this+0xa0]; T == 1 and C = [g_84e9fcb8] with w[C+8] & 3 == 0: the tiled cache action 1, the tile size
//     (w[C+8] bit 2 set: h[C+0x14], h[C+0x16]; else w[this+0xa8], w[this+0xac]);
//   f_801a7a60 (job, record); f_801a5d00 (job, record, [this+0x20]); f_801a4dd0 (job, record, 9, [[U+0x2a0] + 0x498 r +
//     0x488] + 0x88 (s below w[.. + 0x480], else 0), 0);
//   pass 0 or 0xa: mesh_bind_name4 (job, record, 4, O+0x2d8, 0), mesh_bind_name5 (job, record, 5, O+0xc40, 0),
//     f_801a4dd0 (job, record, 0xb, [F+0x120]+0x470, 0);
//   the entry index i = w[P+0x198] below w[P+0x1a0], else 0; G = [F+0x2b0]: its bits 16 / 14 / 15 with this+8 (the kind),
//     the pass byte and the cascade decide the call of the entry E = [P+0x1a8] + 0x90 i's vfunc +0x10 (E, job, 0) (below);
//   mesh_bind_name4 (job, record, 7, P+0x188, 0); i again; b[[this+0x20]+8] bit 0 set: DrawMeshTasksIndirect (cmd,
//     [E+0x80] + h[E+0x48] (b[E+0x4a] >> 4) align_up(w[E+0x40], a)) with E = [P+0x1a8] + 0x90 i and the alignments a, b
//     from E's vfunc +0x28 (f_ssb_alignment_get: w[E+0x88] both);
//   ctx+0x50 += w[P+0x1b0]; T == 1 and w[C+8] & 3 == 0: the tiled cache action 2.
#pragma once

#include <cstdint>

#include "port/render/draw_shape.h"
#include "port/render/env_cube_capture.h"
#include "port/render/job_record_types.h"

namespace hr::port::foliage {

struct GatherDrawHooks {
    virtual void set_tiled_cache_action(uint64_t cmd, uint32_t action) = 0;
    virtual void set_tiled_cache_tile_size(uint64_t cmd, uint32_t w, uint32_t h) = 0;
    /// f_801a7a60 (job, record)
    virtual void bind_7a60(uint64_t job, const render::DrawShapeRecord& r) = 0;
    /// f_801a5d00 (job, record, x2)
    virtual void bind_5d00(uint64_t job, const render::DrawShapeRecord& r, uint64_t x2) = 0;
    /// f_801a4dd0 / mesh_bind_name4 (0x801a2d70) / mesh_bind_name5 (0x801a6a40) (job, record, name, x3, 0)
    virtual void bind(uint64_t fn, uint64_t job, const render::DrawShapeRecord& r, uint32_t name, uint64_t x3) = 0;
    /// E's vfunc +0x28 (E) -> w0 (not f_ssb_alignment_get)
    virtual uint32_t entry_vfunc28(uint64_t fn, uint64_t e) = 0;
    /// E's vfunc +0x10 (E, job, 0)
    virtual void entry_vfunc10(uint64_t fn, uint64_t e, uint64_t job) = 0;
    virtual void draw_mesh_tasks_indirect(uint64_t cmd, uint64_t address) = 0;

protected:
    ~GatherDrawHooks() = default;
};

/// foliage_gather_gate 0x82c03980 (this): bit 0 of w0
uint32_t foliage_gather_gate(render::GuestMemory& m, uint64_t self);

/// mesh_drawer_gather_a 0x82c039c0 (this, &record, w2); job: [ctx+0x28] (guest, the hooks' x0), cmd: [job+0xd8];
/// cascade: b ctx+0x64. Writes ctx.triangle_count (+0x50).
void mesh_drawer_gather_a(render::GuestMemory& m, uint64_t self, const render::DrawShapeRecord& r, render::DrawContext& ctx, uint8_t cascade,
                          uint32_t w2, uint64_t job, uint64_t cmd, GatherDrawHooks& h);

}  // namespace hr::port::foliage
