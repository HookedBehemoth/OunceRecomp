// gsys::RmViewRecord::Create (gsys_ViewCreate.cpp) on the cases of emu.py, in place, with the same heap: the calls in order
// and every word, exact. What the engine leaves unset in new memory is passed over: a draw entry's bytes 1..7, the word
// after the view's effect group count.
// Build and run: LIBS=1 hr/port/tests/run.sh view_create [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_ViewCreate.h"
#include "sead/sead_Delegate1.h"

using namespace arena;

namespace {
void* allocate(size_t size, const sead::Heap* pHeap, s32 alignment) {
    return reinterpret_cast<void*>(next(1, {u(pHeap), size, static_cast<uint64_t>(alignment)})[3]);
}
}  // namespace

void* operator new(std::size_t size, sead::Heap* pHeap, s32 alignment) { return allocate(size, pHeap, alignment); }
void* operator new[](std::size_t size, sead::Heap* pHeap, s32 alignment, const std::nothrow_t&) noexcept { return allocate(size, pHeap, alignment); }
void agl::ViewFrustumCluster::Create(const ViewFrustumClusterSetup& setup, sead::Heap* pHeap) { next(6, {u(this), u(&setup), u(pHeap)}); }
namespace gsys {
void BindVfxDefaultTextures() { next(2, {}); }
void CreateViewBlocks(RmViewRecord& view, const ViewBlocksSetup& s, sead::Heap* pHeap) {
    next(3, {u(&view), s.envBlockCount, s.cameraCount, s.textureTableCount, s.copies, s.envUserDataSize, u(pHeap)});
    // what the engine's made: the arena after the call has the same cameras
    std::memcpy(&view.cameraCount, &g_want[u(&view.cameraCount) - kData], 4);
    std::memcpy(static_cast<void*>(&view.pCameras), &g_want[u(&view.pCameras) - kData], 8);
}
void RmViewRecord::BeginFrame(bool draw, s32 copy) { next(4, {u(this), draw, 0, static_cast<u32>(copy)}); }
void GridOccluder::Create(s32 width, s32 height, sead::Heap* pHeap, sead::Heap* pDebugHeap) {
    next(5, {u(this), static_cast<u32>(width), static_cast<u32>(height), u(pHeap), u(pDebugHeap)});
}
}  // namespace gsys

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        auto& view = at<gsys::RmViewRecord>(k.a[0]);
        view.Create(static_cast<u32>(k.a[1]), at<gsys::ViewSetup>(k.a[2]), at<gsys::ViewHeaps>(k.a[3]));
        auto pass = [](uint64_t a, size_t n) { std::memcpy(reinterpret_cast<void*>(a), &g_want[a - kData], n); };
        pass(u(view.pShadowHolder) + 0xfc, 4);
        for (const Entry& e : g_log)
            if (e.tag == 1 && e.w[3] != 0 && e.w[1] % 16 == 0 && e.w[1] != 0x108)
                for (uint64_t o = 0; o < e.w[1]; o += 16) pass(e.w[3] + o + 1, 7);
        // (run compares floats by tolerance: here every word must be the engine's)
        if (std::memcmp(g_want.data(), reinterpret_cast<const void*>(kData), g_want.size()) != 0) {
            for (size_t i = 0; i < g_want.size() && std::getenv("ARENA_DEBUG"); i++)
                if (g_want[i] != at<uint8_t>(kData + i)) { std::printf("byte +%#zx (view +%#zx)\n", i, i + kData - k.a[0]); break; }
            fail("word");
        }
    });
}
