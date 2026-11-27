// Verified against 0x8049541c .. 0x80495484, 0x80495c80 .. 0x80495ccc, 0x80495eec .. 0x80495f10, 0x80496654 .. 0x804966c0, 0x80496ff4 .. 0x804970ac, 0x80497108 .. 0x80497154, 0x80497c5c .. 0x80497c8c, 0x80498e9c .. 0x80498f54 by line on 2026-11-27: 1 deviation fixed
//   env_param_handle_release: the queue's fullness test (head - tail, 32-bit sub) computed wrapping, was a signed
//     int overflow in C++
// The parameter handle [[g_84c9e8a0]+0x38] (H) that scene_env_procedural_update 0x80494700 takes twice:
//   acquire  0x8049541c..0x80495478 (+ cold 0x80495c80..0x80495cc8) and 0x80496654..0x804966b0 (+ cold 0x80497108..):
//            H set, H+0x150 set and castable to the type g_84c9e838 (vfunc 0); then the count H+0x164 += 1 (ldadd)
//   release  0x80495eec..0x80495f0c with 0x80496ff4..0x804970a8, and 0x80497c68..0x80497c88 with
//            0x80498e9c..0x80498f50: CAS the count down; at 1, through the release queue Q = *[g_84ca0448]: when Q's
//            filter (vfunc +0x20 of [Q+0x18], with H) says so, the name buffer is cut at [H+0x38][w[H+0x40] - 1], its
//            murmur64a hash (seed = vfunc +0x60 of [H+0x150]) pushed into Q's ring when non-zero and the ring not
//            full; then CAS 1 → 0
// None of this writes the item; the handle's nodes are what the section reads.
//
// Fields read (owner: game logic, the resource system): X+0x38, H+0x38 q, H+0x40 w, H+0x150 q, H+0x164 w;
// Q+0x18 q, Q+0x60 w, Q+0x68 q, Q+0x70 w, Q+0x74 w.
#pragma once

#include "port/env_types.h"

namespace hr::port {

/// The handle, or null when it is not taken
EnvHandle* env_param_handle_acquire(const EnvGlobals& globals);

void env_param_handle_release(EnvHandle* h, const EnvGlobals& globals);

}  // namespace hr::port
