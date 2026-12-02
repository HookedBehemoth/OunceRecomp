// gsys::CreateViewBlocks (gsys_ViewBlocksCreate.cpp, agl_UniformBlock.cpp) on the cases of emu.py, in place: the calls in
// order and every byte, exact. The vtable pointers are the engine's only. Without a heap argument the engine asks for the
// current heap at each allocation; here the heap's new does.
// Build and run: LIBS=1 hr/port/tests/run.sh view_blocks_create [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_EnvUniformBlock.h"
#include "gsys/gsys_ViewCreate.h"
#include "sead/sead_Delegate1.h"

using namespace arena;

namespace {
const Case* g_case;
// The engine's bytes
void engines(uint64_t a, size_t n) { std::memcpy(reinterpret_cast<void*>(a), &g_want[a - kData], n); }
void* allocate(size_t size, sead::Heap* heap, s32 align) {
    return reinterpret_cast<void*>(next(1, {heap ? u(heap) : g_case->a[3], size, static_cast<u32>(align)})[3]);
}
}  // namespace

void* operator new(std::size_t size, sead::Heap* heap, s32 align) { return allocate(size, heap, align); }
void* operator new[](std::size_t size, sead::Heap* heap, s32 align, const std::nothrow_t&) noexcept { return allocate(size, heap, align); }

void agl::UniformBlock::AllocateMemory(sead::Heap* heap, s32 copies, s32 n) {
    const auto* w = next(2, {u(this), u(heap), static_cast<u32>(copies), static_cast<u32>(n)});
    SetCpuAddress(reinterpret_cast<void*>(w[4]));
    SetMemoryPoolOffset(w[4] - kData);
    SetMemoryPool(reinterpret_cast<detail::MemoryPool*>(w[6]));
    SetMemBlock(reinterpret_cast<GPUMemBlockBase*>(w[5]));
    SetElementCount(static_cast<u16>(n));
    SetCopies(static_cast<u8>(copies));
}
namespace gsys {
void RmViewRecord::WriteSceneView(s32 copy) { next(3, {u(this), static_cast<u32>(copy)}); }
const SceneViewLayout& GetSceneViewLayout() { return at<SceneViewLayout>(g_case->a[5]); }
s32 GetSystemTextureId(s32 slot) { return at<s32>(g_case->a[6] + 4 * slot); }
const void* GetDefaultBlock() { return at<const void*>(g_case->a[4] + 0x9a0); }
u8 GetDepthRangeZeroToOne() { return static_cast<u8>(g_case->a[7]); }
}  // namespace gsys

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        g_case = &k;
        g_align = 0x100;
        auto& view = at<gsys::RmViewRecord>(k.a[0]);
        for (int i = 0; i < 2; i++) block(&view.envBlocks[i].block), block(&view.pCameras[i].viewBlock);
        gsys::CreateViewBlocks(view, at<gsys::ViewBlocksSetup>(k.a[1]), reinterpret_cast<sead::Heap*>(k.a[2]));
        for (const auto& s : g_saved) at<uint64_t>(s.first) = s.second;
        if (view.envBlocks.mSize > 0) {
            const auto* layout = view.envBlocks[0].block.GetLayout();
            engines(u(layout) + 0xc, 4);
            for (u32 i = 0; i < layout->memberCapacity; i++) {
                const uint64_t m = u(&layout->pMembers[i]);
                if (i < layout->memberCount) engines(m + 0xb, 1);
                else engines(m, 0xc);
            }
        }
        for (auto& e : view.envBlocks) {
            engines(u(&e), 8), engines(u(&e.onWrite), 8);
            // (the engine sets the delegate's class only: its other words stay)
            engines(u(&e.onWrite) + 8, 0x18);
            engines(u(&e) + 0x2c, 4), engines(u(&e) + 0x4c, 0x34);
        }
        for (u32 i = 0; i < view.cameraCount; i++) {
            auto& c = view.pCameras[i];
            engines(u(&c.frustum), 8), engines(u(&c.viewBlock), 8);
            engines(u(&c.frustum) + 0x26a, 6);
            engines(u(&c.viewBlock) + 0x28, 8), engines(u(&c.viewBlock) + 0x44, 4), engines(u(&c.viewBlock) + 0x4c, 0x34);
        }
        for (auto& t : view.textureTables) engines(u(&t) + 4, 4);
        // (run compares floats by tolerance: here every word must be the engine's)
        if (std::memcmp(g_want.data(), reinterpret_cast<const void*>(kData), g_want.size()) != 0) {
            fail("word");
            if (std::getenv("ARENA_DEBUG"))
                for (size_t i = 0; i < g_want.size(); i++)
                    if (g_want[i] != at<uint8_t>(kData + i)) { std::printf("first byte %#zx env %#lx cam %#lx tab %#lx view %#lx\n", i, u(view.envBlocks.mBuffer) - kData, u(view.pCameras) - kData, u(view.textureTables.mBuffer) - kData, k.a[0] - kData); break; }
        }
    });
}
