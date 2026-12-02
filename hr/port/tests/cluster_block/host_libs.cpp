// agl::ViewFrustumCluster::WriteBlock (agl_ViewFrustumClusterBlock.cpp) on the cases of emu.py, in place: the calls in
// order and every word; integers exact, the header's computed floats within libs_compare's tolerance.
// Where the engine's words are not defined: the counters' block takes whole vectors of a stack array that is written only
// as far as the counters go, so the words past the last counter are passed over.
// 1500 cases, seeds 1..3: 0 differ. 401 of 407 instructions (the rest: the stack check, a non-finite depth ratio, an
// impossible count). 12 planted bugs, all caught. Member types past the stride table (20 and up) are not given.
// Build and run: LIBS=1 hr/port/tests/run.sh cluster_block [seed]
#include "port/tests/arena.h"

#include "agl/agl_ViewFrustumCluster.h"

using namespace arena;

namespace {
constexpr uint32_t kHeader = 0x390, kFloats[] = {0x20, 0x24, 0x28, 0x2c, 0x30, 0x34, 0x38, 0x40, 0x44, 0x50, 0x54, 0x58};

/// The words that may be off in the last bits, and the undefined ones
bool passes(const Case& k, uint32_t off) {
    const auto& cluster = at<agl::ViewFrustumCluster>(k.a[0]);
    const uint64_t word = kData + off, copy = u(cluster.headerBlock.GetCpuAddress());
    for (const uint64_t header : {k.a[0] + kHeader, copy + cluster.headerBlock.GetLayout()->pMembers[0].offset})
        for (const uint32_t f : kFloats)
            if (word == header + f) return libs_compare::near(at<uint32_t>(word), g_want_word);
    const uint64_t counters = u(cluster.headerBlock.GetMemberData(2)), stride = 4 * cluster.headerBlock.GetMemberStride(2);
    for (uint32_t i = static_cast<uint32_t>(k.a[1]); i < (cluster.types + 3u) / 4 * 4; i++)
        if (word == counters + i / 4 * stride + i % 4 * 4) return true;
    return false;
}
}  // namespace

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        auto& cluster = at<agl::ViewFrustumCluster>(k.a[0]);
        static const agl::UniformBlock uniform;
        static const agl::ShaderStorageBlock storage;
        put_vtable(u(&cluster.headerBlock), &uniform);
        put_vtable(u(&cluster.indexBlock), &storage);
        cluster.WriteBlock();
    }, passes);
}
