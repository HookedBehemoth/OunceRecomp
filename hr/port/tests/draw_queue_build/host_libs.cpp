// The libs/ variant of host.cpp: gsys::RenderPipelineManager::BuildDrawQueues (kind 0), gsys::SortRecordsByKey (kind 1)
// and gsys::MaterialGroupList::Build (kind 2) (libs/src/gsys/gsys_RenderPipeline.cpp) run in place on emu.py's region:
// the manager, the pipelines, their queue sets, queues, lists, material groups and the records at the engine's
// addresses and offsets. Only the records' items and their models are built as libs objects (gsys::ShapeListItem is
// not at engine layout): each record's item pointer is swapped for its built item for the run and restored after.
// The region is compared bitwise with the engine's, and the declared engine functions' calls (setup, views update,
// yield, TLS, core number, wait) in order with the engine stubs' log; the wait repeats the stub's mask writes.
// Build and run: LIBS=1 hr/port/tests/run.sh draw_queue_build [seed]
#include <sys/mman.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <vector>

#include "gsys/gsys_RenderPipeline.h"

namespace {
struct Write { uint64_t addr; uint32_t value; };
struct Log { uint32_t id; uint64_t a, b, c, r; std::vector<Write> writes; };
const std::vector<Log>* g_log;
size_t g_at;
bool g_bad;
gsys::RenderPipelineManager* g_mgr;

const Log* next(uint32_t id, uint64_t a, uint64_t b, uint64_t c) {
    if (g_at >= g_log->size()) { g_bad = true; return nullptr; }
    const Log& e = (*g_log)[g_at++];
    if (e.id != id || e.a != a || e.b != b || e.c != c) g_bad = true;
    return &e;
}
}  // namespace

namespace nn::os {
u64 GetTlsValue(TlsSlot slot) { const Log* e = next(4, slot.innerValue, 0, 0); return e ? e->r : 0; }
s32 GetCurrentCoreNumber() { const Log* e = next(5, 0, 0, 0); return e ? (s32)e->r : 0; }
void YieldThread() { next(3, 0, 0, 0); }
}  // namespace nn::os

namespace gsys {
void RenderPipeline::SetupQueues() { next(1, reinterpret_cast<uint64_t>(this), 0, 0); }
void RenderPipeline::UpdateViews(const RenderViewUpdateArg& arg) {
    next(2, reinterpret_cast<uint64_t>(this), arg.coreIndex, arg.unk04 | (uint64_t(arg.unk08) << 32));
}
void RenderPipelineManager::WaitForPipelines() {
    const Log* e = next(6, 0, 0, 0);
    if (!e) return;
    const uint64_t M = reinterpret_cast<uint64_t>(g_mgr);
    for (const Write& w : e->writes) {
        if (w.addr == M + 0x210) g_mgr->setupDone = w.value;
        else if (w.addr == M + 0x218) g_mgr->gatherDone = w.value;
        else g_bad = true;
    }
}
// (the items' default virtuals: not reached)
s32 CalcShapeItemPartCount(const ShapeListItem&, s32) { std::abort(); }
void GetShapeItemEntrySphere(const ShapeListItem&, f32*) { std::abort(); }
u32 TestShapeItemLod(const ShapeListItem&, ShapeViewLocals&) { std::abort(); }
u32 GetShapeItemSlotPassWord(const ShapeListItem&, s32) { std::abort(); }
}  // namespace gsys

namespace {
constexpr uint64_t kD = 0x10000000, kRS = 0x100000;

template <class T> T rd(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
template <class T> void wr(uint64_t a, T v) { std::memcpy(reinterpret_cast<void*>(a), &v, sizeof v); }

/// The libs items and models of one case's records
struct Items {
    std::deque<gsys::ShapeListItem> items;
    std::map<uint64_t, gsys::ShapeListItem*> item_at;
    std::deque<gsys::ShapeListItemModel> models;
    std::map<uint64_t, gsys::ShapeListItemModel*> model_at;
    std::deque<gsys::ItemMaterials> params;
    std::deque<std::array<gsys::ShapeListModelView, 4>> views;
    std::map<uint64_t, uint64_t> raw_item;   // record -> its item's engine address

    gsys::ShapeListItemModel* model(uint64_t a) {
        if (auto it = model_at.find(a); it != model_at.end()) return it->second;
        gsys::ShapeListItemModel& m = models.emplace_back();
        model_at[a] = &m;
        gsys::ItemMaterials& p = params.emplace_back();
        p.pMaterials = reinterpret_cast<const gsys::ShapeListMaterial*>(rd<uint64_t>(rd<uint64_t>(a + 0x38) + 8));
        m.pParams = &p;
        auto& vs = views.emplace_back();
        const uint64_t va = rd<uint64_t>(a + 0x40);
        for (int v = 0; v < 4; v++) vs[v].unk60 = rd<float>(va + 0x100 * v + 0x60);
        m.pViews = vs.data();
        m.pSphere = reinterpret_cast<const float*>(rd<uint64_t>(a + 0x60));
        return &m;
    }
    gsys::ShapeListItem* item(uint64_t a) {
        if (auto it = item_at.find(a); it != item_at.end()) return it->second;
        gsys::ShapeListItem& i = items.emplace_back();
        item_at[a] = &i;
        i.pModel = model(rd<uint64_t>(a + 8));
        i.unk10 = rd<uint32_t>(a + 0x10);
        i.materialIndex = rd<uint16_t>(a + 0x1a);
        i.flags = rd<uint16_t>(a + 0x1e);
        i.unk28 = rd<uint32_t>(a + 0x28);
        return &i;
    }
    void records(uint64_t arr, int32_t n) {
        for (int32_t k = 0; k < n; k++) {
            const uint64_t r = rd<uint64_t>(arr + 8 * k);
            if (raw_item.count(r)) continue;
            const uint64_t I = rd<uint64_t>(r + 0x10);
            raw_item[r] = I;
            wr<uint64_t>(r + 0x10, reinterpret_cast<uint64_t>(item(I)));
        }
    }
    void queue_set(uint64_t V) {
        for (int q = 0; q < 6; q++) {
            const uint64_t Q = V + 0x1d8 + 0x100 * q;
            records(rd<uint64_t>(Q + 0x20), std::max(rd<int32_t>(Q + 0x2c), 0));
        }
    }
    void restore() {
        for (auto& [r, I] : raw_item) wr<uint64_t>(r + 0x10, I);
    }
};

struct Case { uint32_t kind, slot, x1; uint64_t x0; std::vector<uint8_t> before, after; std::vector<Log> log; };
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    if (mmap(reinterpret_cast<void*>(kD), kRS, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE,
             -1, 0) != reinterpret_cast<void*>(kD)) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rdf = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, kinds[3] = {}, bad = 0, nan_depths = 0;
    rdf(&n, 4);
    for (uint32_t ci = 0; ci < n; ci++) {
        Case c;
        uint32_t len, nl;
        rdf(&c.kind, 4), rdf(&c.slot, 4), rdf(&c.x1, 4), rdf(&c.x0, 8), rdf(&len, 4);
        c.before.resize(len), c.after.resize(len);
        rdf(c.before.data(), len), rdf(c.after.data(), len);
        rdf(&nl, 4);
        c.log.resize(nl);
        for (Log& e : c.log) {
            uint32_t nw;
            rdf(&e.id, 4), rdf(&e.a, 8), rdf(&e.b, 8), rdf(&e.c, 8), rdf(&e.r, 8), rdf(&nw, 4);
            e.writes.resize(nw);
            for (Write& w : e.writes) rdf(&w.addr, 8), rdf(&w.value, 4);
        }
        kinds[c.kind % 3]++;

        std::memcpy(reinterpret_cast<void*>(kD), c.before.data(), len);
        g_log = &c.log;
        g_at = 0;
        g_bad = false;
        Items items;
        std::vector<uint64_t> depths;
        auto groups = [&](uint64_t G) {
            const uint64_t e = rd<uint64_t>(G + 0x30);
            for (uint32_t k = 0; k < std::max<uint32_t>(rd<uint32_t>(G + 0x28), 1); k++) depths.push_back(e + 8 * k);
        };
        if (c.kind == 0) {
            auto& m = *reinterpret_cast<gsys::RenderPipelineManager*>(c.x0);
            for (int32_t i = 0; i < m.pipelineCount; i++) {
                const gsys::RenderPipeline& p = *m.ppPipelines[i];
                for (uint32_t v = 0; v < std::max<uint32_t>(p.queueSetCount, 1); v++) {
                    items.queue_set(reinterpret_cast<uint64_t>(&p.pQueueSets[v]));
                    groups(reinterpret_cast<uint64_t>(&p.pQueueSets[v].materialGroups));
                }
            }
            g_mgr = &m;
            m.BuildDrawQueues({c.slot});
        } else if (c.kind == 1) {
            items.records(c.x0, std::max((int32_t)c.x1, 0));
            gsys::SortRecordsByKey(reinterpret_cast<gsys::ShapeListRecord**>(c.x0), (int32_t)c.x1);
        } else {
            items.queue_set(c.x0 - 0x7d8);
            groups(c.x0);
            reinterpret_cast<gsys::MaterialGroupList*>(c.x0)->Build((uint16_t)c.x1);
        }
        items.restore();
        // (the set-apart rule: a group depth NaN where the engine's is a NaN: the default NaN's sign differs)
        for (uint64_t a : depths) {
            const uint32_t libs = rd<uint32_t>(a), engine = rd<uint32_t>(reinterpret_cast<uint64_t>(c.after.data()) + (a - kD));
            if (std::isnan(std::bit_cast<float>(libs)) && std::isnan(std::bit_cast<float>(engine))) {
                if (libs != engine) nan_depths++;
                wr<uint32_t>(a, engine);
            }
        }
        bool ok = !g_bad && g_at == c.log.size();
        if (!ok && bad < 10) std::printf("case %u kind %u: call log differs (at %zu of %zu)\n", ci, c.kind, g_at, c.log.size());
        const uint8_t* now = reinterpret_cast<const uint8_t*>(kD);
        if (std::memcmp(now, c.after.data(), len) != 0) {
            if (ok && bad < 10) {
                uint32_t b = 0;
                while (now[b] == c.after[b]) b++;
                std::printf("case %u kind %u: region +%#x: libs %02x engine %02x\n", ci, c.kind, b, now[b], c.after[b]);
            }
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases (%u build, %u sort, %u groups), %u differ (%u group depths another NaN)\n", n, kinds[0], kinds[1],
                kinds[2], bad, nan_depths);
    return bad != 0;
}
