#include "port/env_param_handle.h"

#include "port/env_hooks.h"

namespace hr::port {

EnvHandle* env_param_handle_acquire(const EnvGlobals& g) {
    EnvHandle* h = g.e8a0_q38;                                      // ldr x8, [x20, #0x38] (0x80495430)
    if (!h) return nullptr;                                         // cbz x8 → 0x80495f10
    if (!h->q150_object) return nullptr;                            // 0x80495448
    if (!hook_env_param_cast(h->q150_object, EnvParamType::E848)) return nullptr;  // 0x8049545c / 0x80495460
    h = g.e8a0_q38;                                                 // reloaded (0x80495464)
    if (!h) return nullptr;
    h->w164 += 1;                                                   // ldadd (0x80495474)
    return h;
}

void env_param_handle_release(EnvHandle* h, const EnvGlobals& g) {
    for (;;) {
        uint32_t c = h->w164;                                       // 0x80495eec
        if (c - 1 == 0) {                                           // subs; b.eq 0x80496ff4
            EnvReleaseQueue* q = g.a0448;
            if (hook_release_filter(q->q18, h)) {                   // tbz w0, #0
                h->q38[h->w40 - 1] = 0;                             // sturb wzr, [x8, #-1] (0x80497024)
                uint64_t seed = hook_handle_hash_seed(h->q150_object);
                uint64_t hash = hook_murmur64a_cstr(h->q38, seed);
                if (hash != 0) {                                    // cbz x0
                    for (;;) {
                        int32_t head = q->w70;                      // 0x8049704c
                        if ((int32_t)((uint32_t)head - (uint32_t)q->w74) >= q->w60) break;  // sub; b.ge (signed): full
                        // CAS head → head + 1 (single-threaded: succeeds)
                        q->w70 = head + 1;
                        q->q68[(uint32_t)(q->w60 - 1) & (uint32_t)head] = hash;  // dmb; str x0, [x8, w9, uxtw #3]
                        break;
                    }
                }
            }
            if (h->w164 == 1) { h->w164 = 0; return; }              // cas w9(1), wzr; cmp w9, #1
            continue;
        }
        h->w164 = c - 1;                                            // cas (single-threaded: succeeds)
        return;
    }
}

}  // namespace hr::port
