/* Game patch, direct mode only: hooks for f_80681320's two inline callers, forwarding into
   libs/src/ounce/ounce_Passes.cpp. */
#include "patches.h"
#include "ounce/ounce_Passes.h"

/* f_806688c0 before its call (0x80668d80): x6 = [sp + 0x18] the key + 0xc0, x1 = [sp + 0x10] the list's draw context */
PATCH_AT(0x80668d7c, word(0xf90483e8), after, none, passes_inline_job, as(x6, key_c0), as(x1, drawctx)) {   /* str x8, [sp, #0x900] */
    ounce_passes_inline_job(key_c0 - 0xc0, drawctx);
}
/* f_8028a2a0 before its call (0x8028a588): x2 a copy of the key, x1 the draw context */
PATCH_AT(0x8028a584, word(0xaa1303e1), after, none, passes_inline_key, as(x2, key_copy), as(x1, drawctx)) {   /* mov x1, x19 */
    ounce_passes_inline_key(key_copy, drawctx);
}
