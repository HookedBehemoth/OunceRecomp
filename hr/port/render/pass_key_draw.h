// pass_key_draw 0x8028a2a0 (owner, holder, key): draws a pass by its key, the call shared by about 40 passes (the env
// cube faces' keys, the depth probes, the fog depths, skin shading). Whole function, on guest memory (GuestMemory,
// render/env_cube_capture.h): every read and write at its guest address.
//
// The key K (0xe0 bytes, shadow::PassCallKey's layout): +0x00..+0x6f the bytes matched, +0x34 the pass kind, +0xc0 the
// queue Q, +0xd0 the out word's address (0: none). Q: +0x14 the present mask, +0x2c the record count, +0x30 the key
// record limit, +0x38 the key records (0xe0 each: +0x00 the key bytes, +0xc0 ~crc32, +0xc8 the job count, +0xd0 the
// jobs, +0xd8 the out value), +0x40 the key record count. A job: +0x50 its command list, +0x58 bit 0 recorded, +0x68
// its order (render_job_record 0x800851c0 stores the job's range start there). The owner O: +0x0c bit 0 no jobs,
// +0x568 the observer, +0x5e8 passed on.
//
// Order (C, the listing; `re fn` hides some instructions, the cited ones are from `re asm`):
//   nothing unless w[Q+0x2c] >= 1 and w[Q+0x14] & w[K] != 0, and h[O+0xc] bit 0 clear;
//   with w[Q+0x40] >= 1: crc32x (CRC-32) of K's 14 doublewords from ~0; the first record r (index j below w[Q+0x30],
//     else 0) with w[r+0xc0] ^ crc == ~0 and memcmp(r, K, 0x70) == 0;
//   found: w[r+0xc8] < 1: nothing; the jobs [r+0xd0] sorted by order (a cocktail sort in place, signed compares, as
//     pass_job_caller's); the recorded ones' command lists in that order: b[[holder+0xd8]+0x10] = 1 and one call; then
//     the out word, when K+0xd0 is set, = w[r+0xd8];
//   not found (or no records): the observer's begin event (kind 0) when [[O+0x568]+0x10] is not f_835c3bb0 and returns
//     bit 0, pass_draw_inline (Q, holder, K, O, &(-1 << 32), 0, out, [O+0x5e8]), then the end event (kind 4) the same way.
// Not modelled: more than 255 jobs (the code's stack copy would overrun into its handle array).
#pragma once

#include <cstdint>

#include "port/render/env_cube_capture.h"

namespace hr::port::render {

/// The observer event (sp+0x810, 0x30 bytes): the holder, the kind (0 begin, 4 end), the pass kind w[K+0x34], 0, 0,
/// the owner twice
struct KeyDrawEvent {
    uint64_t holder = 0;
    int32_t kind = 0, pass_kind = 0;
    uint64_t zero_10 = 0, zero_18 = 0;
    uint64_t owner = 0, owner_2 = 0;
};

struct KeyDrawHooks {
    /// [[O+0x568]+0x10](O+0x568): bit 0 set: notify
    virtual uint32_t observer_enabled(uint64_t function, uint64_t observer) = 0;
    /// [[O+0x568]](O+0x568, &event)
    virtual void observer_notify(uint64_t function, uint64_t observer, const KeyDrawEvent& event) = 0;
    /// nvnCommandBufferCallCommands (cmd, count, handles), or its inline copy 0x8028a668.. when w[[g_84ca2dd8]] != 0
    virtual void call_commands(uint64_t cmd, int32_t count, const uint64_t* handles) = 0;
    /// pass_draw_inline 0x80681320 (Q, holder, K, O, &range (range -1 << 32), 0, out, [O+0x5e8])
    virtual void draw_inline(uint64_t queue, uint64_t holder, uint64_t key, uint64_t owner, uint64_t range, uint64_t out,
                             uint64_t unk_5e8) = 0;

protected:
    ~KeyDrawHooks() = default;
};

/// f_835c3bb0: the observer's default enabled slot (not called; no events)
constexpr uint64_t kObserverNoEvents = 0x835c3bb0;

/// pass_key_draw 0x8028a2a0 (O, holder, K)
void pass_key_draw(GuestMemory& m, uint64_t owner, uint64_t holder, uint64_t key, KeyDrawHooks& h);

}  // namespace hr::port::render
