// The steps of the pipeline's creation (gsys_RenderPipelineCreate.cpp, agl_ViewFrustumClusterData.cpp) on the cases of
// emu.py, in place: the calls in order and every byte, exact. The vtable pointers are the engine's only. Without a heap
// argument the engine asks for the current heap at each allocation; here the heap's new does.
// Build and run: LIBS=1 hr/port/tests/run.sh pipeline_create [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ViewCreate.h"
#include "sead/sead_Delegate1.h"

using namespace arena;

namespace {
void engines(uint64_t a, size_t n) { std::memcpy(reinterpret_cast<void*>(a), &g_want[a - kData], n); }
void* allocate(size_t size, sead::Heap*, s32 align) {
    if (g_pos >= g_log.size() || g_log[g_pos].tag != 1) return fail("call order"), nullptr;
    const uint64_t heap = g_log[g_pos].w[0];
    return reinterpret_cast<void*>(next(1, {heap, size, static_cast<u32>(align)})[3]);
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
void gsys::RmViewRecord::Create(u32 slot, const ViewSetup& s, const ViewHeaps& heaps) {
    auto w = [](s32 v) { return static_cast<uint64_t>(static_cast<u32>(v)); };
    next(3, {u(this), slot, s.envBlockCount, s.envUserDataSize, w(s.occluderWidth), w(s.occluderHeight), w(s.cluster.sizeX), w(s.cluster.sizeY),
             w(s.cluster.sizeZ), s.cluster.objectMask, s.cluster.types, w(s.cluster.elementCount), s.cluster.gate, w(s.drawListCapacity), u(&heaps)});
}
// (linked by the block's inline barrier, never reached)
void nn::gfx::CommandBuffer::Barrier(unsigned int) { std::abort(); }

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        auto& pipeline = at<gsys::RenderPipeline>(k.a[0]);
        auto& heaps = at<gsys::ViewHeaps>(k.a[1]);
        if (k.kind == 0) {
            pipeline.CreateEnvObjectBlocks(heaps.pHeap);
        } else {
            pipeline.CreateViews(heaps);
            pipeline.CreateViewClaims(static_cast<s32>(k.a[2]), heaps.pHeap);
        }
        for (const auto& s : g_saved) at<uint64_t>(s.first) = s.second;
        // the new blocks' vtable pointer, padding, and what Declare leaves unset in the layout
        for (const Entry& e : g_log) {
            if (e.tag == 1 && e.w[1] == 0x90) {
                const uint64_t b = e.w[3];
                engines(b, 8), engines(b + 0x28, 8), engines(b + 0x44, 4), engines(b + 0x4c, 0x34), engines(b + 0x8c, 4);
                const auto* layout = at<agl::ShaderStorageBlock>(b).GetLayout();
                engines(u(layout) + 0xc, 4);
                for (u32 i = 0; i < layout->memberCapacity; i++) engines(u(&layout->pMembers[i]) + 0xb, 1);
            }
        }
        // (run compares floats by tolerance: here every word must be the engine's)
        if (std::memcmp(g_want.data(), reinterpret_cast<const void*>(kData), g_want.size()) != 0) {
            fail("word");
            if (std::getenv("ARENA_DEBUG"))
                for (size_t i = 0; i < g_want.size(); i++)
                    if (g_want[i] != at<uint8_t>(kData + i)) { std::printf("kind %u first byte %#zx pipeline +%#lx view +%#lx\n", k.kind, i, kData + i - k.a[0], kData + i - u(pipeline.pViews)); break; }
        }
    });
}
