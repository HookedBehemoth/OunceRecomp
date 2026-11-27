// Verified against 0x836b82e0 .. 0x836b8c2c by line on 2026-11-27: 0 deviations fixed
//   (every block of the range matched; the rodata 0x83e61094 = 0x33d6bf95, 0x83e610ec = 0x3ca3d70a read back;
//   every fcmp + b.cond / fcsel checked for NaN: b.mi / b.gt / b.le / b.eq not taken, b.pl / b.lt taken, as ported)
// The instance LOD choice: f_836b82e0(rec, P), 0x836b82e0..0x836b8c2c (595 instructions).
//
// Callers: 190 bl sites, the per-view instance cull's template instances (f_83628cb0.., cull_instances_view 0x8363c470
// at 0x8363c814 among them); each builds P on its stack (hr/port/cull_instances_view.cpp has the one for
// cull_instances_view). docs/graphics/foliage.md "Recipe: the spruce trees' crowns" is the prose of this rule.
//
// Fields read (offset, struct in hr/port/cull_types.h, owner):
//   rec+0x00 q (the LOD source), +0x08 w (the mask), +0x0c f (p), +0x10 f (z), +0x14 b, +0x16 b      port (cull)
//   rec+0x08 w, +0x14 b, +0x15 b                                                                    written here
//   P+0x00 T: f[T+0], f[T+8], f[T+8+4j] (dead branch), b[T+0x4c]                                    U (model_lod_table_write
//                                                                                                   0x80516d50 / f_80516f10)
//   P+0x10 sphere: f+0xc (r)                                                                        port (cull)
//   P+0x18 S, P+0x24 w, P+0x28 w, P+0x2c w, P+0x30 f, P+0x38 q, P+0x40 w                            port (cull)
//   S+0 vtable (2 slots), S+0xd50 → +0x150 the ModelLodParam node, S+0xd84 / +0xd88 / +0xd8c / +0xd90 f,
//   S+0xe20 q, S+0xe30 w, S+0xe36 b, S+0x1510 / +0x1514 / +0x1518[4] f                              game logic (the scene)
//   node +0x50 / +0x5d and the walk (param_node.h); +0x40 / +0x54 through f_831c2f60 / f_831c2e70   game logic
//   I+0x18 → +0x68 → R: [R+0] → +0xa0 → b, R+8 H, w[R+0x3c] (ldapr)                                 game logic (loader)
//   H+0 U, b[H+8], H+0x10 state, w[H+0x18], q[H+0x20], w[H+0x30] (ldrsw), H+0x38 dependencies       game logic (loader)
//   dependency (0x28 bytes): b+0, q+8 state, w+0x10, q+0x18                                         game logic (loader)
//   state: b+4 (signed), b+0xe, w+0x10, q+0x30, b+0xdb, b+0x163                                     game logic (loader)
//   U+0x78 → +0x18 Q: w+0x38, b+0x3c, f+0x40, f+0x44, f+0x48[15], b+0x84 (signed), b+0x87, w+0x88    port / file (model unit)
//   g_84ea2cd0 b, g_84caa3e0 q, g_84caa3e8 q, [[g_84ca34c0]+0x98 / +0xa0] q, [[g_84cb4890]+0x48] w   system (LodGlobals)
//
// Callees: os_get_tls_value 0x851095f0 (hook), the owner's vfunc 1 / vfunc 0 when not the scene's (hook),
// f_831c2e70 / f_831c2f60 (ported, param_node.cpp), the inlined f_831c3360 walk (param_node.cpp), the parameter
// object's vfunc 0 (hook, param_node.h).
//
// Where the hand port in hr/renderer.cpp ("the instance LOD", Renderer::render) differs from this code: it has only
// the scene owner's inline rule; P+0x28 is 0 (here b[ctx+0x2c]); no step 4.2 (n - 1 when (rec+8 & 0x21) == 0, or
// P+0x24 & 6 with rec+8 bit 5 clear); the resource readiness taken as passed; the fovy branch (Q+0x88 bit 24 and
// S+0xd88 != 0) gives no rule there (here L from f_831c2e70 / f_831c2f60); MaxLevelDistScale from a capture (here
// +0x50 of the node chain); the result clamped to n - 1 (here LOD n is stored); no clear of rec+8 bits 5..8 at
// b[T+0x4c]. Its distance and screen-size operations match these.
#pragma once

#include <cstdint>

#include "port/cull_types.h"

namespace hr::port {

/// HOOK os_get_tls_value 0x851095f0 (nn::os::GetTlsValue): the calling thread's value in the slot. The LOD choice
/// compares it with the loader thread range [[g_84ca34c0]+0x98, +0xa0].
uint64_t hook_os_get_tls_value(uint32_t slot);

/// HOOK (virtual): the guest function at fn called as fn(S, rec, P), returning the LOD (w0). f_836b82e0 calls the
/// owner's vfunc 1 when it is not g_84caa3e8, and vfunc 0 when vfunc 1 matches but vfunc 0 is not g_84caa3e0.
int32_t hook_lod_owner_call(uint64_t fn, const LodOwner* s, InstanceViewRecord* rec, const LodParams* p);

/// f_836b82e0: writes rec+0x15, rec+0x14 (unless rec+0x16 bit 0) and clears rec+8 bits 5..8 when the LOD reaches
/// b[T+0x4c]
void instance_lod_choose(InstanceViewRecord& rec, const LodParams& p, const LodGlobals& g);

}  // namespace hr::port
