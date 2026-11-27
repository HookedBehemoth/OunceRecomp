// Verified against 0x8365d720 .. 0x8365dfc8, 0x835c1d10 .. 0x835c21a0, 0x8356d490 .. 0x8356d590 by line on 2026-11-27: 0 deviations fixed
//   (the offsets and widths the field comments name, as the ports' listings read them)
// The plain-struct inputs shared by the cull_cpu_shapes view-loop ports (hr/port/ccs_model_views.cpp and its leaf
// callees ccs_model_sphere.cpp, ccs_cascade_mask.cpp, ccs_query_records.cpp, ccs_camera_aabb.cpp). Fields are named by
// their engine offset; pointers stand for the engine's pointers; the ports never read engine memory.
//
// Owners: "game logic" (written by the game's update; comes from a capture), "port" (written by a port), "U" (writer
// not found).
#pragma once

#include <cstdint>

#include "port/ccs_camera_aabb.h"
#include "port/cull_occluder.h"
#include "port/cull_types.h"

namespace hr::port {

/// A camera record C = [V + 0x18 + 8k] (game logic: cull_view_setup). base holds the words the instance cull and the
/// LOD choice read (C+0x08 planes, C+0xa8 view rows, C+0x1c8 near, C+0x1e0 1 / tan(fovy / 2)).
struct CcsCamera {
    CameraRecord base;
    float f108[4][4] = {};   // C+0x108 + 0x10·c + 4·i: a 4x4 matrix by columns (the second-camera test's view transform)
    float f1e4 = 0;          // the fade scale of R+0x20 ((near - (z + r)) · f1e4, clamped to [0, 1])
    CcsCameraBox box;        // C+0x1f0..+0x267 (f_8356d490)
};

/// The view V (0x830 bytes each in the engine; game logic: cull_view_setup)
struct CcsView {
    uint16_t h000 = 0;                       // the view's bit index
    uint8_t b002 = 0;                        // bit 1: the second-camera test (with [m38+0x24] bit 1), bit 3: R+0x1b bit 5
    uint8_t b003 = 0;                        // & [m38+0x31] into R+0x18
    float f004 = 0;                          // index bit 2: z + r below it sets R+0x1b bit 1
    float f008 = 0;                          // P+0x30 of the LOD choice
    uint32_t w010 = 0;                       // & [m38+0x2c]: bit 4 (R+0x24 bit 9), bit 5 (the cascade bits)
    const CcsCamera* const* q018 = nullptr;  // the camera records V+0x18 + 8k, k < 28 (cull_view_setup 0x807cd6bc..)
    const CcsCamera* q030 = nullptr;         // the second camera (R+0x24 bit 3): the camera slot k = 3, [V+0x30]
    const Occluder* q818 = nullptr;          // the occluder (flags bit 4)
};

/// [model+0x38] (port / file: the model's resource)
struct CcsViewsModel38 {
    uint8_t b022 = 0;    // the camera record index k; also the mask bit a culled record loses (0: bits 0 and 1)
    uint8_t b023 = 0;    // the LOD bias of R+0x19
    uint8_t b024 = 0;    // bit 1: the second-camera test, bit 2: keep a record whose mask is 0
    uint32_t w02c = 0;   // & V+0x10; bits 0..3 the cascade bits 5..8 of R+0x24; b+0x2c the cascade mask (f_835c2370)
    uint8_t b031 = 0;    // & V+3 into R+0x18
};

/// R, one per tested view (0x38 bytes each, the caller's array sp_8d8; the per-view instance cull's context x1)
struct CcsViewRecord {
    const CcsView* q00 = nullptr;
    const CcsViewsModel38* q08 = nullptr;
    uint32_t w10 = 0;    // the mask (bit 0 / the bit b22 the view, 3 the second camera, 5..8 the cascades)
    uint32_t w14 = 0;    // -1, then bit 29 per the finish
    uint8_t b18 = 0;     // V+3 & m38+0x31
    uint8_t b19 = 0;     // min(m38+0x23 + LOD, n - 1)
    uint8_t b1a = 0;     // the LOD
    uint8_t b1b = 0;     // bits 0 / 1 (the cull's), 3, 4, 5, 6 the flags of the init
    float f1c = 0;       // -FLT_MAX, then z + r
    float f20 = 0;       // 1, then the fade
    uint32_t w24 = 0;    // the full mask
    float f28 = 0;       // the screen size
    uint8_t b2c = 0;     // the minimum LOD (0 at the init)
    uint32_t w30 = 0;    // the occluder's bits 1..2
};

}  // namespace hr::port
