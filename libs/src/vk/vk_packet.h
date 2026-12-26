// The compact typed command records (libs/include/vk/vk_Commands.h's calls as data): a load-time list's packet
// (vk_Commands.cpp, expanded into each caller at vk::CallLists) and a display-list capture's records (vk_dlist.cpp,
// debug.dlist: docs/dlist.md). Per record a PktHdr {CmdKind, payload bytes}, then the payload, 8-byte aligned.
#pragma once

#include <cstdint>
#include <cstring>

#include "nn/gfx/gfx_FixedState.h"
#include "nn/gfx/gfx_Enum.h"
#include "vk_TextureView.h"
#include "vk_program.h"

namespace hsd {

struct PktHdr {
    uint32_t kind;
    uint32_t size;   // payload bytes following this header
};

struct PEvent { uint64_t event; uint32_t pad, value; };   // (event: a vk::EventState's address)
struct PCounter { uint64_t type, addr; };
struct PCond { int mode; uint64_t addr; };
struct PClearBuf { uint64_t dst, size; uint32_t value; };
struct PUpdateUb { uint64_t dst, size; };
struct PCopyBT { uint64_t buf; const vk::Texture* tex; vk::TextureView view; nn::gfx::CopyRegion region; nvn::CopyFlags flags; uint8_t has_view; };
struct PCopyTT { const vk::Texture* src; const vk::Texture* dst; vk::TextureView sv, dv; nn::gfx::CopyRegion sr, dr; nvn::CopyFlags flags; uint8_t has_sv, has_dv; };
struct PClearColor { int index, mask; float rgba[4]; };
struct PClearDS { float depth; int depth_mask, stencil, stencil_mask; };
struct PClearTex { const vk::Texture* tex; vk::TextureView view; nn::gfx::CopyRegion region; uint8_t color[16]; int mask; uint8_t has_view; };
struct PSetRT { int n; const vk::Texture* color[8]; vk::TextureView cview[8]; uint8_t has_cview[8]; const vk::Texture* depth; vk::TextureView dview; uint8_t has_dview; };
struct PViewports { int first, n; };
struct PScissor { int x, y, w, h; };
struct PDepthRange { float near_z, far_z; };
struct PBindProg { vk::Program* prog; uint64_t serial; nn::gfx::ProgramStageBit stages; };   // (prog: held by the list, List::programs; its serial, for the file)
struct PBlendColor { float rgba[4]; };
struct PStencil { int face, which, value; };
struct PPolyOffset { float factor, units, clamp; };
struct PRestart { int enable, index; };
struct PSlice { int first, n; };
struct PBindBuf { int stage, slot; uint64_t addr, size; };
struct PBindHandles { int stage, first, n; uint64_t src; };
struct PPushConst { uint32_t stage, offset, size; };
struct PDrawArrays { nn::gfx::DrawPrimitive prim; int first, count, base_instance, instances; };
struct PDrawElements { nn::gfx::DrawPrimitive prim; int itype, count, base_vertex, base_instance, instances; uint64_t ibuf; };
struct PDrawIndirect { int indexed; nn::gfx::DrawPrimitive prim; int itype, max_draws, stride; uint64_t ibuf, indirect, count_addr; };
struct PDrawMesh { int kind, x, y, z, max_draws, stride; uint64_t indirect, count_addr; };
struct PDispatch { int x, y, z; };

template <class T>
T pkt_get(const uint8_t* p) {
    T v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

}  // namespace hsd
