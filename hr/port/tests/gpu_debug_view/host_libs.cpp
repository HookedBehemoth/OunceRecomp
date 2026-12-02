// Compares gsys::ViewWorkEnd::BeginView (libs/src/gsys/gsys_GpuDebug.cpp) with the engine's 0x807ce630 from emu.py, in
// place. The line callback, the cache calls, the +0xd8 object's step and the default block are stand-ins, logged.
// Every word is compared exactly but the events' five depths: the engine fuses a product with a sum, so a depth may be
// one rounding of the product off; with the product at most |range| = 5000 the absolute bound is
// 2 * 5000 * 2^-24 = 6e-4 for depths within the view (larger depths: the part is large, the relative bound 4 * 2^-24).
// Coverage 480 / 480. Planted bugs 171 / 182; the others change nothing: limits that no index reaches (line 16 and more,
// a target index past the count), loops or arrays one longer (the extra word is padding or 0), an equal value set again.
// Build and run: LIBS=1 hr/port/tests/run.sh gpu_debug_view [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ViewCreate.h"

using namespace arena;

enum Tag : uint32_t { T_INVALIDATE = 1, T_READ, T_EVENT, T_D8, T_DEFAULT };

namespace agl::detail {
void InvalidateMappedRange(MemoryPool* p, s64 offset, s64 size) { next(T_INVALIDATE, {u(p), (uint64_t)offset, (uint64_t)size}); }
}  // namespace agl::detail

namespace nn::gfx {
void CommandBuffer::Barrier(u32) { std::abort(); }   // never called
}  // namespace nn::gfx

namespace gsys {
void ViewWorkEndD8::Update() { next(T_D8, {u(this)}); }
const void* GetDefaultBlock() { next(T_DEFAULT, {}); return reinterpret_cast<const void*>(0x10000020ull); }
}  // namespace gsys

struct DebugBlock final : agl::ShaderStorageBlock {
    u32 GetAlignment() const override { return g_align; }
    void BeginCpuRead(u32 size) const override { next(T_READ, {u(this), size}); }
};

struct Callback final : sead::IDelegate1<gsys::GpuDebugEvent&> {
    void invoke(gsys::GpuDebugEvent& event) override {
        const uint64_t* w = next(T_EVENT, {u(this)});
        uint32_t got[24];
        std::memcpy(got, &event, sizeof got);
        for (int i = 0; i < 24; i++) {
            if (i == 5 || i == 17 || i == 23) continue;   // (padding: the engine's stack)
            const uint32_t want = static_cast<uint32_t>(w[1 + i]);
            if (got[i] == want) continue;
            const bool isFloat = i == 9 || i == 11 || i == 12 || i == 13 || i == 15;   // (the depths)
            const float a = std::bit_cast<float>(got[i]), b = std::bit_cast<float>(want);
            if (!isFloat || !(std::fabs(a - b) <= std::max(6e-4f, 2.4e-7f * std::fabs(b)))) {
                if (std::getenv("ARENA_DEBUG")) std::printf("event word %d: engine %08x libs %08x\n", i, want, got[i]);
                fail("event");
            }
        }
    }
    bool isNoDummy() const override { return true; }
    sead::IDelegate1<gsys::GpuDebugEvent&>* clone(sead::Heap*) const override { return nullptr; }
};

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        auto& object = at<gsys::ViewWorkEnd>(k.a[0]);
        static const DebugBlock blocks;
        static const Callback callback;
        put_vtable(u(&object.lineCallback), &callback);
        for (u32 v = 0; v < object.debugViewCount; v++) {
            gsys::GpuDebugView& view = object.pDebugViews[v];
            put_vtable(u(&view.block), &blocks);
            for (s32 t = 0; t < view.targetCount; t++) put_vtable(u(&view.pTargets[t].blocks), &blocks);
        }
        object.BeginView(at<gsys::RmViewRecord>(k.a[1]));
    });
}
