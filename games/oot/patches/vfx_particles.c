/* Game patch: NintendoWare Vfx3's GPU particle records (docs/direct/pool-users.md, "Vfx3 particle records"). A GPU
   emitter keeps its particles as 0x100-byte records in Vfx3's resource pool (gsys_vfx_mgr_init's 0x22 pool); its compute
   program updates every live record in place each frame (it stores +0x80, +0x90, +0xa0 and one word at +0xf4 to +0xfc).
   The CPU sets a new particle's attributes, those fields among them, through the emitter plugins' setters. Here the
   setters' words and the fill of a new buffer reach the records as buffer clears recorded on the Vfx3 compute pass's
   command buffer before its dispatches: the CPU neither writes the records nor reads them back. A setter whose buffer
   is outside the resource pool (a CPU emitter's array, which vfx_particle_stream_write copies) runs as the game's.

   An A/B switch since the shared memory model (bf93d99f), debug.vfxgpu, read once: on, the above (as before that commit);
   off, every row runs the game's own code (its setters, its fill), the CPU writing the records in the mapped pool.

   Check that it applies: the 600-present line "direct patch vfx particles". */
#include <string.h>
#include "hos.h"
#include "patches.h"
#include "os.h"
#include "rx_nvn.h"

/* the resource pool, [lo, hi): set when vfx3_pools_create made it */
static uint64_t pool_lo, pool_hi;
/* vfx3_pools_create's vfx3_pool_heap_init call for the 0x22 pool (x25 the heap: +0x38 the pool's memory, +0x40 its size) */
PATCH_AT(0x81277450, word(0x94011104), after, none, vfx_pool_made, as(x25, heap)) {
    pool_lo = G64(heap + 0x38), pool_hi = pool_lo + G64(heap + 0x40);
    if (setting_bool(SET_DBG_VFXGPU))
        hos_log("vfx particles: the Vfx3 resource pool at 0x%llx, 0x%llx bytes", (unsigned long long)pool_lo, (unsigned long long)(pool_hi - pool_lo));
}
static int in_pool(uint64_t a, uint64_t size) { return pool_lo && a >= pool_lo && a + size <= pool_hi; }
/* debug.vfxgpu */
static int gpu_on(void) {
    static int on = -1;
    if (on < 0) {
        on = setting_bool(SET_DBG_VFXGPU);
        if (on) hos_log("vfx particles: debug.vfxgpu: the CPU's writes of GPU particle records are clears on the Vfx3 compute pass, in GPU order");
    }
    return on;
}

/* the clears that wait for the next compute pass, in the order the CPU made them; a clear that continues the last one
   with the same value extends it */
typedef struct { uint64_t dst; uint32_t size, value; } Clear;
enum { WAITING = 1 << 18 };
static Clear waiting[WAITING];
static uint32_t n_waiting;
static os_mutex lock = OS_MUTEX_INIT;
static struct { volatile int64_t words, game, fills, fill_bytes, passes, clears, clear_bytes, most; } n;

static void wait_clear(uint64_t dst, uint32_t size, uint32_t value) {   /* (lock held) */
    Clear *last = n_waiting ? &waiting[n_waiting - 1] : NULL;
    if (last && last->dst + last->size == dst && last->value == value) {
        last->size += size;
        return;
    }
    if (n_waiting == WAITING) hos_fatal_lr(0, "vfx particles: more than %d clears wait for the Vfx3 compute pass", WAITING);
    waiting[n_waiting++] = (Clear){dst, size, value};
}

/* a setter's k words for particle idx: obj the attribute buffer (+0 its base, +0x10 the record stride, +0x20 and +0x24
   the dirty index range), attr the attribute (+8 its offset in a record). 0: not the resource pool's */
static int set_words(uint64_t obj, uint64_t attr, uint32_t idx, const float *v, int k) {
    const uint64_t at = G64(obj) + G64(obj + 0x10) * (uint64_t)(int64_t)(int32_t)idx + G64(attr + 8);
    if (!in_pool(at, 4ull * k)) {
        os_atomic_inc(&n.game);
        return 0;
    }
    if (at & 3) hos_fatal_lr(0, "vfx particles: a setter's attribute at 0x%llx is not word-aligned", (unsigned long long)at);
    os_mutex_lock(&lock);
    for (int i = 0; i < k; i++) {
        uint32_t w;
        memcpy(&w, &v[i], 4);
        wait_clear(at + 4ull * i, 4, w);
    }
    os_mutex_unlock(&lock);
    int32_t *range = GP(obj + 0x20);
    if ((int32_t)idx < range[0]) range[0] = (int32_t)idx;
    if (range[1] < (int32_t)idx) range[1] = (int32_t)idx;
    os_atomic_add(&n.words, k);
    return 1;
}

/* the emitter plugins' per-particle setters (x0 the buffer, x1 the attribute, w2 the particle; the value in s0-s3, a
   matrix at x3), replaced whole. A resource-pool record's words wait as clears, every call: the game stores only a value
   that differs from the record's, a read of what the GPU wrote. The dirty range is widened as the game does. Any other
   buffer gets the game's setter */
PATCH_FUNC(0x812f0eb0, word(0xf9400009), body(0xa90a72523f239b1a), aapcs, x0, vfx_set_f32, orig, as(x0, obj), as(x1, attr),
           as(w2, idx), s0) {
    const float v[1] = {s0};
    return gpu_on() && set_words(obj, attr, idx, v, 1) ? 0 : guest_orig(orig);
}
PATCH_FUNC(0x812f0f00, word(0xf9400008), body(0xf9adececc5b088b5), aapcs, x0, vfx_set_vec2, orig, as(x0, obj), as(x1, attr),
           as(w2, idx), s0, s1) {
    const float v[2] = {s0, s1};
    return gpu_on() && set_words(obj, attr, idx, v, 2) ? 0 : guest_orig(orig);
}
PATCH_FUNC(0x812f0f60, word(0xf9400008), body(0x648677e09b0d3947), aapcs, x0, vfx_set_vec3, orig, as(x0, obj), as(x1, attr),
           as(w2, idx), s0, s1, s2) {
    const float v[3] = {s0, s1, s2};
    return gpu_on() && set_words(obj, attr, idx, v, 3) ? 0 : guest_orig(orig);
}
PATCH_FUNC(0x812f0fc0, word(0xf9400008), body(0x1bb2fa47911123fc), aapcs, x0, vfx_set_vec4, orig, as(x0, obj), as(x1, attr),
           as(w2, idx), s0, s1, s2, s3) {
    const float v[4] = {s0, s1, s2, s3};
    return gpu_on() && set_words(obj, attr, idx, v, 4) ? 0 : guest_orig(orig);
}
PATCH_FUNC(0x812f1030, word(0xfc1c0fee), body(0xb437cde1e5affe8c), aapcs, x0, vfx_set_mat4, orig, as(x0, obj), as(x1, attr),
           as(w2, idx), as(x3, m)) {
    float v[16];
    memcpy(v, GP(m), sizeof v);
    return gpu_on() && set_words(obj, attr, idx, v, 16) ? 0 : guest_orig(orig);
}

/* vfx_attr_buffer_init's fill of a new attribute buffer (memset: x0 the buffer, w1 0x6f, x2 its size) */
PATCH_AT(0x812efbd8, word(0x94a5c9e2), instead, none, vfx_fill, as(x0, dst), as(w1, c), as(x2, size)) {
    if (!gpu_on() || !in_pool(dst, size)) {
        if (!hos_guest_range(dst, size)) hos_fatal_lr(0, "vfx particles: a fill at 0x%llx outside guest memory", (unsigned long long)dst);
        memset(GP(dst), (int)(c & 0xff), size);
        return;
    }
    if ((dst | size) & 3 || size >> 32)
        hos_fatal_lr(0, "vfx particles: a fill of 0x%llx bytes at 0x%llx", (unsigned long long)size, (unsigned long long)dst);
    os_mutex_lock(&lock);
    wait_clear(dst, (uint32_t)size, 0x01010101u * (c & 0xff));
    os_mutex_unlock(&lock);
    os_atomic_inc(&n.fills);
    os_atomic_add(&n.fill_bytes, (int64_t)size);
}

/* vfx_compute_pass (x1 the pass context, its command buffer at +0xd0; called by gsys_vfx_compute and f_836d39c0): it
   records the GPU emitters' dispatches (vfx_compute_2x1), so the waiting clears go first on the same command buffer.
   The particle draws come after it in the scene's lists (pass_scene_pipeline calls gsys_vfx_compute before its draw
   passes), and every earlier frame's work is in an earlier submission on the same queue */
uint64_t nvn_native_proc(const char *name);   /* nvn_native.c */
GUEST_FN_PTR(nvn_clear_buffer, none, as(x0, uint64_t, cmd), as(x1, uint64_t, gpu), as(w2, uint32_t, size), as(w3, uint32_t, value));
static uint64_t p_clear;
PATCH_AT(0x80664620, word(0xd503237f), before, none, vfx_pass, guest(computed), sp, as(x1, ctx)) {
    if (!gpu_on()) return;
    if (!p_clear) p_clear = nvn_native_proc("nvnCommandBufferClearBuffer");
    os_atomic_inc(&n.passes);
    const uint64_t cmd = G64(ctx + 0xd0);
    os_mutex_lock(&lock);
    if ((int64_t)n_waiting > n.most) n.most = n_waiting;
    for (uint32_t i = 0; i < n_waiting; i++) {
        const Clear *c = &waiting[i];
        const uint64_t gpu = nvn_cpu_to_gpu(c->dst);
        if (!gpu) hos_fatal_lr(0, "vfx particles: clear address 0x%llx is not in an NVN memory pool", (unsigned long long)c->dst);
        nvn_clear_buffer(p_clear, cmd, gpu, c->size, c->value);
        n.clears++, n.clear_bytes += c->size;
    }
    n_waiting = 0;
    os_mutex_unlock(&lock);
}

void vfx_particles_log(double frames) {
    if (!gpu_on()) return;
    static int64_t last[7];
    const int64_t now[7] = {n.passes, n.words, n.fills, n.fill_bytes, n.clears, n.clear_bytes, n.game};
    hos_log("direct patch vfx particles: %.2f compute passes, %.1f setter words and %.2f fills (%.1f KB) into the resource pool, "
            "%.1f clears (%.1f KB) a frame; %.1f setters on CPU arrays a frame; at most %lld clears waited for a pass",
            (now[0] - last[0]) / frames, (now[1] - last[1]) / frames, (now[2] - last[2]) / frames, (now[3] - last[3]) / frames / 1024,
            (now[4] - last[4]) / frames, (now[5] - last[5]) / frames / 1024, (now[6] - last[6]) / frames, (long long)n.most);
    for (int i = 0; i < 7; i++) last[i] = now[i];
}
