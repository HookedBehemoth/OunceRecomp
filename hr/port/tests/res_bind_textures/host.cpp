// Compares hr/port/texture/res_bind_textures.cpp's g3d_res_bind_textures with the engine's results from emu.py: the
// callees' calls in order with their arguments (the hooks log them in emu.py's format and return the engine's
// results in call order), the whole input region afterwards (the views, the slots, the path buffer's terminator)
// and the return value. The region is mapped at its guest address (0x100000), so the pointers in it are the same.
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/texture/res_bind_textures.h"

using namespace hr::port::texture;

static constexpr uintptr_t kObj = 0x100000, kSize = 0x4000;
static constexpr uintptr_t kMgr = kObj, kAlt = kObj + 0x500, kArg = kObj + 0x600;

static std::vector<uint8_t> g_res, g_log;
static size_t g_rp;
static bool g_bad;

static void take(void* p, size_t n) {
    if (g_rp + n > g_res.size()) { g_bad = true; std::memset(p, 0, n); return; }
    std::memcpy(p, g_res.data() + g_rp, n);
    g_rp += n;
}
static void put(const void* p, size_t n) { const uint8_t* b = (const uint8_t*)p; g_log.insert(g_log.end(), b, b + n); }
template <class T> static void put(T v) { put(&v, sizeof v); }
static void put_str(const char* s) {
    size_t n = 0;
    while (n < 0x200 && s[n]) n++;
    put<uint16_t>((uint16_t)n);
    put(s, n);
}

namespace hr::port::texture {
uint32_t tex_name_resolver_enabled(TexResMgr&) {
    put<uint8_t>(1);
    uint32_t v; take(&v, 4); return v;
}
void tex_name_resolve(TexResMgr&, NameBuffer& buf, const char** file_name, const char** texture_name,
                      const ResFileTex* file) {
    put<uint8_t>(2); put<uint64_t>((uint64_t)(uintptr_t)file);
    put_str(*file_name); put_str(*texture_name); put<int32_t>(buf.cap);
    uint8_t repoint; int32_t cap; uint16_t len;
    take(&repoint, 1); take(&cap, 4); take(&len, 2);
    if (repoint) { buf.ptr = (char*)kAlt; buf.cap = cap; }
    if (g_bad) return;
    take(buf.ptr, len);
    buf.ptr[len] = 0;
}
TexData* texres_request(TexResMgr& mgr, const TexRequest& req, uint32_t flags) {
    uint8_t kind = req.prefix == mgr.path ? 0 : (req.prefix[0] == 0 && req.prefix != mgr.path ? 1 : 2);
    put<uint8_t>(3); put<uint8_t>(kind); put<uint32_t>(flags); put_str(req.name);
    put(&req.arg_28, 9); put(&req.arg_40, 16);
    uint64_t v; take(&v, 8); return (TexData*)(uintptr_t)v;
}
void texres_handle_find(TexHandle& out, TexResMgr&, const TexNameKey& key) {
    put<uint8_t>(4); put<uint32_t>(key.hash); put_str(key.name);
    take(out.words, 16);
}
void texres_handle_release(TexHandle& h) { put<uint8_t>(5); put(h.words, 16); }
int32_t anim_curve_eval_int(const ResAnimCurve* curve, CurveCache& cache, float frame) {
    uint32_t fb; std::memcpy(&fb, &frame, 4);
    put<uint8_t>(6); put<uint64_t>((uint64_t)(uintptr_t)curve); put<uint32_t>(cache.frame_bits);
    put<uint8_t>(cache.valid); put<uint32_t>(fb);
    int32_t v; take(&v, 4); return v;
}
uint32_t mat_anim_bind_texture(TexResMgr&, const ResMaterialAnim* anim, int32_t index, const ResFileTex* file,
                               uint64_t arg_28, uint8_t second, uint64_t arg_40, uint64_t dummy) {
    put<uint8_t>(7); put<uint64_t>((uint64_t)(uintptr_t)anim); put<uint32_t>((uint32_t)index);
    put<uint64_t>((uint64_t)(uintptr_t)file); put<uint64_t>(arg_28); put<uint8_t>(second); put<uint64_t>(arg_40);
    put<uint64_t>(dummy);
    uint32_t v; take(&v, 4); return v;
}
void g3d_res_bind_rollback(TexResMgr&, const BindTexturesArgHead& head, int32_t bound) {
    put<uint8_t>(8); put(head.bytes, 0x38); put<uint32_t>((uint32_t)bound);
}
}  // namespace hr::port::texture

static FILE* f;
static void rd(void* p, size_t sz) { if (sz && std::fread(p, sz, 1, f) != 1) std::exit(2); }

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    if (mmap((void*)kObj, kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) !=
        (void*)kObj) {
        std::puts("mmap failed");
        return 2;
    }
    uint32_t n = 0;
    rd(&n, 4);
    uint32_t differ = 0, rets[2] = {0, 0};
    std::vector<uint8_t> before(kSize), expect(kSize), elog;
    for (uint32_t c = 0; c < n; c++) {
        rd(before.data(), kSize);
        uint32_t nres, nlog;
        rd(&nres, 4); rd(&nlog, 4);
        g_res.resize(nres); rd(g_res.data(), nres);
        elog.resize(nlog); rd(elog.data(), nlog);
        expect = before;
        uint32_t nruns; rd(&nruns, 4);
        for (uint32_t r = 0; r < nruns; r++) {
            uint32_t off, len; rd(&off, 4); rd(&len, 4);
            if (off + len > kSize) return 2;
            rd(expect.data() + off, len);
        }
        uint32_t eret; rd(&eret, 4);
        std::memcpy((void*)kObj, before.data(), kSize);
        g_log.clear(); g_rp = 0; g_bad = false;
        uint32_t ret = g3d_res_bind_textures(*(TexResMgr*)kMgr, *(const BindTexturesArg*)kArg);
        rets[ret & 1]++;
        bool d = ret != eret || g_log != elog || g_bad || g_rp != g_res.size() ||
                 std::memcmp((void*)kObj, expect.data(), kSize) != 0;
        if (d) {
            if (differ < 10)
                std::printf("case %u: ret %u/%u log %zu/%u%s res %zu/%u region %s\n", c, ret, eret, g_log.size(), nlog,
                            g_log == elog ? " same" : " differs", g_rp, nres,
                            std::memcmp((void*)kObj, expect.data(), kSize) ? "differs" : "same");
            differ++;
        }
    }
    std::printf("returns: %u bound, %u failed\n", rets[1], rets[0]);
    std::printf("%u cases, %u differ\n", n, differ);
    return differ ? 1 : 0;
}
