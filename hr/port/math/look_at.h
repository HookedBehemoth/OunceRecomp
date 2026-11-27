// f_807339c0 (look_at_camera_update; 130 instructions, 0x807339c0..0x80733bc8, whole)
// Verified against 0x807339c0..0x80733bc4 by line on 2026-11-27: 0 deviations fixed (the double NaN helpers checked
// against FPProcessNaNs / FPProcessNaNs3 and FPMulAdd's inf x 0 rule; fnmsub negates the addend before them).
// Test: hr/port/tests/cascade_light_basis/ (with f_80733620, which calls it).
//
// sead's LookAtCamera matrix update (the LookAt camera's vtable slot: pointers at 0x84c18aa8, 0x84c18ae0 and
// g_84cb4c28; 10 bl callers, among them f_80733620 and sun_shadow_lispsm_fit). From the camera's double eye and at
// (+0x60, +0x78) and its float up (+0x50) it writes the 3x4 view: z = unit((float)(eye - at)), x = unit(up x z),
// y = z x x (fnmsub, fused), the translations -(axis . eye) in double from the float axes. Nothing is written when
// eye == at (the three compares). The unit vectors: 0 at or under 9.09e-14 (0x29cccccd), an infinite length rescaled
// by g_83e60ccc (3.13e-20) first. shadow/light_camera.cpp's look_at_update is its inline copy (0x8049e388..0x8049e520).
#pragma once

namespace hr::port::math {

/// The fields f_807339c0 reads (the LookAtCamera at x0)
struct LookAtInput {
    float up[3] = {};                 // +0x50
    double eye[3] = {};               // +0x60
    double at[3] = {};                // +0x78
};

/// f_807339c0 (camera, x1 = the 3x4 view it writes; unchanged when eye == at)
void look_at_camera_update(const LookAtInput& camera, float view[12]);

}  // namespace hr::port::math
