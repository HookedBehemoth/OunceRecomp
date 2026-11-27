// Compares hr/port/cull/bookkeeping.cpp's query_block_alloc, query_result_read, instance_lod_flush and arena_commit
// with the engine's 0x8366d570, 0x8356ae30, 0x835b21f0 and 0x81236090 under unicorn (emu.py). The data region is
// mapped at the emulator's address; the port's structs are read from the case's region at the engine's offsets, the
// port runs, its structs are written back at those offsets, and the region after the call (the flag bytes cleared in
// place, the LOD store, the counter), the result and the hook log (the procs with their arguments, the alignment
// vfunc, the TLS and core queries, in order) are compared bitwise. Build (repository root):
//   g++ -std=c++20 -O2 -Ihr hr/port/tests/cull_bookkeeping/host.cpp hr/port/cull/bookkeeping.cpp -o <scratch>/cb
// Run: <scratch>/cb <cases.bin>
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/cull/bookkeeping.h"

using namespace hr::port::cull;

namespace {
constexpr uintptr_t kData = 0x10000000;
constexpr size_t kRegion = 0x10000;
constexpr uint64_t kAlignStub = 0x30000000 + 0x10 * 8;
constexpr uint64_t kDefaultAlign = 0x8002a580, kFieldAlign = 0x80365940;

template <class T>
T get(uint64_t a) {
    T v;
    std::memcpy(&v, (const void*)(uintptr_t)a, sizeof v);
    return v;
}
template <class T>
void put(uint64_t a, T v) {
    std::memcpy((void*)(uintptr_t)a, &v, sizeof v);
}

enum Proc : uint32_t { kFlags, kInval, kFlush, kFin, kDev, kDef, kStor, kInit, kAlign, kTls, kCore };
const char* const kProcName[] = {"flags", "inval", "flush", "fin", "dev", "def", "stor", "init", "align", "tls",
                                 "core"};

struct Log {
    uint32_t p;
    uint64_t a, b, c;
    bool operator==(const Log& o) const { return p == o.p && a == o.a && b == o.b && c == o.c; }
};

// the guest objects behind the host structs (their guest addresses for the log and the write-back)
GpuMemoryPool g_mp[2];
GpuMemoryBase g_base;
uint64_t g_mp_addr[2];
QueryBlock g_blocks[8];
uint64_t g_blocks_addr = 0;
QueryReportSource g_src[2];
uint64_t g_src_addr[2];

uint64_t mp_addr(const GpuMemoryPool* p) {
    for (int i = 0; i < 2; i++)
        if (p == &g_mp[i]) return g_mp_addr[i];
    return p ? ~0ull : 0;
}
uint64_t block_addr(const QueryBlock& b) { return g_blocks_addr + 0x80 * (uint64_t)(&b - g_blocks); }

struct Hooks final : BookkeepingHooks {
    std::vector<Log> log;
    std::vector<uint64_t> ret;
    size_t next = 0;
    uint64_t take() { return next < ret.size() ? ret[next++] : 0xdeadbeef; }
    int32_t call_alignment(uint64_t fn, const LodBuffer& b) override {
        if (fn == kFieldAlign) return (int32_t)b.field_alignment;   // the image's code, not a stub
        if (fn == kDefaultAlign) return 0x100;
        log.push_back({kAlign, kData + 0x100, 0, 0});
        (void)b;
        return (int32_t)take();
    }
    uint32_t memory_pool_flags(const GpuMemoryPool& p) override {
        log.push_back({kFlags, mp_addr(&p), 0, 0});
        return (uint32_t)take();
    }
    void memory_pool_flush(const GpuMemoryPool& p, uint64_t o, uint64_t s) override {
        log.push_back({kFlush, mp_addr(&p), o, s});
    }
    void memory_pool_invalidate(const GpuMemoryPool& p, uint64_t o, uint64_t s) override {
        log.push_back({kInval, mp_addr(&p), o, s});
    }
    void buffer_finalize(QueryBlock& b) override { log.push_back({kFin, block_addr(b) + 0x50, 0, 0}); }
    void builder_set_device(uint64_t d) override { log.push_back({kDev, d, 0, 0}); }
    void builder_set_defaults() override { log.push_back({kDef, 0, 0, 0}); }
    void builder_set_storage(const GpuMemoryPool* m, uint64_t o, uint32_t s) override {
        log.push_back({kStor, mp_addr(m), o, s});
    }
    void buffer_initialize(QueryBlock& b) override { log.push_back({kInit, block_addr(b) + 0x50, 0, 0}); }
    uint64_t tls_value(uint32_t slot) override {
        log.push_back({kTls, slot, 0, 0});
        return take();
    }
    int32_t core_number() override {
        log.push_back({kCore, 0, 0, 0});
        return (int32_t)take();
    }
};

/// a memory pool object at guest address a (index i of the host pools)
const GpuMemoryPool* load_mp(int i, uint64_t a) {
    if (!a) return nullptr;
    g_mp_addr[i] = a;
    g_mp[i].cpu_map = (uint8_t*)(uintptr_t)get<uint64_t>(a + 0x100);
    g_mp[i].unk_10c = get<uint32_t>(a + 0x10c);
    const uint64_t b = get<uint64_t>(a + 0x110);
    // (the read cases leave +0x110 random: only the allocator reads it, and its cases point it into the region)
    g_base.address = b >= kData && b < kData + kRegion ? get<uint64_t>(b + 0x18) : 0;
    g_mp[i].base = b ? &g_base : nullptr;
    return &g_mp[i];
}

void load_block(QueryBlock& b, uint64_t a) {
    b.report_bytes = get<uint32_t>(a + 0x08);
    b.slots_per_row = get<uint16_t>(a + 0x0c);
    b.unk_0e = get<uint8_t>(a + 0x0e);
    b.row = get<uint8_t>(a + 0x0f);
    b.state = get<uint8_t>(a + 0x11);
    b.flag_count = get<uint32_t>(a + 0x18);
    b.slot_flags = (uint8_t*)(uintptr_t)get<uint64_t>(a + 0x20);
    b.slot_total = get<uint32_t>(a + 0x28);
    b.issue_frame = get<uint32_t>(a + 0x2c);
    b.report_offset = get<uint64_t>(a + 0x30);
    b.pool_word = get<uint32_t>(a + 0x38);
    b.memory = nullptr;          // set by the caller (the guest words are pointers to guest objects)
    b.report_source = nullptr;
}

void store_block(const QueryBlock& b, uint64_t a, uint64_t mem, uint64_t src) {
    put(a + 0x08, b.report_bytes);
    put(a + 0x0c, b.slots_per_row);
    put(a + 0x0e, b.unk_0e);
    put(a + 0x0f, b.row);
    put(a + 0x11, b.state);
    put(a + 0x18, b.flag_count);
    put(a + 0x20, (uint64_t)(uintptr_t)b.slot_flags);
    put(a + 0x28, b.slot_total);
    put(a + 0x2c, b.issue_frame);
    put(a + 0x30, b.report_offset);
    put(a + 0x38, b.pool_word);
    put(a + 0x40, mem);
    put(a + 0x48, src);
}

// ---- the four kinds -------------------------------------------------------------------------------------------------

uint64_t run_alloc(const uint64_t* args, Hooks& h) {
    const uint64_t P = args[0];
    QueryPool pool;
    pool.capacity = get<uint32_t>(P + 0x08);
    for (int i = 0; i < 3; i++) pool.frame_cursor[i] = get<uint32_t>(P + 0x0c + 4 * i);
    pool.cursor = get<uint32_t>(P + 0x18);
    pool.allocated_slots = get<uint32_t>(P + 0x20);
    pool.source.base_offset = get<uint64_t>(P + 0x30);
    pool.source.memory = load_mp(0, get<uint64_t>(P + 0x38));
    pool.flag_capacity = get<uint32_t>(P + 0x68);
    pool.flags = (uint8_t*)(uintptr_t)get<uint64_t>(P + 0x70);
    pool.block_ring_size = get<uint32_t>(P + 0xd8);
    for (int i = 0; i < 3; i++) pool.block_mark[i] = get<uint32_t>(P + 0xdc + 4 * i);
    pool.block_index = get<uint32_t>(P + 0xe8);
    pool.status = get<uint32_t>(P + 0xec);
    pool.allocation_count = get<uint32_t>(P + 0xf0);
    pool.block_count = get<uint32_t>(P + 0x128);
    g_blocks_addr = get<uint64_t>(P + 0x130);
    for (int i = 0; i < 8; i++) {
        load_block(g_blocks[i], g_blocks_addr + 0x80 * i);
        // the blocks' pointers: kept as guest words unless the allocator writes them (compared after)
    }
    uint64_t old_mem[8], old_src[8];
    for (int i = 0; i < 8; i++) {
        old_mem[i] = get<uint64_t>(g_blocks_addr + 0x80 * i + 0x40);
        old_src[i] = get<uint64_t>(g_blocks_addr + 0x80 * i + 0x48);
    }
    pool.blocks = g_blocks;
    pool.frame_slot = get<uint32_t>(P + 0x138);
    QueryAllocGlobals g;
    // [[g_84cacc98]] = D+0x1300, [[g_84ca2d60]] = D+0x1400, [g_84e9fc78] = D+0x2200 (emu.py)
    g.device = get<uint64_t>(kData + 0x1300 + 0x170);
    g.live_buffers = (uint32_t*)(uintptr_t)(kData + 0x1400 + 0xd34);
    g.frame = get<uint32_t>(kData + 0x2200 + 0xc);
    QueryBlock& B = query_block_alloc(pool, (int32_t)args[1], g, h);
    // write back
    put(P + 0x08, pool.capacity);
    for (int i = 0; i < 3; i++) put(P + 0x0c + 4 * i, pool.frame_cursor[i]);
    put(P + 0x18, pool.cursor);
    put(P + 0x20, pool.allocated_slots);
    put(P + 0x30, pool.source.base_offset);
    put(P + 0x38, mp_addr(pool.source.memory));
    put(P + 0x68, pool.flag_capacity);
    put(P + 0x70, (uint64_t)(uintptr_t)pool.flags);
    put(P + 0xd8, pool.block_ring_size);
    for (int i = 0; i < 3; i++) put(P + 0xdc + 4 * i, pool.block_mark[i]);
    put(P + 0xe8, pool.block_index);
    put(P + 0xec, pool.status);
    put(P + 0xf0, pool.allocation_count);
    put(P + 0x128, pool.block_count);
    put(P + 0x138, pool.frame_slot);
    for (int i = 0; i < 8; i++) {
        const QueryBlock& b = g_blocks[i];
        const bool touched = &b == &B;
        store_block(b, g_blocks_addr + 0x80 * i, touched ? mp_addr(b.memory) : old_mem[i],
                    touched ? (b.report_source == &pool.source ? P + 0x28 : ~0ull) : old_src[i]);
    }
    return block_addr(B);
}

uint64_t run_read(const uint64_t* args, Hooks& h) {
    const uint64_t a = args[0];
    QueryBlock b;
    load_block(b, a);
    b.memory = load_mp(0, get<uint64_t>(a + 0x40));
    const uint64_t s = get<uint64_t>(a + 0x48);
    if (s) {
        g_src_addr[0] = s;
        g_src[0].base_offset = get<uint64_t>(s + 0x08);
        g_src[0].memory = load_mp(1, get<uint64_t>(s + 0x10));
        b.report_source = &g_src[0];
    }
    uint64_t res;
    std::memcpy(&res, (const void*)(uintptr_t)args[1], 8);
    const bool r = query_result_read(b, res, (int32_t)args[2], (int32_t)args[3], h);
    std::memcpy((void*)(uintptr_t)args[1], &res, 8);
    return r;
}

uint64_t run_flush(const uint64_t* args, Hooks& h) {
    const uint64_t a = args[0];
    Instance i;
    i.lod_nibbles = get<uint32_t>(a + 0x6c);
    i.unk_78 = get<uint64_t>(a + 0x78);
    i.unk_84 = get<uint16_t>(a + 0x84);
    i.flags = get<uint16_t>(a + 0x86);
    i.unk_88 = get<uint16_t>(a + 0x88);
    const uint64_t ba = get<uint64_t>(a + 0x10);
    LodBufferVtable vt;
    vt.alignment = get<uint64_t>(get<uint64_t>(ba) + 0x28);
    LodBuffer b;
    b.vtable = &vt;
    b.cpu_map = (uint8_t*)(uintptr_t)get<uint64_t>(ba + 0x18);
    b.pool_offset = get<uint64_t>(ba + 0x20);
    b.pool = load_mp(0, get<uint64_t>(ba + 0x30));
    b.element_size = get<uint32_t>(ba + 0x40);
    b.unk_48 = get<uint16_t>(ba + 0x48);
    b.unk_4a = get<uint8_t>(ba + 0x4a);
    b.field_alignment = get<uint32_t>(ba + 0x88);
    LodFlushGlobals g;
    g.default_alignment_fn = kDefaultAlign;
    g.field_alignment_fn = kFieldAlign;
    g.lod_member_offset = get<uint32_t>(kData + 0x600 + 0x64);
    instance_lod_flush(i, b, g, h);
    put(a + 0x6c, i.lod_nibbles);
    put(a + 0x78, i.unk_78);
    put(a + 0x84, i.unk_84);
    put(a + 0x86, i.flags);
    put(a + 0x88, i.unk_88);
    return 0;
}

uint64_t run_commit(const uint64_t* args, Hooks& h) {
    const uint64_t a = args[0];
    VisibleList l;
    l.count = get<int32_t>(a);
    l.entries = (VisibleEntry*)(uintptr_t)get<uint64_t>(a + 8);
    // the slots are 0x18 bytes in the engine and in ArenaSlot: the host array is the guest array
    static_assert(sizeof(ArenaSlot) == 0x18);
    ArenaGlobals g;
    g.slots = (ArenaSlot*)(uintptr_t)(kData + 0x100);
    g.core_tls_slot = (uint32_t)args[2];
    arena_commit(l, (int32_t)args[1], g, h);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    void* data = (void*)kData;
    if (mmap(data, kRegion, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0, counts[4] = {}, bads[4] = {};
    rd(&n, 4);
    std::vector<uint8_t> after(kRegion);
    for (uint32_t c = 0; c < n; c++) {
        uint32_t kind, nret;
        uint64_t args[4];
        rd(&kind, 4);
        rd(args, 32);
        rd(&nret, 4);
        Hooks h;
        h.ret.resize(nret);
        if (nret) rd(h.ret.data(), 8 * nret);
        rd(data, kRegion);
        uint64_t x0;
        uint32_t nlog;
        rd(&x0, 8);
        rd(&nlog, 4);
        std::vector<Log> elog(nlog);
        for (Log& e : elog) rd(&e.p, 4), rd(&e.a, 8), rd(&e.b, 8), rd(&e.c, 8);
        rd(after.data(), kRegion);
        uint64_t r = 0;
        switch (kind) {
        case 0: r = run_alloc(args, h); break;
        case 1: r = run_read(args, h); break;
        case 2: r = run_flush(args, h); break;
        default: r = run_commit(args, h); break;
        }
        counts[kind & 3]++;
        // the result: the block for the allocator, the bool for the read (the others return nothing)
        bool same = (kind == 0 || kind == 1) ? (kind == 1 ? (r == (x0 & 1)) : r == x0) : true;
        same = same && h.log == elog && h.next == h.ret.size();
        size_t first = kRegion;
        for (size_t i = 0; i < kRegion; i++)
            if (((const uint8_t*)data)[i] != after[i]) { first = i; break; }
        same = same && first == kRegion;
        if (!same) {
            bads[kind & 3]++;
            if (bad++ < 12) {
                std::printf("case %u kind %u: x0 %llx port %llx; log %zu / %zu; ret %zu / %zu; first byte diff %zx\n",
                            c, kind, (unsigned long long)x0, (unsigned long long)r, elog.size(), h.log.size(), h.next,
                            h.ret.size(), first);
                for (size_t i = 0; i < std::max(elog.size(), h.log.size()); i++) {
                    auto pr = [](const char* w, const std::vector<Log>& L, size_t i) {
                        if (i < L.size())
                            std::printf("  %s %s %llx %llx %llx\n", w, kProcName[L[i].p], (unsigned long long)L[i].a,
                                        (unsigned long long)L[i].b, (unsigned long long)L[i].c);
                    };
                    pr("engine", elog, i);
                    pr("port  ", h.log, i);
                }
            }
        }
    }
    std::printf("%u cases (alloc %u, read %u, flush %u, commit %u), %u differ (%u %u %u %u)\n", n, counts[0], counts[1],
                counts[2], counts[3], bad, bads[0], bads[1], bads[2], bads[3]);
    return bad != 0;
}
