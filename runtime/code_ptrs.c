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
