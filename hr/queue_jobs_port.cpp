// The pass draw queues and view pass setups on libs: queue_jobs_port.h.
#include "engine/engine_Calls.h"
#include "stand_in.h"
#include "queue_jobs_port.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "cull_shapes_port.h"
#include "agl/agl_CubeMap.h"
#include "gsys/gsys_SunShadow.h"

namespace hr {
namespace {

constexpr uint64_t kEngineViewportVtable = 0x84baa218;   // agl::Viewport's vtable + 0x10 (the keys' viewport word)

struct Missing {
    std::string what;
};

template <typename T> T need(const GuestObjects& go, uint64_t a, const char* what) {
    T v{};
    if (!a || !go.read(a, &v, sizeof v, GuestTag::kQueueObj)) throw Missing{what};   // (as the build's entry saw them)
    return v;
}
template <typename T> T vp(const GuestObjects& go, uint64_t a, const char* what) {
    T v{};
    if (!a || !go.read(a, &v, sizeof v, GuestTag::kViewPassesObj)) throw Missing{what};   // (as f_80553cd0's call saw them)
    return v;
}
void vp_bytes(const GuestObjects& go, uint64_t a, void* out, size_t n, const char* what) {
    if (!a || !go.read(a, out, n, GuestTag::kViewPassesObj)) throw Missing{what};
}

/// A guest pass key's words (+0x00..+0x4f, +0x78..): its delegate stays the empty one, its name null
void copy_guest_key(gsys::RenderPassKey& key, const uint8_t* b) {
    std::memcpy(static_cast<void*>(&key), b, offsetof(gsys::RenderPassKey, perShapeDraw));
    std::memcpy(static_cast<void*>(key.scissor), b + offsetof(gsys::RenderPassKey, scissor),
                sizeof(gsys::RenderPassKey) - offsetof(gsys::RenderPassKey, scissor));
}

/// The listener's stand-in: the view events counted (none modelled)
struct CountingListener final : gsys::RenderPipelineListener {
    size_t events = 0;
    void OnViewEvent(u32, gsys::RenderPipeline&, gsys::RmViewRecord&) override { events++; }
};

}  // namespace

/// One f_80553cd0 call's inputs, as libs objects
struct PassInputs {
    gsys::DepthShadowParam shadow_param;
    std::vector<gsys::SunShadow> shadows;
    gsys::RenderOptions rs;
    gsys::DeferredOptions ds;
    gsys::ProbeOptions ps;
    gsys::ToneMappingGate tg;
    std::deque<gsys::RenderChannelObject> channels;
    std::deque<gsys::RenderTargetFormat> formats;
    std::vector<gsys::RenderPassConfigEntry> entries;
    gsys::RenderPassConfig cf;
    std::vector<gsys::ShadingRecord> records;
    gsys::ShadingSet shs;
    bool have_shading = false;
    gsys::ReflectionTarget rt;
    bool have_rt = false;
    bool have_rt_format = false;
    uint32_t rt_format = 0;              // (g_83e400e0's word by the target's format index, record tag 70)
    std::unique_ptr<agl::env::CubeManager> probes;
    std::vector<gsys::RenderPassKey> probe_keys;
    std::vector<agl::env::CubeEntry> probe_entries;
    std::vector<s32> probe_list;
    std::unique_ptr<gsys::RmViewRecord> e = std::make_unique<gsys::RmViewRecord>();
    std::vector<u8> pass_enable;
    u8 tone_gate_c = 0, flags2ee1 = 0, flags2ef9 = 0;
    f32 tone_gate_value = 0.0f;
    u64 outline_source = 0;
    s32 pre_deferred_count = 0;
    u32 flags3b24 = 0;
    bool listener = false;
    u16 module_flags = 0;                // (the shadow module's words)
    u32 module_shadow_count = 0, view_enable = 0, static_channel = 0;
    u8 override_enable = 0, static_flags = 0;
    s8 override_shadow_view = 0, override_mask_view = 0;
    s32 static_size = 0;
    s32 rotation = 0;                    // (w[g_84e9f6b8]: the keys' viewport mode)
    uint64_t guest_L = 0, guest_E = 0;   // (the call's L and E)
    uint64_t guest_X = 0, guest_probe_keys = 0;   // (the probe set [L+0x30f0] and its keys [X+0x250])
    uint64_t mask_functions[2] = {};     // (record tag 70's [g_84cb5da8], [g_84ca9d48])
};

struct QueuePortFrame {
    gsys::RenderPipelineManager m;
    std::vector<gsys::RenderPipeline*> pipeline_ptrs;
    std::deque<std::unique_ptr<gsys::RenderPipeline>> pipelines;
    std::deque<std::unique_ptr<gsys::RenderPipeline>> config_pipelines;   // (each pipeline's [L+0x3270]: its config's flags)
    std::deque<gsys::RenderPassConfig> configs;
    std::deque<std::vector<gsys::ModelView>> sets;
    std::deque<std::vector<gsys::ShapeListRecord*>> records;
    std::deque<std::vector<gsys::RenderQueue*>> lists;
    std::deque<std::vector<gsys::MaterialGroup*>> group_lists;
    std::deque<std::vector<gsys::MaterialGroup>> group_entries;
    std::deque<std::vector<gsys::RenderJobEntry>> job_entries;
    std::deque<std::vector<gsys::RenderJobEntry*>> job_pointers;
    std::map<uint64_t, gsys::RenderQueue*> queue_of;   // (a guest queue V+0x1d8+0x100q -> its host copy)
    std::deque<gsys::RenderQueue> pre_queues;          // (the queues listed before the entry, and their records and items)
    std::deque<gsys::ShapeListRecord> host_records;    // (the build writes the records: copies of region E2's)
    std::deque<gsys::ShapeListItem> pre_items;         // (a listed queue's guest items: +0x10 / +0x1e / +0x28)
    std::map<uint64_t, gsys::ShapeListItem*> pre_item_of;
    std::map<uint64_t, gsys::RenderPipeline*> pipeline_of;   // (a guest pipeline L -> its host copy)
    std::vector<QueuePortJob> jobs;                    // (the jobs the cuts listed, in NextJob's order)
    std::deque<PassInputs> passes;                     // (the view pass setups' inputs and their view elements)
};

namespace {
std::vector<std::unique_ptr<QueuePortFrame>> g_frames;
const PassInputs* g_setup = nullptr;                   // (the running setup: the engine functions' answers)
std::string g_unanswered;                              // (an engine function the hand-over did not answer: the setup left out)
std::map<const gsys::RmViewRecord*, bool> g_emitter_answer;   // (f_83613830 (E, 0x13) as the game answered it)

/// One manager M's build (its first entry at the present)
bool build_one(const GuestObjects& go, uint64_t M, uint64_t tls) {
    auto F = std::make_unique<QueuePortFrame>();
    size_t mapped = 0, unmapped = 0, nonzero_counters = 0;
    auto copy_record = [&](const gsys::ShapeListRecord& src) -> gsys::ShapeListRecord* { return &F->host_records.emplace_back(src); };
    try {
        gsys::RenderPipelineManager& m = F->m;
        m.pipelineCount = need<int32_t>(go, M + 0x30, "the manager M +0x30");
        m.setupStarted = need<uint32_t>(go, M + 0x20c, "the manager M +0x20c");
        m.setupDone = need<uint32_t>(go, M + 0x210, "the manager M +0x210");
        m.gatherDone = need<uint32_t>(go, M + 0x218, "the manager M +0x218");
        const uint64_t LA = need<uint64_t>(go, M + 0x38, "the manager M +0x38");
        if (m.pipelineCount < 0 || m.pipelineCount > 32) throw Missing{"a pipeline count in 0..32"};
        for (int32_t i = 0; i < m.pipelineCount; i++) {
            const uint64_t L = need<uint64_t>(go, LA + 8ull * i, "the pipelines [M+0x38]");
            gsys::RenderPipeline& l = *F->pipelines.emplace_back(std::make_unique<gsys::RenderPipeline>());
            F->pipeline_ptrs.push_back(&l);
            F->pipeline_of[L] = &l;
            auto w32 = [&](uint64_t off) { return need<uint32_t>(go, L + off, "a pipeline's ranges +0x3200 / +0x3b00"); };
            auto w8 = [&](uint64_t off) { return need<uint8_t>(go, L + off, "a pipeline's ranges +0x3200 / +0x3b00"); };
            l.flags3200 = w32(0x3200);
            const uint64_t C = need<uint64_t>(go, L + 0x3270, "a pipeline's ranges +0x3200");
            gsys::RenderPassConfig& c = F->configs.emplace_back();
            c.flags = need<uint32_t>(go, need<uint64_t>(go, C + 0x1b70, "a pipeline's config holder [L+0x3270] +0x1b70") + 0x18,
                                     "a pipeline's config [[L+0x3270]+0x1b70]");
            gsys::RenderPipeline& holder = *F->config_pipelines.emplace_back(std::make_unique<gsys::RenderPipeline>());
            holder.pPassConfig = &c;
            l.pConfigPipeline = &holder;
            l.queueSetCount = w32(0x3278);
            l.gatherCount = w8(0x32a2);
            for (int q = 0; q < gsys::RenderQueueCount; q++) l.sortModes[q] = w8(0x32a6 + q);
            l.listCount = (int32_t)w32(0x32b0), l.listCapacity = (int32_t)w32(0x32b4);
            l.gatherClaims = (int32_t)w32(0x32e0), l.gathersDone = (int32_t)w32(0x32e4);
            l.finishClaims = (int32_t)w32(0x32e8), l.finishesDone = (int32_t)w32(0x32ec);
            nonzero_counters += l.listCount || l.gatherClaims || l.gathersDone || l.finishClaims || l.finishesDone;
            l.ppList = F->lists.emplace_back(std::max<int32_t>(l.listCapacity, 0) + 64).data();
            // (the job list: config from the hand-over, the counters as captured, the arrays hr's)
            l.jobFlags3b15 = w8(0x3b15), l.jobFlags3b19 = w8(0x3b19);
            l.jobList = need<uint64_t>(go, L + 0x3c08, "a pipeline's ranges +0x3b00");
            l.entryLimit = w32(0x3c10), l.entryCounter = w32(0x3c20);
            l.jobCount = (int32_t)w32(0x3c28), l.pointerLimit = (int32_t)w32(0x3c2c);
            l.recordsPerJob = w32(0x3c38), l.maxJobs = (int32_t)w32(0x3c3c), l.runCounter = (int32_t)w32(0x3c84);
            nonzero_counters += l.entryCounter || l.jobCount || l.runCounter;
            l.pEntries = F->job_entries.emplace_back(std::max<uint32_t>(l.entryLimit, 1u)).data();
            l.ppPointers = F->job_pointers.emplace_back(std::max<int32_t>(l.pointerLimit, 1)).data();
            // (the queue sets)
            const uint64_t VA = need<uint64_t>(go, L + 0x3280, "a pipeline's ranges +0x3200");
            std::vector<gsys::ModelView>& vs = F->sets.emplace_back(std::max<uint32_t>(l.queueSetCount, 1u));
            l.pQueueSets = vs.data();
            for (uint32_t v = 0; v < l.queueSetCount; v++) {
                const uint64_t V = VA + 0x830ull * v;
                gsys::ModelView& x = vs[v];
                x.viewIndex = need<uint16_t>(go, V, "a pipeline's queue sets [L+0x3280] 0x830 each");
                x.flags = need<uint8_t>(go, V + 0x810, "a pipeline's queue sets [L+0x3280] 0x830 each");
                for (int q = 0; q < gsys::RenderQueueCount; q++) {
                    const uint64_t Q = V + 0x1d8 + 0x100ull * q;
                    gsys::RenderQueue& y = x.queues[q];
                    F->queue_of[Q] = &y;
                    const char* w = "a queue set's queues";
                    y.flags = need<uint8_t>(go, Q + 0x8, w), y.itemBit = need<uint8_t>(go, Q + 0x9, w);
                    y.sortMode = need<int32_t>(go, Q + 0xc, w);
                    y.requiredMask = need<uint32_t>(go, Q + 0x10, w), y.presentMask = need<uint32_t>(go, Q + 0x14, w);
                    y.itemBits = need<uint32_t>(go, Q + 0x18, w);
                    y.capacity = need<int32_t>(go, Q + 0x28, w);
                    const int32_t n = need<int32_t>(go, Q + 0x2c, w);
                    std::vector<gsys::ShapeListRecord*>& rs = F->records.emplace_back();
                    if (n > 0) {
                        const uint64_t RA = need<uint64_t>(go, Q + 0x20, w);
                        rs.reserve(n);
                        for (int32_t k = 0; k < n; k++) {
                            const uint64_t r = need<uint64_t>(go, RA + 8ull * k, "a queue's record pointers [Q+0x20] 8 x count");
                            if (const gsys::ShapeListRecord* h = cull_port_record(r)) rs.push_back(copy_record(*h)), mapped++;
                            else unmapped++;
                        }
                    }
                    y.ppRecords = rs.data(), y.recordCount = (int32_t)rs.size();
                }
            }
            for (uint32_t v = 0; v < l.queueSetCount; v++) {   // (the material groups: their queues among the sets')
                const uint64_t G = VA + 0x830ull * v + 0x7d8;
                gsys::MaterialGroupList& g = vs[v].materialGroups;
                const char* w = "a queue set's material groups +0x7d8";
                auto queue = [&](uint64_t off) -> gsys::RenderQueue* {
                    const auto it = F->queue_of.find(need<uint64_t>(go, G + off, w));
                    if (it == F->queue_of.end()) throw Missing{"a material group queue outside the pipeline's queue sets"};
                    return it->second;
                };
                g.pFirst = queue(0x8), g.pSecond = queue(0x10);
                g.count = need<int32_t>(go, G + 0x18, w);
                g.capacity = need<int32_t>(go, G + 0x1c, w);
                g.entryLimit = need<uint32_t>(go, G + 0x28, w);
                g.ppList = F->group_lists.emplace_back(std::max<int32_t>(g.capacity, 1)).data();
                g.pEntries = F->group_entries.emplace_back(std::max<uint32_t>(g.entryLimit, 1u)).data();
            }
        }
        m.ppPipelines = F->pipeline_ptrs.data();
        // (the queues listed before the entry (L+0x32b0 not 0): other systems' queues, listed by f_80074b60 /
        // dynres_update / dynres_ratio_listener (0x800751c0 / 0x8007c738 / 0x80077348); the build finishes and sorts them
        // too. Host copies: the queue words, its records and their items' +0x10 / +0x1e / +0x28 as at the entry)
        size_t pre_queues = 0, pre_records = 0;
        for (int32_t i = 0; i < m.pipelineCount; i++) {
            gsys::RenderPipeline& l = *F->pipelines[i];
            const uint64_t L = need<uint64_t>(go, LA + 8ull * i, "the pipelines [M+0x38]");
            const uint64_t LL = need<uint64_t>(go, L + 0x32b8, "a pipeline's ranges +0x3200");
            for (int32_t k = 0; k < std::min(l.listCount, l.listCapacity); k++) {
                const uint64_t q = need<uint64_t>(go, LL + 8ull * k, "a pipeline's queue list [L+0x32b8] 8 x capacity");
                if (const auto it = F->queue_of.find(q); it != F->queue_of.end()) {
                    l.ppList[k] = it->second;
                    continue;
                }
                gsys::RenderQueue& y = F->pre_queues.emplace_back();
                F->queue_of[q] = &y;
                const char* what = "a queue listed before the entry (0x30)";
                std::fprintf(stderr, "hr: draw queues port at present %lld: pipeline %d lists queue %#llx before the build (%d records)\n", go.present, i,
                             (unsigned long long)q, need<int32_t>(go, q + 0x2c, what));
                y.flags = need<uint8_t>(go, q + 0x8, what), y.itemBit = need<uint8_t>(go, q + 0x9, what);
                y.sortMode = need<int32_t>(go, q + 0xc, what);
                y.requiredMask = need<uint32_t>(go, q + 0x10, what), y.presentMask = need<uint32_t>(go, q + 0x14, what);
                y.itemBits = need<uint32_t>(go, q + 0x18, what), y.capacity = need<int32_t>(go, q + 0x28, what);
                const int32_t n = need<int32_t>(go, q + 0x2c, what);
                std::vector<gsys::ShapeListRecord*>& rs = F->records.emplace_back();
                if (const std::vector<gsys::ShapeListRecord>* cube = cull_port_cube_queue(q)) {
                    // (a cube key list (the probe set's queue): region E1's records on the port, with E2's items)
                    for (const gsys::ShapeListRecord& c : *cube) rs.push_back(copy_record(c));
                    std::fprintf(stderr, "hr: draw queues port at present %lld: queue %#llx: region E1's %zu records on the port (the engine's %d)\n",
                                 go.present, (unsigned long long)q, cube->size(), n);
                    pre_records += cube->size();
                } else if (n > 0) {
                    const uint64_t RA = need<uint64_t>(go, q + 0x20, what);
                    for (int32_t j = 0; j < n; j++) {
                        const uint64_t r = need<uint64_t>(go, RA + 8ull * j, "a listed queue's record pointers (8 x count)");
                        gsys::ShapeListRecord& x = F->host_records.emplace_back();
                        const char* rw = "a listed queue's record (0x18)";
                        x.sortKey = need<uint64_t>(go, r, rw), x.mask = need<uint32_t>(go, r + 8, rw);
                        x.subIndex = need<uint16_t>(go, r + 0xc, rw), x.state = need<uint16_t>(go, r + 0xe, rw);
                        const uint64_t I = need<uint64_t>(go, r + 0x10, rw);
                        auto [ii, fresh] = F->pre_item_of.emplace(I, nullptr);
                        if (fresh) {
                            gsys::ShapeListItem& it = F->pre_items.emplace_back();
                            const char* iw = "a listed queue record's item (0x30)";
                            it.unk10 = need<uint32_t>(go, I + 0x10, iw), it.flags = need<uint16_t>(go, I + 0x1e, iw);
                            it.passedViewsSecond = need<uint32_t>(go, I + 0x28, iw);
                            ii->second = &it;
                        }
                        x.pItem = ii->second;
                        rs.push_back(&x);
                        pre_records++;
                    }
                }
                y.ppRecords = rs.data(), y.recordCount = (int32_t)rs.size();
                l.ppList[k] = &y;
                pre_queues++;
            }
        }
        if (pre_queues)
            std::fprintf(stderr, "hr: draw queues port at present %lld: manager %#llx: %zu queues (%zu records) listed before the build, taken as handed over\n",
                         go.present, (unsigned long long)M, pre_queues, pre_records);
        // (the hand-over's pipeline words: a list that would outgrow its capacity is the engine's unmodelled case)
        std::string words;
        bool over = false;
        for (int32_t i = 0; i < m.pipelineCount; i++) {
            const gsys::RenderPipeline& l = *m.ppPipelines[i];
            int32_t listed = l.listCount;
            for (uint32_t v = 0; v < l.gatherCount; v++)
                for (const gsys::RenderQueue& q : l.pQueueSets[v < l.queueSetCount ? v : 0].queues) listed += q.recordCount >= 1;
            over |= listed > l.listCapacity;
            char b[160];
            std::snprintf(b, sizeof b, " [%d: sets %u/%u, list %d cap %d (%d to list), claims %d %d %d %d, masks %#x %#x %#x]", i, l.gatherCount,
                          l.queueSetCount, l.listCount, l.listCapacity, listed, l.gatherClaims, l.gathersDone, l.finishClaims, l.finishesDone,
                          m.setupStarted, m.setupDone, m.gatherDone);
            words += b;
        }
        std::fprintf(stderr, "hr: draw queues port at present %lld: manager %#llx: the hand-over's pipelines:%s\n", go.present, (unsigned long long)M, words.c_str());
        if (over) throw Missing{"a pipeline list capacity the queues fit in (the engine would list past it)"};
        m.BuildDrawQueues(nn::os::TlsSlot{static_cast<u32>(tls)});
    } catch (const Missing& e) {
        std::fprintf(stderr, "hr: draw queues port at present %lld: manager %#llx not run: not handed over: %s\n", go.present, (unsigned long long)M, e.what.c_str());
        return false;
    }
    std::string per;
    for (int32_t i = 0; i < F->m.pipelineCount; i++) {
        const gsys::RenderPipeline& l = *F->m.ppPipelines[i];
        size_t n = 0;
        for (int32_t k = 0; k < std::min(l.listCount, l.listCapacity); k++) n += l.ppList[k]->recordCount;
        per += " " + std::to_string(i) + ":" + std::to_string(l.gatherCount) + "v/" + std::to_string(l.listCount) + "q/" + std::to_string(n) + "r";
    }
    std::fprintf(stderr,
                 "hr: draw queues port at present %lld: manager %#llx: BuildDrawQueues run on %d pipelines (queue sets / listed queues / records:%s); "
                 "%zu records the port's, %zu of the engine's lists not written by the port (their models not run: left out); "
                 "%zu pipelines with counters not zero at the hand-over\n",
                 go.present, (unsigned long long)M, F->m.pipelineCount, per.c_str(), mapped, unmapped, nonzero_counters);
    g_frames.push_back(std::move(F));
    return true;
}
}  // namespace

std::vector<QueuePortJob> queue_port_jobs() {
    std::vector<QueuePortJob> out;
    for (const auto& f : g_frames) out.insert(out.end(), f->jobs.begin(), f->jobs.end());
    return out;
}

namespace {

void load_queue(const GuestObjects& go, gsys::RenderQueue& q, uint64_t a) {
    const char* w = "a queue (0x30)";
    q.requiredMask = vp<uint32_t>(go, a + 0x10, w), q.presentMask = vp<uint32_t>(go, a + 0x14, w);
    q.registeredMask = vp<uint32_t>(go, a + 0x1c, w), q.recordCount = vp<int32_t>(go, a + 0x2c, w);
}

void decode_pass_inputs(const GuestObjects& go, PassInputs& p, gsys::RenderPipeline& pipeline, uint64_t L, uint64_t E) {
    // the shadow module's parameters and sun shadows (L+0xae0)
    const uint64_t SS = vp<uint64_t>(go, L + 0xae8, "L+0xae0 0xe30");
    const char* sw = "the shadow settings [L+0xae8] 0x1a40";
    gsys::DepthShadowParam& sp = p.shadow_param;
    sp.enableSunShadow = vp<uint8_t>(go, SS + 0x4e0, sw), sp.createDepthShadow = vp<uint8_t>(go, SS + 0xa40, sw);
    sp.disableFlags = vp<uint8_t>(go, SS + 0x19f8, sw), sp.enableStaticDepthShadow = vp<uint8_t>(go, SS + 0x520, sw);
    const uint32_t nsh = vp<uint32_t>(go, L + 0xd58, "L+0xae0 0xe30");
    p.shadows.resize(std::max<uint32_t>(nsh, 1));
    for (uint32_t i = 0; i < nsh; i++) {
        const uint64_t F = vp<uint64_t>(go, L + 0xd60, "L+0xae0 0xe30") + 0x15d0ull * i;
        const char* fw = "a sun shadow [L+0xd60] (0x490)";
        p.shadows[i].cascadeCount = vp<int32_t>(go, F + 0x250, fw);
        p.shadows[i].target.mapWidth = vp<int32_t>(go, F + 0x408, fw), p.shadows[i].target.mapHeight = vp<int32_t>(go, F + 0x428, fw);
        p.shadows[i].target.keyVariant = vp<uint8_t>(go, F + 0x488, fw);
    }
    // the options
    const uint64_t S = vp<uint64_t>(go, L + 0x168, "L+0x140 0x30");
    const char* rw = "the render settings [L+0x168] 0x1590";
    p.rs.noZPrePassBlend = vp<uint8_t>(go, S + 0x5a0, rw), p.rs.passes14 = vp<uint8_t>(go, S + 0x720, rw);
    p.rs.pass13 = vp<uint8_t>(go, S + 0x760, rw), p.rs.pass17 = vp<uint8_t>(go, S + 0x780, rw);
    p.rs.waterPasses = vp<uint8_t>(go, S + 0x7c0, rw), p.rs.xluPasses = vp<uint8_t>(go, S + 0x7e0, rw);
    p.rs.indirectPasses = vp<uint8_t>(go, S + 0x800, rw), p.rs.waterReducedTarget = vp<uint8_t>(go, S + 0x1588, rw);
    const uint64_t D = vp<uint64_t>(go, L + 0x1b60, "L+0x1b60 0x18");
    const char* dw = "the deferred settings [L+0x1b60] 0x1190";
    p.ds.zPrePass = vp<uint8_t>(go, D + 0x580, dw), p.ds.zPrePassHighlight = vp<uint8_t>(go, D + 0x5c0, dw);
    p.ds.preDeferred = vp<uint8_t>(go, D + 0x6e0, dw), p.ds.gbufferHighlight = vp<uint8_t>(go, D + 0x700, dw);
    p.ds.outlinePasses = vp<uint8_t>(go, D + 0x740, dw), p.ds.toneGateA = vp<uint8_t>(go, D + 0x9a0, dw);
    p.ds.toneGateB = vp<uint8_t>(go, D + 0x9c0, dw), p.ds.selectableZPrePass = vp<uint8_t>(go, D + 0x1188, dw);
    const uint64_t PS = vp<uint64_t>(go, L + 0x2f08, "L+0x2ed0 0x40");
    p.ps.probeJobs = vp<uint8_t>(go, PS + 0x540, "the probe settings [L+0x2f08] 0x570");
    p.ps.reflectionPasses = vp<uint8_t>(go, PS + 0x560, "the probe settings [L+0x2f08] 0x570");
    const uint64_t TG = vp<uint64_t>(go, L + 0x2050, "L+0x2050 8");
    p.tg.enable = vp<uint8_t>(go, TG, "the tone gate [L+0x2050] 8"), p.tg.viewMask = vp<uint32_t>(go, TG + 4, "the tone gate [L+0x2050] 8");
    // the pass configuration
    std::map<uint64_t, gsys::RenderChannelObject*> chan;
    auto channel = [&](uint64_t v) -> const gsys::RenderChannelObject* {
        if (!v) return nullptr;
        auto [it, fresh] = chan.emplace(v, nullptr);
        if (fresh) {
            it->second = &p.channels.emplace_back();
            it->second->keyByte = vp<uint8_t>(go, v + 0xc0, "a channel object (0xc8)");
        }
        return it->second;
    };
    std::map<uint64_t, gsys::RenderTargetFormat*> fmt;
    auto format = [&](uint64_t X) -> const gsys::RenderTargetFormat* {
        auto [it, fresh] = fmt.emplace(X, nullptr);
        if (!fresh) return it->second;
        gsys::RenderTargetFormat& f = p.formats.emplace_back();
        it->second = &f;
        const char* fw = "a target format [N+0x5338] (0x15c0)";
        f.drawn.channelMask = vp<uint32_t>(go, X + 0x510, fw), f.merged.channelMask = vp<uint32_t>(go, X + 0xaa8, fw);
        for (int c = 0; c < gsys::RenderTargetFormat::ChannelCount; c++) {
            const uint64_t CH = X + 0xb40 + 0x128ull * c;
            if (c != (int)gsys::RenderTargetFormat::Channel3) f.channels[c].value = vp<uint32_t>(go, CH, fw);
            f.channels[c].slot = vp<int8_t>(go, CH + 0x120, fw);
        }
        vp_bytes(go, X + 0x15a8, f.gbufferWord, sizeof f.gbufferWord, fw), f.gbufferWord28 = vp<uint32_t>(go, X + 0x15b0, fw);
        vp_bytes(go, X + 0x15b4, f.gbufferBlendWord, sizeof f.gbufferBlendWord, fw), f.gbufferBlendWord28 = vp<uint32_t>(go, X + 0x15bc, fw);
        return &f;
    };
    const uint64_t C = vp<uint64_t>(go, L + 0x1b70, "L+0x1b60 0x18");
    const char* cw = "the pass configuration [L+0x1b70] 0x48";
    p.cf.entryCount = vp<uint32_t>(go, C + 8, cw);
    p.entries.resize(std::max<uint32_t>(p.cf.entryCount, 1));
    const uint64_t N0 = vp<uint64_t>(go, C + 0x10, cw);
    for (uint32_t i = 0; i < p.cf.entryCount; i++) {
        const uint64_t N = N0 + 0x53d8ull * i;
        gsys::RenderPassConfigEntry& n = p.entries[i];
        const char* nw = "a pass configuration entry (0x53d8)";
        n.flags = vp<uint32_t>(go, N, nw), n.flags6 = vp<uint8_t>(go, N + 6, nw), n.depthBuffer.flags08 = vp<uint32_t>(go, N + 0x1c8, nw);
        vp_bytes(go, N + 0x20, &n.preToneViewport.bounds, sizeof(agl::ViewportBounds), nw);
        vp_bytes(go, N + 0x50, n.preToneScissor, sizeof n.preToneScissor, nw), vp_bytes(go, N + 0x3a10, n.scissor, sizeof n.scissor, nw);
        vp_bytes(go, N + 0x3e80, &n.viewport.bounds, sizeof(agl::ViewportBounds), nw);
        vp_bytes(go, N + 0x3eb0, n.scissorB, sizeof n.scissorB, nw);
        vp_bytes(go, N + 0x4320, &n.viewportB.bounds, sizeof(agl::ViewportBounds), nw);
        vp_bytes(go, N + 0x4350, n.scissorC, sizeof n.scissorC, nw);
        vp_bytes(go, N + 0x47c0, &n.viewportC.bounds, sizeof(agl::ViewportBounds), nw);
        for (int j = 0; j < gsys::RenderPassConfigEntry::ChannelObjectCount; j++) {
            n.preToneChannels[j] = channel(vp<uint64_t>(go, N + 0x60 + 8 * j, nw));
            n.channels[j] = channel(vp<uint64_t>(go, N + 0x3a20 + 8 * j, nw));
        }
        n.pFormat = format(vp<uint64_t>(go, N + 0x5338, nw));
    }
    p.cf.pEntries = p.entries.data();
    p.cf.flags = vp<uint32_t>(go, C + 0x18, cw);
    p.cf.channelByte = vp<uint32_t>(go, C + 0x20, cw), p.cf.channelByte8 = vp<uint32_t>(go, C + 0x24, cw);
    p.cf.reducedChannelByte8 = vp<uint32_t>(go, C + 0x30, cw), p.cf.reducedQuatChannelByte8 = vp<uint32_t>(go, C + 0x3c, cw);
    p.cf.reducedChannelByte = vp<uint32_t>(go, C + 0x44, cw);
    // the shading set, the reflection
    const uint64_t SH = vp<uint64_t>(go, L + 0x2ed8, "L+0x2ed0 0x40");
    p.have_shading = SH != 0;
    if (SH) {
        const char* hw = "the shading set [L+0x2ed8] 0x20";
        p.shs.flags = vp<uint8_t>(go, SH + 8, hw), p.shs.recordCount = vp<uint32_t>(go, SH + 0x10, hw);
        p.records.resize(std::max<uint32_t>(p.shs.recordCount, 1));
        for (uint32_t i = 0; i < p.shs.recordCount; i++) {
            const uint64_t R = vp<uint64_t>(go, SH + 0x18, hw) + 0xec8ull * i;
            vp_bytes(go, R + 2, p.records[i].channels, sizeof p.records[i].channels, "a shading record (0xec8)");
            p.records[i].queueWord = vp<uint32_t>(go, R + 0x294, "a shading record (0xec8)");
        }
        p.shs.pRecords = p.records.data();
    }
    const uint64_t RT = vp<uint64_t>(go, L + 0x30f8, "L+0x30f0 0x10");
    p.have_rt = RT != 0;
    if (RT) {
        const char* tw = "the reflection target [L+0x30f8] 0x340";
        p.rt.formatIndex = vp<int32_t>(go, RT + 0x2e8, tw);
        p.rt.scaleX = vp<f32>(go, RT + 0x330, tw), p.rt.scaleY = vp<f32>(go, RT + 0x334, tw);
    }
    // the probe set
    const uint64_t X = vp<uint64_t>(go, L + 0x30f0, "L+0x30f0 0x10");
    if (X) {
        p.probes = std::make_unique<agl::env::CubeManager>();
        agl::env::CubeManager& x = *p.probes;
        load_queue(go, x.queues[0], X + 0x48), load_queue(go, x.queues[1], X + 0x148);
        const char* xw = "the probe set [L+0x30f0] 0xf18";
        x.keyCount = vp<uint32_t>(go, X + 0x248, xw);
        p.probe_keys.resize(std::max<uint32_t>(x.keyCount, 1));
        if (x.keyCount) {
            std::vector<uint8_t> raw(0xc0ull * x.keyCount);
            vp_bytes(go, vp<uint64_t>(go, X + 0x250, xw), raw.data(), raw.size(), "the probe keys (0xc0 x key_limit)");
            for (uint32_t k = 0; k < x.keyCount; k++) copy_guest_key(p.probe_keys[k], raw.data() + 0xc0ull * k);
        }
        x.pKeys = p.probe_keys.data();
        x.entryCount = vp<int32_t>(go, X + 0xee8, xw);
        p.probe_entries.resize(std::max<int32_t>(x.entryCount, 1));
        for (int32_t j = 0; j < x.entryCount; j++) {
            const uint64_t P = vp<uint64_t>(go, X + 0xef0, xw) + 0x1c0ull * j;
            p.probe_entries[j].pUnit = reinterpret_cast<agl::env::CubeUnit*>(vp<uint64_t>(go, P + 0x160, "a probe entry (0x1c0)"));   // (only told from null)
            p.probe_entries[j].faceBegin = vp<int8_t>(go, P + 0x1b8, "a probe entry (0x1c0)");
            p.probe_entries[j].faceEnd = vp<int8_t>(go, P + 0x1b9, "a probe entry (0x1c0)");
        }
        x.pEntries = p.probe_entries.data();
        x.listLimit = vp<uint32_t>(go, X + 0xf00, xw);
        p.probe_list.resize(std::max<uint32_t>(x.listLimit, 1));
        if (x.listLimit) vp_bytes(go, vp<uint64_t>(go, X + 0xf08, xw), p.probe_list.data(), 4ull * x.listLimit, "the probe list (4 x list_limit)");
        x.pList = p.probe_list.data();
        x.listCount = vp<int32_t>(go, X + 0xf10, xw);
    }
    // the pipeline's words
    p.pass_enable.resize(gsys::RenderPassCount);
    vp_bytes(go, L + 0x140, p.pass_enable.data(), p.pass_enable.size(), "L+0x140 0x30");
    const char* lw = "L+0x27c0 0x240 / +0x2ed0 0x40 / +0x3b00 0x200";
    p.tone_gate_c = vp<uint8_t>(go, L + 0x27c0, lw), p.tone_gate_value = vp<f32>(go, L + 0x29f8, lw);
    p.outline_source = vp<uint64_t>(go, L + 0x2ed0, lw);
    p.flags2ee1 = vp<uint8_t>(go, L + 0x2ee1, lw), p.pre_deferred_count = vp<int32_t>(go, L + 0x2ee8, lw);
    p.flags2ef9 = vp<uint8_t>(go, L + 0x2ef9, lw);
    p.flags3b24 = vp<uint32_t>(go, L + 0x3b24, lw), p.listener = vp<uint64_t>(go, L + 0x3b60, lw) != 0;
    // the module's words
    const char* aw = "L+0xae0 0xe30";
    p.module_flags = vp<uint16_t>(go, L + 0xd14, aw), p.module_shadow_count = nsh;
    p.view_enable = vp<uint32_t>(go, L + 0xe40, aw), p.override_enable = vp<uint8_t>(go, L + 0xe50, aw);
    p.override_shadow_view = vp<int8_t>(go, L + 0xe51, aw), p.override_mask_view = vp<int8_t>(go, L + 0xe52, aw);
    p.static_channel = vp<uint32_t>(go, L + 0x18e8, aw), p.static_size = vp<int32_t>(go, L + 0x18f4, aw);
    p.static_flags = vp<uint8_t>(go, L + 0x190c, aw);
    // the view
    gsys::RmViewRecord& e = *p.e;
    e.viewSlot = vp<uint8_t>(go, E + 8, "E 0x10");
    e.flags54d8 = vp<uint32_t>(go, E + 0x54d8, "E+0x54d8 8"), e.flags54dc = vp<uint16_t>(go, E + 0x54dc, "E+0x54d8 8");
    e.queueSet = vp<int8_t>(go, E + 0x54df, "E+0x54d8 8");
    for (int i = 0; i < gsys::RenderPassCount; i++) {
        const uint64_t P = E + 0x3828 + 0xd0ull * i;
        e.passes[i].flags = vp<uint8_t>(go, P, "E+0x3828 0xd0 x 0x23");
        e.passes[i].out = vp<uint32_t>(go, P + 0xc8, "E+0x3828 0xd0 x 0x23");
    }
    // the view's queue set: the registered masks as at the call (the build does not write them)
    const uint32_t set = pipeline.queueSetCount > (uint32_t)(int32_t)e.queueSet ? (uint32_t)(int32_t)e.queueSet : 0u;
    const uint64_t V = need<uint64_t>(go, L + 0x3280, "a pipeline's ranges +0x3200") + 0x830ull * set;
    for (int q = 0; q < gsys::RenderQueueCount; q++)
        pipeline.pQueueSets[set].queues[q].registeredMask = vp<uint32_t>(go, V + 0x1d8 + 0x100ull * q + 0x1c, "the view set's queues (V+0x1d8 0x600)");
}

/// The setup's inputs into its pipeline (the pass options, the shadow module's words; the queues and the job list are
/// the build's)
void bind_pass_inputs(PassInputs& p, gsys::RenderPipeline& l, CountingListener& listener) {
    std::copy(p.pass_enable.begin(), p.pass_enable.end(), l.passEnable);
    l.pOptions = &p.rs, l.pDeferredOptions = &p.ds, l.pPassConfig = &p.cf, l.pToneGate = &p.tg;
    l.toneGateC = p.tone_gate_c, l.toneGateValue = p.tone_gate_value, l.outlineSource = p.outline_source;
    l.pShading = p.have_shading ? &p.shs : nullptr;
    l.flags2ee1 = p.flags2ee1, l.preDeferredCount = p.pre_deferred_count, l.flags2ef9 = p.flags2ef9;
    l.pProbeOptions = &p.ps, l.pProbes = p.probes.get(), l.pReflection = p.have_rt ? &p.rt : nullptr;
    l.flags3b24 = p.flags3b24, l.pListener = p.listener ? &listener : nullptr;
    gsys::SunShadowModule& a = l.shadowModule;
    a.pParam = &p.shadow_param;
    a.flags = p.module_flags, a.shadowCount = p.module_shadow_count, a.pShadows = p.shadows.data();
    a.viewEnable = p.view_enable, a.overrideEnable = p.override_enable;
    a.overrideShadowView = p.override_shadow_view, a.overrideMaskView = p.override_mask_view;
    a.staticShadowChannel = p.static_channel, a.staticShadowSize = p.static_size, a.staticShadowFlags = p.static_flags;
}
}  // namespace

size_t pass_setup_port_run(const GuestObjects& go) {
    // (CreateViewPasses per view element in the engine's order, on the build's pipelines; then NextJob on each pipeline)
    g_emitter_answer.clear();
    CountingListener listener;
    std::map<uint64_t, bool> answers;
    for (const GuestObjects::Range* r : go.records(GuestTag::kVfxEmitterQuery)) {
        if (r->bytes.size() < 16) continue;
        uint64_t w[2];
        std::memcpy(w, r->bytes.data(), 16);
        answers.emplace(w[0], w[1] & 1);
    }
    const auto recs = go.records(GuestTag::kViewPasses);
    size_t run = 0, jobs = 0;
    std::map<std::string, size_t> skipped;
    for (const GuestObjects::Range* r : recs) {
        if (r->bytes.size() < 24 + 0xc0 + 0x100) continue;
        uint64_t w[3];
        std::memcpy(w, r->bytes.data(), 24);
        QueuePortFrame* F = nullptr;
        gsys::RenderPipeline* pipeline = nullptr;
        for (const auto& f : g_frames)
            if (auto it = f->pipeline_of.find(w[0]); it != f->pipeline_of.end()) F = f.get(), pipeline = it->second;
        if (!pipeline) { skipped["a pipeline no build handed over"]++; continue; }
        PassInputs& p = F->passes.emplace_back();
        try {
            decode_pass_inputs(go, p, *pipeline, w[0], w[1]);
        } catch (const Missing& m) {
            skipped["not handed over: " + m.what]++;
            continue;
        }
        p.rotation = (int32_t)(uint32_t)w[2];
        p.guest_L = w[0], p.guest_E = w[1];
        if (p.probes) {   // (the probe set's queues: the build's (the queues listed before it: region E1's records, sorted))
            go.read(w[0] + 0x30f0, &p.guest_X, 8);
            go.read(p.guest_X + 0x250, &p.guest_probe_keys, 8);
            for (int q = 0; q < 2; q++)
                if (const auto it = F->queue_of.find(p.guest_X + 0x48 + 0x100ull * q); it != F->queue_of.end()) {
                    gsys::RenderQueue& d = p.probes->queues[q];
                    if (d.recordCount != it->second->recordCount)
                        std::fprintf(stderr, "hr: pass setup port at present %lld: probe queue %d: %d records at the setup, %d built on the port\n",
                                     go.present, q, d.recordCount, it->second->recordCount);
                    d.ppRecords = it->second->ppRecords, d.recordCount = it->second->recordCount, d.flags = it->second->flags;
                }
        }
        if (r->bytes.size() >= 24 + 0xc0 + 0x100 + 16) std::memcpy(p.mask_functions, r->bytes.data() + 24 + 0xc0 + 0x100, 16);
        if (p.have_rt) {
            uint32_t table[0x40];
            std::memcpy(table, r->bytes.data() + 24 + 0xc0, sizeof table);
            if (p.rt.formatIndex >= 0 && p.rt.formatIndex < 0x40) p.rt_format = table[p.rt.formatIndex], p.have_rt_format = true;
        }
        if (const auto a = answers.find(w[1]); a != answers.end()) g_emitter_answer[p.e.get()] = a->second;
        bind_pass_inputs(p, *pipeline, listener);
        g_setup = &p, g_unanswered.clear();
        pipeline->CreateViewPasses(*p.e, kEngineViewportVtable);
        g_setup = nullptr;
        if (!g_unanswered.empty()) {   // (its keys and jobs stand as made: the answer's default taken)
            skipped["an engine function not answered (its default taken): " + g_unanswered]++;
            continue;
        }
        run++;
    }
    for (const auto& f : g_frames)
        for (size_t li = 0; li < f->pipeline_ptrs.size(); li++) {
            gsys::RenderPipeline* l = f->pipeline_ptrs[li];
            while (const gsys::RenderJobEntry* e = l->NextJob()) {
                QueuePortJob& j = f->jobs.emplace_back();
                j.pipeline = l, j.entry = e, j.pipeline_index = (int)li;
                for (uint32_t v = 0; v < l->queueSetCount && j.view < 0; v++)
                    for (int q = 0; q < gsys::RenderQueueCount; q++)
                        if (&l->pQueueSets[v].queues[q] == e->pQueue) j.view = (int)v, j.queue = q;
                for (const PassInputs& p : f->passes) {
                    if (e->pPass == p.e.get()) {
                        j.guest_pass = p.guest_E;
                        std::memcpy(j.mask_functions, p.mask_functions, 16);
                    }
                    for (int i = 0; i < gsys::RenderPassCount; i++)
                        if (e->pKey == &p.e->passes[i].key) j.pass_index = i, j.guest_key = p.guest_E + 0x3828 + 0xd0ull * i + 8;
                    // (the probe set's jobs: P = X+0x258, Q = X+0x48 + 0x100 q, K = [X+0x250] + 0xc0 k)
                    if (p.probes && e->pPass == &p.probes->views) {
                        j.probe = true, j.guest_pass = p.guest_X + 0x258;
                        std::memcpy(j.mask_functions, p.mask_functions, 16);
                        for (int q = 0; q < 2; q++)
                            if (e->pQueue == &p.probes->queues[q]) j.guest_queue = p.guest_X + 0x48 + 0x100ull * q;
                        for (size_t k = 0; k < p.probe_keys.size(); k++)
                            if (e->pKey == &p.probe_keys[k]) j.guest_key = p.guest_probe_keys + 0xc0ull * k;
                    }
                }
                jobs++;
            }
        }
    std::string sk;
    for (const auto& [w, n] : skipped) sk += "; " + std::to_string(n) + " " + w;
    std::fprintf(stderr, "hr: pass setup port at present %lld: %zu view pass setups handed over, %zu run%s; %zu listener events (none modelled); %zu jobs\n",
                 go.present, recs.size(), run, sk.c_str(), listener.events, jobs);
    for (const auto& f : g_frames)   // (the listener is this function's)
        for (gsys::RenderPipeline* l : f->pipeline_ptrs) l->pListener = nullptr;
    return jobs;
}

bool queue_jobs_port_build(const GuestObjects& go) {
    g_frames.clear();
    const auto recs = go.records(GuestTag::kQueueBuild);
    if (recs.empty()) {
        std::fprintf(stderr, "hr: draw queues port at present %lld: the queue build's inputs not handed over (record tag 68)\n", go.present);
        return false;
    }
    bool any = false;
    for (const GuestObjects::Range* r : recs) {
        if (r->bytes.size() < 16) continue;
        uint64_t M, tls;
        std::memcpy(&M, r->bytes.data(), 8), std::memcpy(&tls, r->bytes.data() + 8, 8);
        any |= build_one(go, M, tls);
    }
    return any;
}

}  // namespace hr

// The pipeline's engine functions the view pass setup calls, answered from the running setup's hand-over
namespace gsys {
bool HasVfxEmitterGroup(const RmViewRecord& view, u32) {
    const auto it = hr::g_emitter_answer.find(&view);
    if (it != hr::g_emitter_answer.end()) return it->second;
    hr::g_unanswered = "f_83613830 (E, 0x13)'s answer (record tag 72)";
    return false;
}
u32 GetReflectionTargetFormat(const ReflectionTarget&) {
    if (hr::g_setup && hr::g_setup->have_rt_format) return hr::g_setup->rt_format;
    hr::g_unanswered = "the reflection target's format (g_83e400e0 by its index)";
    return 0;
}
/// w[g_84e9f6b8] (the keys' viewport mode): the running setup's (record tag 70); 0 otherwise (hr draws the shadow
/// cascades itself and does not run their target's state)
s32 GetDeviceRotation() {
    if (hr::t_translated_frame) return *static_cast<const s32*>(engine::GetAddresses().pViewportMode);
    return hr::g_setup ? hr::g_setup->rotation : 0;
}
nn::os::TlsSlot GetCoreIndexSlot() { return {0xffffffffu}; }
}  // namespace gsys
