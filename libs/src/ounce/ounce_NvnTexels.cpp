/* nvn_texels.h: a game patch's storage-layout bytes to a texture's image. */
#include "nvn_texels.h"
#include "ounce/ounce_Texels.h"
#include "ounce/ounce_Settings.h"
#include "hos.h"
#include "os.h"
#include "renderer.h"
#include "rx_nvn.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" int nvn_tex_live_at(uint64_t gpu, nvn_tex* out);

extern "C" {

int nvn_texels_storage(uint32_t source, const void* tex, const uint8_t* src, uint64_t n, bl_stats* st) {
    const auto* t = static_cast<const nvn_tex*>(tex);
    int bw = 1, bh = 1;
    const int bpb = nvn_fmt_bpb(t->d.format, &bw, &bh);
    if (bpb <= 0 || n != t->L.size) return 0;
    if (nvn_tex_is_linear(&t->d)) {
        if (t->d.target != NVN_TEXTURE_TARGET_2D || !t->d.stride) return 0;
        const NVNcopyRegion r = {0, 0, 0, static_cast<int>(t->d.width), static_cast<int>(t->d.height), 1};
        gpu_texels(source, t, 0, 0, &r, src, t->d.stride, 0);
        os_atomic_inc(&st->uploads);
        os_atomic_add(&st->bytes, static_cast<int64_t>(n));
        return 1;
    }
    const uint32_t depth = t->d.target == NVN_TEXTURE_TARGET_3D ? (t->d.depth ? t->d.depth : 1) : t->L.layers;
    const uint64_t lin = static_cast<uint64_t>((t->d.width + bw - 1) / bw) * ((t->d.height + bh - 1) / bh) *
                         static_cast<uint64_t>(bpb) * depth;
    static thread_local struct {
        uint8_t* p;
        uint64_t cap;
    } buf;
    if (lin > buf.cap) {
        std::free(buf.p);
        buf.p = static_cast<uint8_t*>(std::malloc(lin));
        buf.cap = buf.p ? lin : 0;
        if (!buf.p) return 0;
    }
    const int64_t t0 = os_now_ns();
    if (nvn_tex_level0_linear(&t->d, src, n, buf.p) != lin) return 0;
    const int64_t ns = os_now_ns() - t0;
    const NVNcopyRegion r = {0, 0, 0, static_cast<int>(t->d.width), static_cast<int>(t->d.height), static_cast<int>(depth)};
    gpu_texels(source, t, 0, 0, &r, buf.p, 0, 0);
    const int64_t k = os_atomic_inc(&st->uploads);
    os_atomic_add(&st->bytes, static_cast<int64_t>(n));
    os_atomic_add(&st->ns, ns);
    for (int64_t m = st->max_ns; ns > m && !__sync_bool_compare_and_swap(&st->max_ns, m, ns); m = st->max_ns) {
    }
    if (k <= 3) {
        hos_log("texels: deswizzled %ux%ux%u format %#x (%llu bytes, block height %u) in %.3f ms on thread %s",
                t->d.width, t->d.height, depth, t->d.format, static_cast<unsigned long long>(n), t->L.tileH,
                ns / 1e6, hos_thread_name(hos_self()));
    }
    return 1;
}

void nvn_texels_cpu_made(const void* tex, uint64_t src) {
    static bl_stats st;
    const auto* t = static_cast<const nvn_tex*>(tex);
    if (!src) return;
    const char* why = t->d.levels > 1 ? "more than one level"
                    : !hos_guest_range(src, t->L.size) ? "its data outside guest memory"
                    : !nvn_texels_storage(GPU_TEXELS_CPU, t, reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(src)), t->L.size, &st)
                        ? "a layout not deswizzled"
                        : nullptr;
    if (!why) return;
    char line[200];
    std::snprintf(line, sizeof line, "texture %ux%u format %#x at %#llx: %s", t->d.width, t->d.height, t->d.format,
                  static_cast<unsigned long long>(t->gpu), why);
    hos_log("texels: ERROR: a texture the game's code made, not handed over: %s", line);
    gpu_host_event("a texture the game's code made, not handed over", line);
}

void nvn_texels_not_handed(const char* site, uint64_t dst, uint64_t n, const void* tex) {
    static volatile int32_t told = 0;
    const auto* t = static_cast<const nvn_tex*>(tex);
    char line[240];
    std::snprintf(line, sizeof line, "%s: %#llx (%llu bytes) is no live texture's whole storage (%s %llu bytes)", site,
                  static_cast<unsigned long long>(dst), static_cast<unsigned long long>(n),
                  t ? "the texture there has" : "no texture there",
                  static_cast<unsigned long long>(t ? t->L.size : 0));
    if (os_atomic_inc(&told) <= 16) hos_log("texels: ERROR: a CPU texel write not handed over: %s", line);
    gpu_host_event("a CPU texel write not handed over", line);
}

void nvn_texels_fill(const char* site, uint64_t dst, int c, uint64_t n) {
    static bl_stats st;
    nvn_tex t;
    const int live = nvn_tex_live_at(dst, &t);
    auto* b = live && n == t.L.size ? static_cast<uint8_t*>(std::malloc(n)) : nullptr;
    if (b) std::memset(b, c, n);
    if (!b || !nvn_texels_storage(GPU_TEXELS_CPU, &t, b, n, &st)) {
        std::free(b);
        nvn_texels_not_handed(site, dst, n, live ? &t : nullptr);
        std::memset(reinterpret_cast<void*>(static_cast<uintptr_t>(dst)), c, n);
        return;
    }
    std::free(b);
}

}  // extern "C"

namespace ounce {

bool HandOverStorageTexels(const void* pStorage, const void* pTexels, u64 size) {
    static bl_stats s_Stats;
    static volatile int64_t s_Refused = 0;
    if (setting_bool(SET_DBG_NOASSETS)) return false;
    const auto storage = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(pStorage));
    const auto texels = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(pTexels));
    nvn_tex texture;
    const bool isLive = storage != 0 && nvn_tex_live_at(storage, &texture);
    if (isLive && nvn_texels_storage(GPU_TEXELS_FILE, &texture, static_cast<const uint8_t*>(pTexels), size, &s_Stats)) {
        return true;
    }
    if (os_atomic_inc(&s_Refused) <= 5) {
        hos_log("texels: %llu bytes from %#llx for the storage at %#llx: %s, written there", static_cast<unsigned long long>(size),
                static_cast<unsigned long long>(texels), static_cast<unsigned long long>(storage),
                isLive ? "a layout not made into rows" : "no live texture's storage");
    }
    return false;
}

}  // namespace ounce
