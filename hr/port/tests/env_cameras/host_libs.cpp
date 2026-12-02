// Compares gsys::UpdateBa0 (libs/src/gsys/gsys_EnvCameras.cpp) with the engine's f_80493d90 from emu.py, in place.
// Rounding: the position and the matrix's last column are sums of terms that can cancel; they are compared within 2^-22 of
// the largest coordinate times the matrix row's largest word.
// Build and run: LIBS=1 hr/port/tests/run.sh env_cameras [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_Env.h"
#include "sead/sead_Projection.h"

using namespace arena;

namespace agl::utl {
const void* CastParameterObject(const void*, const ParameterTypeId& type) {
    if (type.pId != &gsys::ShadowCasterTypeId) fail("the cast's type");
    return at<const void*>(kData + 0x10);
}
}  // namespace agl::utl

namespace {
bool rounded(const Case& k, uint32_t off) {
    const auto& ba0 = at<gsys::EnvBa0>(k.a[0]);
    for (int i = 0; i < 2; i++) {
        const auto& view = ba0.pViews[i];
        if (!in(u(view.pCamera))) continue;
        const float* m = &at<float>(u(view.pCamera) + 8);
        const float reach = std::fmax(std::fabs(m[3]), std::fmax(std::fabs(m[7]), std::fabs(m[11])));
        const float* word = &at<float>(kData + off);
        const float error = std::fabs(*word - bf(g_want_word)) / 0x1p-22f;
        for (const float* p : {&view.position.x, &view.position.y, &view.position.z})
            if (word == p) return error <= reach;
        for (int r = 0; r < 4; r++) {
            const float* row = view.viewProjection.m[r];
            if (word == row + 3) return error <= reach * std::sqrt(row[0] * row[0] + row[1] * row[1] + row[2] * row[2]);
        }
    }
    return false;
}
}  // namespace

int main(int argc, char** argv) {
    static const sead::PerspectiveProjection perspective;
    return run(argc, argv, [](const Case& k) {
        auto& ba0 = at<gsys::EnvBa0>(k.a[0]);
        const auto& scene = *ba0.pModelScene;
        std::map<uint64_t, bool> done;
        for (int i = 0; i < 2; i++) {
            const uint64_t holder = u(scene.pViewRecords[i].pCameraHolder);
            const uint64_t proj = holder ? at<uint64_t>(holder + 0x80) : 0;
            if (proj && !done[proj]) put_vtable(proj, &perspective), done[proj] = true;
        }
        gsys::EnvUpdateGlobals globals;
        globals.pDefaultCamera = at<const sead::Camera*>(kData + 0x18);
        globals.graphicsDepthMode = at<int>(kData + 0x20);
        gsys::UpdateBa0(&ba0, &at<gsys::EnvView>(k.a[1]), &at<gsys::RmItem::LightAnchor>(k.a[2]), &at<char>(k.a[3]), globals);
        for (u32 i = 0; i < ba0.viewCount; i++) {
            const auto& view = ba0.pViews[i];
            floats(view.position), floats(view.viewProjection);
            floats(view.halfHeight), floats(view.halfWidth), floats(view.offsetX), floats(view.offsetY);
        }
    }, rounded);
}
