// gsys::EnvObjectSet::UpdateActive (gsys_EnvObjectUpdate.cpp) and agl::ViewFrustumCluster::AddObject
// (agl_ViewFrustumClusterObject.cpp) on the cases of emu.py, in place: the calls in order, every word and the result. A
// cluster's depth range (a float's thousandth cut to an integer) may be 1 off.
// Build and run: LIBS=1 hr/port/tests/run.sh env_object_update [seed]
#include "port/tests/arena.h"

#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_EnvObject.h"

using namespace arena;

namespace gsys {
void EnvObject::Update() { next(1, {u(this)}); }
void EnvObject::UpdateView(const EnvObjectView& view, s32 index) {
    const auto* w = next(2, {u(this), static_cast<u32>(index)});
    if (std::memcmp(w + 2, &view, sizeof view) != 0) fail("view");
}
s32 EnvObject::GetBlockData(EnvObjectBlockData& data) {
    const auto* w = next(3, {u(this)});
    if (std::memcmp(w + 4, data.pElement, 0x60) != 0 || std::memcmp(w + 16, data.pBounds, 0x50) != 0) fail("block data");
    if (w[2]) data.pElement = reinterpret_cast<const EnvObjectElement*>(w[2]);
    if (w[3]) data.pBounds = reinterpret_cast<const EnvObjectBounds*>(w[3]);
    return static_cast<s32>(w[1]);
}
u32 EnvObject::GetClusterMask() { return static_cast<u32>(next(4, {u(this)})[1]); }
}  // namespace gsys

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        if (k.kind == 0) {
            const bool last = at<gsys::EnvObjectSet>(k.a[0]).UpdateActive();
            if (last != ((k.result & 1) != 0)) fail("result");
        } else {
            at<agl::ViewFrustumCluster>(k.a[0]).AddObject(static_cast<u32>(k.a[1]), static_cast<u32>(k.a[2]), at<nn::util::Float4>(k.a[3]), k.a[4] != 0);
        }
        for (size_t i = k.kind == 0; i < (k.kind == 0 ? k.a.size() : 1); i++)
            for (uint64_t a = k.a[i] + 0x44; a <= k.a[i] + 0x48; a += 4) {
                u32 w;
                std::memcpy(&w, &g_want[a - kData], 4);
                if (at<u32>(a) - w + 1 <= 2) at<u32>(a) = w;
            }
        // (run compares floats by tolerance: here every word must be the engine's)
        if (std::memcmp(g_want.data(), reinterpret_cast<const void*>(kData), g_want.size()) != 0) fail("word");
    });
}
