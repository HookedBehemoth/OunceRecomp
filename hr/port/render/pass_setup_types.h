// UNVERIFIED (line verification pending; tested by emulation: hr/port/tests/pass_setup)
// The field models the pass setup reads (render/pass_setup.h: render_pass_desc_init 0x80554440, its key builders and
// f_80553cd0 0x80553cd0). Each struct mirrors the fields these functions read or write of one engine object; a
// field's engine offset is in its trailing comment. The view element is shadow::ViewElement, the pass key
// shadow::CascadePassKey (the engine's 0xc0 layout), the shadow module shadow::ShadowModule, the queue sets and the
// job list render::QueueLayer (render/draw_queue_types.h).
// Owners: all "game logic" (from a capture) unless a comment says "written": the pipeline's settings and the pass
// configuration are set up by the engine's options and the frame's view setup, not here.
#pragma once

#include <cstdint>

#include "port/render/draw_queue_types.h"
#include "port/shadow/types.h"

namespace hr::port::render {

/// A claim counter pair of [L+0x3c48] (8 bytes; the element loop's ClaimCounter, render/job_scheduler.h, is the
/// same memory)
struct ClaimSlot {
    uint32_t phase = 0;                    // +0: job_phase_per_list's index (ldadd w, 1)
    uint32_t element_loop = 0;             // +4: job_scheduler's element loop
};

/// An object of a target block's channel table: one byte read
struct ChannelObject {
    uint8_t unk_c0 = 0;                    // +0xc0: the key's byte (case 0x20)
};

/// The target format [entry+0x5338] (f_805559f0's x0): the channels a key's bytes +0xb0..+0xb9 take
struct TargetFormat {
    uint32_t flags_510 = 0;                // +0x510: bits 0..4: channels 0..4 are written (f_805559f0)
    uint32_t flags_aa8 = 0;                // +0xaa8: with flags_510, & 0x1f != 0: passes 7..9 and case 6's channels
    uint32_t value_b40 = 0;                // +0xb40: channel 0's byte
    int8_t slot_c60 = 0;                   // +0xc60: channel 0's slot in the 10 bytes (signed)
    uint32_t value_c68 = 0;                // +0xc68
    int8_t slot_d88 = 0;                   // +0xd88
    uint32_t value_d90 = 0;                // +0xd90
    int8_t slot_eb0 = 0;                   // +0xeb0
    int8_t slot_fd8 = 0;                   // +0xfd8: channel 3 (its byte: PassConfig::unk_20)
    uint32_t value_fe0 = 0;                // +0xfe0
    int8_t slot_1100 = 0;                  // +0x1100
    uint64_t unk_15a8 = 0;                 // +0x15a8: the key's +0x20 (cases 7, 8)
    uint32_t unk_15b0 = 0;                 // +0x15b0: the key's +0x28 (cases 7, 8)
    uint64_t unk_15b4 = 0;                 // +0x15b4: the key's +0x20 (cases 9, 13)
    uint32_t unk_15bc = 0;                 // +0x15bc: the key's +0x28 (cases 9, 13)
};

/// A view's pass configuration (0x53d8 bytes, PassConfig::entries): the rectangles the keys copy. The 16-byte
/// scissor / viewport blocks and the 12-byte depth blocks are copied as words (float bits), unread.
struct PassConfigEntry {
    uint32_t flags = 0;                    // +0x0000: bit 1: case 0x20 takes the +0x3a00 block (with its gate)
    uint8_t flags_6 = 0;                   // +0x0006: bit 1: pass 0x1e, bit 2: pass 0x1f (written by f_8027d960)
    uint32_t unk_1c8 = 0;                  // +0x01c8: bit 4 written by job_phase_per_list's case 4
    uint32_t viewport_20[4] = {};          // +0x0020
    uint32_t depth_30[3] = {};             // +0x0030
    uint32_t scissor_50[4] = {};           // +0x0050
    const ChannelObject* channels_60[9] = {};   // +0x0060: + 8 j
    uint32_t scissor[4] = {};              // +0x3a10 (also read as floats: case 15..18's size)
    const ChannelObject* channels[9] = {}; // +0x3a20: + 8 j
    uint32_t viewport[4] = {};             // +0x3e80
    uint32_t depth[3] = {};                // +0x3e90
    uint32_t scissor_b[4] = {};            // +0x3eb0
    uint32_t viewport_b[4] = {};           // +0x4320
    uint32_t depth_b[3] = {};              // +0x4330
    uint32_t scissor_c[4] = {};            // +0x4350
    uint32_t viewport_c[4] = {};           // +0x47c0
    uint32_t depth_c[3] = {};              // +0x47d0
    const TargetFormat* format = nullptr;  // +0x5338
};

/// The pass configuration [L+0x1b70] (f_8360e020's G+0x18)
struct PassConfig {
    uint32_t entry_count = 0;              // +0x08: a view slot at or past it uses entry 0
    PassConfigEntry* entries = nullptr;    // +0x10
    uint32_t flags = 0;                    // +0x18: bit 2: pass 0x1e; bits 2, 3: pass 0x1f; bit 12 (byte +0x19 bit 4):
                                           // f_8360e020's result; bit 13: case 0x15's pass flags
    uint32_t unk_20 = 0;                   // +0x20: a key's byte +0xb0 (channel 3)
    uint32_t unk_24 = 0;                   // +0x24: a key's byte +0xb8
    uint32_t unk_30 = 0;                   // +0x30
    uint32_t unk_3c = 0;                   // +0x3c
    uint32_t unk_44 = 0;                   // +0x44
};

/// The render settings [L+0x168]: option bytes (1: on)
struct RenderSettings {
    uint8_t unk_5a0 = 0;                   // +0x5a0: bit 0: no pass 6
    uint8_t unk_720 = 0;                   // +0x720: passes 0x15, 0x14
    uint8_t unk_760 = 0;                   // +0x760: pass 0x13
    uint8_t unk_780 = 0;                   // +0x780: pass 0x17
    uint8_t unk_7c0 = 0;                   // +0x7c0: passes 0x18, 0x19
    uint8_t unk_7e0 = 0;                   // +0x7e0: passes 0xa, 0xd, 0x16, 0x1a
    uint8_t unk_800 = 0;                   // +0x800: passes 0x1b..0x1d
    uint8_t unk_680 = 0;                   // +0x680: job_phase_per_list case 6 (1: on)
    uint8_t unk_1588 = 0;                  // +0x1588: != 0: cases 0x18, 0x19 take the +0x3eb0 block
};

/// The deferred settings [L+0x1b60] (f_8360e020's G+8): option bytes (1: on)
struct DeferredSettings {
    uint8_t unk_580 = 0;                   // +0x580: passes 5, 6 (with the view's 54dc bit 4)
    uint8_t unk_5c0 = 0;                   // +0x5c0: case 5's pass flags bit 30 (with 54dc bit 6)
    uint8_t unk_6e0 = 0;                   // +0x6e0: passes 0xa..0xc, 0xe (with L+0x2ee8)
    uint8_t unk_700 = 0;                   // +0x700: case 7's pass flags bit 30 (with 54dc bit 6)
    uint8_t unk_740 = 0;                   // +0x740: passes 0x21, 0x22 (with L+0x2ed0)
    uint8_t unk_9a0 = 0;                   // +0x9a0: case 0x20's gate
    uint8_t unk_9c0 = 0;                   // +0x9c0: case 0x20's gate
    uint8_t unk_1188 = 0;                  // +0x1188: bit 0: case 5 is "Model(ZPrePass/Selectable)"
};

/// The object [L+0x2f08]: option bytes (1: on)
struct ProbeSettings {
    uint8_t unk_540 = 0;                   // +0x540: the probe set's job cut
    uint8_t unk_560 = 0;                   // +0x560: passes 0xf, 0x11
    uint8_t unk_480 = 0;                   // +0x480: job_phase_per_list case 8's [L+0x3108] call (1: on)
    uint8_t unk_5e0 = 0;                   // +0x5e0: job_phase_per_list case 3's [L+0x3100] call (1: on)
};

/// The object [L+0x2050] (case 0x20's gate)
struct ToneGate {
    uint8_t on = 0;                        // +0x0: 1
    uint32_t view_mask = 0;                // +0x4: bit view slot
};

/// A record of [L+0x2ed8] (0xec8 bytes)
struct ShadingRecord {
    uint8_t bytes_02[10] = {};             // +0x02..+0x0b: the key's +0xb0..+0xb9 (cases 0xb, 0xc)
    uint32_t unk_294 = 0;                  // +0x294: the key's +0x20 (with bit 32 set)
};

/// The object [L+0x2ed8]
struct ShadingSet {
    uint8_t flags_8 = 0;                   // +0x08: bit 1: passes 0xa..0xc (f_836c2ce0)
    uint32_t record_count = 0;             // +0x10: a view slot at or past it uses record 0
    const ShadingRecord* records = nullptr;   // +0x18
};

/// The object [L+0x30f8] (cases 0xf..0x12)
struct ReflectionTarget {
    int32_t format_index = 0;              // +0x2e8: the format table's index (g_83e400e0, ldrsw)
    uint32_t scale_x = 0;                  // +0x330: float bits: the scissor's width scale
    uint32_t scale_y = 0;                  // +0x334
};

/// An entry of the probe set (0x1c0 bytes, ProbeSet::entries)
struct ProbeEntry {
    uint64_t unk_160 = 0;                  // +0x160: != 0: the entry is listed
    int8_t first = 0;                      // +0x1b8: listed when <= 5
    int8_t last = 0;                       // +0x1b9: its listed indices first..min(last, 6) - 1
};

/// The probe set X = [L+0x30f0]: a list of indices, then two queues' records cut into job entries
struct ProbeSet {
    ViewQueue queues[2];                   // +0x48 + 0x100 (i & 1)
    uint32_t key_limit = 0;                // +0x248: a pass index at or past it uses key 0
    const shadow::CascadePassKey* keys = nullptr;   // +0x250 (0xc0 each)
    const void* pass = nullptr;            // &X+0x258: the job entries' pass object (its identity only)
    int32_t entry_count = 0;               // +0xee8 (ldrsw; a negative count is not modelled)
    const ProbeEntry* entries = nullptr;   // +0xef0
    uint32_t list_limit = 0;               // +0xf00: an index at or past it writes slot 0
    int32_t* list = nullptr;               // +0xf08: written
    int32_t list_count = 0;                // +0xf10: written (zeroed, then counted)
    int32_t block_count = 0;               // +0x12a8 (ldrsw): job_phase_per_list case 8's blocks (a negative count
                                           // is not modelled)
    uint64_t blocks = 0;                   // +0x12b0: the blocks (0x600 each; handles, passed to the hook)
};

/// The object [L+0x1aa0] (job_phase_per_list case 1's gate)
struct ItemSetSettings {
    uint8_t unk_900 = 0;                   // +0x900: 1: on
};

/// The object [L+0x1af0] (job_phase_per_list case 1)
struct ViewItemSet {
    uint32_t unk_2468 = 0;                 // +0x2468: != 0: on
    uint32_t unk_246c = 0;                 // +0x246c: 2 or above 3: on
    int32_t item_count = 0;                // +0xbd8 (ldrsw; a negative count is not modelled)
    const uint64_t* items = nullptr;       // +0xbe0: the items (handles, passed to the hook)
};

/// The pipeline L (render_pass_desc_init's x0): the fields the pass setup reads. The queue sets (+0x3278, +0x3280)
/// and the job list (+0x3b15.., +0x3c08..) are the layer's (the same object).
struct PassPipeline {
    QueueLayer* layer = nullptr;           // L itself: views (+0x3278 / +0x3280) and jobs (written)
    uint8_t pass_enable[shadow::kPassEntries] = {};   // +0x140 + i: bit 0 register, bit 1 make jobs
    const RenderSettings* settings = nullptr;         // +0x168
    shadow::ShadowModule* shadow = nullptr;           // +0xae0 (embedded; its settings [L+0xae8] = shadow->settings)
    const DeferredSettings* deferred = nullptr;       // +0x1b60
    const PassConfig* config = nullptr;               // +0x1b70
    const ToneGate* tone_gate = nullptr;              // +0x2050
    uint8_t unk_27c0 = 0;                  // +0x27c0: case 0x20's gate (1)
    uint32_t unk_29f8 = 0;                 // +0x29f8: float bits; > 0: case 0x20's gate
    uint64_t unk_2ed0 = 0;                 // +0x2ed0: != 0: passes 0x21, 0x22
    const ShadingSet* shading = nullptr;   // +0x2ed8
    uint8_t unk_2ee1 = 0;                  // +0x2ee1 (G+0x1389): bit 3: case 0x20's gate; bit 2: f_8360e020 is 1
    int32_t unk_2ee8 = 0;                  // +0x2ee8: >= 1: passes 0xa..0xc, 0xe
    uint8_t unk_2ef9 = 0;                  // +0x2ef9 (G+0x13a1): bit 0: f_8360e020 is 1; bit 1: case 5's flags 0x101
    const ProbeSettings* probe_settings = nullptr;    // +0x2f08
    ProbeSet* probes = nullptr;            // +0x30f0
    const ReflectionTarget* reflection = nullptr;     // +0x30f8
    uint32_t unk_3b24 = 0;                 // +0x3b24: bit 17: case 0x15's item mask 0x80000200
    uint64_t listener = 0;                 // +0x3b60: != 0: f_80553cd0's tail call (a hook)
    // job_phase_per_list (render/job_phases.h):
    int32_t element_count = 0;             // +0x130 (ldrsw; a negative count is not modelled)
    shadow::ViewElement* elements = nullptr;   // +0x138 (0x5548 each)
    const ItemSetSettings* item_settings = nullptr;   // +0x1aa0
    const ViewItemSet* items = nullptr;    // +0x1af0 (may be null)
    uint64_t unk_3100 = 0;                 // +0x3100: case 3's object (a handle; 0: none)
    uint64_t unk_3108 = 0;                 // +0x3108: case 8's object (a handle; 0: none)
    uint64_t unk_3b70 = 0;                 // +0x3b70: case 6's object (a handle; 0: none)
    uint32_t unk_3b14 = 0;                 // +0x3b14 (the word; its byte +0x3b15 is JobList::unk_3b15): bit 5 case 9's
                                           // argument, bit 19 (byte +0x3b16 bit 3) case 4's config bit
    uint32_t claim_limit = 0;              // +0x3c40: a view slot at or past it claims from counter 0
    ClaimSlot* claims = nullptr;           // +0x3c48 (8 bytes each; +0: this phase's, +4: the element loop's)
};

/// The image constants and the one game word the keys store
struct PassKeyImage {
    uint64_t default_name = 0x83f04f8cu;   // [g_84c9dad0]: the defaults' name (+0x70)
    uint64_t mask_vtable = 0x84c2a0b8u;    // [g_84cb5db0] (= &g_84c2a0b8): +0x10 stored at +0x50
    uint64_t key_vtable = 0x84baa208u;     // [g_84ca9cf0] (= &g_84baa208): +0x10 stored at +0x88
    uint32_t unk_a0 = 0;                   // w[g_84e9f6b8] (game data; [g_84cb4c38] = &g_84e9f6b8): +0xa0
    const uint32_t* format_table = nullptr;   // g_83e400e0: words by ReflectionTarget::format_index
};

}  // namespace hr::port::render
