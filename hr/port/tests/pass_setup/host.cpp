// Compares hr/port/render/pass_setup.cpp with the engine (emu.py). The arena is placed at the emulator's address; per
// case it is filled (splitmix64 from the case's seed, as emu.py) and patched, the port's structs are built from it,
// kind 0 runs render_pass_desc_init (index i), kind 1 view_passes_create; the residue is the arena's stack bytes at
// the engine's key frame. The written fields (the view's pass entries, the queues' registered masks, the probe list
// and its count, the job entries, pointers and counters, the hooks' logs) are stored back at their engine offsets and
// the arena below the stack is compared bitwise with the engine's.
// Build: hr/port/tests/run.sh pass_setup (tests.tsv). Run: host <cases.bin>
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include "port/render/pass_setup.h"

using namespace hr::port::render;
namespace sh = hr::port::shadow;

namespace {

enum Reg {
    rL, rE, rShadows, rSSettings, rSettings, rDeferred, rPSettings, rViews, rConfig, rEntries, rFormats, rChannels,
    rShading, rRecords, rReflection, rTone, rProbes, rPEntries, rPKeys, rPList, rJobs, rPointers, rOut, rListener,
    rStack, rCount
};
uint64_t base[rCount];
uint32_t size[rCount];
constexpr uint64_t kA0 = 0x10000000;
constexpr int kJobs = 24, kPointers = 26, kPointerPad = 2;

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

struct Patch { uint32_t off; std::vector<uint8_t> data; };
struct Change { uint32_t off; uint8_t v; };
struct Case { uint32_t kind, index; uint64_t seed; uint32_t a0; std::vector<Patch> patches; std::vector<Change> changes; };

const uint32_t kFormatTable[5] = {0x23, 0x1e, 0x1a, 0x2c, 0};

bool vfx_hook(const sh::ViewElement&, uint32_t group) {
    const uint64_t o = base[rOut];
    const uint32_t ret = rd<uint32_t>(o + 0x20);
    wr<uint32_t>(o + 0x24, rd<uint32_t>(o + 0x24) + 1);
    wr<uint32_t>(o + 0x28, group);
    wr<uint64_t>(o + 0x30, base[rE]);
    return ret & 1;
}
void listener_hook(const PassPipeline&, sh::ViewElement&, uint32_t event) {
    const uint64_t o = base[rOut];
    wr<uint32_t>(o + 0x38, rd<uint32_t>(o + 0x38) + 1);
    wr<uint32_t>(o + 0x3c, event);
    wr<uint64_t>(o + 0x40, base[rL]);
    wr<uint64_t>(o + 0x48, base[rE]);
}

void load_queue(ViewQueue& q, uint64_t a) {
    q.required_mask = rd<uint32_t>(a + 0x10);
    q.present_mask = rd<uint32_t>(a + 0x14);
    q.registered_mask = rd<uint32_t>(a + 0x1c);
    q.record_count = rd<int32_t>(a + 0x2c);
}

bool run(const Case& c, std::vector<uint8_t>& expect, uint32_t& at) {
    uint8_t* arena = reinterpret_cast<uint8_t*>(kA0);
    const uint32_t total = (uint32_t)(base[rStack] + size[rStack] - kA0);
    fill(arena, total, c.seed);
    for (const Patch& p : c.patches) std::memcpy(arena + p.off, p.data.data(), p.data.size());
    const uint32_t lo = (uint32_t)(base[rStack] - kA0);
    expect.assign(arena, arena + lo);
    for (const Change& ch : c.changes) expect[ch.off] = ch.v;

    const uint64_t L = base[rL], E = base[rE];
    // the shadow module (L+0xae0)
    sh::ShadowSettings ss;
    const uint64_t SS = base[rSSettings];
    ss.unk_4e0 = rd<uint8_t>(SS + 0x4e0);
    ss.create_depth_shadow = rd<uint8_t>(SS + 0xa40);
    ss.unk_19f8 = rd<uint8_t>(SS + 0x19f8);
    ss.unk_520 = rd<uint8_t>(SS + 0x520);
    auto shadows = std::make_unique<sh::SunShadowPass[]>(2);
    for (int i = 0; i < 2; i++) {
        const uint64_t F = base[rShadows] + 0x15d0 * i;
        shadows[i].cascade_count = rd<int32_t>(F + 0x250);
        shadows[i].map_width = rd<int32_t>(F + 0x408);
        shadows[i].map_height = rd<int32_t>(F + 0x428);
        shadows[i].unk_488 = rd<uint8_t>(F + 0x488);
    }
    auto a = std::make_unique<sh::ShadowModule>();
    a->settings = &ss;
    a->flags = rd<uint16_t>(L + 0xd14);
    a->shadow_count = rd<uint32_t>(L + 0xd58);
    a->shadows = shadows.get();
    a->view_enable = rd<uint32_t>(L + 0xe40);
    a->override_on = rd<uint8_t>(L + 0xe50);
    a->override_shadow = rd<int8_t>(L + 0xe51);
    a->override_view = rd<int8_t>(L + 0xe52);
    a->unk_e08 = rd<uint32_t>(L + 0x18e8);
    a->unk_e14 = rd<int32_t>(L + 0x18f4);
    a->unk_e2c = rd<uint8_t>(L + 0x190c);
    // the settings
    RenderSettings rs;
    const uint64_t S = base[rSettings];
    rs.unk_5a0 = rd<uint8_t>(S + 0x5a0), rs.unk_720 = rd<uint8_t>(S + 0x720), rs.unk_760 = rd<uint8_t>(S + 0x760);
    rs.unk_780 = rd<uint8_t>(S + 0x780), rs.unk_7c0 = rd<uint8_t>(S + 0x7c0), rs.unk_7e0 = rd<uint8_t>(S + 0x7e0);
    rs.unk_800 = rd<uint8_t>(S + 0x800), rs.unk_1588 = rd<uint8_t>(S + 0x1588);
    DeferredSettings ds;
    const uint64_t D = base[rDeferred];
    ds.unk_580 = rd<uint8_t>(D + 0x580), ds.unk_5c0 = rd<uint8_t>(D + 0x5c0), ds.unk_6e0 = rd<uint8_t>(D + 0x6e0);
    ds.unk_700 = rd<uint8_t>(D + 0x700), ds.unk_740 = rd<uint8_t>(D + 0x740), ds.unk_9a0 = rd<uint8_t>(D + 0x9a0);
    ds.unk_9c0 = rd<uint8_t>(D + 0x9c0), ds.unk_1188 = rd<uint8_t>(D + 0x1188);
    ProbeSettings ps;
    ps.unk_540 = rd<uint8_t>(base[rPSettings] + 0x540);
    ps.unk_560 = rd<uint8_t>(base[rPSettings] + 0x560);
    ToneGate tg;
    tg.on = rd<uint8_t>(base[rTone]);
    tg.view_mask = rd<uint32_t>(base[rTone] + 4);
    // the pass configuration
    ChannelObject ch[4];
    for (int i = 0; i < 4; i++) ch[i].unk_c0 = rd<uint8_t>(base[rChannels] + 0xc8 * i + 0xc0);
    TargetFormat fm[2];
    for (int i = 0; i < 2; i++) {
        const uint64_t X = base[rFormats] + 0x15c0 * i;
        TargetFormat& f = fm[i];
        f.flags_510 = rd<uint32_t>(X + 0x510);
        f.flags_aa8 = rd<uint32_t>(X + 0xaa8);
        f.value_b40 = rd<uint32_t>(X + 0xb40), f.slot_c60 = rd<int8_t>(X + 0xc60);
        f.value_c68 = rd<uint32_t>(X + 0xc68), f.slot_d88 = rd<int8_t>(X + 0xd88);
        f.value_d90 = rd<uint32_t>(X + 0xd90), f.slot_eb0 = rd<int8_t>(X + 0xeb0);
        f.slot_fd8 = rd<int8_t>(X + 0xfd8);
        f.value_fe0 = rd<uint32_t>(X + 0xfe0), f.slot_1100 = rd<int8_t>(X + 0x1100);
        f.unk_15a8 = rd<uint64_t>(X + 0x15a8), f.unk_15b0 = rd<uint32_t>(X + 0x15b0);
        f.unk_15b4 = rd<uint64_t>(X + 0x15b4), f.unk_15bc = rd<uint32_t>(X + 0x15bc);
    }
    auto channel = [&](uint64_t v) -> const ChannelObject* {
        return v == 0 ? nullptr : &ch[(v - base[rChannels]) / 0xc8];
    };
    auto entries = std::make_unique<PassConfigEntry[]>(2);
    for (int i = 0; i < 2; i++) {
        const uint64_t N = base[rEntries] + 0x53d8 * i;
        PassConfigEntry& n = entries[i];
        n.flags = rd<uint32_t>(N);
        n.flags_6 = rd<uint8_t>(N + 6);
        n.unk_1c8 = rd<uint32_t>(N + 0x1c8);
        std::memcpy(n.viewport_20, (void*)(N + 0x20), 16);
        std::memcpy(n.depth_30, (void*)(N + 0x30), 12);
        std::memcpy(n.scissor_50, (void*)(N + 0x50), 16);
        std::memcpy(n.scissor, (void*)(N + 0x3a10), 16);
        std::memcpy(n.viewport, (void*)(N + 0x3e80), 16);
        std::memcpy(n.depth, (void*)(N + 0x3e90), 12);
        std::memcpy(n.scissor_b, (void*)(N + 0x3eb0), 16);
        std::memcpy(n.viewport_b, (void*)(N + 0x4320), 16);
        std::memcpy(n.depth_b, (void*)(N + 0x4330), 12);
        std::memcpy(n.scissor_c, (void*)(N + 0x4350), 16);
        std::memcpy(n.viewport_c, (void*)(N + 0x47c0), 16);
        std::memcpy(n.depth_c, (void*)(N + 0x47d0), 12);
        for (int j = 0; j < 9; j++) {
            n.channels_60[j] = channel(rd<uint64_t>(N + 0x60 + 8 * j));
            n.channels[j] = channel(rd<uint64_t>(N + 0x3a20 + 8 * j));
        }
        n.format = &fm[(rd<uint64_t>(N + 0x5338) - base[rFormats]) / 0x15c0];
    }
    PassConfig cf;
    const uint64_t C = base[rConfig];
    cf.entry_count = rd<uint32_t>(C + 8);
    cf.entries = entries.get();
    cf.flags = rd<uint32_t>(C + 0x18);
    cf.unk_20 = rd<uint32_t>(C + 0x20), cf.unk_24 = rd<uint32_t>(C + 0x24), cf.unk_30 = rd<uint32_t>(C + 0x30);
    cf.unk_3c = rd<uint32_t>(C + 0x3c), cf.unk_44 = rd<uint32_t>(C + 0x44);
    // the shading set, the reflection
    ShadingRecord recs[2];
    for (int i = 0; i < 2; i++) {
        const uint64_t R = base[rRecords] + 0xec8 * i;
        std::memcpy(recs[i].bytes_02, (void*)(R + 2), 10);
        recs[i].unk_294 = rd<uint32_t>(R + 0x294);
    }
    ShadingSet shs;
    shs.flags_8 = rd<uint8_t>(base[rShading] + 8);
    shs.record_count = rd<uint32_t>(base[rShading] + 0x10);
    shs.records = recs;
    ReflectionTarget rt;
    rt.format_index = rd<int32_t>(base[rReflection] + 0x2e8);
    rt.scale_x = rd<uint32_t>(base[rReflection] + 0x330);
    rt.scale_y = rd<uint32_t>(base[rReflection] + 0x334);
    // the probe set
    const uint64_t X = base[rProbes];
    ProbeSet pr;
    load_queue(pr.queues[0], X + 0x48);
    load_queue(pr.queues[1], X + 0x148);
    pr.key_limit = rd<uint32_t>(X + 0x248);
    std::vector<sh::CascadePassKey> pkeys(6);
    std::memcpy(pkeys.data(), (void*)base[rPKeys], 6 * 0xc0);
    pr.keys = pkeys.data();
    pr.pass = reinterpret_cast<const void*>(X + 0x258);
    pr.entry_count = rd<int32_t>(X + 0xee8);
    ProbeEntry pe[6];
    for (int j = 0; j < 6; j++) {
        const uint64_t P = base[rPEntries] + 0x1c0 * j;
        pe[j].unk_160 = rd<uint64_t>(P + 0x160);
        pe[j].first = rd<int8_t>(P + 0x1b8);
        pe[j].last = rd<int8_t>(P + 0x1b9);
    }
    pr.entries = pe;
    pr.list_limit = rd<uint32_t>(X + 0xf00);
    int32_t plist[16];
    std::memcpy(plist, (void*)base[rPList], sizeof plist);
    pr.list = plist;
    pr.list_count = rd<int32_t>(X + 0xf10);
    // the layer: queue sets and the job list
    auto layer = std::make_unique<QueueLayer>();
    layer->view_limit = rd<uint32_t>(L + 0x3278);
    std::vector<QueueView> views(2);
    for (int s = 0; s < 2; s++)
        for (int q = 0; q < 6; q++) load_queue(views[s].queues[q], base[rViews] + 0x830 * s + 0x1d8 + 0x100 * q);
    layer->views = views.data();
    JobList& j = layer->jobs;
    std::vector<JobEntry> jobs(kJobs);
    const uint64_t ea = base[rJobs], pa = base[rPointers] + 8 * kPointerPad;
    for (int i = 0; i < kJobs; i++) {
        const uint64_t e = ea + 0x28 * i;
        jobs[i].pass = reinterpret_cast<const void*>(rd<uint64_t>(e));
        jobs[i].queue = reinterpret_cast<ViewQueue*>(rd<uint64_t>(e + 8));
        jobs[i].key = reinterpret_cast<const sh::CascadePassKey*>(rd<uint64_t>(e + 0x10));
        jobs[i].range.start = rd<int32_t>(e + 0x18);
        jobs[i].range.count = rd<int32_t>(e + 0x1c);
        jobs[i].hint = rd<uint32_t>(e + 0x20);
    }
    std::vector<JobEntry*> pointers(kPointers);
    for (int i = 0; i < kPointers; i++) pointers[i] = reinterpret_cast<JobEntry*>(rd<uint64_t>(pa + 8 * (i - kPointerPad)));
    j.unk_3b15 = rd<uint8_t>(L + 0x3b15);
    j.unk_3b19 = rd<uint8_t>(L + 0x3b19);
    j.job_list = rd<uint64_t>(L + 0x3c08);
    j.entry_limit = rd<uint32_t>(L + 0x3c10);
    j.entries = jobs.data();
    j.entry_counter = rd<uint32_t>(L + 0x3c20);
    j.pointer_counter = rd<int32_t>(L + 0x3c28);
    j.pointer_limit = rd<int32_t>(L + 0x3c2c);
    j.pointers = pointers.data() + kPointerPad;
    j.records_per_job = rd<uint32_t>(L + 0x3c38);
    j.max_jobs = rd<int32_t>(L + 0x3c3c);
    // the pipeline
    PassPipeline l;
    l.layer = layer.get();
    std::memcpy(l.pass_enable, (void*)(L + 0x140), sh::kPassEntries);
    l.settings = &rs;
    l.shadow = a.get();
    l.deferred = &ds;
    l.config = &cf;
    l.tone_gate = &tg;
    l.unk_27c0 = rd<uint8_t>(L + 0x27c0);
    l.unk_29f8 = rd<uint32_t>(L + 0x29f8);
    l.unk_2ed0 = rd<uint64_t>(L + 0x2ed0);
    l.shading = rd<uint64_t>(L + 0x2ed8) ? &shs : nullptr;
    l.unk_2ee1 = rd<uint8_t>(L + 0x2ee1);
    l.unk_2ee8 = rd<int32_t>(L + 0x2ee8);
    l.unk_2ef9 = rd<uint8_t>(L + 0x2ef9);
    l.probe_settings = &ps;
    l.probes = rd<uint64_t>(L + 0x30f0) ? &pr : nullptr;
    l.reflection = rd<uint64_t>(L + 0x30f8) ? &rt : nullptr;
    l.unk_3b24 = rd<uint32_t>(L + 0x3b24);
    l.listener = rd<uint64_t>(L + 0x3b60);
    // the view
    auto e = std::make_unique<sh::ViewElement>();
    e->view_slot = rd<uint8_t>(E + 8);
    e->unk_54d8 = rd<uint32_t>(E + 0x54d8);
    e->unk_54dc = rd<uint16_t>(E + 0x54dc);
    e->queue_set = rd<int8_t>(E + 0x54df);
    for (int i = 0; i < sh::kPassEntries; i++) {
        const uint64_t P = E + 0x3828 + 0xd0 * i;
        e->passes[i].flags = rd<uint8_t>(P);
        std::memcpy(&e->passes[i].key, (void*)(P + 8), 0xc0);
        e->passes[i].out = rd<uint32_t>(P + 0xc8);
    }
    PassKeyImage img;
    img.unk_a0 = c.a0;
    img.format_table = kFormatTable;
    PassSetupHooks hooks;
    hooks.vfx_view_has_emitters = vfx_hook;
    hooks.listener_event = listener_hook;
    // the residue: render_pass_desc_init's key frame (sp + 8; its frame 0x150, f_80553cd0's 0x40)
    const uint64_t sp0 = base[rStack] + size[rStack] - 0x100;
    const uint64_t key_at = sp0 - (c.kind == 0 ? 0 : 0x40) - 0x150 + 8;
    sh::CascadePassKey residue;
    std::memcpy(&residue, (void*)key_at, sizeof residue);

    if (c.kind == 0)
        render_pass_desc_init(l, *e, (int32_t)c.index, img, hooks, &residue);
    else
        view_passes_create(l, *e, img, hooks, &residue);

    // the write-back
    for (int i = 0; i < sh::kPassEntries; i++) {
        const uint64_t P = E + 0x3828 + 0xd0 * i;
        wr<uint8_t>(P, e->passes[i].flags);
        std::memcpy((void*)(P + 8), &e->passes[i].key, 0xc0);
    }
    for (int s = 0; s < 2; s++)
        for (int q = 0; q < 6; q++)
            wr<uint32_t>(base[rViews] + 0x830 * s + 0x1d8 + 0x100 * q + 0x1c, views[s].queues[q].registered_mask);
    std::memcpy((void*)base[rPList], plist, sizeof plist);
    wr<int32_t>(X + 0xf10, pr.list_count);
    auto raw_of = [&](const void* p) -> uint64_t {
        for (int s = 0; s < 2; s++)
            for (int q = 0; q < 6; q++)
                if (p == &views[s].queues[q]) return base[rViews] + 0x830 * s + 0x1d8 + 0x100 * q;
        for (int q = 0; q < 2; q++)
            if (p == &pr.queues[q]) return X + 0x48 + 0x100 * q;
        for (int i = 0; i < sh::kPassEntries; i++)
            if (p == &e->passes[i].key) return E + 0x3828 + 0xd0 * i + 8;
        for (int k = 0; k < 6; k++)
            if (p == &pkeys[k]) return base[rPKeys] + 0xc0 * k;
        if (p == e.get()) return E;
        return reinterpret_cast<uint64_t>(p);
    };
    wr<uint32_t>(L + 0x3c20, j.entry_counter);
    wr<int32_t>(L + 0x3c28, j.pointer_counter);
    for (int i = 0; i < kJobs; i++) {
        const uint64_t a2 = ea + 0x28 * i;
        wr<uint64_t>(a2, raw_of(jobs[i].pass));
        wr<uint64_t>(a2 + 8, raw_of(jobs[i].queue));
        wr<uint64_t>(a2 + 0x10, raw_of(jobs[i].key));
        wr<int32_t>(a2 + 0x18, jobs[i].range.start);
        wr<int32_t>(a2 + 0x1c, jobs[i].range.count);
        wr<uint32_t>(a2 + 0x20, jobs[i].hint);
    }
    for (int i = 0; i < kPointers; i++) {
        const JobEntry* x = pointers[i];
        uint64_t v = reinterpret_cast<uint64_t>(x);
        if (x >= jobs.data() && x < jobs.data() + kJobs) v = ea + 0x28 * (uint64_t)(x - jobs.data());
        wr<uint64_t>(pa + 8 * (i - kPointerPad), v);
    }
    for (at = 0; at < lo; at++)
        if (arena[at] != expect[at]) return false;
    return true;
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
    const size_t total = (base[rStack] + size[rStack] - kA0 + 0xfff) & ~(size_t)0xfff;
    if (base[0] != kA0 ||
        mmap(reinterpret_cast<void*>(kA0), total, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != reinterpret_cast<void*>(kA0)) {
        std::perror("mmap");
        return 2;
    }
    uint32_t bad = 0, kinds[2] = {}, bads[2] = {};
    std::vector<uint8_t> expect;
    for (uint32_t ci = 0; ci < n; ci++) {
        Case c;
        rdf(&c.kind, 4), rdf(&c.index, 4), rdf(&c.seed, 8), rdf(&c.a0, 4);
        uint32_t np;
        rdf(&np, 4);
        c.patches.resize(np);
        for (Patch& p : c.patches) {
            uint32_t len;
            rdf(&p.off, 4), rdf(&len, 4);
            p.data.resize(len);
            rdf(p.data.data(), len);
        }
        uint32_t nc;
        rdf(&nc, 4);
        c.changes.resize(nc);
        for (Change& ch : c.changes) rdf(&ch.off, 4), rdf(&ch.v, 1);
        kinds[c.kind & 1]++;
        uint32_t at = 0;
        if (!run(c, expect, at)) {
            if (bad < 10) {
                int r = 0;
                while (r + 1 < rCount && base[r + 1] <= kA0 + at) r++;
                std::printf("case %u kind %u index %#x: arena +%#x (region %d +%#llx): port %02x engine %02x\n", ci,
                            c.kind, c.index, at, r, (unsigned long long)(kA0 + at - base[r]),
                            reinterpret_cast<uint8_t*>(kA0)[at], expect[at]);
            }
            bad++;
            bads[c.kind & 1]++;
        }
    }
    std::printf("%u cases (%u desc_init, %u view_passes), %u differ (%u, %u)\n", n, kinds[0], kinds[1], bad, bads[0],
                bads[1]);
    return bad != 0;
}
