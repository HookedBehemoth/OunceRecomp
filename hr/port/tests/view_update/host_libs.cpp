// gsys::RenderPipeline::UpdateViews and the listener's default jobs (gsys_RenderPipelineUpdate.cpp) on the cases of emu.py,
// in place: the calls in order and every word, exact. The cores' handler lists are made here at the engine's addresses.
// Build and run: LIBS=1 hr/port/tests/run.sh view_update [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_RenderPipeline.h"

using namespace arena;

namespace {
constexpr uint64_t kGlobals = 0x84eb5000, kFrame = 0x84eb56f0, kView = 0x84eb58d0;
bool g_view;
struct Handler final : sead::IDelegate1<gsys::FrameJobEvent&> {
    void invoke(gsys::FrameJobEvent& e) override { next(7, {u(this), u(e.pPipeline), e.stage | u64(e.listenerId) << 32, static_cast<u32>(e.index)}); }
    sead::IDelegate1<gsys::FrameJobEvent&>* clone(sead::Heap*) const override { return nullptr; }
    bool isNoDummy() const override { return true; }
};
struct ViewHandler final : sead::IDelegate1<gsys::ViewJobEvent&> {
    void invoke(gsys::ViewJobEvent& e) override { next(7, {u(this), u(e.pPipeline), u(e.pView), e.stage, e.listenerId, e.index}); }
    sead::IDelegate1<gsys::ViewJobEvent&>* clone(sead::Heap*) const override { return nullptr; }
    bool isNoDummy() const override { return true; }
};
struct Listener final : gsys::RenderPipelineListener {
    void OnViewEvent(u32, gsys::RenderPipeline&, gsys::RmViewRecord&) override {}
};
struct OwnListener final : gsys::RenderPipelineListener {
    void OnViewEvent(u32, gsys::RenderPipeline&, gsys::RmViewRecord&) override {}
    void OnFrameJob(u32 stage, gsys::RenderPipeline& p, s32 index) override { next(8, {u(this), stage, u(&p), static_cast<u32>(index)}); }
};
const Handler g_handler;
const ViewHandler g_viewHandler;
const Listener g_listener;
const OwnListener g_own;

// The case's lists (its words are at the arena's start): each core's empty but one's
void make_lists() {
    const auto* w = reinterpret_cast<const uint64_t*>(kData + 0x40);
    const uint64_t base = w[0], offset = w[1], count = w[2];
    for (uint64_t core = 0; core < 6; core++) {
        auto& list = at<gsys::JobEventHandlerList<gsys::FrameJobEvent>>(base + 0x50 * core);
        list.handlers.init(static_cast<s32>(offset));
        if (core != w[6]) continue;
        sead::ListNode* last = &list.handlers.head;
        for (uint64_t i = 0; i < count; i++) {
            auto* node = &at<sead::ListNode>(w[3 + i] + offset);
            last->next = node;
            last = node;
            put_vtable(w[3 + i] + 8, base == kView ? static_cast<const void*>(&g_viewHandler) : &g_handler);
        }
        // (the nodes' own links, in the arena, are the engine's: the last one's is the list's head)
    }
}
}  // namespace

namespace nn::os {
void LockMutex(MutexType* m) { next(3, {u(m)}); }
void UnlockMutex(MutexType* m) { next(4, {u(m)}); }
void YieldThread() { next(5, {}); }
}  // namespace nn::os
namespace gsys {
nn::os::TlsSlot GetCoreIndexSlot() { return {0}; }
u32 GetCoreIndex(nn::os::TlsSlot) {
    next(1, {});
    if (g_pos < g_log.size() && g_log[g_pos].tag == 2) next(2, {});
    return static_cast<u32>(at<uint64_t>(kData + 0x78));
}
bool EnvObjectSet::UpdateActive() { next(6, {u(this)}); return false; }
JobEventHandlerList<FrameJobEvent>* GetFrameJobHandlers() { return &at<JobEventHandlerList<FrameJobEvent>>(kFrame); }
JobEventHandlerList<ViewJobEvent>* GetViewJobHandlers() { return &at<JobEventHandlerList<ViewJobEvent>>(kView); }
}  // namespace gsys

int main(int argc, char** argv) {
    if (mmap(reinterpret_cast<void*>(kGlobals), 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != reinterpret_cast<void*>(kGlobals)) return 2;
    return run(argc, argv, [](const Case& k) {
        make_lists();
        auto listener = [&](uint64_t a, bool own) {
            put_vtable(a, own ? static_cast<const void*>(&g_own) : &g_listener);
            return reinterpret_cast<gsys::RenderPipelineListener*>(a);
        };
        if (k.kind == 0) {
            listener(k.a[3], k.a[2] != 0);
            at<gsys::RenderPipeline>(k.a[0]).UpdateViews(at<gsys::RenderViewUpdateArg>(k.a[1]));
        } else if (k.kind == 1) {
            listener(k.a[0], false)->OnFrameJob(static_cast<u32>(k.a[1]), at<gsys::RenderPipeline>(k.a[2]), static_cast<s32>(k.a[3]));
        } else {
            listener(k.a[0], false)->OnViewJob(static_cast<u32>(k.a[1]), at<gsys::RenderPipeline>(k.a[2]), at<gsys::RmViewRecord>(k.a[3]), static_cast<u32>(k.a[4]));
        }
        for (const auto& v : g_saved) std::swap(at<uint64_t>(v.first), const_cast<uint64_t&>(v.second));
        if (std::memcmp(g_want.data(), reinterpret_cast<const void*>(kData), g_want.size()) != 0) fail("word");
        for (const auto& v : g_saved) std::swap(at<uint64_t>(v.first), const_cast<uint64_t&>(v.second));
    });
}
