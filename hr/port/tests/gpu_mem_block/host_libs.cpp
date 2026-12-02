// agl::NewGPUMemBlock (agl_UniformBlockAlloc.cpp) on the cases of emu.py, in place: the calls in order and every byte of
// the block and of the place it returns, exact (the block's vtable pointer and padding apart).
// Build and run: LIBS=1 hr/port/tests/run.sh gpu_mem_block [seed]
#include "port/tests/arena.h"

using namespace arena;

namespace {
uint64_t g_current;
}
namespace agl {
bool AllocGPUMemBlock(GPUMemBlockBase& block, const GPUMemBlockDesc& desc, s32 copies) {
    const auto* w = next(2, {u(&block), u(&desc), static_cast<u32>(copies)});
    at<uint64_t>(u(&block) + 8) = w[3];
    at<uint64_t>(u(&block) + 0x10) = w[4];
    return true;
}
namespace detail {
void* GetThreadHeap() { return reinterpret_cast<void*>(g_current); }
void* AllocHeapMemory(void* heap, u64 size, s32 alignment) {
    return reinterpret_cast<void*>(next(1, {heap ? u(heap) : g_current, size, static_cast<u64>(alignment)})[3]);
}
void InitializeBuffer(void*, BufferOwner, const MemoryPool&, u64, u32) { std::abort(); }
void FinalizeBuffer(void*, BufferOwner) { std::abort(); }
u64 GetBufferAddress(const void*) { std::abort(); }
}  // namespace detail
}  // namespace agl

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        const uint64_t ret = at<uint64_t>(kData + 0x40), block = g_log[0].w[3];
        g_current = at<uint64_t>(kData + 0x48);
        auto engines = [](uint64_t a, size_t n) { std::memcpy(reinterpret_cast<void*>(a), &g_want[a - kData], n); };
        const agl::GPUMemAddress place = agl::NewGPUMemBlock(at<const agl::GPUMemBlockDesc>(k.a[0]));
        at<uint64_t>(ret) = place.offset;
        at<uint32_t>(ret + 8) = place.poolSerial;
        at<uint64_t>(ret + 0x10) = u(place.pPool);
        at<uint64_t>(ret + 0x18) = u(place.pBlock);
        engines(block, 8), engines(block + 0x3b, 5);
        if (std::memcmp(g_want.data(), reinterpret_cast<const void*>(kData), g_want.size()) != 0) {
            fail("word");
            if (std::getenv("ARENA_DEBUG"))
                for (size_t i = 0; i < g_want.size(); i++)
                    if (g_want[i] != at<uint8_t>(kData + i)) { std::printf("block +%#lx place +%#lx\n", kData + i - block, kData + i - ret); break; }
        }
    });
}
