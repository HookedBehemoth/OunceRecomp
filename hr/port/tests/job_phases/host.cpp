// Compares hr/port/render/job_phases.cpp (job_phase_per_list) with the engine (emu.py). The arena is placed at the
// emulator's address; per case it is filled and patched as emu.py does, the pipeline and view elements are built from
// it, the port runs with hooks that log their calls in the emulator's form (the engine's registers: the hook's
// arguments and the values the engine derives from them), the claims and the config entries' +0x1c8 words are stored
// back, and the arena and the call log are compared with the engine's.
// Build: hr/port/tests/run.sh job_phases (tests.tsv). Run: host <cases.bin>
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include "port/render/job_phases.h"

using namespace hr::port::render;
namespace sh = hr::port::shadow;

namespace {

enum Reg {
    rL, rE, rClaims, rConfig, rEntries, rViews, rISettings, rItems, rItemList, rSettings, rPSettings, rProbes,
    rCameras, rListener, rCount
};
uint64_t base[rCount];
uint32_t size[rCount];
constexpr uint64_t kA0 = 0x10000000, kLStub = 0x30000100, kDefaultListener = 0x83b73f10;

template <class T> T rd(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
template <class T> void wr(uint64_t a, T v) { std::memcpy(reinterpret_cast<void*>(a), &v, sizeof v); }

void fill(uint8_t* p, size_t n, uint64_t seed) {
    for (size_t i = 0; i * 8 < n; i++) {
        uint64_t z = seed + (uint64_t)(i + 1) * 0x9e3779b97f4a7c15ull;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        z ^= z >> 31;
        std::memcpy(p + 8 * i, &z, n - 8 * i < 8 ? n - 8 * i : 8);
    }
}

struct Log {
    uint32_t id;
    uint64_t x[5];
    uint32_t s[4];
    bool operator==(const Log& o) const {
        return id == o.id && std::memcmp(x, o.x, sizeof x) == 0 && std::memcmp(s, o.s, sizeof s) == 0;
    }
};
std::vector<Log> got;
sh::ViewElement* elements = nullptr;

uint64_t e_addr(const sh::ViewElement& e) { return base[rE] + 0x5548 * (uint64_t)(&e - elements); }
void add(uint32_t id, uint64_t x0 = 0, uint64_t x1 = 0, uint64_t x2 = 0, uint64_t x3 = 0, uint64_t x4 = 0,
         uint64_t cam_floats = 0) {
    Log l{};
    l.id = id, l.x[0] = x0, l.x[1] = x1, l.x[2] = x2, l.x[3] = x3, l.x[4] = x4;
    if (cam_floats)
        for (int i = 0; i < 4; i++) l.s[i] = rd<uint32_t>(cam_floats + 0x228 + 4 * i);
    got.push_back(l);
}

PhaseHooks make_hooks() {
    PhaseHooks h;
    h.view_block_write = [](sh::ViewElement& e) { add(0, e_addr(e) + 0x3160); };
    h.item_update = [](uint64_t item, uint8_t slot, uint64_t cam) {
        add(1, item, slot, cam, cam + 0x1a8, cam + 0x248, cam);
    };
    h.shadow_bind = [](PassPipeline&, sh::ViewElement& e) { add(2, base[rL] + 0xae0, e_addr(e)); };
    h.shadow_update = [](PassPipeline&, sh::ViewElement& e) { add(3, base[rL] + 0xae0, e_addr(e)); };
    h.object_3100_update = [](uint64_t obj, uint8_t slot, uint64_t cam) {
        add(4, obj, slot, cam, cam + 0x1a8, cam + 0x248, cam);
    };
    h.view_flags_update = [](PassPipeline&, sh::ViewElement& e) { add(5, base[rL], e_addr(e)); };
    h.view_passes = [](PassPipeline&, sh::ViewElement& e) { add(6, base[rL], e_addr(e)); };
    h.slot_update = [](PassPipeline&, uint8_t slot) { add(7, base[rL], slot); };
    h.object_3b70_update = [](uint64_t obj, uint8_t slot, uint64_t cam) { add(8, obj, slot, cam, cam + 0x1a8); };
    h.view_update_1a98 = [](PassPipeline&, sh::ViewElement& e) { add(9, base[rL] + 0x1a98, e_addr(e)); };
    h.object_3108_update = [](uint64_t obj) { add(10, obj); };
    h.probe_block_write = [](uint64_t block) { add(0, block); };
    h.view_update_19e8 = [](PassPipeline&, sh::ViewElement& e, uint32_t bit) { add(11, base[rL] + 0x19e8, e_addr(e), bit); };
    h.listener_job = [](PassPipeline&, sh::ViewElement& e, uint32_t index) {
        const uint64_t obj = rd<uint64_t>(base[rL] + 0x3b60);
        const uint64_t fn = rd<uint64_t>(rd<uint64_t>(obj) + 0x38);
        if (fn != kDefaultListener) {
            if (fn == kLStub) add(13, obj, 0, base[rL], e_addr(e), index);
        } else if (rd<uint8_t>(obj + 0x70) & 1) {
            add(14, rd<uint32_t>(obj + 0x68), index);
        }
    };
    h.yield = [] { add(12); };
    return h;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rdf = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, nreg;
    rdf(&n, 4), rdf(&nreg, 4);
    if (nreg != rCount) return 2;
    for (int r = 0; r < rCount; r++) rdf(&base[r], 8), rdf(&size[r], 4);
    const uint32_t total = (uint32_t)(base[rCount - 1] + size[rCount - 1] - kA0);
    const size_t mapped = (total + 0xfff) & ~(size_t)0xfff;
    if (base[0] != kA0 || mmap(reinterpret_cast<void*>(kA0), mapped, PROT_READ | PROT_WRITE,
                               MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != reinterpret_cast<void*>(kA0)) {
        std::perror("mmap");
        return 2;
    }
    uint8_t* arena = reinterpret_cast<uint8_t*>(kA0);
    const PhaseHooks hooks = make_hooks();
    uint32_t bad = 0, calls = 0;
    std::vector<uint8_t> expect;
    for (uint32_t ci = 0; ci < n; ci++) {
        uint64_t seed;
        rdf(&seed, 8);
        fill(arena, total, seed);
        uint32_t np;
        rdf(&np, 4);
        for (uint32_t k = 0; k < np; k++) {
            uint32_t off, len;
            rdf(&off, 4), rdf(&len, 4);
            rdf(arena + off, len);
        }
        expect.assign(arena, arena + total);
        uint32_t nc;
        rdf(&nc, 4);
        for (uint32_t k = 0; k < nc; k++) {
            uint32_t off;
            uint8_t v;
            rdf(&off, 4), rdf(&v, 1);
            expect[off] = v;
        }
        uint32_t nl;
        rdf(&nl, 4);
        std::vector<Log> want(nl);
        for (Log& l : want) {
            l = Log{};
            rdf(&l.id, 4);
            rdf(l.x, 40);
            rdf(l.s, 16);
        }
        calls += nl;

        const uint64_t L = base[rL];
        // the pipeline
        std::vector<sh::ViewElement> es(3);
        elements = es.data();
        for (int k = 0; k < 3; k++) {
            const uint64_t E = base[rE] + 0x5548 * k;
            es[k].view_slot = rd<uint8_t>(E + 8);
            es[k].cameras = rd<uint64_t>(E + 0x18);
            es[k].unk_54dc = rd<uint16_t>(E + 0x54dc);
            es[k].queue_set = rd<int8_t>(E + 0x54df);
            es[k].camera_index = rd<uint8_t>(E + 0x54e0);
        }
        ClaimSlot claims[5];
        std::memcpy(claims, (void*)base[rClaims], sizeof claims);
        PassConfigEntry* entries = new PassConfigEntry[2];
        for (int k = 0; k < 2; k++) entries[k].unk_1c8 = rd<uint32_t>(base[rEntries] + 0x53d8 * k + 0x1c8);
        PassConfig cf;
        cf.entry_count = rd<uint32_t>(base[rConfig] + 8);
        cf.entries = entries;
        auto layer = std::make_unique<QueueLayer>();
        std::vector<QueueView> views(2);
        for (int s = 0; s < 2; s++) views[s].queues[0].flags = rd<uint8_t>(base[rViews] + 0x830 * s + 0x1e0);
        layer->view_limit = rd<uint32_t>(L + 0x3278);
        layer->views = views.data();
        ItemSetSettings is;
        is.unk_900 = rd<uint8_t>(base[rISettings] + 0x900);
        ViewItemSet items;
        const uint64_t X = base[rItems];
        items.unk_2468 = rd<uint32_t>(X + 0x2468);
        items.unk_246c = rd<uint32_t>(X + 0x246c);
        items.item_count = rd<int32_t>(X + 0xbd8);
        uint64_t itemlist[4];
        std::memcpy(itemlist, (void*)base[rItemList], sizeof itemlist);
        items.items = itemlist;
        RenderSettings rs;
        rs.unk_680 = rd<uint8_t>(base[rSettings] + 0x680);
        ProbeSettings ps;
        ps.unk_480 = rd<uint8_t>(base[rPSettings] + 0x480);
        ps.unk_540 = rd<uint8_t>(base[rPSettings] + 0x540);
        ps.unk_5e0 = rd<uint8_t>(base[rPSettings] + 0x5e0);
        ProbeSet pr;
        pr.block_count = rd<int32_t>(base[rProbes] + 0x12a8);
        pr.blocks = rd<uint64_t>(base[rProbes] + 0x12b0);
        PassPipeline l;
        l.layer = layer.get();
        l.settings = &rs;
        l.config = &cf;
        l.probe_settings = &ps;
        l.probes = rd<uint64_t>(L + 0x30f0) ? &pr : nullptr;
        l.listener = rd<uint64_t>(L + 0x3b60);
        l.element_count = rd<int32_t>(L + 0x130);
        l.elements = es.data();
        l.item_settings = &is;
        l.items = rd<uint64_t>(L + 0x1af0) ? &items : nullptr;
        l.unk_3100 = rd<uint64_t>(L + 0x3100);
        l.unk_3108 = rd<uint64_t>(L + 0x3108);
        l.unk_3b70 = rd<uint64_t>(L + 0x3b70);
        l.unk_3b14 = rd<uint32_t>(L + 0x3b14);
        l.claim_limit = rd<uint32_t>(L + 0x3c40);
        l.claims = claims;

        got.clear();
        job_phase_per_list(l, hooks, PassKeyImage{}, PassSetupHooks{}, nullptr);

        std::memcpy((void*)base[rClaims], claims, sizeof claims);
        for (int k = 0; k < 2; k++) wr<uint32_t>(base[rEntries] + 0x53d8 * k + 0x1c8, entries[k].unk_1c8);
        delete[] entries;
        uint32_t at = 0;
        while (at < total && arena[at] == expect[at]) at++;
        const bool mem_ok = at == total;
        const bool log_ok = got == want;
        if (!mem_ok || !log_ok) {
            if (bad < 10) {
                if (!mem_ok) {
                    int r = 0;
                    while (r + 1 < rCount && base[r + 1] <= kA0 + at) r++;
                    std::printf("case %u: arena +%#x (region %d +%#llx): port %02x engine %02x\n", ci, at, r,
                                (unsigned long long)(kA0 + at - base[r]), arena[at], expect[at]);
                } else {
                    size_t k = 0;
                    while (k < got.size() && k < want.size() && got[k] == want[k]) k++;
                    std::printf("case %u: call %zu of %zu / %zu: port id %d engine id %d\n", ci, k, got.size(),
                                want.size(), k < got.size() ? (int)got[k].id : -1,
                                k < want.size() ? (int)want[k].id : -1);
                    if (k < got.size() && k < want.size())
                        for (int i = 0; i < 5; i++)
                            std::printf("case   x%d port %#llx engine %#llx\n", i, (unsigned long long)got[k].x[i],
                                        (unsigned long long)want[k].x[i]);
                }
            }
            bad++;
        }
    }
    std::printf("%u cases (%u calls), %u differ\n", n, calls, bad);
    return bad != 0;
}
