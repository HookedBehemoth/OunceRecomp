// The sun's shadow: what the cascades and the mask pass read, computed as the game does from
// the main camera (view, projection, near, far, focus distance) and the sun's travel direction (env m5): the split
// distances (sun_shadow_split_update), the cascade ranges, the light basis and the projections (cascade 0 orthographic,
// 1-2 LiSPSM), section 3. The Sage Room capture's matrices are kept only as a cross-check (shadow_check_capture).
#pragma once

#include <cstdint>

namespace hr {

struct SunShadow {
    static constexpr int kCascades = 3;
    static constexpr uint32_t kSize = 1600;   // (1600x1600x3 D16: pass_sun_shadow_quality_init, docked)
    float light_view[12] = {};                // (world -> light, 3x4 rows: a rotation, no translation; every cascade's)
    float proj[kCascades][16] = {};           // (4x4 rows, clip z -w..w)
    float view_proj[kCascades][16] = {};      // (proj x light_view)
    float tex_from_view[kCascades][16] = {};  // (T x view_proj x inverse(main view): c3 m7 / m25, view space -> shadow texture)
    float splits[4] = {};                     // (c3 m8 / m25 +0x110: view distance where cascade i ends, s1..s3; the 4th FLT_MAX)
    float range[kCascades][2] = {};           // (each cascade's [near, far] view distances, margins included)
    // (whether the cascades are drawn: pass_sun_shadow 0x80668fc0 (0x8066900c..0x80669044) and sun_shadow_view_update
    // 0x80731040 run them only when [mod+8] (the ModelScene's config) +0xa40 == 1, +0x4e0 == 1, +0x19f8 bit 0 clear and the
    // view's bit in [mod+0x360] is set; without them the mask takes the DYNAMIC_DEPTH_SHADOW_TYPE 0 merge (variation 36).
    // The caller sets it from the rendering mode: scene_rendering_mode_apply 0x80ea2840 clears +0x4e0 for modes 1, 4 and 6
    // (STOPGAP(rendering-mode-links)); true for the other modes)
    bool cascades = true;
    // (the environment's shadow words (scene_env_procedural_update f_80494700): c6 0x410 the cascade blend margins, 0x420 the far fade {1/len,
    // start/len}, 0x428 the normal offset's distance scale, 0x700 {OffsetLightV, OffsetLight, PowNL, DepthNrmWeight}; STOPGAP(shadow-env-words):
    // the values both captures hold)
    float margin[4] = {}, fade[2] = {}, offset_scale = 0, offset_light[4] = {};
    // (c6 0x430..0x43c: LocalShadowOffsetLightV, LocalShadowOffsetLight, LocalShadowOffsetPowNL, LocalShadowOffsetDepthNrmWeight;
    // 0x70c (offset_light[3]): ShadowOffsetDepthNrmWeight)
    float local_offset[4] = {};
    // (c6 0x4cc: the shadow weight of the caustics term; the Model programs read it only there (C: the rock FS
    // d6c27ce7433e3f36). The game writes min([env+0xdc4], [env+0xdc8]): [env+0xdc4] is palette value 0x39
    // CausticsShadowAffectedRatio (I), stored at 0x803dd0f8, 1 as no palette sets it; [env+0xdc8] is (rendering mode == 1) ?
    // 0 : 1 (scene_rendering_mode_apply 0x80ea2840), which the caller applies)
    float strength = 0;
    // (each cascade's cull planes (shadows.md "Recipe: the per-cascade CPU cull"): the cascade record's R+0x490 count and
    // R+0x494 planes (n, d), n outward: a sphere (c, r) is outside when n.c - d > r for any plane)
    static constexpr int kMaxPlanes = 24;
    int plane_count[kCascades] = {};
    float planes[kCascades][kMaxPlanes][4] = {};
};

/// cull_cpu_shapes 0x8009bb80's cascade test (0x800a063c..0x800a0670): true when the world sphere (c, r) is inside
/// cascade k's planes
bool cascade_sphere_in(const SunShadow& s, int k, const float c[3], float r);

/// The static depth shadow ("Model(StaticDepthShadow/ZOnly)", set up by f_80555e40; pass_static_shadow_depth
/// 0x809ec950): one orthographic map of the scene's box, drawn once at load, read only by the
/// mask pass (shadow_pre_pass_merge variation 51, into the mask's A) and the systems that bind gsys_static_depth_shadow
struct StaticShadow {
    static constexpr uint32_t kFine = 12288;    // (the fine map: 12288^2 D16, compare LEQUAL (C: texdump #1688))
    static constexpr uint32_t kCoarse = 4096;   // (the coarse map: 4096^2 D32F (C: texdump #3655, gsys_static_depth_shadow))
    float light_view[12] = {};   // (world -> light, 3x4 rows: x, y, z = the travel; no translation)
    float proj[16] = {};         // (4x4 rows, clip z -w..w, as SunShadow's)
    float view_proj[16] = {};    // (proj x light_view)
    float tex[16] = {};          // (c3 0x3170: world -> (u, v, depth, 1), each 0..1 over the box (C to 1e-8, Kokiri))
    // (the environment's words 0x3f0..0x404 (C: scene_env_procedural_update f_80494700 and the capture): the fine taps'
    // radius (1/8192 each), the fine ramp {lo 0, hi 0.5}, the coarse blend {start 20, end 25}; and 0x3c8 / 0x3cc, the
    // Model FS's fade of the mask's A {25 - SsaoDistDampWidth, 25})
    float radius[2] = {}, ramp[2] = {}, blend[2] = {}, a_fade[2] = {};
};

/// The static map's basis and box fit (C): z = the travel, x = normalize(travel x (0, 0, 1)), y = z x x;
/// the box's 8 corners fit to 0..1 on each axis (the low end 0); false: a degenerate travel or box
bool static_shadow_setup(const float travel[3], const float lo[3], const float hi[3], StaticShadow& out);

/// A projection shadow item's world -> texture rows (shadows.md "Recipe: the projection shadows"; C, the HF and Kokiri
/// captures' c3 m5): the projector's M = P · V (f_8025c8a0: V the look-at of f_8025cb00, P the perspective), the item's
/// bias rows of f_80528a00 v0 = (0.5 cos θ / Sx, 0.5 sin θ / Sy, 0, tau.x), v1 = (0.5 sin θ / Sx, -0.5 cos θ / Sy, 0,
/// tau.y), and out = (v0 · M, v1 · M, M row 3) (f_805283d0). θ = BiasRotate + ρ; tau = BiasTrans + 0.5 + the scroll
/// and the swing. out: 3x4 rows (u, v, w) of world positions; the shader samples .x at (u/w, v/w). False: a degenerate
/// projector (a fovy or aspect out of range, or an up along the direction: that branch, 0x8025cd94, is not read)
bool projector_tex_rows(const float pos[3], const float at[3], const float up[3], float fovy_deg, float aspect, float rotate,
                        const float scale[2], const float tau[2], float out[12]);

/// The main camera as the shadow setup reads it
struct ShadowCamera {
    float view[12] = {};   // (world -> view, 3x4 rows)
    float proj[16] = {};   // (4x4 rows; proj[0][0], proj[1][1] give the frustum's slopes)
    float near = 0.1f, far = 1000.0f;
    float focus = 10.0f;   // (the eye -> look-at distance: the per-view entry +0, default 10)
};

/// The light basis (sun_shadow_cascade_setup f_80733120's basis f_80733620, C): z = -travel (towards the light), y = the camera's forward (-row 2 of the main view)
/// projected off z, x = y x z; rows x, y, z, no translation
void sun_light_basis(const float main_view[12], const float travel[3], float out[12]);

/// The whole setup (sun_shadow_view_update f_80731040 -> sun_shadow_cascade_ranges f_80732f40 -> per cascade
/// sun_shadow_cascade_setup f_80733120: the slice f_807352f0, the fit f_80733be0; C): splits, ranges, basis, projections, the composed matrices and the environment words
void sun_shadow_setup(const ShadowCamera& cam, const float travel[3], SunShadow& out);

/// A cross-check against the Sage Room capture (block_layouts.json sun_shadow.captured.sage_room): the largest error of
/// the light view, the splits and each cascade's projection (the script's tolerances: 2e-5, 1e-3, 8e-3), for a setup
/// made with that capture's camera
void shadow_check_capture(const SunShadow& s, float& view_err, float& split_err, float proj_err[SunShadow::kCascades]);

}  // namespace hr
