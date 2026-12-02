// Compares gsys::ViewRequestSet::UpdateView (libs/src/gsys/gsys_ViewRequests.cpp) with the engine's 0x80353810 from
// emu.py, in place. Every word is compared exactly, but the sign of a 0 in the inverse matrix (the engine adds its terms
// in another order). The matrices are binary fractions: nothing is rounded. Both sides use the same tanf.
// Stand-ins, logged: the mutex, and the projection's attributes (direct_projection_update has its own test): it gives
// the port the engine's four numbers.
// Coverage 232 / 232. All 65 planted bugs noticed.
// Build and run: LIBS=1 hr/port/tests/run.sh view_requests [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_ViewRequests.h"
#include "sead/sead_Projection.h"

using namespace arena;

enum Tag : uint32_t { T_LOCK = 1, T_UNLOCK, T_PROJECTION };

namespace nn::os {
void LockMutex(MutexType* p) { next(T_LOCK, {u(p)}); }
void UnlockMutex(MutexType* p) { next(T_UNLOCK, {u(p)}); }
}  // namespace nn::os
namespace gsys {
u32 GetGraphicsDepthMode() { return 0; }
}  // namespace gsys

static bool close(const Case& k, uint32_t off) {
    auto& set = at<gsys::ViewRequestSet>(k.a[0]);
    const uint32_t i = static_cast<uint32_t>(k.a[3]);
    auto& view = set.pViews[i < set.viewCount ? i : 0];
    const uint64_t inverse = u(&view.cameras[view.cameraIndex < 2 ? view.cameraIndex : 0].inverseView), address = kData + off;
    return address >= inverse && address < inverse + 48 && at<float>(address) == 0 && wanted(off) == 0;
}

// the linker sends the port's call here (--wrap)
extern "C" void __wrap__ZN4sead16DirectProjection35UpdateAttributesForDirectProjectionEi(sead::DirectProjection* p, int) {
    const auto* m = reinterpret_cast<const uint32_t*>(&p->GetDirectMatrix());
    const uint64_t* w = next(T_PROJECTION, {m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], m[12], m[13], m[14], m[15]});
    auto* pAttributes = reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(p) + 0xd8);   // near, far, fovy, aspect
    if (w != nullptr) for (int i = 0; i < 4; i++) pAttributes[i] = static_cast<uint32_t>(w[16 + i]);
}

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        at<gsys::ViewRequestSet>(k.a[0]).UpdateView(at<nn::util::MatrixRowMajor4x3f>(k.a[1]), at<nn::util::MatrixRowMajor4x4f>(k.a[2]), static_cast<uint32_t>(k.a[3]));
    }, close);
}
