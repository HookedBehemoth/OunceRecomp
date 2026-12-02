// The libs/ variant of host.cpp: compares tera::SceneNodeIds and tera::NodeHeapSort with tera::NodeSerialCompare
// (libs/src/tera/tera_Node.cpp) with the engine's from emu.py. The region is rebuilt at the emulator's address per case
// (tera::Scene and tera::Node have the engine's layouts, so the case's pointers are valid here); kind 0 runs
// SceneNodeIds, kind 1 NodeHeapSort on the list at +0xd000. The segments after the call are compared bitwise (every
// word is an integer or a pointer) and the engine calls (Scene::RequestLevels, StreamRefresh, ViewRefresh: their
// arguments in order, the first returning the engine stub's word, each repeating the engine stub's writes) against
// the log.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_node_ids [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_Node.h"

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

namespace tera {
bool Scene::RequestLevels(u32 levels, bool request) { return (hook(1, this, levels, request) & 1) != 0; }
void Scene::StreamRefresh(bool wait, bool notify) { hook(2, this, wait, notify); }
void Scene::ViewRefresh(u32 view, bool flag) { hook(3, this, view, flag); }
}  // namespace tera

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x20000, kScene = kD, kListHead = kD + 0xd000;
struct Seg { uint32_t off, len; std::vector<uint8_t> before, after; };
struct Case { uint32_t kind; std::vector<Seg> segs; std::vector<Log> log; };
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
    uint32_t n, kinds[2] = {}, bad = 0;
    rd(&n, 4);
    for (uint32_t i = 0; i < n; i++) {
        Case c;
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

        std::memset(reinterpret_cast<void*>(kD), 0, kRSize);
        for (const Seg& s : c.segs) std::memcpy(reinterpret_cast<void*>(kD + s.off), s.before.data(), s.len);
        g_log = &c.log;
        g_at = 0;
        g_bad = false;
        if (c.kind == 0) {
            tera::SceneNodeIds(reinterpret_cast<tera::Scene*>(kScene));
        } else {
            int32_t count;
            tera::Node** entries;
            std::memcpy(&count, reinterpret_cast<const void*>(kListHead), 4);
            std::memcpy(&entries, reinterpret_cast<const void*>(kListHead + 8), 8);
            tera::NodeHeapSort(count, entries, tera::NodeSerialCompare);
        }
        bool ok = !g_bad && g_at == c.log.size();
        if (!ok && bad < 10) std::printf("case %u kind %u: call log differs (at %zu of %zu)\n", i, c.kind, g_at, c.log.size());
        for (const Seg& s : c.segs) {
            const uint8_t* now = reinterpret_cast<const uint8_t*>(kD + s.off);
            if (std::memcmp(now, s.after.data(), s.len) == 0) continue;
            if (ok && bad < 10) {
                uint32_t b = 0;
                while (now[b] == s.after[b]) b++;
                std::printf("case %u kind %u: region +%#x: libs %02x engine %02x\n", i, c.kind, s.off + b, now[b], s.after[b]);
            }
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases (%u scene, %u sort), %u differ\n", n, kinds[0], kinds[1], bad);
    return bad != 0;
}
