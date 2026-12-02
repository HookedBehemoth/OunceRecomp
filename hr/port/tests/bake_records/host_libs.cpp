// Compares gsys::BakeRecordManager::Initialize and Finalize (libs/src/gsys/gsys_BakeRecords.cpp) with the engine's
// storage_block_create and f_83b12590 from emu.py, in place.
// Not compared: the made objects' vtable pointers, and the storage block's +0x8 word, which libs does not know.
// Build and run: LIBS=1 hr/port/tests/run.sh bake_records [seed]
#include <new>

#include "port/tests/arena.h"

#include "gsys/gsys_BakeRecords.h"

using namespace arena;

enum Tag : uint32_t { T_NEW = 1, T_FREE, T_GPU, T_SPAN };

namespace {
std::vector<uint64_t> g_slots, g_buffers;
void* allocate(std::size_t size, int alignment) {
    const uint64_t p = next(T_NEW, {size, static_cast<uint32_t>(alignment)})[2];
    if (size == 0x78) g_slots.push_back(p);
    if (size == 0xd0) g_buffers.push_back(p);
    return reinterpret_cast<void*>(p);
}
void release(void* p) {
    if (in(u(p))) next(T_FREE, {u(p)});
    else std::free(p);
}
bool skip(const Case&, uint32_t off) {
    const uint64_t word = kData + off;
    const auto inside = [word](uint64_t object, std::initializer_list<uint32_t> starts) {
        for (const uint32_t s : starts)
            if (word >= object + s && word < object + s + 8) return true;
        return false;
    };
    for (const uint64_t s : g_slots)
        if (inside(s, {0, 8, 0x38})) return true;
    for (const uint64_t b : g_buffers)
        if (inside(b, {0, 0x40, 0x48})) return true;
    return false;
}
}  // namespace

void* operator new(std::size_t size, sead::Heap*, s32 alignment) { return allocate(size, alignment); }
void* operator new[](std::size_t size, sead::Heap*, s32 alignment, const std::nothrow_t&) noexcept { return allocate(size, alignment); }
void operator delete(void* p) noexcept { release(p); }
void operator delete(void* p, std::size_t) noexcept { release(p); }
void operator delete[](void* p) noexcept { release(p); }
void operator delete[](void* p, std::size_t) noexcept { release(p); }

namespace agl {
bool AllocGPUMemBlock(GPUMemBlockBase& block, const GPUMemBlockDesc& d, s32 copies) {
    const uint64_t* w = next(T_GPU, {u(&block), d.size, u(d.pHeap), d.alignment | static_cast<uint64_t>(d.kind) << 32, d.unk18, d.unk28,
                                     static_cast<uint32_t>(copies)});
    block.SetUp(reinterpret_cast<void*>(w[7]), reinterpret_cast<detail::MemoryPool*>(w[8]), w[9]);
    at<uint8_t>(u(&block) + 0x3a) = 0;   // (the emulator's block has no flags)
    return true;
}
void SetBlockStorage(ShaderStorageBlock& block, const GPUMemSpan& s, u32 size) {
    const uint64_t* w = next(T_SPAN, {u(&block), s.offset, s.poolSerial, u(s.pPool), u(s.pBlock), size});
    std::memcpy(reinterpret_cast<char*>(&block) + 0x20, w + 1, 32);
}
}  // namespace agl

int main(int argc, char** argv) {
    static const gsys::BakeRecordSlot made;
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        g_slots.clear(), g_buffers.clear();
        auto& manager = at<gsys::BakeRecordManager>(k.a[0]);
        if (k.kind == 0) {
            if (manager.Initialize(at<gsys::BakeRecordConfig>(k.a[1])) != static_cast<bool>(k.result & 1)) fail("the result");
            return;
        }
        for (gsys::BakeRecordSlot* pSlot : manager.slots) {
            if (!pSlot) continue;
            g_slots.push_back(u(pSlot));
            put_vtable(u(pSlot), &made);
        }
        if (manager.pBuffer) g_buffers.push_back(u(manager.pBuffer));
        manager.Finalize();
    }, skip);
}
