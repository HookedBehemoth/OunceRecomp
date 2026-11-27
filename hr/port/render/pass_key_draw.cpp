// pass_key_draw 0x8028a2a0 (render/pass_key_draw.h). Each rule ends with the instruction it reproduces.
#include "port/render/pass_key_draw.h"

#include <cstring>

namespace hr::port::render {

namespace {

struct Mem {
    GuestMemory& g;
    uint8_t* p(uint64_t a, size_t n) const {
        uint8_t* q = g.at(a, n);
        if (!q) __builtin_trap();   // (an address the inputs do not cover)
        return q;
    }
    template <class T> T r(uint64_t a) const { T v; std::memcpy(&v, p(a, sizeof v), sizeof v); return v; }
    template <class T> void w(uint64_t a, T v) const { std::memcpy(p(a, sizeof v), &v, sizeof v); }
    uint64_t q(uint64_t a) const { return r<uint64_t>(a); }
    uint32_t w32(uint64_t a) const { return r<uint32_t>(a); }
};

/// crc32x w, w, x (CRC-32, the polynomial 0x04c11db7 reflected) of one doubleword
uint32_t crc32x(uint32_t crc, uint64_t data) {
    for (int k = 0; k < 64; k++) crc = (crc >> 1) ^ (0xedb88320u & (0u - ((crc ^ (uint32_t)(data >> k)) & 1)));
    return crc;
}

}  // namespace

void pass_key_draw(GuestMemory& gm, uint64_t o, uint64_t holder, uint64_t k, KeyDrawHooks& h) {
    const Mem m{gm};
    const uint64_t q = m.q(k + 0xc0);                                     // ldr x25, [x2, #0xc0]
    const uint64_t out = m.q(k + 0xd0);                                   // ldr x6, [x2, #0xd0]
    const uint64_t unk_5e8 = m.q(o + 0x5e8);                              // ldr x7, [x0, #0x5e8]
    const uint32_t present = m.w32(q + 0x14) & m.w32(k);                  // ldr w10, [x25, #0x14]; and w8, w10, w8
    if (!(m.r<int32_t>(q + 0x2c) >= 1 && present != 0)) return;           // cmp w9, #1; ccmp w8, #0, #4, ge; b.eq
    if (m.r<uint16_t>(o + 0xc) & 1) return;                               // ldrh w8, [x0, #0xc]; tbnz w8, #0
    uint64_t found = 0;
    const int32_t nrec = m.r<int32_t>(q + 0x40);                          // ldr w26, [x25, #0x40]; cmp w26, #1; b.lt
    if (nrec >= 1) {
        uint32_t crc = 0xffffffffu;                                       // mov w8, #-1
        for (int i = 0; i < 14; i++) crc = crc32x(crc, m.q(k + 8ull * i));   // ldp; crc32x x 14 (0x8028a310..0x8028a374)
        const uint64_t limit = m.w32(q + 0x30);                           // ldr w19, [x25, #0x30]
        const uint64_t recs = m.q(q + 0x38);                              // ldr x21, [x25, #0x38]
        for (uint64_t j = 0; j != (uint64_t)(uint32_t)nrec; j++) {        // add x27, #1; cmp x26, x27; b.ne
            const uint64_t r = recs + (j < limit ? j : 0) * 0xe0;         // cmp x27, x19; csel lo; madd x0, x8, x24 (0xe0), x21
            if ((m.w32(r + 0xc0) ^ crc) != 0xffffffffu) continue;         // eor w8, w8, w28; cmn w8, #1; b.eq
            if (std::memcmp(m.p(r, 0x70), m.p(k, 0x70), 0x70) != 0) continue;   // bl libc_memcmp; cbnz w0
            found = r;
            break;
        }
    }
    if (found) {
        // 0x8028a3c4..0x8028a548 (x20 = r; x22 = holder, 0x8028a3c8)
        if (m.r<int32_t>(found + 0xc8) < 1) return;                       // ldr w8, [x20, #0xc8]; cmp w8, #1; b.lt
        const uint64_t jobs = m.q(found + 0xd0);                          // ldr x1, [x20, #0xd0]
        if (m.r<int32_t>(found + 0xc8) >= 2) {                            // cmp w8, #2; b.lt
            // 0x8028a3e4..0x8028a49c: a cocktail sort by the order +0x68 (signed)
            auto job = [&](uint64_t i) { return m.q(jobs + 8 * i); };
            auto order = [&](uint64_t j) { return m.r<int32_t>(j + 0x68); };
            uint32_t lo = 0;                                              // mov w9, wzr
            uint32_t hi = (uint32_t)(m.r<int32_t>(found + 0xc8) - 1);     // sub w10, w8, #1
            while ((int32_t)lo < (int32_t)hi) {                           // cmp w9, w10; b.ge
                uint64_t carried = job(lo);                               // ldr x12, [x1, w9, uxtw #3]
                uint32_t position = lo, last = lo;                        // mov w15, w9; mov w10, w9
                for (uint64_t n = (uint64_t)hi - lo, p = (uint64_t)lo + 1; n != 0; n--, p++) {   // sub x14, x10, w9, uxtw
                    const uint64_t next = job(p);                         // ldr x16, [x13]
                    if (order(carried) > order(next)) {                   // cmp w17, w18; b.gt
                        m.w<uint64_t>(jobs + 8 * (p - 1), next), m.w<uint64_t>(jobs + 8 * p, carried);   // stp x16, x12, [x13, #-8]
                        last = position;                                  // mov w10, w15
                    } else {
                        carried = next;                                   // mov x12, x16
                    }
                    position++;                                           // add w15, w15, #1
                }
                if ((int32_t)last <= (int32_t)lo) break;                  // cmp w10, w9; b.le
                const uint32_t lo_start = lo;                             // (x11 = w9 before)
                lo = last;                                                // mov w9, w10
                for (int64_t i = (int64_t)last; i > (int64_t)lo_start; i--) {   // sub x12, #1; cmp x12, x11; b.gt
                    const uint64_t left = job((uint64_t)i - 1), right = job((uint64_t)i);   // ldp x15, x14, [x13, #-8]
                    if (order(right) < order(left)) {                     // cmp w16, w17; b.lt
                        m.w<uint64_t>(jobs + 8 * ((uint64_t)i - 1), right), m.w<uint64_t>(jobs + 8 * (uint64_t)i, left);
                        lo = (uint32_t)i;                                 // mov w9, w12
                    }
                }
                if (lo == last) break;                                    // cmp w9, w10; b.ne
                hi = last;
            }
        }
        const int32_t n = m.r<int32_t>(found + 0xc8);                     // ldr w8, [x20, #0xc8]; cbz
        if (n != 0) {
            const uint64_t list = m.q(found + 0xd0);                      // ldr x1, [x20, #0xd0] (0x8028a4a0)
            if (n > 0xff) __builtin_trap();                               // (not modelled: the stack copy overruns)
            uint64_t copy[0xff], handles[0xff];
            std::memcpy(copy, m.p(list, 8ull * (uint32_t)n), 8ull * (uint32_t)n);   // bl libc_memcpy (sp+0x18, x1, (n - 1) * 8 + 8)
            int32_t c = 0;
            for (int32_t i = 0; i < n; i++)                               // ldr x11, [x9], #8; ldrb w12, [x11, #0x58]; tbz #0
                if (m.r<uint8_t>(copy[i] + 0x58) & 1) handles[c++] = m.q(copy[i] + 0x50);   // ldr x11, [x11, #0x50]; str
            if (c > 0) {                                                  // cmp w1, #0; b.le
                const uint64_t cmd = m.q(holder + 0xd8);                  // ldr x0, [x22, #0xd8]
                m.w<uint8_t>(cmd + 0x10, 1);                              // strb w8 (1), [x0, #0x10]
                h.call_commands(cmd, c, handles);                         // blr nvnCommandBufferCallCommands (or 0x8028a668..)
            }
        }
        if (out) m.w<uint32_t>(out, m.w32(found + 0xd8));                 // ldr x9, [sp, #8]; cbz; ldr w8, [x20, #0xd8]; str
        return;
    }
    // 0x8028a54c..0x8028a664: the inline path between the observer's events
    auto event = [&](int32_t kind) {
        const uint64_t obs = o + 0x568;
        const uint64_t enabled = m.q(m.q(obs) + 0x10);                    // ldr x8, [x22, #0x568]; ldr x8, [x8, #0x10]
        if (enabled == kObserverNoEvents) return;                         // cmp x8, x20 (&f_835c3bb0); b.ne
        if (!(h.observer_enabled(enabled, obs) & 1)) return;              // blr x8; tbz w0, #0
        KeyDrawEvent e;
        e.holder = holder, e.kind = kind, e.pass_kind = m.r<int32_t>(k + 0x34);   // str x9 / w9 / w8, [sp, #0x810 / 0x818 / 0x81c]
        e.owner = o, e.owner_2 = o;                                       // str x22, [sp, #0x830]; str x22, [sp, #0x838]
        h.observer_notify(m.q(m.q(obs)), obs, e);                         // ldr x8, [x22, #0x568]; ldr x8, [x8]; blr x8
    };
    event(0);                                                             // (0x8028a5c0..0x8028a61c)
    h.draw_inline(q, holder, k, o, 0xffffffff00000000ull, out, unk_5e8);  // mov x8, #-0x100000000; str [sp, #0x810]; bl pass_draw_inline
    event(4);                                                             // mov w9, #4 (0x8028a620..0x8028a664)
}

}  // namespace hr::port::render
