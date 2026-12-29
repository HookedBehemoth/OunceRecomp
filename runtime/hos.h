/* Horizon OS layer (HLE of the Nintendo SDK at the nn:: boundary) for a64-kit games.

   An import or SDK function the game calls is a guest function `imp_<mangled name>` (HLE(...), runtime/patch.h; the form:
   libs/include/guest/hos_guest.h): arguments in x0..x7, the result returned. A symbol with such a definition is hooked both where the game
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

/* rt/a64_rt.c: code pointers are host function pointers (docs/lifter-output.md, "Indirect calls and jumps"); a64_guest_of
   the guest address of one (the functions code pointers name), for logs */
#ifdef __cplusplus
extern "C" {
#endif
uint64_t a64_guest_of(uint64_t v);

#define CODE_PTR(f) ((uint64_t)(uintptr_t)(f))   /* (a lifted function, f_<address>, as the game sees it) */
/* At rows and replaced functions (PATCH_AT, runtime/patch.h; libs' GUEST_REPLACE): host functions of plain values; a 16-byte vector
   register ("qN") is a hos_q. They call guest code through the typed
   calls (GUEST_FN, GUEST_FN_PTR, runtime/patch.h) */
typedef uint64_t hos_q __attribute__((vector_size(16)));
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

/* ---- logging: trace logs every HLE call that uses HOS_TRACE_CALL (in its body, where the registers are) */
extern int hos_trace;
long long hos_vi_present_number(void);   /* (ounce_Presents.cpp) */
/* the player, as the game's patches tell at each update of him (libs/src/ounce/ounce_Player.h). The present of the shots'
   anchor; -1: not yet */
void hos_player_update(int loading, int event_playing);
long long hos_shots_anchor(void);
/* a scenario's commands of the game's (libs/src/ounce/ounce_Scenario.h): the patches take one (1 and its text) where they can run it, and
   answer it once, ok or not, with what happened. */
int hos_scenario_take(char *out, size_t cap);
void hos_scenario_answer(int ok, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#define HOS_TRACE_CALL(name) do { if (hos_trace) hos_log("%s(%#llx, %#llx, %#llx, %#llx) lr %#llx", name, \
    (unsigned long long)x0, (unsigned long long)x1, (unsigned long long)x2, (unsigned long long)x3, \
    (unsigned long long)lr); } while (0)
/* (with the lr and sp of the guest's last call of the host; hos_fatal_lr: the address it is given, an SVC's or a caller's) */
void hos_fatal(const char *fmt, ...) __attribute__((noreturn));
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

#include "patch.h"   /* (the patch declarations: PATCH_AT, HLE, NV, ...) */
#ifdef __cplusplus
}
#endif
#endif
