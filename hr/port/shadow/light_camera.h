// Verified bitwise 2026-11-27 (NaN sign and payload included): the rewrite onto math/a64_arith.h (every float
// operation the A64 instruction's, in the code's operand order; local fneg / fnmul / fnmsub / fnmadd and the double
// fsub / fmul / fmadd for the look-at translations) checked against 0x8049e1b4..0x8049e51c, 0x8049e8d4..0x8049ec4c
// and 0x8049ecb4..0x8049ecf0 by line; tests/light_camera 20000 + 20000 cases on seeds 1..3: 0 differ (before it:
// about 150 box and 4300 camera cases differed per seed, the host's 0xffc00000).
// Verified against 0x8049def4..0x8049dfdc and 0x8049e160..0x8049ef5c (with their out-of-line blocks) by line on
// 2026-11-27: 3 deviations fixed. Differential test: hr/port/tests/light_camera/.
// The local depth shadow's box and light camera: the two sections of light_local_shadow_update (0x8049dd00, called
// from scene_env_procedural_update) that place an orthographic camera on a light's box. Spans:
// light_local_shadow_box 0x8049def4..0x8049dfdc, light_local_shadow_camera 0x8049e160..0x8049ef5c (the default
// min-depth path; L+0x2a0 and L+0x2a4 are inputs: the section before it that writes them, with the paths at L+0x5f8
// bits 7 / 13 / 24 and M+0xc08 == 1, is light_local_shadow_sources in local_shadow_sources.cpp).
//
// Order in the frame: the box (the bounds padded), then the camera: the eye at the box corners' mean, the target
// eye + D, the look-at view V, the view-space bounds of the 8 corners, the orthographic P on them, the device
// rotation, the world-to-map matrix bias × P × V, and the box matrix (V⁻¹ × the projection's volume) with its world
// bounds. The casters draw with V and P (pass_local_shadow); the resolve reads the shadow and box matrices.
#pragma once

#include <cstdint>

#include "port/shadow/local_shadow_types.h"

namespace hr::port::shadow {

/// The guest values the camera compares with (vtable slots, global words)
struct LightCameraConstants {
    uint64_t look_at_update = 0;     // g_84cb4c28: the LookAt camera's inline matrix update
    uint64_t ortho_update = 0;       // g_84cb4c90: the ortho projection's inline update
    uint64_t rotate_default = 0;     // g_84cb4c50: the inline device rotation
    uint64_t near_default = 0;       // g_84ca9d00: the inline getNear (+0x230)
    uint64_t far_default = 0;        // g_84ca9d08: the inline getFar (+0x234)
    int32_t depth_mode = 0;          // w[0x84e9f6c0] (= [g_84ca5858]): the global depth mode (0, 1, else)
};

// ---- hooks ----------------------------------------------------------------------------------------------------

/// [[L+0x108]+0x20](L+0x108, L+0x110): a camera class that is not the LookAt default (0x8049fad8)
void call_light_camera_update(uint64_t function, LocalShadowLight& light);
/// [[L+0x198]+0x58](L+0x198, L+0x1a4): a projection class that is not the ortho default (0x8049fb30: g_84cb4c80 has
/// an inline copy at 0x8049fb40 and g_84cb4cc0 one at 0x804a0054 (P = the 64 bytes at L+0x230); both are the
/// hook's to model, not ported, U). The port sets +0x1a0 / +0x1a1 to 0 / 1 after it on every path.
void call_light_projection_update(uint64_t function, LocalShadowLight& light);
/// [[L+0x198]+0x60](L+0x198, L+0x1e4, L+0x1a4, L+0x224): a rotation that is not the default (0x8049fc04)
void call_light_projection_rotate(uint64_t function, LocalShadowLight& light);
/// [[L+0x198]+0x20](L+0x198) / +0x28: getNear / getFar of a projection class that is not the default. The code calls
/// getFar, then getNear, then getNear a second time for the box's z offset (0x804a0580).
float call_light_projection_near(uint64_t function, const LocalShadowLight& light);
float call_light_projection_far(uint64_t function, const LocalShadowLight& light);

// ---- the port -------------------------------------------------------------------------------------------------

/// light_local_shadow_box (0x8049def4..0x8049dfdc): the box from the casters' bounds. Returns false (nothing
/// written) when an axis of the bounds is inverted or empty, or when L+0x5f8 bit 4 or 9 is set or bit 0 is clear.
/// Otherwise sets bit 1, writes the box as centre ± (extent + pad) / 2 per axis, and with bit 14 clears and sets
/// bit 15. The caller has already taken the light types 0xb and 0xc to their own paths.
bool light_local_shadow_box(LocalShadowLight& light);

/// light_local_shadow_camera (0x8049e160..0x8049ef5c): the light camera on the box. Reads the box (L+0x668..),
/// D (L+0x2a4) and the min depth (L+0x2a0); writes V, P, the rotated P, the shadow matrix, the box matrix and its
/// world bounds. The default min-depth path's L+0x2a0 = L+0x7b8 store (0x8049e170) is the caller's: min_depth is
/// an input.
///
/// `previous_box_rows`: V⁻¹ when V's determinant is ±0 (the rows stay as they were). The code keeps them loop-carried
/// across the lights of one light_local_shadow_update call (sp+0xc0 / +0xb0 / +0xa0 → v25 / v29 / v30; written only
/// at 0x8049ef64): they are the box matrix rows (L+0x620 / +0x630 / +0x640) of the light that last ran this camera
/// in the same call. Before any light did, lane 0 of rows 0 / 1 / 2 is the prologue's spill of the local camera
/// object's view words m[2][0] / m[2][1] / m[1][0] (x29−0xb0 + 8, filled by 0x8025d0a0; stores 0x8049ddb8..c4) and
/// lanes 1..3 are uninitialized stack (indeterminate, U).
void light_local_shadow_camera(LocalShadowLight& light, const LightCameraConstants& constants,
                               const Vec4 previous_box_rows[3]);

}  // namespace hr::port::shadow
