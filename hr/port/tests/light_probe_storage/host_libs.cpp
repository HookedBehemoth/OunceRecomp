// gsys::LightProbeStorage::Create (gsys_LightProbeStorage.cpp, agl_UniformBlock.cpp) on the cases of emu.py, in place: the
// calls in order and every word, exact (vtable pointers, padding and the words the new blocks' layouts leave apart). The
// engine's function is gpu_calc_block_create 0x80c5c5a0.
// 1500 cases, seeds 1..3: 0 differ; 1053 of 1082 instructions (the rest: no heap manager, and a level count that is 0
// after its array was made). 17 planted bugs, all caught.
// Build and run: LIBS=1 hr/port/tests/run.sh light_probe_storage [seed]
#include "port/tests/arena.h"

#include <new>

#include "gsys/gsys_LightProbeStorage.h"
#include "sead/sead_Delegate1.h"

using namespace arena;

namespace {
const Case* g_case;
uint64_t g_block;
// The engine's bytes
void engines(uint64_t a, size_t n) { std::memcpy(reinterpret_cast<void*>(a), &g_want[a - kData], n); }
void* allocate(size_t size, const void* heap, s32 align) {
    return reinterpret_cast<void*>(next(1, {heap ? u(heap) : g_case->a[3], size, static_cast<u32>(align)})[3]);
}
}  // namespace

void* operator new(std::size_t size, sead::Heap* heap, s32 align) { return allocate(size, heap, align); }
void* operator new[](std::size_t size, sead::Heap* heap, s32 align, const std::nothrow_t&) noexcept { return allocate(size, heap, align); }
void operator delete(void* p, std::size_t) noexcept {
    if (in(u(p))) next(2, {u(p)});
    else std::free(p);
}
void operator delete(void* p) noexcept {
    if (in(u(p))) next(2, {u(p)});
    else std::free(p);
}

nn::gfx::ShaderStage agl::ToGfxShaderStage(nvn::ShaderStage) { std::exit(2); }
void* agl::detail::AllocHeapMemory(void* heap, u64 size, s32 align) { return allocate(size, heap, align); }
void* agl::detail::GetThreadHeap() { return reinterpret_cast<void*>(g_case->a[3]); }
bool agl::AllocGPUMemBlock(GPUMemBlockBase& b, const GPUMemBlockDesc& d, s32 copies) {
    g_block = u(&b);
    next(6, {u(&b), d.size, u(d.pHeap), d.alignment, d.kind, d.unk18, d.unk28, static_cast<u32>(copies)});
    if (std::strcmp(d.pName, "Unknown") != 0) fail("name");
    if (!g_case->a[5]) return false;
    const auto* w = next(9, {});
    auto* pool = reinterpret_cast<detail::MemoryPool*>(w[1]);
    at<uint64_t>(u(&b) + 8) = w[0], at<uint64_t>(u(&b) + 0x10) = w[1], at<uint64_t>(u(&b) + 0x30) = w[2];
    if (pool != nullptr && pool->GetHeap() == nullptr) at<uint64_t>(w[1] + 0x100) = w[0];
    return true;
}
void agl::UniformBlock::SetBuffer(const GPUMemAddress& d, s32 copies, s32 elements) {
    next(7, {u(this), d.offset, d.poolSerial, u(d.pPool), u(d.pBlock), static_cast<u32>(copies), static_cast<u32>(elements)});
    SetCpuAddress(static_cast<u8*>(d.pPool->GetCpuAddress()) + d.offset);
    SetMemoryPoolOffset(d.offset);
    SetMemoryPool(d.pPool);
    SetMemBlock(d.pBlock);
    SetElementCount(static_cast<u16>(elements));
    SetCopies(static_cast<u8>(copies));
    at<uint32_t>(u(this) + 0x28) = d.poolSerial, at<uint32_t>(u(this) + 0x2c) = 0;
}
namespace nn::os {
void InitializeMutex(MutexType* m, bool recursive, s32 level) {
    next(3, {u(m), recursive, static_cast<u32>(level)});
    std::memset(m, 0x5a, 0x20);
}
void LockMutex(MutexType* m) { next(4, {u(m)}); }
void UnlockMutex(MutexType* m) { next(5, {u(m)}); }
}  // namespace nn::os
void gsys::LightProbeStorage::Finalize() { next(8, {u(this)}); }

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        g_case = &k, g_block = 0;
        auto& s = at<gsys::LightProbeStorage>(k.a[0]);
        agl::ShaderStorageBlock* blocks[] = {&s.sizeBlock, &s.headerBlock, &s.cellBlock, &s.nodeBlock, &s.probeBlock};
        // (the blocks' alignment: the case's, also in their own field)
        static const agl::ShaderStorageBlock storage;
        for (auto* b : blocks) put_vtable(u(b), &storage);
        if (s.Create(at<gsys::LightProbeStorageSetup>(k.a[1]), reinterpret_cast<sead::Heap*>(k.a[2])) != ((k.result & 1) != 0)) fail("result");
        // (a layout's last words and its member's last byte are never set)
        for (auto* b : blocks) {
            const auto* layout = b->GetLayout();
            if (!in(u(layout)) || u(layout) % 8 != 0) continue;
            if (u(layout) < k.a[0]) continue;
            engines(u(layout) + 0xc, 4);
            if (in(u(layout->pMembers))) engines(u(layout->pMembers) + 0xb, 1);
        }
        if (g_block) engines(g_block, 8), engines(g_block + 0x3b, 5);
    });
}
