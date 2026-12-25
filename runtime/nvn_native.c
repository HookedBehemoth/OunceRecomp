/* The native NVN layer's API: the game's NVN calls are answered here, in place of the console's driver. See
   libs/include/vk/rx_nvn.h for the design.

   - What is left is the device. Every other object is libs' own (nn::gfx, vk::MemoryPool, vk::Buffer, vk::Texture,
     vk::TextureView). A proc of theirs the game calls by pointer is one not implemented.
   - A function no game has been seen calling stops the game with its name when called (no silent wrong result).

   Calls come from lifted code: arguments are in the guest registers (x0-x7, floats in v0-v7), pointers are guest
   addresses. Adapted from the MIT-licensed NVN layer of d2r-mobile / MacNativeGames (jhaizhou), on Metal: its
   semantics and findings; simplified here where noted.

   NVN2 (the Switch 2's): its driver's device limits. The SDK's exports reach the
   same functions as the proc table (nvn2_dispatch). */
#include "hos.h"
#include "rx_nvn.h"
#include "hos_ledger.h"
#include "renderer.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "os.h"
void hos_backtrace(void);

/* ---- calling convention: arguments from the guest registers ---- */
static void die(const char *fmt, ...);
/* (runtime) guest memory this layer reads or writes for the game: non-null, no address wraparound (OS MMU faults on unmapped) */
#define NVN_OBJ_MIN 1u
static void *gw(uint64_t a, uint64_t n) {
    void *p = hos_guest_range(a, n);
    if (!p) die("guest memory %#llx + %#llx is null or wraps", (unsigned long long)a, (unsigned long long)n);
    return p;
}
#define P(i) ((void *)(c->x[i] ? gw(c->x[i], NVN_OBJ_MIN) : NULL))   /* host pointer of a guest pointer argument */
#define I(i) ((int)c->x[i])
#define U32(i) ((uint32_t)c->x[i])
#define U64(i) (c->x[i])

static void die(const char *fmt, ...) {
    char b[512];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    hos_fatal(NULL, "native NVN: %s", b);
}

/* ---- device ---- */
static volatile int32_t depth_minus_w = 1;   /* (OoT's mode from the start: the shaders prepared before the game made its device were
                                            translated without the depth conversion, and the menu's text and logo fell outside the depth range
                                            on a first start. d3zessete, PR 54) */
int nvn_depth_minus_w(void) { return depth_minus_w != 0; }
uint64_t nvn_native_proc(const char *name);

NV(nvnDeviceBuilderSetDefaults) { memset(P(0), 0, sizeof(nvn_dev_builder)); }
NV(nvnDeviceBuilderSetFlags) { ((nvn_dev_builder *)P(0))->flags = U32(1); }
NV(nvnDeviceInitialize) {
    nvn_dev *o = (nvn_dev *)P(0);
    memset(o, 0, sizeof *o);
    o->magic = NVN_MAGIC('D', 'E', 'V', 0);
    o->flags = ((const nvn_dev_builder *)P(1))->flags;
    hos_log("nvn: native NVN device (flags %#x): no Switch GPU emulation", o->flags);
    RET(1);
}
NV(nvnDeviceFinalize) { ((nvn_dev *)P(0))->magic = 0; }
NV(nvnDeviceGetProcAddress) { RET(U64(1) ? nvn_native_proc((const char *)GP(U64(1))) : 0); }
/* (runtime) API version 231.40: OoT (SDK 22.2.8) skips its graphics setup unless the minor is >= 40 (main
   0x8348c11c). */
/* The Switch 2 NVN2 driver's device limits: its nvnDeviceGetInteger (sdk+0x65b680) run for every id under
   Unicorn with a zeroed device. The few it reads from device state (0 there) keep NVN1's value. */
static const int devinfo[] = {
    [0x00] = 231, [0x01] = 40, [0x02] = 14, [0x03] = 65536, [0x04] = 256, [0x05] = 8, [0x06] = 32, [0x07] = 4,
    [0x08] = 16, [0x09] = 32, [0x0A] = 16, [0x0B] = 4, [0x0C] = 4, [0x0D] = 4, [0x0E] = 32, [0x0F] = 32,
    [0x10] = 32, [0x11] = 256, [0x12] = 256, [0x13] = 4, [0x14] = 8, [0x15] = 512, [0x16] = 256, [0x17] = 2,
    [0x18] = 256, [0x19] = 4096, [0x1A] = 16384, [0x1B] = 16, [0x1C] = 1024, [0x1D] = 1024, [0x1E] = 64,
    [0x1F] = 1024, [0x20] = 2147483647, [0x21] = 65535, [0x22] = 65535, [0x23] = 8, [0x24] = 1048576,
    [0x25] = 4096, [0x26] = 16, [0x27] = 4096, [0x28] = 1, [0x29] = 1, [0x2A] = 1, [0x2B] = 262144, [0x2C] = 16,
    [0x2D] = 2048, [0x2E] = 201, [0x2F] = 201, [0x30] = 20, [0x31] = 5, [0x32] = 1, [0x33] = 8, [0x34] = 8,
    [0x35] = 4, [0x36] = 32, [0x37] = 128, [0x38] = 32, [0x39] = 128, [0x3A] = 65536, [0x3B] = 1, [0x3C] = 4,
    [0x3D] = 16384, [0x3E] = 134217728, [0x3F] = 2048, [0x40] = 16384, [0x41] = 16384, [0x42] = 1, [0x43] = 1,
    [0x44] = 1, [0x45] = 1, [0x46] = 5, [0x47] = 1, [0x48] = 1, [0x49] = 1, [0x4A] = 1, [0x4B] = 1, [0x4C] = 1,
    [0x4D] = 16, [0x4E] = 2048, [0x4F] = 32, [0x50] = 4096, [0x51] = 65536, [0x52] = 65536, [0x53] = 256,
    [0x54] = 16384, [0x55] = 262144, [0x56] = 4096, [0x57] = 1, [0x58] = 4, [0x59] = 2, [0x5A] = 0, [0x5B] = 4096,
    [0x5C] = 16384, [0x5D] = 4096, [0x5E] = 128, [0x5F] = 32, [0x60] = 65535, [0x61] = 1, [0x62] = 0, [0x63] = 256,
    [0x64] = 16, [0x65] = 65535, [0x66] = 65535, [0x67] = 256, [0x68] = 1, [0x69] = 16, [0x6A] = 16, [0x6B] = 16,
    [0x6C] = 1, [0x6D] = 1, [0x6E] = 1, [0x6F] = 256, [0x70] = 0, [0x71] = 16, [0x72] = 8, [0x73] = 16,
    [0x74] = 32, [0x75] = 31, [0x76] = 536870912, [0x77] = 16777216, [0x78] = 16777216, [0x79] = 1073741824,
    [0x7A] = 32, [0x7B] = 1, [0x7C] = 64, [0x7D] = 0, [0x7E] = 1, [0x7F] = 2147483647, [0x80] = 32, [0x81] = 32,
    [0x82] = 4194303, [0x83] = 512, [0x84] = 256, [0x85] = 32, [0x86] = 16383, [0x87] = 0, [0x88] = 8, [0x89] = 0,
    [0x8A] = 0, [0x8B] = 4, [0x8C] = 256, [0x8D] = 16, [0x8E] = 0, [0x8F] = 1, [0x90] = 31, [0x91] = 0,
    [0x92] = 64, [0x93] = 1, [0x94] = 58368, [0x95] = 24576, [0x96] = 0, [0x97] = 256, [0x98] = 262144, [0x99] = 0,
    [0x9A] = 0, [0x9B] = 0, [0x9C] = 201, [0x9D] = 14, [0x9E] = 201, [0x9F] = 20, [0xA0] = 163840, [0xA1] = 8,
    [0xA2] = 4, [0xA3] = 256, [0xA4] = 256, [0xA5] = 4, [0xA6] = 65536, [0xA7] = 201, [0xA8] = 5, [0xA9] = 1,
    [0xAA] = 0, [0xAB] = 63, [0xAC] = 1, [0xAD] = 0, [0xAE] = 1, [0xAF] = 0, [0xB0] = 4096, [0xB1] = 32768,
    [0xB2] = 0, [0xB3] = 0, [0xB4] = 0, [0xB5] = 0, [0xB6] = 0, [0xB7] = 0, [0xB8] = 0, [0xB9] = 0, [0xBA] = 0,
    [0xBB] = 0, [0xBC] = 0, [0xBD] = 0, [0xBE] = 0, [0xBF] = 0,
};
NV(nvnDeviceGetInteger) {
    const unsigned w = U32(1);
    if (w >= sizeof devinfo / sizeof *devinfo) die("device property %#x", w);
    static int devinfo_log = -1;
    if (devinfo_log < 0) devinfo_log = setting_bool(SET_NVN_LOG_DEVINFO);
    if (devinfo_log) hos_log("nvn: nvnDeviceGetInteger(%u) -> %d", w, devinfo[w]);
    *(int *)P(2) = devinfo[w];
}
NV(nvnDeviceRegisterFastClearColor) { RET(0); }   /* "not registered": the game keeps its normal clears */
NV(nvnDeviceRegisterFastClearColori) { RET(0); }
NV(nvnDeviceRegisterFastClearColorui) { RET(0); }
NV(nvnDeviceRegisterFastClearDepth) { RET(0); }
/* combined handle = texture id (20 bits) | sampler id << 20: the Maxwell layout, which the shaders' handle reads expect */
NV(nvnDeviceGetTexelFetchHandle) { RET((uint64_t)I(1)); }
NV(nvnDeviceGetSeparateTextureHandle) { RET((uint64_t)I(1)); }
NV(nvnDeviceGetSeparateSamplerHandle) { RET((uint64_t)I(1) << 20); }
NV(nvnDeviceInstallDebugCallback) {}
NV(nvnDeviceSetWindowOriginMode) {
    ((nvn_dev *)P(0))->origin = U32(1);
    hos_log("nvn: window origin %s", U32(1) ? "upper left" : "lower left");
}
NV(nvnDeviceSetDepthMode) {
    ((nvn_dev *)P(0))->depth_mode = U32(1);
    const int32_t was = os_atomic_xchg(&depth_minus_w, U32(1) == NVN_DEPTH_MODE_NEAR_IS_MINUS_W);
    hos_log("nvn: depth mode %s", U32(1) == NVN_DEPTH_MODE_NEAR_IS_MINUS_W ? "near = -w (GL)" : "near = 0");
    if (was != (int32_t)(depth_minus_w != 0))
        hos_log("nvn: the depth mode is not the one the prepared shaders were made for: their vertex stages draw wrong");
}
NV(nvnDeviceFinalizeCommandHandle) {}   /* (libs' owners hold the lists: docs/graphics/list-lifetimes.md) */
/* GPU time on the CPU's tick clock (31.25 MHz: 32 ns a tick), as on the console: a game's frame pacer
   takes a timestamp report, ConvertToTick's it and subtracts its own GetSystemTick of the frame's start.
   From hos_now_ns (since boot, where the ticks count from the start) that came to the PC's uptime: always late, the
   game stayed at 30 fps */
NV(nvnDeviceGetCurrentTimestampInNanoseconds) { RET(hos_ticks() * (1000000000ull / HOS_TICK_HZ)); }
/* counters hold Tegra GPU ticks (19.2 MHz): ns = ticks * 625 / 12 */
NV(nvnDeviceGetTimestampInNanoseconds) {
    const uint64_t t = ((const NVNcounterData *)P(1))->timestamp;
    RET(t / 12 * 625 + t % 12 * 625 / 12);
}
NV(nvnDeviceSetDebugLabel) {}
NV(nvnDeviceIsExternalDebuggerAttached) { RET(0); }
NV(nvnDeviceSetIntermediateShaderCache) {}

/* (debug.drawlog) the guest's frame chain on this thread now: x30, then the return addresses up the x29 chain */
int nvn_guest_frames(uint64_t *out, int n) {
    Ctx *c = hos_ctx();
    if (!c || n < 1) return 0;
    int k = 0;
    out[k++] = c->x[30];
    uint64_t fp = c->x[29];
    while (k < n && fp && !(fp & 15) && hos_mapped_range(GP(fp), 16)) {
        const uint64_t lr = G64(fp + 8), next = G64(fp);
        out[k++] = lr;
        if (next <= fp) break;
        fp = next;
    }
    return k;
}

/* ---- texel sources watched ---- */
/* nvn.watch_texels=<w>x<h> (debugging): after each WriteTexels into a texture that size its source buffer's pages are made read-only, and the
   next write to them is logged with the writer's call stack (f_XXXXXXXX frames are guest code), then allowed */
static uintptr_t wts_lo[16], wts_hi[16];
static int wts_n;
static volatile int32_t wts_reports;
void hos_backtrace(void);
static int wts_handler(const os_fault *f) {
    if (f->kind != OS_FAULT_ACCESS || !f->write) return OS_FAULT_PASS;
    const uintptr_t a = f->addr;
    for (int i = 0; i < wts_n; i++)
        if (a >= wts_lo[i] && a < wts_hi[i]) {
            HosThread *th = hos_self();
            const char *tn = th ? hos_thread_name(th) : "?";
            static uint64_t after = ~0ull;   /* nvn.watch_after=<seconds>: only writes after that are reported */
            if (after == ~0ull) after = (uint64_t)(os_now_ns() / 1000000) + (uint64_t)setting_int(SET_NVN_WATCH_AFTER) * 1000;
            static int all_threads = -1;   /* nvn.watch_all: the Resource Memory thread's writes too */
            if (all_threads < 0) all_threads = setting_bool(SET_NVN_WATCH_ALL);
            if ((all_threads || strcmp(tn, "Resource Memory")) && (uint64_t)(os_now_ns() / 1000000) >= after && os_atomic_inc(&wts_reports) <= 12) {   /* (not the allocation's zero fill) */
                hos_log("nvn: write to a WriteTexels source at %#llx by %s (host pc exe+%#llx)", (unsigned long long)a, tn,
                        (unsigned long long)(f->pc - os_exe_base()));
                hos_backtrace();
            }
            os_mem_protect((void *)(a & ~(uintptr_t)4095), 4096, OS_PROT_RW);
            return OS_FAULT_RESUME;
        }
    return OS_FAULT_PASS;
}
static void wts_rearm(void *p) {   /* (every 2 ms: the pages a write made writable are watched again) */
    (void)p;
    for (int k = 0; k < 300000 && wts_reports < 12; k++) {
        os_sleep_ns(2LL * 1000000);
        for (int i = 0; i < wts_n; i++) os_mem_protect((void *)wts_lo[i], wts_hi[i] - wts_lo[i], OS_PROT_R);
    }
}
/* (also for other debugging hooks) the pages of [data, data + size) watched as above */
void hos_watch_guest_writes(const uint8_t *data, uint64_t size) {
    const uintptr_t lo = (uintptr_t)data & ~(uintptr_t)4095, hi = ((uintptr_t)data + size + 4095) & ~(uintptr_t)4095;
    for (int i = 0; i < wts_n; i++) if (wts_lo[i] == lo) return;
    if (wts_n >= 16) return;
    static int handler;
    if (!handler++) {
        os_fault_add(wts_handler, true);
        os_thread_release(os_thread_start(wts_rearm, NULL, 0, "nvn watch"));
    }
    wts_lo[wts_n] = lo, wts_hi[wts_n] = hi, wts_n++;
    os_mem_protect((void *)lo, hi - lo, OS_PROT_R);
    hos_log("nvn: watching writes to %#llx..%#llx", (unsigned long long)lo, (unsigned long long)hi);
}
void nvn_watch_texels_source(const nvn_tex *t, const uint8_t *data, uint64_t size) {
    static int on = -1;
    static unsigned want_w, want_h;   /* nvn.watch_texels=<width>x<height>: only uploads into textures that size */
    if (on < 0) on = sscanf(setting_str(SET_NVN_WATCH_TEXELS_SRC), "%ux%u", &want_w, &want_h) == 2;
    if (!on || t->d.width != want_w || t->d.height != want_h || size < 4096 || wts_n >= 16) return;
    const uintptr_t lo = ((uintptr_t)data + 4095) & ~(uintptr_t)4095, hi = ((uintptr_t)data + size) & ~(uintptr_t)4095;
    if (hi <= lo) return;
    for (int i = 0; i < wts_n; i++) if (wts_lo[i] == lo) return;
    static int handler;
    if (!handler++) {
        os_fault_add(wts_handler, true);
        os_thread_release(os_thread_start(wts_rearm, NULL, 0, "nvn watch"));
    }
    wts_lo[wts_n] = lo, wts_hi[wts_n] = hi, wts_n++;
    os_mem_protect((void *)lo, hi - lo, OS_PROT_R);
    hos_log("nvn: watching WriteTexels source %#llx..%#llx", (unsigned long long)lo, (unsigned long long)hi);
}
/* ---- the procs ---- */
typedef struct { const char *name; A64Fn fn, counted; HosProc *proc; } nvn_impl;
#define NVE(name) {#name, n_##name, nc_##name, &hp_##name}
static const nvn_impl impls[] = {
/* table: every NV() above (regenerated from the NV() lines of this file) */
    NVE(nvnDeviceBuilderSetDefaults),
    NVE(nvnDeviceBuilderSetFlags),
    NVE(nvnDeviceInitialize),
    NVE(nvnDeviceFinalize),
    NVE(nvnDeviceGetProcAddress),
    NVE(nvnDeviceGetInteger),
    NVE(nvnDeviceRegisterFastClearColor),
    NVE(nvnDeviceRegisterFastClearColori),
    NVE(nvnDeviceRegisterFastClearColorui),
    NVE(nvnDeviceRegisterFastClearDepth),
    NVE(nvnDeviceGetTexelFetchHandle),
    NVE(nvnDeviceGetSeparateTextureHandle),
    NVE(nvnDeviceGetSeparateSamplerHandle),
    NVE(nvnDeviceInstallDebugCallback),
    NVE(nvnDeviceSetWindowOriginMode),
    NVE(nvnDeviceSetDepthMode),
    NVE(nvnDeviceFinalizeCommandHandle),
    NVE(nvnDeviceGetCurrentTimestampInNanoseconds),
    NVE(nvnDeviceGetTimestampInNanoseconds),
    NVE(nvnDeviceSetDebugLabel),
    NVE(nvnDeviceIsExternalDebuggerAttached),
    NVE(nvnDeviceSetIntermediateShaderCache),
/* end of table */
};

/* An NVN function the SDK exports with no NV(...) here (nvnInstallGlobalDebugCallback, nvnBootstrapLoaderInternal,
   nvnDevtoolsBootstrap, the external memory pool builder, nvndetailUseMiddleWare): a call goes through nvn2_dispatch to
   unimplemented below, which stops the game; a direct call of one is lifted as a noreturn call
   (ounce/lift stops) */

/* A proc not implemented here: the game may ask for it (nvnDeviceGetProcAddress hands out every name it asks for), a
   call of it stops the game with its name and caller. A proc the game needs is an NV(...) above. Each name asked for
   gets one of a fixed set of stub functions (its pointer is a real function, as every proc's), by the order asked */
enum { UNIMPL_MAX = 0x800 };
static const char *unimpl_name[UNIMPL_MAX];
static void unimplemented(Ctx *c, int i) {
    /* (a twin's child answers a game's body, or says that it reaches the GPU: libs/src/ounce/ounce_Twin.cpp) */
    static HosProc proc;
    proc.name = unimpl_name[i];
    if (hos_proc_hook && hos_proc_hook(&proc, c)) return;
    die("the game called NVN %s, which is not implemented (x0 %#llx x1 %#llx x2 %#llx)", unimpl_name[i],
        (unsigned long long)c->x[0], (unsigned long long)c->x[1], (unsigned long long)c->x[2]);
}
#define UNIMPL_FN(i) static void unimpl_##i(Ctx *A64_NOESC c) { unimplemented(c, i); }
#define UNIMPL_PTR(i) unimpl_##i,
#define UNIMPL_16(m, p) m(p##0) m(p##1) m(p##2) m(p##3) m(p##4) m(p##5) m(p##6) m(p##7) m(p##8) m(p##9) m(p##a) m(p##b) \
    m(p##c) m(p##d) m(p##e) m(p##f)
#define UNIMPL_256(m, p) UNIMPL_16(m, p##0) UNIMPL_16(m, p##1) UNIMPL_16(m, p##2) UNIMPL_16(m, p##3) UNIMPL_16(m, p##4)   \
    UNIMPL_16(m, p##5) UNIMPL_16(m, p##6) UNIMPL_16(m, p##7) UNIMPL_16(m, p##8) UNIMPL_16(m, p##9) UNIMPL_16(m, p##a)       \
    UNIMPL_16(m, p##b) UNIMPL_16(m, p##c) UNIMPL_16(m, p##d) UNIMPL_16(m, p##e) UNIMPL_16(m, p##f)
#define UNIMPL_ALL(m) UNIMPL_256(m, 0x0) UNIMPL_256(m, 0x1) UNIMPL_256(m, 0x2) UNIMPL_256(m, 0x3) UNIMPL_256(m, 0x4)        \
    UNIMPL_256(m, 0x5) UNIMPL_256(m, 0x6) UNIMPL_256(m, 0x7)
UNIMPL_ALL(UNIMPL_FN)
static const A64Fn unimpl_fn[UNIMPL_MAX] = {UNIMPL_ALL(UNIMPL_PTR)};

/* (hostcall.stats, tracing, hostcall.slow or debug.twin: every proc through its counted entry, nc_<name>; a twin's
   child refuses the GPU's through hos_proc_hook: docs/twin.md. A coverage build sets the hook before the game
   starts, to count the procs' call sites: libs/src/ounce/ounce_Coverage.cpp) */
static int procs_counted(void) {
    static int on = -1;
    if (on < 0) on = setting_bool(SET_HOSTCALL_STATS) || hos_trace || setting_bool(SET_HOSTCALL_SLOW) || setting_str(SET_DBG_TWIN)[0] || hos_proc_hook;
    return on;
}
static int cmp_impl(const void *a, const void *b) { return strcmp(((const nvn_impl *)a)->name, ((const nvn_impl *)b)->name); }
/* the proc of a name: its host function (the counted one when counting) */
static A64Fn native_fn(const char *name) {
    static nvn_impl *sorted;
    static os_mutex lock = OS_MUTEX_INIT;
    enum { N = sizeof impls / sizeof *impls };
    os_mutex_lock(&lock);
    if (!sorted) {
        sorted = (nvn_impl *)malloc(sizeof impls);
        memcpy(sorted, impls, sizeof impls);
        qsort(sorted, N, sizeof *sorted, cmp_impl);
        hos_log("nvn: native NVN layer: %d procs%s", (int)N, procs_counted() ? ", each counted (hostcall.stats / tracing)" : "");
    }
    const nvn_impl key = {name, NULL, NULL, NULL};
    const nvn_impl *f = (const nvn_impl *)bsearch(&key, sorted, N, sizeof *sorted, cmp_impl);
    A64Fn fn;
    if (f) {
        fn = procs_counted() ? f->counted : f->fn;
    } else {   /* asked for, maybe never called: it stops the game only when called */
        static int nun;
        int k;
        for (k = 0; k < nun && strcmp(unimpl_name[k], name); k++) {}
        if (k == nun) {
            if (nun == UNIMPL_MAX) die("the game asked for more than %d NVN procs this layer does not implement (%s)", UNIMPL_MAX, name);
            unimpl_name[nun++] = strdup(name);
        }
        fn = unimpl_fn[k];
    }
    os_mutex_unlock(&lock);
    return fn;
}
uint64_t nvn_native_proc(const char *name) { return (uint64_t)(uintptr_t)native_fn(name); }

/* An NVN function the SDK exports, called directly (the lift hooks every one, so the console driver in the SDK
   never runs): the same function the proc table hands out */
void nvn2_dispatch(Ctx *c, const char *name, void **cache) {
    A64Fn fn = (A64Fn)__atomic_load_n(&cache[0], __ATOMIC_ACQUIRE);
    if (!fn) __atomic_store_n(&cache[0], (void *)(fn = native_fn(name)), __ATOMIC_RELEASE);
    fn(c);
}

/* nvnBootstrapLoader(char const* name) -> the proc */
HLE(nvnBootstrapLoader) {
    const char *name = ARG(0) ? (const char *)GP(ARG(0)) : "";
    RET(nvn_native_proc(name));
}
