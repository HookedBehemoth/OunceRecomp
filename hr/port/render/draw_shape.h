// draw_shape 0x8008f8e0 (SI, ctx, w2, w3): the item drawer [[SI]+0x58] of shapes that draw through a delegate (the
// terrain's and other systems' shapes). Whole function. The item SI and every object behind its delegate are read on
// guest memory (GuestMemory, render/env_cube_capture.h); the draw context is the recorder's (DrawContext).
//
// Order (C, `re asm 0x8008f8e0 200`):
//   the geometry mode b[[SI+0x68]+0x69e] against ctx+0x3b: different: ctx+0x3b = it, the command
//     nvnCommandBufferSetGeometryPrimitive-like [g_84d67d90](cmd [[ctx+0x28]+0xd8], mode), and when it is 1 or ctx+0x5c
//     bit 14 is set, bit 14 = (mode == 1);
//   draw_material_bind (ctx, SI, 0): bit 0 clear: nothing more;
//   the record (sp): {ctx, SI, [SI+0x68] + 0x40 · slot + 0x18 (slot: sb ctx+0x62, or sb[SI + 0x2c + b ctx+0x39] when it is
//     0xff), w2, w3};
//   the delegate D = [SI+0x88]: its invoke [[D+8]]:
//     [g_84cd9190]: object [D+0x10] (0: nothing), function [D+0x18], adjust [D+0x20] (bit 0 virtual; none of both:
//       nothing), this = object + (adjust >> 1), virtual: the function [[this] + function]; when the function is
//       f_83ac90d0 the gate (G = [g_84eb0cf8]: k = sb[[G+0x68]+0x158 + 2 · (b ctx+0x38 below w[[G+0x68]+0x150], else 0)],
//       k != -1, w[G+0xaa8] bits 2, 3 set, w[G+0x200] == 0, T = [this+0x18]: w[T] bits 2, 3 set, b[[T+0x1e30] + 0xf8 ·
//       (k below w[T+0x1e28], else 0) + 0xc6] == 1) then [[this]+0x30](this, k, &record); else the function (this,
//       &record);
//     f_82c015e0: the same member resolution; when the function is f_82c01120 the gate (w[this+0xc] bits 0, 1 set;
//       [[this]+0x20] (this) bit 0 unless it is [g_84ca3020]; F = [g_84e42540]: b[F+0x141] bit 0 clear, b[F+0x2b0] bit 1
//       clear, w[[F+0xf0]+0x338] + 8] bit 1 set; U = [this+0x18], i = b ctx+0x38: w[U+0x288] > i (signed), e = [U+0x290]
//       + 0xc · i: b[e+8] == 1, w[e+4] >= 0, [SI+0x68] == [[this+0x20]+0x50]) then [[this]+0x58](this, &record); else
//       the function (this, &record);
//     another invoke: invoke (D+8, &record).
#pragma once

#include <cstdint>

#include "port/render/env_cube_capture.h"
#include "port/render/job_record_types.h"

namespace hr::port::render {

/// The record the delegate gets (sp, 0x20 bytes)
struct DrawShapeRecord {
    const DrawContext* ctx = nullptr;   // +0x00
    uint64_t item = 0;                  // +0x08: SI (guest)
    uint64_t slot = 0;                  // +0x10: [SI+0x68] + 0x40 · slot + 0x18 (guest)
    uint32_t w2 = 0, w3 = 0;            // +0x18, +0x1c: the caller's w2, w3 (the LOD and the draw flags)
};

struct DrawShapeHooks {
    /// [g_84d67d90](cmd, mode): the command buffer's geometry mode
    virtual void set_geometry_mode(uint64_t cmd, uint8_t mode) = 0;
    /// draw_material_bind 0x8008fc00 (ctx, SI, 0)
    virtual uint32_t material_bind(DrawContext& ctx, uint64_t item) = 0;
    /// [[this]+0x30](this, k, &record) (f_83ac90d0's class)
    virtual void call_slot30(uint64_t fn, uint64_t self, int32_t k, const DrawShapeRecord& r) = 0;
    /// [[this]+0x20](this) -> bit 0 (f_82c01120's class gate)
    virtual uint32_t call_gate20(uint64_t fn, uint64_t self) = 0;
    /// [[this]+0x58](this, &record) (f_82c01120's class; x2 holds w[e+4])
    virtual void call_slot58(uint64_t fn, uint64_t self, const DrawShapeRecord& r, uint32_t w2) = 0;   // (x2 = w[e+4])
    /// the delegate's member function (this, &record)
    virtual void call_member(uint64_t fn, uint64_t self, const DrawShapeRecord& r) = 0;
    /// the delegate's invoke (D+8, &record)
    virtual void call_invoke(uint64_t fn, uint64_t delegate8, const DrawShapeRecord& r) = 0;

protected:
    ~DrawShapeHooks() = default;
};

/// draw_shape 0x8008f8e0 (SI, ctx, w2, w3); cmd: [[ctx+0x28]+0xd8] (the job's command buffer)
void draw_shape(GuestMemory& m, uint64_t item, DrawContext& ctx, uint64_t cmd, uint32_t w2, uint32_t w3, DrawShapeHooks& h);

}  // namespace hr::port::render
