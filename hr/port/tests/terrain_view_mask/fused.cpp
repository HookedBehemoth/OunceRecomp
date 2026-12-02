// The terrain_view_mask libs host's classifier: libs/src/tera/tera_Height.cpp compiled again with its multiply-adds
// contracted into fused multiply-adds (namespace tera_fused, so it links beside libs' own). A case where libs differs
// from the engine but this build matches it differs only by the rounding of the engine's fused operations: a knife
// edge (host_libs.cpp counts it as degenerate), not behaviour.
#pragma GCC target("fma")
#pragma GCC optimize("fp-contract=fast")
#define tera tera_fused
#include "../../../../libs/src/tera/tera_Height.cpp"
#undef tera

extern "C" {
void tera_fused_camera_planes(void* q, const void* camera, float far) {
    tera_fused::ViewMaskCameraPlanes(*static_cast<tera_fused::MaskVolume*>(q),
                                     *static_cast<const tera_fused::MaskCamera*>(camera), far);
}
unsigned tera_fused_box_test(const void* occluder, const float* centre, const float* extents, float near) {
    return tera_fused::OccluderBoxTest(*static_cast<const gsys::GridOccluder*>(occluder), centre, extents, near);
}
void tera_fused_mask_build(unsigned long long* mask, const void* args) {
    tera_fused::ViewMaskBuild(reinterpret_cast<u64*>(mask), *static_cast<const tera_fused::ViewMaskArgs*>(args));
}
}
