// Verified against 0x8008f840 .. 0x8008f8dc, 0x812c3470 .. 0x812c347c, 0x812c34e0 .. 0x812c34ec, 0x812c3500, 0x8029fef0 .. 0x8029ff8c, 0x83607840 .. 0x836078fc by line on 2026-11-27: 0 deviations fixed
// (notes: the header)
#include "port/rjr_submesh_draw.h"

namespace hr::port {

namespace {
constexpr uint32_t kPrim[10] = {0, 1, 3, 4, 5, 0xa, 0xb, 0xc, 0xd, 0xe};   // g_83e79c60 (I)
constexpr uint32_t kIndex[3] = {0, 1, 2};                                  // g_83e7a994 (I)
}  // namespace

uint32_t rjr_nvn_primitive(uint32_t prim) { return kPrim[prim]; }    // 0x812c3478 (U: prim >= 10)
uint32_t rjr_nvn_index_type(uint32_t fmt) { return kIndex[fmt]; }    // 0x812c34e8 (U: fmt >= 3)

void rjr_draw_elements_instanced(uint64_t cmd, uint32_t prim, uint32_t fmt, const uint64_t address[2], int32_t count,
                                 int32_t base_vertex, int32_t instances, int32_t base_instance) {
    const uint32_t mode = rjr_nvn_primitive(prim);    // 0x8008f87c
    const uint32_t type = rjr_nvn_index_type(fmt);    // 0x8008f888
    const uint64_t addr = address[0];                 // 0x8008f894 f_812c3500(x0, x1): x0
    hook_rjr_nvn_draw_elements_instanced(cmd, mode, type, count, addr, base_vertex, base_instance, instances);
}

int32_t rjr_range_index_count(const CcsMesh& mesh, int32_t first, int32_t count, uint32_t* first_offset) {
    const CcsSubmesh* T = mesh.q00;
    const uint32_t f = T[(int64_t)first].w00;                         // sbfiz x9, x2
    const CcsSubmesh& last = T[(int64_t)(int32_t)(first + count) - 1];   // add w10; sxtw #3; [x10 - 8]
    const int64_t span = (int64_t)((uint64_t)last.w00 - (uint64_t)f) >> (mesh.w28 & 63);   // sub x8; asr
    *first_offset = f;
    return (int32_t)((uint32_t)last.w04 + (uint32_t)span);            // add w4, w24, w25
}

void rjr_mesh_draw(const CcsMesh& mesh, uint64_t cmd, int32_t first, int32_t count, int32_t instances, int32_t base_instance) {
    uint32_t f = 0;
    const int32_t n = rjr_range_index_count(mesh, first, count, &f);
    uint64_t addr[2] = {0, 0};                                         // 0x8029ff44
    hook_ccs_buffer_address(mesh.q10, addr);                           // f_8002a5f0
    addr[0] = addr[0] + f;                                             // 0x8029ff70 (u32 offset, zero-extended)
    rjr_draw_elements_instanced(cmd, mesh.w24, mesh.w28, addr, n, (int32_t)mesh.w30, instances, base_instance);
}

int32_t rjr_mesh_draw_tris(const CcsMesh& mesh, uint64_t cmd, int32_t first, int32_t count, int32_t instances,
                           int32_t base_instance) {
    uint32_t f = 0;
    const int32_t n = rjr_range_index_count(mesh, first, count, &f);
    uint64_t addr[2] = {0, 0};
    hook_ccs_buffer_address(mesh.q10, addr);
    addr[0] = addr[0] + f;
    rjr_draw_elements_instanced(cmd, mesh.w24, mesh.w28, addr, n, (int32_t)mesh.w30, instances, base_instance);
    return rjr_div3(n);                                                // 0x836078d0
}

}  // namespace hr::port
