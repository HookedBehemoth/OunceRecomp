// Verified against 0x80902060, 0x80902624..0x80902750, 0x80902210, 0x809023c0, 0x809014a0, 0x80900500, 0x80900580,
// g_83f8ee5c, g_83f8f01c and f_80a3abe0 by line on 2026-11-27: 1 deviation fixed (this comment: m1 is [M + 0x38 + ...]
// of [G+0x78], not of [G+0x3c0]; the code had none). Differential test: tests/terrain_grid_mesh.
// The terrain's grid meshes (the patch meshes a tera view takes at +0x128): their layout in the shared streams and
// their vertex and index contents.
//
// Who builds them (C, static): terrain_streams_create 0x80902560 (2553 instructions; called by f_809e38d0 from
// terrain_tera_mgr_init 0x809e3350, which stores the object as [G+0x78], G = [g_84c9f1e8]; f_809e38d0 zeroes the
// streams' counters, vertex stream +0x390 and index stream +0xa8, right before) makes 45 grid meshes first (vtable
// 0x84c789a0, 0x38 bytes, stored at M + 8 + 8 i) with the vertex dimensions kTeraGridDims[i] (g_83f8ee5c), each
// placed at the streams' running counters (tera_grid_mesh_init: the loop body 0x80902624..0x80902750). A tera view's
// six meshes are picked from these by f_80a3abe0 (dst = view + 0x128, r = {4, 8, 16, 32, 64}[b[view+0xc]] from
// g_83f8e73c, else 16; f_809e2310 passes +0x1b0 and r = 8; another r writes nothing), all from M = [G+0x78], each
// through the checked cast f_80a3a600: m0 = [M + 0x40 + 8 log2(r/4)] (the (r+1)^2 grid), m1 = [M + 0x38 + 8 log2(r/4)]
// (the (r/2+1)^2 grid), m2 / m3 = the (r+1) x 2 / (r/2+1) x 2 strips, m4 / m5 the 2 x (r+1) / 2 x (r/2+1) strips
// (r = 32: grids 10, 9, 42, 40, 41, 39). The rest of terrain_streams_create (further mesh classes and sets) is not
// ported.
//
// The contents are written on the CPU by the mesh's vfunc +0x48 f_80902210 (tera_grid_mesh_fill): flag bit 31 set, the
// vertices at vertices + 8 base_vertex (f_809023c0 -> f_809014a0 with the divide functor 0x83acb720: per vertex two
// floats, u = x / (w - 1) at +0, v = y / (h - 1) at +4, ucvtf / fdiv), the indices at indices + 2 first_index
// (f_80900500 -> f_80900580: u16 triangle strips over column chunks of 7 when flag bit 0 is set, 0xffff pairs
// between strips). The meshes' vfuncs +0x60 / +0x68 are the field reads +0x30 / +0x34 (f_809022f0 / f_80902300) and
// are read directly here.
#pragma once

#include <cstdint>

namespace hr::port::terrain {

/// One grid mesh (vtable 0x84c789a0; 0x38 bytes)
struct TeraGridMeshObj {
    uint64_t vtable;                    // +0x00 (guest address)
    uint64_t vertex_stream;             // +0x08 (the streams' vertex stream + 0x170)
    uint64_t index_stream;              // +0x10
    uint32_t unk_18;                    // +0x18 (0)
    uint32_t base_vertex;               // +0x1c
    uint32_t vertex_count;              // +0x20 (w h)
    uint32_t first_index;               // +0x24
    uint32_t index_count;               // +0x28
    uint32_t flags;                     // +0x2c (bit 0: strips in chunks of 7; bit 30: placed; bit 31: written)
    uint32_t cells_x;                   // +0x30 (w - 1: vfunc +0x60)
    uint32_t cells_y;                   // +0x34 (h - 1: vfunc +0x68)
};
static_assert(sizeof(TeraGridMeshObj) == 0x38);

/// g_83f8ee5c: the 45 grid meshes' vertex dimensions (w, h)
extern const int32_t kTeraGridDims[45][2];
/// The grid mesh vtable terrain_streams_create installs (0x84c78990 + 0x10)
constexpr uint64_t kTeraGridMeshVtable = 0x84c789a0;

/// f_80902060 (vfunc +0x58; also inline in terrain_streams_create 0x80902684..0x80902720): the index count
uint32_t tera_grid_index_count(uint32_t cells_x, uint32_t cells_y, uint32_t flags);
/// terrain_streams_create 0x80902624..0x80902750 (grid i): the mesh's fields from kTeraGridDims[i] and the streams'
/// counters (vertex_counter: the vertex stream's +0x390, index_counter: the index stream's +0xa8), which it advances
void tera_grid_mesh_init(TeraGridMeshObj* m, uint64_t vtable, uint64_t vertex_stream, uint64_t index_stream,
                         uint32_t grid, uint32_t* vertex_counter, uint32_t* index_counter);

/// f_809014a0 with the divide functor (x0 = {g_84cd9130 + 0x10, 0x83acb720}): per vertex (x, y) of the ranges
/// [x0, x1] x [y0, y1], in chunks of `chunk` (0: the shorter range's length), the floats x / div_u at dst + off_u and
/// y / div_v at dst + off_v, dst advancing by stride
void tera_grid_write_vertices(uint8_t* dst, uint32_t off_u, uint32_t off_v, uint32_t stride, uint32_t div_u,
                              uint32_t div_v, uint32_t x0, uint32_t x1, uint32_t y0, uint32_t y1, uint32_t chunk);
/// f_80900580 (dst, w1..w7, [sp] byte): the u16 strip indices of the ranges [a, b] (chunked by `chunk`, 0: the whole
/// length) x [c, d), `flag` the orientation, `base` the first vertex, `lead` bit 0 the leading-index variant
void tera_strip_indices(uint16_t* dst, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t flag, uint32_t base,
                        uint32_t chunk, uint8_t lead);
/// f_80900500 (vfunc +0x80): the strips over the longer axis of [x0, x1] x [y0, y1]
void tera_grid_indices(const TeraGridMeshObj* m, uint16_t* dst, uint32_t x0, uint32_t x1, uint32_t y0, uint32_t y1,
                       uint32_t base);
/// f_80902210 (vfunc +0x48): writes the mesh's vertices and indices into the streams' mapped memory
void tera_grid_mesh_fill(TeraGridMeshObj* m, uint8_t* vertices, uint16_t* indices);

}  // namespace hr::port::terrain
