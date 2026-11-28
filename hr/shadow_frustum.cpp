// sead::Frustum::Set for the cascade views (shadow_frustum.h).
#include "shadow_frustum.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

#include "nn/util/util_MathTypes.h"
#include "sead/sead_Frustum.h"
#include "sead/sead_Projection.h"

namespace hr {

namespace {

template <typename ProjT>
void RunFrustumSet(sead::Frustum& f, const nn::util::MatrixRowMajor4x3f& cam, void* rawProj, int32_t depthMode) {
    ProjT proj;
    auto* dst = reinterpret_cast<uint8_t*>(&proj);
    auto* src = static_cast<uint8_t*>(rawProj);
    std::memcpy(dst + 8, src + 8, sizeof(ProjT) - 8);
    f.Set(cam, proj, depthMode);
    std::memcpy(src + 8, dst + 8, sizeof(ProjT) - 8);
}

}  // namespace

void shadow_frustum_set(uint8_t* frustum, const float camera[12], void* projection, const ShadowFrustumConstants& c) {
    static_assert(sizeof(sead::Frustum) == 0x270);

    // Read the engine projection's vtable word at +0x58 (DoUpdateMatrix) to pick the matching sead::Projection subclass.
    const uint64_t* vtable = nullptr;
    std::memcpy(&vtable, projection, sizeof(vtable));
    const uint64_t matrixFn = vtable[0x58 / 8];

    sead::Frustum f;
    std::memcpy(&f, frustum, sizeof(f));
    nn::util::MatrixRowMajor4x3f cam{};
    std::memcpy(&cam, camera, sizeof(cam));

    if (matrixFn == c.got[6]) {
        RunFrustumSet<sead::OrthoProjection>(f, cam, projection, c.depth_mode);
    } else if (matrixFn == c.got[7]) {
        RunFrustumSet<sead::PerspectiveProjection>(f, cam, projection, c.depth_mode);
    } else if (matrixFn == c.got[8]) {
        RunFrustumSet<sead::DirectProjection>(f, cam, projection, c.depth_mode);
    } else {
        char b[32];
        std::snprintf(b, sizeof b, "%#llx", (unsigned long long)matrixFn);
        throw std::runtime_error(std::string("not handed over: the cascade projection's virtual +0x58 (matrix) ") + b);
    }

    std::memcpy(frustum, &f, sizeof(f));
}

}  // namespace hr
