// sead_persp_proj_inline_b 0x8035a8c0 on its port (hr/port/view/frustum.h frustum_set) for hr/shadow_port.cpp's
// view_camera_set hook. Its own unit: port/view/frustum.h and port/view/camera_volume.h both name view::Frustum.
#pragma once

#include <cstdint>

namespace hr {

/// The guest values frustum_set compares P's virtuals with: the contents of the 22 GOT entries in
/// port/view/frustum.h FrustumSetConstants' order (guest code addresses), and w[[g_84ca5858]]
struct ShadowFrustumConstants {
    uint64_t got[22] = {};
    int32_t depth_mode = 0;
    /// P's virtual +0x48 when it is f_80353bc0 (the direct projection's update, called on P itself): its port
    void (*direct_update)(void* projection, int32_t depth_mode) = nullptr;
};

/// F (0x270 bytes, the engine's layout, cull/occluder_build.h Frustum) from the camera's 3x4 and the projection object
/// (0xf0 bytes, the engine's layout, port/view/frustum.h SeadProjection; +0 the host address of its vtable's 13 guest
/// words). A call through one of P's virtuals other than the defaults is not handed over: throws std::runtime_error
/// naming it
void shadow_frustum_set(uint8_t* frustum, const float camera[12], void* projection, const ShadowFrustumConstants& k);

}  // namespace hr
