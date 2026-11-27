// Compares hr/port/terrain/node_residency.cpp with the engine (emu.py): per case the region is rebuilt at the
// emulator's address (so the case's pointers are valid here) with g_84eb0920's page mapped too; kind 0 runs
// tera_residency_context (compared with the engine's context block +0x00..+0x44, the bytes f_808c3880 writes, when the
// engine reached its call) and tera_residency_fill, kind 1 tera_residency_mark; the bitset after is compared bitwise.
// Then the port is compiled again with planted mutations (the source included in a namespace of its own with one
// identifier redefined) and the mutants that the cases catch by a bitwise difference are counted (a case a mutant
// does not finish is skipped, never counted as a catch).
// Build: hr/port/tests/run.sh terrain_node_residency (tests.tsv). Run: host <cases.bin>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/math/a64_arith.h"
#include "port/terrain/node_residency.h"

namespace hr::port::terrain {
TeraDescriptor* tera_default_descriptor() { return reinterpret_cast<TeraDescriptor*>(0x84eb0920ull); }
}  // namespace hr::port::terrain

// ---- the mutants ----
#define tera_residency_mark tera_residency_mark_mut
#define tera_residency_fill tera_residency_fill_mut
#define tera_residency_context tera_residency_context_mut
#define MUTANT_PROLOGUE                                                                                   \
    namespace hr::port::a64 { using namespace ::hr::port::a64; }                                       \
    namespace hr::port::terrain {                                                                       \
    using namespace ::hr::port::terrain;                                                                \
    void tera_residency_mark_mut(float size, const ::hr::port::terrain::TeraResidencyContext* ctx,         \
                             const ::hr::port::terrain::TeraNode* node, const float centre[2], int32_t index); \
    }
namespace m0 { MUTANT_PROLOGUE
#define fmadd(n, m, c) fadd(::hr::port::a64::fmul(n, m), c)
#include "port/terrain/node_residency.cpp"
#undef fmadd
}
namespace m1 { MUTANT_PROLOGUE
#define fsqrt(x) fadd(x, 0.0f)
#include "port/terrain/node_residency.cpp"
#undef fsqrt
}
namespace m2 { MUTANT_PROLOGUE
#define distance_bias unk_3c
#include "port/terrain/node_residency.cpp"
#undef distance_bias
}
namespace m3 { MUTANT_PROLOGUE
#define vertical_clamp span
#include "port/terrain/node_residency.cpp"
#undef vertical_clamp
}
namespace m4 { MUTANT_PROLOGUE
#define resource_mask id
#include "port/terrain/node_residency.cpp"
#undef resource_mask
}
namespace m5 { MUTANT_PROLOGUE
#define span_second span
#include "port/terrain/node_residency.cpp"
#undef span_second
}
namespace m6 { MUTANT_PROLOGUE
#define min_size distance_bias
#include "port/terrain/node_residency.cpp"
#undef min_size
}
namespace m7 { MUTANT_PROLOGUE
#define height_hi height_lo
#include "port/terrain/node_residency.cpp"
#undef height_hi
}

#undef tera_residency_mark
#undef tera_residency_fill
#undef tera_residency_context

namespace {
using namespace hr::port::terrain;
constexpr uint64_t kD = 0x10000000, kRSize = 0x20000, kDefaultPage = 0x84eb0000, kDefault = 0x84eb0920;
constexpr uint64_t kView = kD, kScene = kD + 0x800, kEye = kD + 0x920, kCtx = kD + 0x940, kCentre = kD + 0x9a0,
                   kBits = kD + 0x18000;

struct Seg { uint32_t off, len; std::vector<uint8_t> bytes; };
struct Case {
    uint32_t kind;
    float size;
    int32_t index;
    uint64_t node;
    uint8_t reached;
    uint8_t ctx[0x48];
    uint8_t def[8];
    std::vector<Seg> segs;
    uint32_t bits_off, bits_len;
    std::vector<uint8_t> after;
};

struct Port {
    TeraResidencyContext (*context)(const uint8_t*, uint64_t*, const TeraScene*, const float*);
    void (*fill)(const uint8_t*, uint64_t*, const TeraScene*, const float*);
    void (*mark)(float, const TeraResidencyContext*, const TeraNode*, const float*, int32_t);
};

void load(const Case& c) {
    std::memset(reinterpret_cast<void*>(kD), 0, kRSize);
    std::memcpy(reinterpret_cast<void*>(kDefault), c.def, 8);
    for (const Seg& s : c.segs) std::memcpy(reinterpret_cast<void*>(kD + s.off), s.bytes.data(), s.len);
}

// from: the first case; progress (the mutant runs): the case index is stored before each case, a case gets 1 s
// (setitimer), and the run stops at the first difference
uint32_t check(const std::vector<Case>& cases, const Port& p, bool print, size_t from = 0,
               volatile uint32_t* progress = nullptr) {
    uint32_t bad = 0, i = static_cast<uint32_t>(from);
    for (size_t ci = from; ci < cases.size(); ci++) {
        const Case& c = cases[ci];
        if (progress) {
            *progress = i;
            const itimerval t{{0, 0}, {1, 0}};
            setitimer(ITIMER_REAL, &t, nullptr);
        }
        load(c);
        auto* view = reinterpret_cast<const uint8_t*>(kView);
        auto* bits = reinterpret_cast<uint64_t*>(kBits);
        auto* scene = reinterpret_cast<const TeraScene*>(kScene);
        auto* eye = reinterpret_cast<const float*>(kEye);
        bool ok = true;
        if (c.kind == 0) {
            if (c.reached) {
                const TeraResidencyContext ctx = p.context(view, bits, scene, eye);
                if (std::memcmp(&ctx, c.ctx, 0x45) != 0) {
                    ok = false;
                    if (print && bad < 10) {
                        std::printf("case %u context:", i);
                        for (int b = 0; b < 0x45; b++)
                            if (reinterpret_cast<const uint8_t*>(&ctx)[b] != c.ctx[b])
                                std::printf(" +%#x %02x/%02x", b, reinterpret_cast<const uint8_t*>(&ctx)[b], c.ctx[b]);
                        std::printf("\n");
                    }
                }
            }
            p.fill(view, bits, scene, eye);
        } else {
            p.mark(c.size, reinterpret_cast<const TeraResidencyContext*>(kCtx),
                   reinterpret_cast<const TeraNode*>(c.node), reinterpret_cast<const float*>(kCentre), c.index);
        }
        if (std::memcmp(reinterpret_cast<const void*>(kD + c.bits_off), c.after.data(), c.bits_len) != 0) {
            ok = false;
            if (print && bad < 10) {
                std::printf("case %u kind %u bits:", i, c.kind);
                for (uint32_t b = 0; b < c.bits_len; b += 8) {
                    uint64_t x, y;
                    std::memcpy(&x, reinterpret_cast<const void*>(kD + c.bits_off + b), 8);
                    std::memcpy(&y, c.after.data() + b, 8);
                    if (x != y) std::printf(" +%#x %016llx/%016llx", b, (unsigned long long)x, (unsigned long long)y);
                }
                std::printf("\n");
            }
        }
        bad += !ok;
        if (progress && !ok) return bad;
        i++;
    }
    return bad;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    if (mmap(reinterpret_cast<void*>(kD), kRSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE,
             -1, 0) != reinterpret_cast<void*>(kD) ||
        mmap(reinterpret_cast<void*>(kDefaultPage), 0x1000, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != reinterpret_cast<void*>(kDefaultPage)) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n;
    rd(&n, 4);
    std::vector<Case> cases(n);
    uint32_t kinds[2] = {};
    for (Case& c : cases) {
        rd(&c.kind, 4), rd(&c.size, 4), rd(&c.index, 4), rd(&c.node, 8), rd(&c.reached, 1), rd(c.ctx, 0x48), rd(c.def, 8);
        uint32_t ns;
        rd(&ns, 4);
        c.segs.resize(ns);
        for (Seg& s : c.segs) {
            rd(&s.off, 4), rd(&s.len, 4);
            s.bytes.resize(s.len);
            rd(s.bytes.data(), s.len);
        }
        rd(&c.bits_off, 4), rd(&c.bits_len, 4);
        c.after.resize(c.bits_len);
        rd(c.after.data(), c.bits_len);
        kinds[c.kind & 1]++;
    }
    for (int ch; (ch = std::fgetc(f)) != EOF;) std::putchar(ch);   // emu.py's trailer (special values, fused cases)
    const Port port{tera_residency_context, tera_residency_fill, tera_residency_mark};
    const uint32_t bad = check(cases, port, true);
    std::printf("%u cases (%u fill, %u mark), %u differ\n", n, kinds[0], kinds[1], bad);

    const Port mutants[] = {
        {m0::hr::port::terrain::tera_residency_context_mut, m0::hr::port::terrain::tera_residency_fill_mut,
         m0::hr::port::terrain::tera_residency_mark_mut},
        {m1::hr::port::terrain::tera_residency_context_mut, m1::hr::port::terrain::tera_residency_fill_mut,
         m1::hr::port::terrain::tera_residency_mark_mut},
        {m2::hr::port::terrain::tera_residency_context_mut, m2::hr::port::terrain::tera_residency_fill_mut,
         m2::hr::port::terrain::tera_residency_mark_mut},
        {m3::hr::port::terrain::tera_residency_context_mut, m3::hr::port::terrain::tera_residency_fill_mut,
         m3::hr::port::terrain::tera_residency_mark_mut},
        {m4::hr::port::terrain::tera_residency_context_mut, m4::hr::port::terrain::tera_residency_fill_mut,
         m4::hr::port::terrain::tera_residency_mark_mut},
        {m5::hr::port::terrain::tera_residency_context_mut, m5::hr::port::terrain::tera_residency_fill_mut,
         m5::hr::port::terrain::tera_residency_mark_mut},
        {m6::hr::port::terrain::tera_residency_context_mut, m6::hr::port::terrain::tera_residency_fill_mut,
         m6::hr::port::terrain::tera_residency_mark_mut},
        {m7::hr::port::terrain::tera_residency_context_mut, m7::hr::port::terrain::tera_residency_fill_mut,
         m7::hr::port::terrain::tera_residency_mark_mut},
    };
    // Each mutant runs in child processes from case 0; the child stores the case index before each case. A mutant is
    // caught only by a bitwise difference; a case it does not finish (a signal, or over 1 s: a recursion without end
    // where the engine stopped) is counted as unfinished and skipped, and the next child starts after it.
    auto* progress = static_cast<volatile uint32_t*>(
        mmap(nullptr, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0));
    uint32_t caught = 0;
    std::fflush(stdout);
    for (const Port& m : mutants) {
        const int k = static_cast<int>(&m - mutants);
        size_t from = 0;
        uint32_t unfinished = 0;
        bool hit = false;
        while (from < cases.size()) {
            const pid_t pid = fork();
            if (pid == 0) {
                const rlimit no_core{0, 0};
                setrlimit(RLIMIT_CORE, &no_core);   // a crashing mutant: no core dump
                _exit(check(cases, m, false, from, progress) != 0 ? 1 : 0);
            }
            int st = 0;
            waitpid(pid, &st, 0);
            if (WIFEXITED(st)) {
                hit = WEXITSTATUS(st) == 1;
                break;
            }
            unfinished++;
            from = *progress + 1u;
        }
        caught += hit;
        if (hit)
            std::printf("mutant m%d caught at case %u (%u cases unfinished before)\n", k, *progress, unfinished);
        else
            std::printf("mutant m%d not caught (%u cases unfinished)\n", k, unfinished);
    }
    std::printf("mutations: %u / %zu\n", caught, sizeof(mutants) / sizeof(mutants[0]));
    return bad != 0;
}
