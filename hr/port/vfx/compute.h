// UNVERIFIED. vfx_compute_pass 0x80664620 (130 instructions, whole) and vfx_compute_2x1 0x81260fc0 (215, whole), with
// their leaves inlined: f_805ea950 (w[em+0x20] == 2), f_8002d420 / f_8126a110..f_8126a150 (owner +0xc8, +0x50, +0x58,
// +0x60, +0x68, w[+0x70]), f_812ac830 / 840 / 850 (the system's list counts +0xd38 / +0xd50 / +0xd68), f_812adce0 /
// f_812add60 (the +0x160 / +0x168 walks), f_812bd7f0 (DispatchCompute on [cmd+0xd0]). The binds call the existing
// ports (gfx_bind.h, emitter_buffers.h). Test: hr/port/tests/vfx_compute/.
//
// What they decide (C): which GPU emitters' compute programs run, with which buffers, and how many groups. The pass
// walks the system's compute groups (+0x4c0, stride 0x18, count +0x4c8; each group's emitter count w[[+0x4d8]+4k],
// re-read per emitter). An emitter with b[+0x24] == 1 and b[+0x25] bit 0 clear gets the +0x1c0 callbacks; the +0x150
// callbacks AND their results and a true AND (a non-empty list) skips it; a kind 2 emitter (w[+0x20]) runs
// vfx_compute_2x1; then the +0x1c8 callbacks. vfx_compute_2x1 runs unless s[em+0xdc] <= 0 (NaN runs), and when em+0x98 meets
// the info's mask: the program bind f_81269c40 (a hook) decides the binds and the dispatch; the binds are the owner's
// ring buffer (owner+0xc8, slots owner+0x50, copy 0), the emitter buffer em+0x1b8 (owner+0x58, copy info+0x50), the
// block em+0x510 (owner+0x60, 0x1d0 bytes, copy info+0x50 when > 0), the buffer em+0x288 (owner+0x68, copy 0), each
// kind 4 storage / 3 uniform at g3d stage 5 when its slot (signed byte) >= 0; then the +0x160 callbacks (when
// +0xd50 is set), the emitter's +0x38 modules' +0x380 (index bytes em+0x668, count em+0x670), the renderers' +0x3a0
// and +0x4f8 (index bytes em+0x710, count em+0x718), the +0x160 callbacks again when +0xd38 is set (the engine tests
// +0xd38 and walks +0xd48), and DispatchCompute(ceil((float)w[em+0x7c] / (float)w[owner+0x70]) (fcvtps), 1, 1).
// Whatever the program bind said: the +0x168 callbacks (when +0xd68 is set), then em+0xdc = 0, em+0xe0 = em+0xe8.
//
// Boundaries: the info block's bytes the engine leaves unwritten (+0x54, +0x64, +0x7c) are 0 here; the hooks see
// them. The gsys object's slots here are the base class's (+0x150 returns 1, the others ret).
//
// Inputs. Game state (captures): the system's compute groups, counts and callback lists, the emitters' fields, their
// owners' slot records, buffers and group size. The caller's arguments (program index, copy, mask, view / camera,
// core) come from the frame (vfx_compute_pass's two callers). Hooks: VfxComputeHooks below and the NVN binds
// (VfxBindHooks).
#pragma once

#include <cstddef>
#include <cstdint>

#include "port/vfx/bind_hooks.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// vfx_compute_pass's block (0x88, sp+8): what vfx_compute_2x1 and the callbacks get
struct VfxComputeInfo {
    uint64_t head[5];                    // +0x00 ([sys+0x900][core], [sys+0x918][core], sys+0x8a8, +0x8b0, +0x8b8)
    uint64_t method_mask;                // +0x28 (x4)
    VfxViewParam* view;                  // +0x30 (x5[0])
    VfxSystem* system;                   // +0x38
    VfxCameraBlock* camera;              // +0x40 (x5[1])
    int32_t core;                        // +0x48 (w6)
    int32_t program;                     // +0x4c (w2: f_81269c40's index into owner+0x180)
    int32_t copy;                        // +0x50 (w3)
    uint32_t unk_54;                     // (not written by the engine)
    uint64_t cache_q0;                   // +0x58 (0)
    int32_t cache_w8;                    // +0x60 (-1)
    uint32_t unk_64;                     // (not written)
    uint8_t* core_block_718;             // +0x68
    uint64_t* core_entry_748;            // +0x70
    uint32_t slot_708;                   // +0x78
    uint32_t unk_7c;                     // (not written)
    uint64_t q80;                        // +0x80 (0)
};
static_assert(offsetof(VfxComputeInfo, core) == 0x48 && offsetof(VfxComputeInfo, cache_w8) == 0x60);
static_assert(offsetof(VfxComputeInfo, slot_708) == 0x78 && sizeof(VfxComputeInfo) == 0x88);

/// x5: the view / camera pair
struct VfxComputeView {
    VfxViewParam* view;
    VfxCameraBlock* camera;
};

/// The engine calls vfx_compute_pass / vfx_compute_2x1 leave to the integration
struct VfxComputeHooks {
    virtual ~VfxComputeHooks() = default;
    /// f_81269c40 (owner = [em+0x88], cmd, em, info) (0x81261018): binds the program (owner+0x180 by info.program),
    /// its uniform block (f_8124dd90), texture, and the +0x158 callbacks; false: no binds, no dispatch
    virtual bool compute_program_bind(const void* owner, VfxCmd8 cmd, VfxEmitter* em, VfxComputeInfo& info) = 0;
    /// Callback object slots: +0x1c0 (0x80664760), +0x150 (0x80664798, the result's bit 0), +0x1c8 (0x806647f8),
    /// +0x160 (f_812adce0 0x812add38), +0x168 (f_812add60 0x812addb8); each (obj, cmd, em, &info)
    virtual void callback_compute_begin(VfxCallbackObject* obj, VfxCmd8 cmd, VfxEmitter* em, VfxComputeInfo& info) = 0;
    virtual bool callback_compute_check(VfxCallbackObject* obj, VfxCmd8 cmd, VfxEmitter* em, VfxComputeInfo& info) = 0;
    virtual void callback_compute_end(VfxCallbackObject* obj, VfxCmd8 cmd, VfxEmitter* em, VfxComputeInfo& info) = 0;
    virtual void callback_compute_bind(VfxCallbackObject* obj, VfxCmd8 cmd, VfxEmitter* em, VfxComputeInfo& info) = 0;
    virtual void callback_compute_post(VfxCallbackObject* obj, VfxCmd8 cmd, VfxEmitter* em, VfxComputeInfo& info) = 0;
    /// [[em+0x38]+8i]->vf380(m, cmd, &info) (0x8126121c)
    virtual void emitter_module_380(const void* module, VfxCmd8 cmd, VfxComputeInfo& info) = 0;
    /// [[em+0x50]+8i]->vf3a0 / vf4f8 (r, cmd, &info) (0x8126125c / 0x81261278)
    virtual void renderer_compute_3a0(VfxRenderer* r, VfxCmd8 cmd, VfxComputeInfo& info) = 0;
    virtual void renderer_compute_4f8(VfxRenderer* r, VfxCmd8 cmd, VfxComputeInfo& info) = 0;
    /// nvnCommandBufferDispatchCompute([[cmd+0xd0]], x, y, z) (f_812bd7f0, pfn at [g_84cad910])
    virtual void nvn_dispatch_compute(VfxCmd8 cmd, int32_t x, int32_t y, int32_t z) = 0;
};

/// vfx_compute_pass 0x80664620 (sys, cmd, program, copy, mask, &view_camera, core)
void vfx_compute_pass(VfxSystem* sys, VfxCmd8 cmd, int32_t program, int32_t copy, uint64_t method_mask,
                      const VfxComputeView& vc, int32_t core, VfxComputeHooks& hooks, VfxBindHooks& bind);
/// vfx_compute_2x1 0x81260fc0 (em, cmd, &info)
void vfx_compute_2x1(VfxEmitter* em, VfxCmd8 cmd, VfxComputeInfo& info, VfxComputeHooks& hooks, VfxBindHooks& bind);

}  // namespace hr::port::vfx
