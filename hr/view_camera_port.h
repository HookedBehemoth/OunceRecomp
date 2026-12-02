// N2 (docs/graphics/seam/takeover.md): the main view's c3 camera members from hr's own camera. hr builds the view
// record (sead::UpdateCameraView: the view, the frustum of its projection, the cull volume) from the camera game logic
// handed over (MirrorCamera), then writes the members ubo_view_camera_write writes from a view's own record (m0, m1,
// m18, m22, m24: gsys::WriteViewCameraMembers) into its c3 copy. Taken from the engine's record (EB_VIEW_CAMERA_IN, at
// ubo_view_camera_write's entry): the registration fields (the plane flags, the flags, the m18 parameter, the user data),
// the pipeline's mask, the range flag and the graphics system's depth mode. The previous frame's copy (m4) and the
// clocks (m3) stay mirrored (engine_c3), as do the members other writers own.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "mirror.h"
#include "sead/sead_Frustum.h"

namespace hr {

/// EB_VIEW_CAMERA_IN (hrhost/engine_blocks.h struct view_camera_in, then the engine's record)
struct ViewCameraInputs {
    sead::CameraView engine_view;
    uint32_t pipeline_mask = 0, range_flag = 0;
    bool parse(const uint8_t* b, size_t size);
};

/// hr's view record: the engine's registration fields, the rest from the camera
void view_camera_record(const MirrorCamera& cam, const ViewCameraInputs& in, sead::CameraView& out);

/// The c3 copy (`size` bytes) with the members hr writes; the others 0
std::vector<uint8_t> view_camera_c3(const sead::CameraView& view, const ViewCameraInputs& in, size_t size);

/// The c3 members hr owns (m0, m1, m18, m22, m24): {offset, size}
struct C3Range {
    uint32_t offset, size;
    const char* name;
};
extern const C3Range kViewCameraMembers[5];

/// The check: hr's record against the engine's, and hr's members against the engine's c3, per field / member (bitwise
/// equal words, within 1e-4, beyond); "" when every word is within tolerance, else the differences
std::string view_camera_check(const sead::CameraView& hr_view, const sead::CameraView& engine_view, const std::vector<uint8_t>& hr_c3,
                              const std::vector<uint8_t>& engine_c3, std::string& summary);

}  // namespace hr
