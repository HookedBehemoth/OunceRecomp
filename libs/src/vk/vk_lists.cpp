// Command lists lifecycle and stats (vk_CommandList.h). Commands are recorded directly via vk_Commands.cpp's
// functions with zero NOP_* serialization/decoding for per-frame lists. Load-time pre-recorded lists (l->packet) keep a
// compact typed command stream expanded into each caller at vk::CallLists.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

#include "host/host_Log.h"
#include "vk_assets.h"
#include "vk_check.h"
#include "vk_cmd.h"
#include "vk_compute.h"
#include "vk_counters.h"
#include "vk_draw.h"
#include "vk_dump.h"
#include "vk_internal.h"
#include "vk_dlist.h"
#include "vk_lists.h"
#include "vk_pass.h"
#include "vk_query.h"

namespace hsd {

/// A new list's serial (List::serial)
static uint32_t list_serial() {
    static std::atomic<uint32_t> n{0};
    return n.fetch_add(1, std::memory_order_relaxed) + 1;
}
namespace {

static_assert(CMD_COUNT_ == 53, "CmdKind changed: update kCmdNames below");
const char* const kCmdNames[CMD_COUNT_] = {
    "CALL",
    "SIGNAL_EVENT", "WAIT_EVENT", "BARRIER",
    "REPORT_COUNTER", "RESET_COUNTER", "SET_RENDER_ENABLE", "SET_RENDER_ENABLE_COND",
    "", "CLEAR_BUF", "UPDATE_UB", "",
    "COPY_B2T", "COPY_T2B", "COPY_T2T",
    "CLEAR_COLOR", "CLEAR_DS", "CLEAR_TEX",
    "SET_RT", "VIEWPORTS", "SCISSOR", "DEPTH_RANGE",
    "BIND_PROGRAM", "BIND_BLEND", "BIND_COLOR", "BIND_CHMASK",
    "BIND_MS", "BIND_POLY", "BIND_DS",
    "BLEND_COLOR", "STENCIL", "POLY_OFFSET",
    "DEPTH_CLAMP", "RASTER_DISCARD", "PRIMITIVE_RESTART",
    "BIND_VATTR", "BIND_VSTREAM", "BIND_VBUF",
    "BIND_UBO", "BIND_SSBO", "",
    "BIND_TEX", "", "BIND_IMG",
    "", "", "PUSH_CONST",
    "DRAW_ARRAYS", "DRAW_ELEMENTS", "DRAW_INDIRECT", "DRAW_MESH",
    "DISPATCH", "DISPATCH_INDIRECT",
};

constexpr int kLoadKinds = (int)nn::gfx::LoadListKind::BindingCache + 1;
constexpr uint32_t kEmitEvery = 16;
struct EmitTicks;
ThreadCounters<EmitTicks, 2 * kListKinds> st_ticks;   // (direct cmd recording by kind, then vk::CallLists's)
thread_local uint32_t my_pick = 0x9E3779B9u;
void call_ticks(uint32_t kind, uint64_t t) { st_ticks.add(kListKinds + (int)kind, (int64_t)t); }
double tsc_per_ns() {
    static const double r = [] {
        const auto a = std::chrono::steady_clock::now();
        const uint64_t t = __builtin_ia32_rdtsc();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        const double ns = (double)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - a).count();
        return (double)(__builtin_ia32_rdtsc() - t) / ns;
    }();
    return r;
}
std::atomic<int64_t> st_pkt_bytes{0}, st_pkt_lists{0};
enum { PK_CALLS, PK_OPS, PK_NESTED, PK_COUNT };
struct PacketStats;
ThreadCounters<PacketStats, PK_COUNT> st_pkt;   // (packets expanded at their calls)
std::atomic<int64_t> st_ops[CMD_COUNT_], st_kinds[kListKinds], st_calls{0}, st_live{0}, st_dropped{0}, st_uncalled{0};
std::mutex jobs_mu;
std::vector<List*> jobs_new, jobs_old;   // (job lists with draws, ended since the last present and the one before: lists_present)

const char* const kLoadKindNames[kLoadKinds] = {"", " (vertex list)", " (draw list)", " (binding cache)"};

/// The lists by kind and load kind, since the start
struct Site {
    std::atomic<int64_t> n{0}, submitted{0}, self_submitted{0};
    int64_t last_n = 0;
};
constexpr int kSites = kListKinds * kLoadKinds;
Site sites[kSites];
struct SiteCalls;
ThreadCounters<SiteCalls, kSites * kListKinds> site_calls;
int32_t site_note(const nn::gfx::CommandListInfo& i) {
    const int32_t k = (int32_t)i.kind * kLoadKinds + (int32_t)i.loadKind;
    if (sites[k].n.fetch_add(1, std::memory_order_relaxed) == 0)
        logf("direct: a list of kind %s%s begun", kListKindNames[(int)i.kind], kLoadKindNames[(int)i.loadKind]);
    return k;
}
}  // namespace

bool list_cmd_timed() {
    uint32_t x = my_pick;
    x ^= x << 13, x ^= x >> 17, x ^= x << 5;
    my_pick = x;
    return x % kEmitEvery == 0;
}
void list_cmd_ticks(uint32_t kind, uint64_t t) { st_ticks.add((int)kind, (int64_t)t * kEmitEvery); }

void list_ref(List* l) { l->refs.fetch_add(1, std::memory_order_relaxed); }
void list_unref(List* l) {
    if (l->refs.fetch_sub(1, std::memory_order_acq_rel) != 1) return;
    std::vector<List*> work{l};
    while (!work.empty()) {
        List* x = work.back();
        work.pop_back();
        for (const FrameOp& o : x->ops)
            if (o.kind == FrameOpKind::Call && o.callee->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) work.push_back(o.callee);
        draw_list_free(x);
        compute_list_free(x);
        query_list_free(x);
        memory_list_free(x);
        if (List* d = x->submitted.load(std::memory_order_acquire); d && d->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) work.push_back(d);
        if (x->packet && x->ended) st_pkt_bytes.fetch_sub((int64_t)x->pkt.size(), std::memory_order_relaxed), st_pkt_lists.fetch_sub(1, std::memory_order_relaxed);
        if (x->slot) cmd_slot_drop(x->slot);
        dump_free(x->dumps);
        if (x->dl) dlist_free(x);
        if (x->counted) mem_account_main(MO_M_LISTS, -(int64_t)x->counted);
        delete x;
        st_live.fetch_sub(1, std::memory_order_relaxed);
    }
}
std::atomic<int64_t> st_drawn_submitted{0};
void list_submitted(const List* l) {
    sites[l->site].submitted.fetch_add(1, std::memory_order_relaxed);
}
List* list_for_submit(List* l) {
    if (!l->packet || !l->ended || !l->pkt_ops) return l;
    st_drawn_submitted.fetch_add(1, std::memory_order_relaxed);
    if (List* d = l->submitted.load(std::memory_order_acquire)) return d;
    if (sites[l->site].self_submitted.fetch_add(1, std::memory_order_relaxed) == 0) {
        char b[400];
        int k = std::snprintf(b, sizeof b, "kind %s%s, %u ops:", kListKindNames[l->kind()],
                              kLoadKindNames[l->site % kLoadKinds], l->pkt_ops);
        for (int i = 0; i < CMD_COUNT_ && k < 360; i++)
            if (l->counts[i]) k += std::snprintf(b + k, sizeof b - k, " %s %u", kCmdNames[i], l->counts[i]);
        logf("direct: a packet submitted by itself, drawn as an immediate list: %s", b);
    }
    nn::gfx::CommandListInfo info = l->info;
    info.kind = ListKind::Immediate;
    List* d = new List;
    d->info = info, d->rec = true, d->serial = list_serial(), d->site = site_note(info);
    dlist_begin(d);
    st_live.fetch_add(1, std::memory_order_relaxed);
    vk::CallLists(d, 1, &l);
    vk::EndList(d);
    List* none = nullptr;
    if (l->submitted.compare_exchange_strong(none, d, std::memory_order_acq_rel)) return d;
    list_unref(d);
    return none;
}
void list_flatten(const List* l, std::vector<const FrameOp*>& out) {
    for (const FrameOp& o : l->ops) {
        if (o.kind == FrameOpKind::Call) list_flatten(o.callee, out);
        else out.push_back(&o);
    }
}

void list_items(const List* l, std::vector<SubItem>& out, std::vector<CmdSlot*>& slots, std::vector<DumpItem*>* dumps) {
    for (const List* j : l->executed)
        if (j->slot) slots.push_back(j->slot);
    if (l->has_cmds && l->slot) slots.push_back(l->slot);
    size_t oi = 0;
    auto ops_to = [&](size_t seg) {
        for (; oi < l->ops.size() && l->ops[oi].seg <= seg; oi++) {
            const FrameOp& o = l->ops[oi];
            if (o.kind != FrameOpKind::Call) out.push_back({&o, VK_NULL_HANDLE});
            else if (!o.callee->has_cmds) list_items(o.callee, out, slots, dumps);
        }
    };
    if (l->has_cmds)
        for (size_t i = 0; i < l->segs.size(); i++) {
            ops_to(i);
            const Seg& s = l->segs[i];
            if (s.callee) {
                list_items(s.callee, out, slots, dumps);
                continue;
            }
            out.push_back({nullptr, s.cb, l->slot ? l->slot->on_compute : l->on_compute});
            if (dumps)
                for (DumpItem* d : l->dumps)
                    if (d->cb == s.cb) dumps->push_back(d);
        }
    ops_to(SIZE_MAX);
}

void list_buffers(const List* l, std::vector<VkCommandBuffer>& out, std::vector<CmdSlot*>& slots, std::vector<DumpItem*>* dumps) {
    for (const List* j : l->executed)
        if (j->slot) slots.push_back(j->slot);
    if (!l->has_cmds) return;
    if (l->slot) slots.push_back(l->slot);
    for (const Seg& s : l->segs) {
        if (s.callee) {
            list_buffers(s.callee, out, slots, dumps);
            continue;
        }
        out.push_back(s.cb);
        if (dumps)
            for (DumpItem* d : l->dumps)
                if (d->cb == s.cb) dumps->push_back(d);
    }
}

void lists_stats(char* out, size_t cap, double frames) {
    int k = std::snprintf(out, cap, "lists a frame:");
    for (int i = 1; i < kListKinds; i++)
        k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, " %s %.1f", kListKindNames[i], st_kinds[i].exchange(0) / frames);
    double all = 0, by[kListKinds], calls[kListKinds];
    for (int i = 0; i < kListKinds; i++) {
        by[i] = st_ticks.take(i) / tsc_per_ns() / 1e6 / frames, calls[i] = st_ticks.take(kListKinds + i) / tsc_per_ns() / 1e6 / frames;
        all += by[i];
    }
    k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, ", %.3f ms a frame in cmd_api (all recording threads, one op in %u timed; by kind:", all, kEmitEvery);
    for (int i = 0; i < kListKinds; i++)
        if (by[i] > 0) k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, " %s %.3f", kListKindNames[i], by[i]);
    k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, "; in vk::CallLists by the caller's kind:");
    for (int i = 0; i < kListKinds; i++)
        if (calls[i] > 0) k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, " %s %.3f", kListKindNames[i], calls[i]);
    k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, "); packets: %lld live (%.1f MB), %.1f calls a frame expanding %.1f ops, "
                       "%.1f called by packets (in place)", (long long)st_pkt_lists.load(),
                       st_pkt_bytes.load() / 1048576.0, st_pkt.take(PK_CALLS) / frames, st_pkt.take(PK_OPS) / frames,
                       st_pkt.take(PK_NESTED) / frames);
    k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, ", calls %.1f; %lld lists live, %lld dropped unended, %lld job lists with draws never called, "
                       "%.1f packets submitted by themselves (drawn as immediate lists); cmds a frame:",
                       st_calls.exchange(0) / frames, (long long)st_live.load(), (long long)st_dropped.load(), (long long)st_uncalled.load(),
                       st_drawn_submitted.exchange(0) / frames);
    for (int i = 0; i < CMD_COUNT_; i++) {
        const int64_t n = st_ops[i].exchange(0);
        if (n) k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, " %s %.1f", kCmdNames[i], n / frames);
    }
}
void sites_stats(char* out, size_t cap, double frames) {
    int k = std::snprintf(out, cap, "lists by kind, a frame (since the start; called by kind, submitted):");
    for (int i = 0; i < kSites; i++) {
        Site& s = sites[i];
        const int64_t n = s.n.load(std::memory_order_relaxed);
        if (!n) continue;
        k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, " %s%s %.2f (%lld;", kListKindNames[i / kLoadKinds],
                           kLoadKindNames[i % kLoadKinds], (n - s.last_n) / frames, (long long)n);
        s.last_n = n;
        for (int c = 0; c < kListKinds; c++)
            if (const int64_t b = site_calls.total(i * kListKinds + c))
                k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, " by %s %lld", kListKindNames[c], (long long)b);
        k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, " submitted %lld);", (long long)s.submitted.load());
    }
}

}  // namespace hsd

using namespace hsd;

nn::gfx::NativeCommandList* vk::BeginList(const nn::gfx::CommandListInfo& info) {
    List* l = new List;
    l->info = info;
    l->serial = list_serial();
    l->site = site_note(info);
    l->packet = info.kind == ListKind::Load;
    l->rec = !l->packet && info.kind != ListKind::Job;
    l->on_compute = info.kind == ListKind::Compute;
    l->dirty = l->on_compute ? (List::DIRTY_COMPUTE | List::DIRTY_XFER) : List::DIRTY_ALL;
    if (info.kind == ListKind::Job) pass_job_begin(l);
    dlist_begin(l);
    st_live.fetch_add(1, std::memory_order_relaxed);
    return l;
}

void vk::CallLists(NativeCommandList* l, s32 count, NativeCommandList* const* ppLists) {
    const uint64_t t0 = __builtin_ia32_rdtsc();
    struct Timed {
        uint32_t kind;
        uint64_t t0;
        ~Timed() { call_ticks(kind, __builtin_ia32_rdtsc() - t0); }
    } timed{l->kind(), t0};
    for (s32 i = 0; i < count; i++) {
        List* c = ppLists[i];
        if (c->packet) {
            l->counts[CMD_CALL]++;
            site_calls.add(c->site * kListKinds + (int)l->kind());
            if (!c->ended) host::Fatal("a list of kind %s is called before it is ended", kListKindNames[c->kind()]);
            if (l->packet) {
                l->pkt.insert(l->pkt.end(), c->pkt.begin(), c->pkt.end());
                l->programs.insert(l->programs.end(), c->programs.begin(), c->programs.end());
                l->pkt_ops += c->pkt_ops;
                st_pkt.add(PK_NESTED);
                continue;
            }
            st_pkt.add(PK_CALLS);
            st_pkt.add(PK_OPS, c->pkt_ops);
            if (l->dl) dlist_packet(l, c);
            cmd_replay_packet(l, c->pkt.data(), c->pkt.size());
            continue;
        }
        if (l->dl) dlist_call(l, c);   // (first: what pass_call does not run is noted at the call's record)
        pass_call(l, c);
        c->called.store(true, std::memory_order_release);
        list_ref(c);
        site_calls.add(c->site * kListKinds + (int)l->kind());
        FrameOp o;
        o.kind = FrameOpKind::Call, o.callee = c, o.seg = (uint32_t)l->segs.size();
        l->ops.push_back(o);
        l->counts[CMD_CALL]++;
    }
}

void vk::EndList(NativeCommandList* l) {
    pass_list_end(l);
    if (!l->counted) {
        l->counted = sizeof(List) + l->pkt.capacity() + l->ops.capacity() * sizeof(FrameOp) + l->segs.capacity() * sizeof(Seg) +
                     l->programs.capacity() * sizeof(ProgramRef) +
                     l->executed.capacity() * sizeof(const List*);
        mem_account_main(MO_M_LISTS, (int64_t)l->counted);
    }
    if (l->packet) {
        l->pkt.shrink_to_fit();
        st_pkt_bytes.fetch_add((int64_t)l->pkt.size(), std::memory_order_relaxed);
        st_pkt_lists.fetch_add(1, std::memory_order_relaxed);
    }
    l->ended = true;
    if (l->has_cmds && !l->counts[CMD_DRAW_ARRAYS] && !l->counts[CMD_DRAW_ELEMENTS] && !l->counts[CMD_CLEAR_COLOR] && !l->counts[CMD_CLEAR_DEPTH_STENCIL] &&
        !l->counts[CMD_COPY_TEXTURE_TO_TEXTURE] && !l->counts[CMD_COPY_BUFFER_TO_TEXTURE] && !l->counts[CMD_CALL] && !l->counts[CMD_DISPATCH_COMPUTE] &&
        !l->counts[CMD_DISPATCH_COMPUTE_INDIRECT] && !l->counts[CMD_CLEAR_BUFFER] && present_count() > 1200) {
        static std::atomic<int> told{0};
        if (told++ < 12) {
            char b[600];
            int k = std::snprintf(b, sizeof b, "direct: list of kind %s has command buffers but records:", kListKindNames[l->kind()]);
            for (int i = 0; i < CMD_COUNT_ && k < 560; i++)
                if (l->counts[i]) k += std::snprintf(b + k, sizeof b - k, " %s %u", kCmdNames[i], l->counts[i]);
            logf("%s", b);
        }
    }
    st_kinds[l->kind()].fetch_add(1, std::memory_order_relaxed);
    if (l->info.kind == ListKind::Job) {
        assets_job_list();
        if (l->counts[CMD_DRAW_ARRAYS] || l->counts[CMD_DRAW_ELEMENTS]) {   // (lists_present checks that some list calls it)
            l->made_at = present_count();
            list_ref(l);
            std::lock_guard<std::mutex> g(jobs_mu);
            jobs_new.push_back(l);
        }
    }
    for (int i = 0; i < CMD_COUNT_; i++)
        if (l->counts[i]) st_ops[i].fetch_add(l->counts[i], std::memory_order_relaxed);
    st_calls.fetch_add(l->counts[CMD_CALL], std::memory_order_relaxed);
}

// (a job list is called in the frame that records it, but the present of that frame may come before or after the call:
// so a job is checked at the second present after it ended, and one not called by then never will be)
void hsd::lists_present(uint64_t n) {
    std::vector<List*> check;
    {
        std::lock_guard<std::mutex> g(jobs_mu);
        check.swap(jobs_old);
        jobs_old.swap(jobs_new);
    }
    struct Key { uint64_t key; uint32_t lists, draws; uint64_t made; };
    std::vector<Key> keys;
    for (List* l : check) {
        if (!l->called.load(std::memory_order_acquire)) {
            const uint32_t d = l->counts[CMD_DRAW_ARRAYS] + l->counts[CMD_DRAW_ELEMENTS];
            auto it = std::find_if(keys.begin(), keys.end(), [&](const Key& k) { return k.key == l->pass_key(); });
            if (it == keys.end()) keys.push_back({l->pass_key(), 1, d, l->made_at});
            else it->lists++, it->draws += d;
            st_uncalled.fetch_add(1, std::memory_order_relaxed);
        }
        list_unref(l);
    }
    if (keys.empty()) return;
    char b[1024];
    int k = std::snprintf(b, sizeof b, "direct: job lists never called (present %llu, recorded by present %llu):", (unsigned long long)n,
                          (unsigned long long)keys[0].made);
    for (const Key& x : keys)
        if (k < (int)sizeof b - 80) k += std::snprintf(b + k, sizeof b - k, " key %#llx %u lists %u draws;", (unsigned long long)x.key, x.lists, x.draws);
    logf("%s", b);
}

void vk::HoldList(NativeCommandList* pList) { list_ref(pList); }

vk::ListCounts vk::GetListCounts() {
    ListCounts counts{};
    for (const Site& s : sites) counts.begun += s.n.load(std::memory_order_relaxed);
    for (int i = 0; i < kSites * kListKinds; i++) counts.called += site_calls.total(i);
    return counts;
}

void vk::ReleaseList(NativeCommandList* pList) {
    if (!pList->ended) st_dropped.fetch_add(1, std::memory_order_relaxed);
    list_unref(pList);
}
