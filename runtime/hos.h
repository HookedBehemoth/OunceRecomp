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
#include "guest/hos_guest.h"   /* (the guest's memory, threads and time) */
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

/* Null/wraparound guard only — no software guest-window range validation; bad pointers fault via the OS MMU. */
static inline void *hos_guest_range(uint64_t a, uint64_t n) {
    return a >= 0x10000ULL && n <= UINT64_MAX - a ? GP(a) : (void *)0;
}

/* ---- logging: trace logs every HLE call that uses HOS_TRACE_CALL */
extern int hos_trace;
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
/* (libs/src/ounce/ounce_HostStart.cpp) main's first call: host's log, crash report and errors get what they ask of the
   runtime: the guest's part of a crash report, the counts of NVN's procs */
void hos_host_start(void);
void hos_stats_start(void);   /* (stats_after: a thread that logs what the game is doing at that time) */
void hos_debug_crash(int64_t present);   /* (the debug.crash setting, at each present: ounce_DebugCrash.cpp) */

int hos_gpu_mapped_ranges(uint64_t (*out)[2], int cap);   /* {cpu, size} of the pools mapped from Vulkan (nvn_native.c) */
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

int64_t hos_spin_ns(void);   /* how long a sync wait spins before it sleeps: threads.spin_us, default 5 us (nn_os_sync.c) */
#include "patch.h"   /* (the patch declarations: PATCH_AT, PATCH_FUNC, HLE, NV, ...) */
#ifdef __cplusplus
}
#endif
#endif
