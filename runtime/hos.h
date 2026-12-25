/* Horizon OS layer (HLE of the Nintendo SDK at the nn:: boundary) for a64-kit games.

   An import or SDK function the game calls is a C function `void imp_<mangled name>(Ctx *c)` (HLE(...), runtime/patch.h):
   arguments in c->x[0..7], the result in c->x[0]. A symbol with such a definition is hooked both where the game
   imports it and at the sdk's own definition, so lifted SDK code reaching it lands here too (nx_image.py).
   Everything without a definition gets a generated stub that logs its first call and returns 0.

   Native host address space: guest pointers are native host pointers (`A64_PTR(a) = (uint8_t *)(uintptr_t)(a)`).
   The static guest image (rtld, main, subsdk0, subsdk1, sdk) lives in `@hos_image_mem` (relocated at link/boot),
   and the system region, heap, VAMM region, and address regions are independent OS mappings. */
#ifndef HOS_H
#define HOS_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {   /* (a64_rt.c is C) */
#endif
#include "a64.h"
#ifdef __cplusplus
}
#endif
#include "os.h"
#include "ounce/ounce_Settings.h"   /* (the settings: libs/include/ounce/ounce_Settings.h) */
#include <stdarg.h>

/* rt/a64_rt.c: code pointers are host function pointers (docs/lifter-output.md, "Indirect calls and jumps"). What the game
   hands the host (thread entries, fiber functions, the TLS hooks) goes through these: a64_fn_of the function a code
   pointer names (NULL: none), a64_call_received a call of it (one that is no host function stops the thread);
   a64_guest_of the guest address of a code pointer (the functions code pointers name), for logs */
#ifdef __cplusplus
extern "C" {
#endif
A64Fn a64_fn_of(uint64_t v);
void a64_call_received(Ctx *A64_NOESC c, uint64_t v);
uint64_t a64_guest_of(uint64_t v);

#define CODE_PTR(f) ((uint64_t)(uintptr_t)(f))   /* (a lifted function, f_<address>, as the game sees it) */
/* At rows and replaced functions (PATCH_AT, PATCH_FUNC, runtime/patch.h): host functions of plain values; a 16-byte vector
   register ("qN") is a hos_q. They call guest code through the typed
   calls (GUEST_FN, GUEST_FN_PTR, runtime/patch.h), which put every register back as it was */
typedef uint64_t hos_q __attribute__((vector_size(16)));
#define ARG(n) (c->x[n])
#define RET(v) (c->x[0] = (uint64_t)(v))
#define GP(a) ((void *)A64_PTR(a))           /* host pointer of a guest address (identity) */
#define G64(a) (*(uint64_t *)GP(a))
#define G32(a) (*(uint32_t *)GP(a))

extern uint8_t hos_image_mem[];                        /* (gen/hos_image.ll: relocated static guest image) */
extern const uint64_t hos_image_base, hos_image_end;   /* (gen/hos_image.ll: original guest bounds) */
extern const uint64_t hos_program_id;                  /* (gen/hos_image.ll: main.npdm's) */
extern const char hos_main_build_id[];                 /* (gen/hos_image.ll: main's NSO build id, hex) */
/* Translate an original static-image guest address (e.g. 0x84c9e740) to its relocated host address in hos_image_mem. */
static inline uint64_t hos_img_addr(uint64_t orig) {
    return (uint64_t)(uintptr_t)hos_image_mem + (orig - hos_image_base);
}
#define IMG_PTR(orig) ((void *)(uintptr_t)hos_img_addr(orig))
#define IMG64(orig) (*(uint64_t *)IMG_PTR(orig))
#define IMG32(orig) (*(uint32_t *)IMG_PTR(orig))

void hos_commit(uint64_t addr, uint64_t size);         /* (hos_process.c) commit pages in an OS mapping */
/* Null/wraparound guard only — no software guest-window range validation; bad pointers fault via the OS MMU. */
static inline void *hos_guest_range(uint64_t a, uint64_t n) {
    return a >= 0x10000ULL && n <= UINT64_MAX - a ? GP(a) : (void *)0;
}
#define HOS_TICK_HZ 31250000ULL   /* (mkw-recomp: the Switch 2 counter; the SDK checks it at init) */

/* ---- logging: trace logs every HLE call that uses HOS_TRACE_CALL */
extern int hos_trace;
void hos_log(const char *fmt, ...);
void hos_log_flush(void);
long long hos_vi_present_number(void);   /* (nn_vi.c) */
int hos_log_switch(setting_id id);   /* (a debug log: on, or debug.logall) */
/* scenarios and the player's state (runtime/scenario.c). The game's patches report each update of the player
   (loading: a map loads; event_playing: an event plays): bench's and a scenario's "in play" is an update with neither
   within the last presents. hos_player_play_present: the present of the last update in play (-1000 none);
   hos_shots_anchor: the present of the shots' anchor, the first update in play (shots_from=in_play) or the scenario's
   anchor command (shots_from=scenario), -1 none yet: the shots count from the present after it;
   hos_scenario_done: the present the scenario reached its end at (-1: not yet, or none) */
void hos_player_update(int loading, int event_playing);
long long hos_player_play_present(void);
long long hos_shots_anchor(void);
long long hos_first_in_play(void);   /* (the first update in play, -1 none yet, whatever shots_from says) */
long long hos_scenario_done(void);
/* the counts a scenario's asserts read, added by libs as it makes and draws effects: kind HOS_COUNT_*, effect the
   emitter set's name or NULL */
enum { HOS_COUNT_SETS_CREATED, HOS_COUNT_SETS_DRAWN, HOS_COUNT_RENDERER_DRAWS, HOS_COUNT_PARTICLES, HOS_COUNT_STRIPES,
       HOS_COUNT_COMPUTES, HOS_COUNT_KINDS };
void hos_count(int kind, int64_t amount, const char *effect);
/* the scenario's input at a controller read (nn_hid.c): 1 while one runs. A command of the game's: the game's patches
   take it (1 and its text) where they can run it and answer it once, ok or not, with what happened */
int hos_scenario_input(uint64_t *buttons, int32_t stick[4]);
int hos_scenario_take(char *out, size_t cap);
int hos_scenario_has(const char *text);   /* (a game command of the scenario starts with the text) */
void hos_scenario_answer(int ok, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
/* bench (runtime/bench.c): the frames to measure, 0 when off; the presents */
int hos_bench_on(void);
void hos_bench_present(int64_t now);
/* the scene's state (runtime/bench.c), watched for a benchmark's ready test and for pacing=settled: the game's file reads
   and its worker threads' messages counted (by thread group), and at each present what is settled; hos_scene_settled: 1
   when everything was at the last present */
int hos_scene_watched(void);
void hos_scene_fs_read(void);
void hos_scene_message(void);
void hos_scene_present(void);
int hos_scene_settled(void);
void hos_bench_recording(int begin);   /* (a command buffer's BeginRecording (1) and EndRecording (0) on this thread) */
#define HOS_TRACE_CALL(name) do { if (hos_trace) hos_log("%s(%#llx, %#llx, %#llx, %#llx) lr %#llx", name, \
    (unsigned long long)c->x[0], (unsigned long long)c->x[1], (unsigned long long)c->x[2], \
    (unsigned long long)c->x[3], (unsigned long long)c->x[30]); } while (0)
void hos_fatal(Ctx *c, const char *fmt, ...);
/* (the same without a context: the guest address it reports, an SVC's or a caller's) */
void hos_fatal_lr(uint64_t lr, const char *fmt, ...) __attribute__((noreturn));
/* (hos_process.c) The crash report, one at a time: hos_crash_begin is 1 for the thread that reports, 0 for a crash
   inside its own report (end at once); a thread that crashes while another reports waits there for the end. Then
   hos_crash_report writes the CRASH: lines (what, at pc when known, the host and guest stacks, the guest registers) */
int hos_crash_begin(void);
void hos_crash_report(const char *what, uintptr_t pc);
void hos_debug_crash(int64_t present);   /* (the debug.crash setting, at each present) */

/* ---- guest memory (hos_mem.c) */
uint64_t hos_sys_alloc(uint64_t size, uint64_t align);     /* zeroed, from the system region, never freed */
uint64_t hos_region_alloc(uint64_t size, uint64_t align);  /* independent OS mapping */
void hos_region_free(uint64_t addr);
void hos_mem_init(uint64_t image_end);
int hos_mem_commit(uint64_t addr, uint64_t size);
void hos_mem_discard(uint64_t addr, uint64_t size);
int hos_heap_resize(uint64_t size);
int hos_mapped_range(const void *p, size_t n);             /* for crash peek and speculative BNTX header probing only */
uint64_t hos_mem_resident(void);
void hos_pages_mapped(uint64_t addr, uint64_t size, int set);   /* AllocateMemoryPages / MapPhysicalMemory's count */
uint64_t hos_mem_used_told(int svc);                       /* the used memory the game is told (mem.real_used) */
int hos_mem_query(uint64_t addr, uint64_t *base, uint64_t *size, uint32_t *state, uint32_t *perm);
int hos_mem_ranges(uint64_t (*out)[3], int cap);   /* {base, size, kind} of the guest memory (hos_mem.c) */
int hos_gpu_mapped_ranges(uint64_t (*out)[2], int cap);   /* {cpu, size} of the pools mapped from Vulkan (nvn_native.c) */
extern uint64_t hos_heap_base, hos_heap_cap, hos_heap_size, hos_heap_used, hos_total_memory, hos_program_size;
extern uint64_t hos_sys_base, hos_sys_size, hos_vamm_base, hos_vamm_size;

/* ---- threads (hos_thread.c) */
typedef struct HosThread HosThread;
HosThread *hos_self(void);
Ctx *hos_ctx(void);
uint64_t hos_thread_guest(HosThread *t);                   /* its nn::os::ThreadType in guest memory */
uint64_t hos_thread_id(HosThread *t);
HosThread *hos_thread_of(uint64_t guest_thread_type);      /* NULL if unknown */
HosThread *hos_thread_create(uint64_t guest_tt, uint64_t entry, uint64_t arg, uint64_t stack, uint64_t stack_size,
                             int priority, int core);
void hos_thread_start(HosThread *t);
void hos_thread_join(HosThread *t);
void hos_thread_destroy(HosThread *t);
void hos_thread_set_name(HosThread *t, const char *name);
void hos_thread_pin(os_thread *h, const char *name);   /* threads.pin: host CPU affinity by thread name */
const char *hos_thread_name(HosThread *t);
void hos_thread_affinity(HosThread *t, int ideal, uint64_t mask);
uint64_t hos_thread_mask(HosThread *t);
int hos_thread_priority(HosThread *t, int set, int value);
int hos_thread_core(HosThread *t);
int hos_cores(void);
void hos_thread_fp_log(long long present);   /* (hos_thread.c) log.fp: FPCR and MXCSR of the presenting thread */
int hos_current_core(uint64_t lr);   /* (hos_thread.c) GetCurrentCoreNumber for the running thread */
int hos_cv_sleep(os_cond *cv, os_mutex *lk, int64_t timeout_ns);   /* os_cond_wait for guest threads: 0 or OS_ETIMEDOUT */
void hos_thread_stack(HosThread *t, uint64_t *addr, uint64_t *size);
uint64_t hos_thread_tlr(HosThread *t);   /* its TPIDRRO_EL0: the thread local region */
#define HOS_TLS_SLOTS 32
Ctx *hos_boot_main_thread(uint64_t stack_size);           /* the calling host thread becomes the guest main thread */
/* the kernel side: Horizon handles and blocking for hos_svc.c's arbitration */
uint32_t hos_thread_handle(HosThread *t);
HosThread *hos_thread_by_handle(uint32_t h);
int hos_thread_prio(HosThread *t);
void hos_thread_wait(HosThread *t, int64_t timeout_ns, int *timed_out);   /* < 0: forever */
void hos_thread_wake(HosThread *t);

/* ---- for host-side devices: guest events (nn_os_sync.c) */
void hos_event_signal(uint64_t guest_event);

/* ---- videos: a video file read as compressed samples or as decoded NV12 frames */
typedef struct MovieReader MovieReader;
MovieReader *movie_reader_open(const char *host_path, int decoded, int *width, int *height, int64_t *duration_us);
/* compressed: the next sample into dst; its size, 0 at the end, -1 on an error or if it does not fit */
int movie_reader_sample(MovieReader *r, void *dst, int cap, int64_t *time_us);
/* decoded: the next frame as NV12 (width x height luma rows of `width` bytes, then the interleaved chroma rows);
   1, or 0 at the end */
int movie_reader_frame(MovieReader *r, uint8_t *dst, int64_t *time_us);
void movie_reader_close(MovieReader *r);
uint32_t movie_reader_codec(MovieReader *r);   /* the stream's FourCC: 'VP90', 'VP80', 'H264', ... */

/* ---- time */
uint64_t hos_ticks(void);
void hos_sleep_ns(int64_t ns);
int64_t hos_now_ns(void);
int64_t hos_spin_ns(void);   /* how long a sync wait spins before it sleeps: threads.spin_us, default 5 us (nn_os_sync.c) */
#include "patch.h"   /* (the patch declarations: PATCH_AT, PATCH_FUNC, HLE, NV, ...) */
#ifdef __cplusplus
}
#endif
#endif
