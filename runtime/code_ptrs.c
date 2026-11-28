/* Code and static-data relocation at boot:
   - a64_code_slots (gen/a64_code_slots.ll): relocated slots holding a function entry -> host function pointer.
   - a64_data_slots (gen/a64_data_slots.ll): relocated slots holding a static image address -> shifted into hos_image_mem.
   The lifted BLR and BR call these pointers as they are (no guest-address path behind them). */
#include "hos.h"

extern const uint32_t a64_code_slot_count, a64_code_slot[], a64_code_slot_fn[];   /* gen/a64_code_slots.ll */
extern const uint32_t a64_data_slot_count, a64_data_slot[];                       /* gen/a64_data_slots.ll */
extern const uint32_t a64_code_fn_count, a64_code_fn_addr[];                      /* gen/a64_table.ll: the functions */
extern const A64Fn a64_code_fn_ptr[];                                             /* a code pointer can name */

/* After image.bin is loaded into hos_image_mem: patch every relocated code slot with its host function pointer,
   and pre-build the reverse map a64_guest_of uses. */
void hos_code_ptrs_init(void) {
    for (uint32_t i = 0; i < a64_code_slot_count; i++) {
        uint64_t *slot = (uint64_t *)(hos_image_mem + (a64_code_slot[i] - hos_image_base));
        const uint32_t k = a64_code_slot_fn[i];
        if (k >= a64_code_fn_count || *slot != a64_code_fn_addr[k])
            hos_fatal(NULL, "code pointers: the slot at %#x holds %#llx, the lift's relocation %#x: image and lift differ",
                      a64_code_slot[i], (unsigned long long)*slot, k < a64_code_fn_count ? a64_code_fn_addr[k] : 0);
        *slot = (uint64_t)(uintptr_t)a64_code_fn_ptr[k];
    }
    hos_log("boot: code pointers: %u relocated slots hold host function pointers", a64_code_slot_count);
    (void)a64_guest_of(1ull << 40);
}

/* Shift every non-code static-image relocation slot from [hos_image_base, hos_image_end] into hos_image_mem. */
void hos_data_ptrs_init(void) {
    const int64_t delta = (int64_t)((uintptr_t)hos_image_mem - hos_image_base);
    for (uint32_t i = 0; i < a64_data_slot_count; i++) {
        uint64_t *slot = (uint64_t *)(hos_image_mem + (a64_data_slot[i] - hos_image_base));
        const uint64_t v = *slot;
        if (v < hos_image_base || v > hos_image_end)
            hos_fatal(NULL, "data pointers: slot at %#x holds %#llx, outside image [%#llx, %#llx]",
                      a64_data_slot[i], (unsigned long long)v, (unsigned long long)hos_image_base,
                      (unsigned long long)hos_image_end);
        *slot = (uint64_t)((int64_t)v + delta);
    }
    hos_log("boot: data pointers: %u relocated slots shifted into hos_image_mem (%p)", a64_data_slot_count,
            (void *)hos_image_mem);
}

/* A host code pointer as its function's relocated address inside hos_image_mem. Its one user is the capture's
   translation in games/oot/patches/model_mirror.c, kept until the capture's readability pass; the game's own compare
   of a code pointer with module bounds (__nnmusl_init_dso) is answered by a row (games/oot/patches/hooks.c) */
static volatile uint64_t guest_values;
uint64_t hos_code_ptr_as_guest(uint64_t v) {
    const uint64_t n = __atomic_add_fetch(&guest_values, 1, __ATOMIC_RELAXED);
    const uint64_t g = a64_guest_of(v);
    const uint64_t r = (g >= hos_image_base && g <= hos_image_end) ? hos_img_addr(g) : g;
    if (n <= 4) hos_log("code pointers: a guest check reads %#llx as %#llx (orig %#llx, row %llu)",
                        (unsigned long long)v, (unsigned long long)r, (unsigned long long)g, (unsigned long long)n);
    return r;
}
