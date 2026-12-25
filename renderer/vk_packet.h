// The compact typed command records (renderer/api/gpu_cmd_api.h's calls as data): a load-time list's packet
// (vk_cmd_api.cpp, expanded into each caller at gpu_list_call) and a display-list capture's records (vk_dlist.cpp,
// debug.dlist: docs/dlist.md). Per record a PktHdr {CmdKind, payload bytes}, then the payload, 8-byte aligned.
#pragma once

#include <cstdint>
#include <cstring>

#include "nn/gfx/gfx_FixedState.h"
#include "rx_nvn.h"
#include "vk_program.h"

namespace hsd {

struct PktHdr {
    uint32_t kind;
    uint32_t size;   // payload bytes following this header
};

struct PEvent { uint64_t event; uint32_t pad, value; };   // (event: a gpu_event's address)
struct PCounter { uint64_t type, addr; };
struct PCond { int mode; uint64_t addr; };
struct PCopyBB { uint64_t src, dst, size; };
struct PClearBuf { uint64_t dst, size; uint32_t value; };
struct PUpdateUb { uint64_t dst, size; };
struct PCopyBT { uint64_t buf; const nvn_tex* tex; nvn_view view; NVNcopyRegion region; int flags; uint8_t has_view; };
struct PCopyTT { const nvn_tex* src; const nvn_tex* dst; nvn_view sv, dv; NVNcopyRegion sr, dr; int flags; uint8_t has_sv, has_dv; };
struct PClearColor { int index, mask; float rgba[4]; };
struct PClearDS { float depth; int depth_mask, stencil, stencil_mask; };
struct PClearTex { const nvn_tex* tex; nvn_view view; NVNcopyRegion region; uint8_t color[16]; int mask, is_uint; uint8_t has_view; };
struct PSetRT { int n; const nvn_tex* color[8]; nvn_view cview[8]; uint8_t has_cview[8]; const nvn_tex* depth; nvn_view dview; uint8_t has_dview; };
struct PViewports { int first, n; };
struct PScissor { int x, y, w, h; };
struct PDepthRange { float near_z, far_z; };
struct PBindProg { vk::Program* prog; uint64_t serial; int stages; };   // (prog: held by the list, List::programs; its serial, for the file)
struct PBlendColor { float rgba[4]; };
struct PStencil { int face, which, value; };
struct PPolyOffset { float factor, units, clamp; };
struct PRestart { int enable, index; };
struct PSlice { int first, n; };
struct PBindBuf { int stage, slot; uint64_t addr, size; };
struct PBindBufsDef { int ssbo, stage, first, n; uint64_t src; };
struct PBindHandles { int stage, first, n; uint64_t src; };
struct PPushConst { uint32_t stage, offset, size; };
struct PDrawArrays { int prim, first, count, base_instance, instances; };
struct PDrawElements { int prim, itype, count, base_vertex, base_instance, instances; uint64_t ibuf; };
struct PDrawIndirect { int indexed, prim, itype, max_draws, stride; uint64_t ibuf, indirect, count_addr; };
struct PDrawMesh { int kind, x, y, z, max_draws, stride; uint64_t indirect, count_addr; };
struct PDispatch { int x, y, z; };

template <class T>
T pkt_get(const uint8_t* p) {
    T v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

}  // namespace hsd
