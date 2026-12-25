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
long long hos_vi_present_number(void);   /* (ounce_Presents.cpp) */
int hos_log_switch(setting_id id);   /* (a debug log: on, or debug.logall) */
/* (libs/src/ounce/ounce_GuestExpression.cpp) $<name> in debug.guestlog's and debug.watch's expressions */
void hos_guest_root_set(const char *name, uint64_t value);
/* the player, as the game's patches tell at each update of him (libs/src/ounce/ounce_Player.h). The presents of the first update in
   play and of the shots' anchor; -1: not yet */
void hos_player_update(int loading, int event_playing);
long long hos_first_in_play(void);
long long hos_shots_anchor(void);
/* a scenario's commands of the game's (libs/src/ounce/ounce_Scenario.h): the patches take one (1 and its text) where they can run it, and
   answer it once, ok or not, with what happened. hos_scenario_has: one of the scenario's starts with the text */
int hos_scenario_take(char *out, size_t cap);
int hos_scenario_has(const char *text);
void hos_scenario_answer(int ok, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
/* a benchmark's frames to measure (libs/src/ounce/ounce_Bench.h), 0 when off */
int hos_bench_on(void);
#define HOS_TRACE_CALL(name) do { if (hos_trace) hos_log("%s(%#llx, %#llx, %#llx, %#llx) lr %#llx", name, \
    (unsigned long long)c->x[0], (unsigned long long)c->x[1], (unsigned long long)c->x[2], \
    (unsigned long long)c->x[3], (unsigned long long)c->x[30]); } while (0)
void hos_fatal(Ctx *c, const char *fmt, ...) __attribute__((noreturn));
/* (the same without a context: the guest address it reports, an SVC's or a caller's) */
void hos_fatal_lr(uint64_t lr, const char *fmt, ...) __attribute__((noreturn));
void hos_debug_crash(int64_t present);   /* (the debug.crash setting, at each present: ounce_DebugCrash.cpp) */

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

#include "patch.h"   /* (the patch declarations: PATCH_AT, PATCH_FUNC, HLE, NV, ...) */
#ifdef __cplusplus
}
#endif
#endif
