// Compares hr/port/render/pass_jobs.cpp with the engine (emu.py). The region is placed at the emulator's address per
// case; the JobList, the queue and the key are built from it (P and the arrays' old words stay raw), kind 0 runs
// queue_jobs_cut, kind 1 job_next (its outcome written to the region's first 16 bytes as the emulation does); the
// counters, the 20 entries and the 24 pointer slots (from index -2) are stored back at their engine offsets and the
// region is compared bitwise with the engine's.
// Build: hr/port/tests/run.sh pass_jobs (tests.tsv). Run: host <cases.bin>
#include <sys/mman.h>

#include <bit>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/math/a64_arith.h"
#include "port/render/pass_jobs.h"
#include "port/shadow/types.h"

using namespace hr::port::render;


namespace {
constexpr uint64_t kD = 0x10000000, kRS = 0x10000;
constexpr int kEntries = 20, kPointers = 24, kPointerPad = 2;

template <class T> T rd(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
template <class T> void wr(uint64_t a, T v) { std::memcpy(reinterpret_cast<void*>(a), &v, sizeof v); }

struct Case { uint32_t kind; uint64_t L, P, Q, K; std::vector<uint8_t> before, after; };
struct Port {
    void (*cut)(JobList&, const void*, ViewQueue*, const hr::port::shadow::CascadePassKey*);
    const JobEntry* (*next)(JobList&);
};

uint32_t check(const std::vector<Case>& cases, const Port& p, bool print) {
    uint32_t bad = 0;
    for (size_t ci = 0; ci < cases.size(); ci++) {
        const Case& c = cases[ci];
        std::memcpy(reinterpret_cast<void*>(kD), c.before.data(), c.before.size());
        const uint64_t L = c.L;
        ViewQueue q;
        q.required_mask = rd<uint32_t>(c.Q + 0x10);
        q.record_count = rd<int32_t>(c.Q + 0x2c);
        hr::port::shadow::CascadePassKey k;
        std::memset(&k, 0, sizeof k);
        k.item_mask = rd<uint32_t>(c.K);
        k.job_hint_mode = rd<uint32_t>(c.K + 0xbc);
        auto raw_of = [&](const void* x) -> uint64_t {
            if (x == &q) return c.Q;
            if (x == &k) return c.K;
            return reinterpret_cast<uint64_t>(x);
        };
        const uint64_t ea = rd<uint64_t>(L + 0x3c18), pa = rd<uint64_t>(L + 0x3c30);
        std::vector<JobEntry> entries(kEntries);
        for (int i = 0; i < kEntries; i++) {
            const uint64_t e = ea + 0x28 * i;
            entries[i].pass = reinterpret_cast<const void*>(rd<uint64_t>(e));
            entries[i].queue = reinterpret_cast<ViewQueue*>(rd<uint64_t>(e + 8));
            entries[i].key = reinterpret_cast<const hr::port::shadow::CascadePassKey*>(rd<uint64_t>(e + 0x10));
            entries[i].range.start = rd<int32_t>(e + 0x18);
            entries[i].range.count = rd<int32_t>(e + 0x1c);
            entries[i].hint = rd<uint32_t>(e + 0x20);
        }
        std::vector<JobEntry*> pointers(kPointers);
        for (int i = 0; i < kPointers; i++)
            pointers[i] = reinterpret_cast<JobEntry*>(rd<uint64_t>(pa + 8 * (i - kPointerPad)));
        JobList j;
        j.unk_3b19 = rd<uint8_t>(L + 0x3b19);
        j.job_list = rd<uint64_t>(L + 0x3c08);
        j.entry_limit = rd<uint32_t>(L + 0x3c10);
        j.entries = entries.data();
        j.entry_counter = rd<uint32_t>(L + 0x3c20);
        j.pointer_counter = rd<int32_t>(L + 0x3c28);
        j.pointer_limit = rd<int32_t>(L + 0x3c2c);
        j.pointers = pointers.data() + kPointerPad;
        j.records_per_job = rd<uint32_t>(L + 0x3c38);
        j.max_jobs = rd<int32_t>(L + 0x3c3c);
        j.run_counter = rd<int32_t>(L + 0x3c84);
        if (c.kind == 0) {
            p.cut(j, reinterpret_cast<const void*>(c.P), &q, &k);
        } else {
            const JobEntry* e = p.next(j);
            wr<uint64_t>(kD, e ? 1 : 0);
            wr<uint64_t>(kD + 8, e ? (uint64_t)(uint32_t)(int32_t)(e - entries.data()) : 0);
        }
        // the write-back
        wr<uint32_t>(L + 0x3c20, j.entry_counter);
        wr<int32_t>(L + 0x3c28, j.pointer_counter);
        wr<int32_t>(L + 0x3c84, j.run_counter);
        for (int i = 0; i < kEntries; i++) {
            const uint64_t e = ea + 0x28 * i;
            wr<uint64_t>(e, raw_of(entries[i].pass));
            wr<uint64_t>(e + 8, raw_of(entries[i].queue));
            wr<uint64_t>(e + 0x10, raw_of(entries[i].key));
            wr<int32_t>(e + 0x18, entries[i].range.start);
            wr<int32_t>(e + 0x1c, entries[i].range.count);
            wr<uint32_t>(e + 0x20, entries[i].hint);
        }
        for (int i = 0; i < kPointers; i++) {
            const JobEntry* x = pointers[i];
            uint64_t v = reinterpret_cast<uint64_t>(x);
            if (x >= entries.data() && x < entries.data() + kEntries) v = ea + 0x28 * (uint64_t)(x - entries.data());
            wr<uint64_t>(pa + 8 * (i - kPointerPad), v);
        }
        const uint8_t* now = reinterpret_cast<const uint8_t*>(kD);
        if (std::memcmp(now, c.after.data(), c.after.size()) != 0) {
            if (print && bad < 10) {
                uint32_t b = 0;
                while (now[b] == c.after[b]) b++;
                std::printf("case %zu kind %u: region +%#x: port %02x engine %02x\n", ci, c.kind, b, now[b], c.after[b]);
            }
            bad++;
        }
    }
    return bad;
}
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
    uint32_t n, kinds[2] = {};
    rdf(&n, 4);
    std::vector<Case> cases(n);
    for (Case& c : cases) {
        uint32_t len;
        rdf(&c.kind, 4), rdf(&c.L, 8), rdf(&c.P, 8), rdf(&c.Q, 8), rdf(&c.K, 8), rdf(&len, 4);
        c.before.resize(len), c.after.resize(len);
        rdf(c.before.data(), len), rdf(c.after.data(), len);
        kinds[c.kind & 1]++;
    }
    const uint32_t bad = check(cases, {queue_jobs_cut, job_next}, true);
    std::printf("%u cases (%u cut, %u claim), %u differ\n", n, kinds[0], kinds[1], bad);
    return bad != 0;
}
