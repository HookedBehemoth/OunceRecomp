// Compares hr/port/terrain/node_init.cpp with the engine (emu.py): the region is rebuilt at the emulator's address per
// case; kind 0 runs tera_node_init (its hook tera_name_format checks the format string and the three words against the
// engine's f_80062b70 call and writes the bytes the stub wrote), kind 1 tera_node_attach; the result and the region
// after are compared bitwise. Then the port is compiled again with planted mutations (the source included in a
// namespace of its own with one identifier redefined) and the mutants that the cases catch by a bitwise difference are
// counted (a case a mutant does not finish is skipped, never counted as a catch).
// Build: hr/port/tests/run.sh terrain_node_init (tests.tsv). Run: host <cases.bin>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/terrain/node_init.h"

namespace {
struct Fmt { char format[16]; uint32_t w2, w3, w4; std::vector<uint8_t> data; uint64_t ptr; int32_t size; };
const std::vector<Fmt>* g_fmt;
size_t g_at;
bool g_bad;
}  // namespace

namespace hr::port::terrain {
void tera_name_format(TeraNameBuffer* buffer, const char* format, uint32_t lz, uint32_t depth, uint32_t path) {
    if (g_at >= g_fmt->size()) { g_bad = true; return; }
    const Fmt& f = (*g_fmt)[g_at++];
    if (std::strcmp(format, f.format) != 0 || f.w2 != lz || f.w3 != depth || f.w4 != path) g_bad = true;
    std::memcpy(buffer->data, f.data.data(), f.data.size());
    if (f.ptr) buffer->data = reinterpret_cast<char*>(f.ptr);   // the stub's {pointer, size} rewrites
    if (f.size) buffer->size = f.size;
}
}  // namespace hr::port::terrain

// ---- the mutants ----
#define tera_node_init tera_node_init_mut
#define tera_node_attach tera_node_attach_mut
#define tera_crc32_step tera_crc32_step_mut
#define MUTANT_PROLOGUE                                                                                       \
    namespace hr::port::terrain { using namespace ::hr::port::terrain; }
namespace m0 { MUTANT_PROLOGUE
#define name_length name_end
#include "port/terrain/node_init.cpp"
#undef name_length
}
namespace m1 { MUTANT_PROLOGUE
#define size_lz serial
#include "port/terrain/node_init.cpp"
#undef size_lz
}
namespace m2 { MUTANT_PROLOGUE
#define level size_lz
#include "port/terrain/node_init.cpp"
#undef level
}
namespace m3 { MUTANT_PROLOGUE
#define memcpy(d, s, n) memmove(d, s, (n) ? (n) - 1 : 0)
#include "port/terrain/node_init.cpp"
#undef memcpy
}
namespace m4 { MUTANT_PROLOGUE
#define name_hash path
#include "port/terrain/node_init.cpp"
#undef name_hash
}
namespace m5 { MUTANT_PROLOGUE
#define child_index serial
#include "port/terrain/node_init.cpp"
#undef child_index
}
#undef tera_node_init
#undef tera_node_attach
#undef tera_crc32_step

namespace {
using namespace hr::port::terrain;
constexpr uint64_t kD = 0x10000000, kRSize = 0x4000;

struct Case {
    uint32_t kind;
    uint64_t x0, x1, x2;
    uint32_t w0;
    std::vector<uint8_t> before, after;
    std::vector<Fmt> fmt;
};
struct Port {
    uint32_t (*init)(TeraNode*, const TeraNodeInitArgs*);
    uint32_t (*attach)(TeraNode*, int32_t, TeraNode*);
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
        std::memcpy(reinterpret_cast<void*>(kD), c.before.data(), kRSize);
        g_fmt = &c.fmt;
        g_at = 0;
        g_bad = false;
        uint32_t r;
        if (c.kind == 0)
            r = p.init(reinterpret_cast<TeraNode*>(c.x0), reinterpret_cast<const TeraNodeInitArgs*>(c.x1));
        else
            r = p.attach(reinterpret_cast<TeraNode*>(c.x0), static_cast<int32_t>(c.x1), reinterpret_cast<TeraNode*>(c.x2));
        bool ok = !g_bad && g_at == c.fmt.size() && r == c.w0;
        if (!ok && print && bad < 10) std::printf("case %u kind %u: result %u / %u, format log %d\n", i, c.kind, r, c.w0, g_bad);
        const uint8_t* now = reinterpret_cast<const uint8_t*>(kD);
        if (std::memcmp(now, c.after.data(), kRSize) != 0) {
            if (print && bad < 10 && ok) {
                uint32_t b = 0;
                while (now[b] == c.after[b]) b++;
                std::printf("case %u kind %u: region +%#x: port %02x engine %02x\n", i, c.kind, b, now[b], c.after[b]);
            }
            ok = false;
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
        uint32_t len, nf;
        rd(&c.kind, 4), rd(&c.x0, 8), rd(&c.x1, 8), rd(&c.x2, 8), rd(&c.w0, 4), rd(&len, 4);
        if (len != kRSize) return 2;
        c.before.resize(len), c.after.resize(len);
        rd(c.before.data(), len), rd(c.after.data(), len);
        rd(&nf, 4);
        c.fmt.resize(nf);
        for (Fmt& e : c.fmt) {
            uint32_t m;
            rd(e.format, 16), rd(&e.w2, 4), rd(&e.w3, 4), rd(&e.w4, 4), rd(&m, 4);
            e.format[15] = 0;
            e.data.resize(m);
            rd(e.data.data(), m);
            rd(&e.ptr, 8), rd(&e.size, 4);
        }
        kinds[c.kind & 1]++;
    }
    const uint32_t bad = check(cases, {tera_node_init, tera_node_attach}, true);
    std::printf("%u cases (%u init, %u attach), %u differ\n", n, kinds[0], kinds[1], bad);
#define MUT(m) {m::hr::port::terrain::tera_node_init_mut, m::hr::port::terrain::tera_node_attach_mut}
    const Port mutants[] = {MUT(m0), MUT(m1), MUT(m2), MUT(m3), MUT(m4), MUT(m5)};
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
