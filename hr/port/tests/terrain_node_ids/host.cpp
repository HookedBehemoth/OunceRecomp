// Compares hr/port/terrain/node_ids.cpp with the engine (emu.py): the region is rebuilt at the emulator's address per
// case (so the case's pointers are valid here); kind 0 runs tera_scene_node_ids, kind 1 tera_node_heap_sort with
// tera_node_serial_compare; the segments after the call are compared bitwise, and the hooks' calls (f_80a34640,
// f_8019d5e0, f_80a33ad0: their arguments in order, the first returning the engine stub's word, each repeating the
// engine stub's writes) against the log.
// Then the port is compiled again with planted mutations (the source included in a namespace of its own with one
// identifier redefined) and the mutants that the cases catch by a bitwise difference are counted (a case a mutant does
// not finish is skipped, never counted as a catch).
// Build: hr/port/tests/run.sh terrain_node_ids (tests.tsv). Run: host <cases.bin>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/terrain/node_ids.h"

namespace {
struct Write { uint64_t addr; std::vector<uint8_t> bytes; };
struct Log { uint32_t id; uint64_t x0; uint32_t w1, w2; uint64_t r; std::vector<Write> writes; };
const std::vector<Log>* g_log;
size_t g_at;
bool g_bad;
uint64_t hook(uint32_t id, const void* x0, uint32_t w1, uint32_t w2) {
    if (g_at >= g_log->size()) { g_bad = true; return 0; }
    const Log& e = (*g_log)[g_at++];
    if (e.id != id || e.x0 != reinterpret_cast<uint64_t>(x0) || e.w1 != w1 || e.w2 != w2) g_bad = true;
    for (const Write& w : e.writes) std::memcpy(reinterpret_cast<void*>(w.addr), w.bytes.data(), w.bytes.size());
    return e.r;
}
}  // namespace

namespace hr::port::terrain {
uint32_t tera_scene_request_levels(TeraScene* s, uint32_t levels, uint32_t request) {
    return static_cast<uint32_t>(hook(1, s, levels, request));
}
void tera_scene_stream_refresh(TeraScene* s, uint32_t a, uint32_t b) { hook(2, s, a, b); }
void tera_scene_view_refresh(TeraScene* s, uint32_t view, uint32_t flag) { hook(3, s, view, flag); }
}  // namespace hr::port::terrain

// ---- the mutants ----
#define tera_scene_node_ids tera_scene_node_ids_mut
#define tera_node_levels tera_node_levels_mut
#define tera_node_ids_at_level tera_node_ids_at_level_mut
#define tera_node_table_fill tera_node_table_fill_mut
#define tera_node_serial_compare tera_node_serial_compare_mut
#define tera_node_heap_sort tera_node_heap_sort_mut
#define MUTANT_PROLOGUE                                                                                       \
    namespace hr::port::terrain {                                                                           \
    using namespace ::hr::port::terrain;                                                                    \
    void tera_node_levels(TeraNode*, uint32_t*, uint32_t);                                                  \
    void tera_node_ids_at_level(TeraNode*, uint32_t, uint32_t*);                                            \
    void tera_node_table_fill(TeraScene*, TeraNode*);                                                       \
    int32_t tera_node_serial_compare(const TeraNode*, const TeraNode*);                                     \
    void tera_node_heap_sort(int32_t, TeraNode**, int32_t (*)(const TeraNode*, const TeraNode*));           \
    }
namespace m0 { MUTANT_PROLOGUE
#define list_capacity list_count
#include "port/terrain/node_ids.cpp"
#undef list_capacity
}
namespace m1 { MUTANT_PROLOGUE
#define node_count list_capacity
#include "port/terrain/node_ids.cpp"
#undef node_count
}
namespace m2 { MUTANT_PROLOGUE
#define request_levels max_level
#include "port/terrain/node_ids.cpp"
#undef request_levels
}
namespace m3 { MUTANT_PROLOGUE
#define serial path
#include "port/terrain/node_ids.cpp"
#undef serial
}
namespace m4 { MUTANT_PROLOGUE
#define view_count list_count
#include "port/terrain/node_ids.cpp"
#undef view_count
}
namespace m5 { MUTANT_PROLOGUE
#define neg(r) 0u
#include "port/terrain/node_ids.cpp"
#undef neg
}
namespace m6 { MUTANT_PROLOGUE
#define bits path
#include "port/terrain/node_ids.cpp"
#undef bits
}
#undef tera_scene_node_ids
#undef tera_node_levels
#undef tera_node_ids_at_level
#undef tera_node_table_fill
#undef tera_node_serial_compare
#undef tera_node_heap_sort

namespace {
using namespace hr::port::terrain;
constexpr uint64_t kD = 0x10000000, kRSize = 0x20000, kScene = kD, kListHead = kD + 0xd000;

struct Seg { uint32_t off, len; std::vector<uint8_t> before, after; };
struct Case { uint32_t kind; std::vector<Seg> segs; std::vector<Log> log; };
struct Port {
    void (*ids)(TeraScene*);
    void (*sort)(int32_t, TeraNode**, int32_t (*)(const TeraNode*, const TeraNode*));
    int32_t (*compare)(const TeraNode*, const TeraNode*);
};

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
        std::memset(reinterpret_cast<void*>(kD), 0, kRSize);
        for (const Seg& s : c.segs) std::memcpy(reinterpret_cast<void*>(kD + s.off), s.before.data(), s.len);
        g_log = &c.log;
        g_at = 0;
        g_bad = false;
        if (c.kind == 0) {
            p.ids(reinterpret_cast<TeraScene*>(kScene));
        } else {
            int32_t n;
            TeraNode** e;
            std::memcpy(&n, reinterpret_cast<const void*>(kListHead), 4);
            std::memcpy(&e, reinterpret_cast<const void*>(kListHead + 8), 8);
            p.sort(n, e, p.compare);
        }
        bool ok = !g_bad && g_at == c.log.size();
        if (!ok && print && bad < 10) std::printf("case %u kind %u: hook log differs (at %zu of %zu)\n", i, c.kind, g_at, c.log.size());
        for (const Seg& s : c.segs) {
            const uint8_t* now = reinterpret_cast<const uint8_t*>(kD + s.off);
            if (std::memcmp(now, s.after.data(), s.len) != 0) {
                if (print && bad < 10 && ok) {
                    uint32_t b = 0;
                    while (now[b] == s.after[b]) b++;
                    std::printf("case %u kind %u: region +%#x: port %02x engine %02x\n", i, c.kind, s.off + b, now[b],
                                s.after[b]);
                }
                ok = false;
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
             -1, 0) != reinterpret_cast<void*>(kD)) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, kinds[2] = {};
    rd(&n, 4);
    std::vector<Case> cases(n);
    for (Case& c : cases) {
        uint32_t ns;
        rd(&c.kind, 4), rd(&ns, 4);
        c.segs.resize(ns);
        for (Seg& s : c.segs) {
            rd(&s.off, 4), rd(&s.len, 4);
            s.before.resize(s.len), s.after.resize(s.len);
            rd(s.before.data(), s.len), rd(s.after.data(), s.len);
        }
        uint32_t nl;
        rd(&nl, 4);
        c.log.resize(nl);
        for (Log& e : c.log) {
            uint32_t nw;
            rd(&e.id, 4), rd(&e.x0, 8), rd(&e.w1, 4), rd(&e.w2, 4), rd(&e.r, 8), rd(&nw, 4);
            e.writes.resize(nw);
            for (Write& w : e.writes) {
                uint32_t len;
                rd(&w.addr, 8), rd(&len, 4);
                w.bytes.resize(len);
                rd(w.bytes.data(), len);
            }
        }
        kinds[c.kind & 1]++;
    }
    const uint32_t bad = check(cases, {tera_scene_node_ids, tera_node_heap_sort, tera_node_serial_compare}, true);
    std::printf("%u cases (%u scene, %u sort), %u differ\n", n, kinds[0], kinds[1], bad);
#define MUT(m) {m::hr::port::terrain::tera_scene_node_ids_mut, m::hr::port::terrain::tera_node_heap_sort_mut, \
                m::hr::port::terrain::tera_node_serial_compare_mut}
    const Port mutants[] = {MUT(m0), MUT(m1), MUT(m2), MUT(m3), MUT(m4), MUT(m5), MUT(m6)};
    // Each mutant runs in child processes from case 0; the child stores the case index before each case. A mutant is
    // caught only by a bitwise difference; a case it does not finish (a signal, or over 1 s) is counted as unfinished
    // and skipped, and the next child starts after it.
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
