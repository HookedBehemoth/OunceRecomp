// Verified against the field accesses of 0x80554440..0x80555c2c, 0x8028f770..0x8028f970, 0x806687e0..0x80669450 by line on 2026-11-27: 0 deviations fixed
// The objects the sun shadow's draw selection reads (hr/port/shadow/): the shadow module A, its sun shadows F, the
// pipeline L, the view element V (render_job_record's RenderPass), its pass queues and their job records, and the
// cascade pass key. Field models with the engine offsets in comments, not the engine's layout, except
// CascadePassKey and PassCallKey: pass_job_caller hashes and compares their bytes (crc32x, memcmp), so their layout is
// the engine's.
#pragma once

#include <cstddef>
#include <cstdint>

#include "port/render/job_record_types.h"
#include "port/render/record_loop_plain.h"

namespace hr::port::shadow {

// ---- the pass key -------------------------------------------------------------------------------------------

/// A pass key (0xc0): render_pass_desc_init's sp+8, kept at ViewElement::passes[i].key. The cascade's values are
/// pass_key_depth_shadow_cascade's (cascade_pass_key.cpp). Byte layout is the engine's.
struct CascadePassKey {
    uint32_t item_mask;          // +0x00: & QueueRecord::pass_mask (the cascade: 1 << k, or 0xf)
    uint32_t pass_byte;          // +0x04: DrawContext::pass_byte (8: the sun shadow; draw_material_bind's slot)
    uint32_t view_index;         // +0x08: DrawContext::view_index (k + 5: the cascade's PassView)
    uint32_t unk_0c;             // +0x0c: PassKey::unk_0c (0xffff: no JobMask::kUnk0c)
    uint32_t unk_10;             // +0x10
    uint32_t unk_14;             // +0x14
    uint64_t pass_flags;         // +0x18: DrawContext::pass_word's source (see KeyPassFlag)
    uint64_t queue_index;        // +0x20
    uint64_t unk_28;             // +0x28: low byte DrawContext::unk_61 (the blend target bits)
    int32_t unk_30;              // +0x30
    int32_t pass_kind;           // +0x34: the observer events' pass kind (k + 9)
    int32_t cascade;             // +0x38: the cascade k (ctx+0x64: the polygon offset mode 4 + k)
    float unk_3c[4];             // +0x3c
    uint32_t registered_mask;    // +0x4c: PassQueue::registered_mask when registered
    uint64_t mask_function;      // +0x50: the key object's vtable + 0x10 (its slot +0x10: the mask function)
    uint64_t unk_58;             // +0x58
    uint64_t unk_60, unk_68;     // +0x60, +0x68
    // (crc32x and memcmp cover +0x00..+0x6f)
    uint64_t name;               // +0x70: "Model(DepthShadow/ZOnly)" (0x83e1754a)
    float scissor[4];            // +0x78: min x, min y, max x, max y
    uint64_t unk_88;             // +0x88: [g_84ca9cf0] + 0x10
    float viewport[4];           // +0x90: min x, min y, max x, max y
    uint32_t unk_a0;             // +0xa0: w[[g_84cb4c38]]
    float depth_near;            // +0xa4: 0
    float depth_far;             // +0xa8: 1
    uint32_t unk_ac;             // +0xac: not written (the engine's stack; not read here)
    uint64_t unk_b0;             // +0xb0
    uint8_t unk_b8;              // +0xb8: 0x5a / 0x5c by SunShadow::unk_488
    uint8_t unk_b9;              // +0xb9
    uint16_t unk_ba;             // +0xba: not written (the engine's stack)
    uint32_t job_hint_mode;      // +0xbc: the job entries' hint (see JobHintMode)
};
static_assert(sizeof(CascadePassKey) == 0xc0);
static_assert(offsetof(CascadePassKey, name) == 0x70);
static_assert(offsetof(CascadePassKey, job_hint_mode) == 0xbc);

/// CascadePassKey::pass_flags bits written here (meaning by their use in the class bind: record_loop_plain.cpp)
namespace KeyPassFlag {
constexpr uint64_t kRegisterQueue = 1u << 0;   // the key's queue gets the item mask in PassQueue::registered_mask
constexpr uint64_t kDepthClamp = 1u << 4;      // the depth clamp on
constexpr int kBit19 = 19;                     // = ShadowModule::flags bit 12 (meaning unknown)
constexpr uint64_t kCascadeBase = 0x400000;    // bit 22 (meaning unknown)
}  // namespace KeyPassFlag

/// CascadePassKey::job_hint_mode: the job entries' cost hint from the chunk size
namespace JobHintMode {
constexpr uint32_t kHalf = 1;      // chunk / 2
constexpr uint32_t kTenth = 2;     // fcvtzu(chunk · 0.1f)
constexpr uint32_t kTimes10 = 3;   // chunk · 10
}  // namespace JobHintMode

/// pass_job_caller's local key (sp+0x28, 0xe0): the stored key's 0x88 bytes and some later fields; the job's
/// PassKey (render_job_record's K). Byte layout is the engine's.
struct PassCallKey {
    CascadePassKey key;              // +0x00..+0xbf (+0x88 replaced by the vtable, +0xac not copied)
    const void* queue;               // +0xc0: the pass queue
    uint64_t range;                  // +0xc8: 0xffffffff00000000 (start 0, count -1: to the end)
    uint32_t* out;                   // +0xd0: &ViewElement::passes[i].out
    uint32_t unk_d8;                 // +0xd8: 0
    uint32_t unk_dc;                 // +0xdc: not written
};
static_assert(sizeof(PassCallKey) == 0xe0);

// ---- the pass queue and its job records ---------------------------------------------------------------------

/// A recorded job (the job scheduler's; pass_job_caller reads three fields)
struct RecordedJob {
    uint64_t command_handle = 0;     // +0x50: its command list (nvnCommandBufferCallCommands)
    uint8_t flags = 0;               // +0x58: bit 0: recorded (kRecorded)
    int32_t order = 0;               // +0x68: the call order (sorted ascending, signed)
    static constexpr uint8_t kRecorded = 1u << 0;
};

/// A key's job record in a pass queue (0xe0 each)
struct QueueKeyRecord {
    uint8_t key[0x70] = {};          // +0x00: the pass key's first 0x70 bytes
    uint32_t crc = 0;                // +0xc0: ~crc32x(key) (matched by crc ^ the running crc == 0xffffffff)
    int32_t job_count = 0;           // +0xc8
    RecordedJob** jobs = nullptr;    // +0xd0: sorted in place by RecordedJob::order
    uint32_t out_value = 0;          // +0xd8: stored to the pass's out word when the jobs are called
};

/// A pass queue (0x100 each, [V+0x600] + q << 8)
struct PassQueue {
    uint32_t required_mask = 0;      // +0x10: job entries only when the key's item mask has no bit outside it
    uint32_t present_mask = 0;       // +0x14: & item mask != 0: the queue has records for the pass
    uint32_t registered_mask = 0;    // +0x1c
    int32_t record_count = 0;        // +0x2c: the queue's records (> 0: the pass is registered / called)
    uint32_t key_record_limit = 0;   // +0x30: an index at or past it reads record 0
    QueueKeyRecord* key_records = nullptr;   // +0x38
    int32_t key_record_count = 0;    // +0x40
};

// ---- the command holder (pass_job_caller's x1, pass_sun_shadow's x1) ----------------------------------------------

/// A render target the holder's target stack holds (pass_set_rt_b's x0)
struct HolderTarget {
    uint64_t pop_function = 0;       // [[T]+0x20]: (T) when not the default pass_set_rt_b
};

struct PassHolder {
    uint8_t unk_09 = 0;              // +0x09: bit 1 takes unk_168's bit 1 at a cascade's end
    uint64_t command_buffer = 0;     // +0xd8
    uint64_t unk_110 = 0;            // +0x110: zeroed at a cascade's end
    int32_t target_depth = 0;        // +0x118: the target stack's depth
    HolderTarget* const* targets = nullptr;   // +0x120: the target stack
    uint8_t unk_168 = 0;             // +0x168: bit 0 cleared at a cascade's end
};

/// The inputs the cascade end compares with or reads (guest addresses and image words)
struct CascadeEndConstants {
    uint64_t default_target_pop = 0;   // g_84cb56a0: [[T]+0x20] == it: pass_set_rt_b called directly (bl)
    uint32_t graphics_unk_9cc = 0;     // w[[[g_84ca2d60]]+0x9cc]: bit 1: barrier bits 0x112, else 0x12
};

// ---- the view element V (0x5548; render_job_record's RenderPass) -------------------------------------------------

/// A pass entry of the view (V+0x3828 + 0xd0 i)
struct PassEntry {
    uint8_t flags = 0;               // +0x00: bit 0: the pass is on (kOn)
    CascadePassKey key = {};         // +0x08
    uint32_t out = 0;                // +0xc8: QueueKeyRecord::out_value / pass_draw_inline's out
    static constexpr uint8_t kOn = 1u << 0;
};

constexpr int kPassEntries = 0x23;   // render_pass_desc_init's indices 0..0x22
constexpr int kViewTextures = 0x2c;  // the texture slots written here: 0..3 (the sun shadow), 0x1e + 0..0xd (others)

/// ViewElement::view_flags (+0xa)
namespace ViewFlag {
constexpr uint8_t kKeepTextures = 1u << 1;   // no shadow texture is bound into the view's table (meaning unknown)
}
/// ViewElement::flags (+0xc)
namespace ViewElementFlag {
constexpr uint16_t kNoJobs = 1u << 0;        // pass_job_caller calls nothing (PassFlag bit 0 of the record loop)
}
/// ViewElement::texture_states[s] (+0x188 + 0x10 s)
namespace TextureState {
constexpr uint8_t kStale = 1u << 0;          // cleared when the slot is written here (meaning unknown)
}

struct ViewElement {
    uint8_t view_slot = 0;                       // +0x08: the view's slot (shadow index, cascade bits)
    uint8_t view_flags = 0;                      // +0x0a: see ViewFlag
    uint16_t flags = 0;                          // +0x0c: see ViewElementFlag
    const void* textures[kViewTextures] = {};    // +0x20 + 8 s
    uint8_t texture_states[kViewTextures] = {};  // +0x188 + 0x10 s
    const float* viewport_rect = nullptr;        // +0x520: +0x10 min x, +0x14 min y, +0x18 max x, +0x1c max y
    render::PassObserver observer;               // +0x568
    uint64_t unk_5e8 = 0;                        // +0x5e8: pass_draw_inline's last argument
    PassQueue* queues = nullptr;                 // +0x600
    PassEntry passes[kPassEntries];              // +0x3828
    uint32_t unk_54d8 = 0;                       // +0x54d8: written by f_8027d960 (job_phase_per_list's case 4); bit
                                                 // 14 (byte +0x54d9 bit 6): passes 0xf, 0x11 (render/pass_setup.h)
    uint16_t unk_54dc = 0;                       // +0x54dc: bit 11: indices 5, 6 use queue 5 (else 0)
    int8_t queue_set = 0;                        // +0x54df: render_pass_desc_init's queue set (clamped)
    // Added with render/job_phases.cpp (job_phase_per_list; now gsys::RenderPipeline::RunViewPhases):
    uint64_t cameras = 0;                        // +0x18: the view's camera array (0x480 each)
    uint8_t camera_index = 0;                    // +0x54e0: job_phase_per_list case 1's camera
    static constexpr uint16_t kQueue5ForIndices5And6 = 1u << 11;
};

// ---- the sun shadow F (0x15d0) and the shadow module A -----------------------------------------------------------

struct ShadowDepthArray;

/// The render target object F+0x398 (pass_sun_shadow_cascade's x0): the fields read here
struct ShadowTarget {
    uint64_t unk_5f8 = 0;            // +0x5f8 (F+0x990): != 0: the cascade end issues a barrier
    uint8_t layer_count = 0;         // +0x751 (F+0xae9): after cascade layer_count - 1, +0x1d8 = &+0x1e8
    // +0x1d8 is F+0x570 (SunShadowPass::depth_texture), +0x1e8 is F+0x580 (SunShadowPass::texture_580)
    // The fields pass_sun_shadow_cascade reads and writes (shadow/sun_shadow_cascade_target.h):
    int32_t width = 0;               // +0x070 (F+0x408): the map width (scvtf); written per frame with +0x090,
                                     // +0x750 bit 2 and +0x752 by sun_shadow_split_update (its header)
    int32_t height = 0;              // +0x090 (F+0x428)
    uint8_t scissor_enabled = 0;     // +0x130 (F+0x4c8): == 1: the record's scissor rectangle is set
    float scissor_margin = 0;        // +0x1d0 (F+0x568): widens the scissor rectangle on each side
    void* unk_3e0 = nullptr;         // +0x3e0: freed (dta_free) and cleared on reallocation
    void* unk_4e0 = nullptr;         // +0x4e0: likewise
    uint16_t min_layers = 0;         // +0x62c: the reallocation's layer count is at least this
    uint8_t unk_631 = 0;             // +0x631: pass_sun_shadow_alloc's x3 on reallocation
    uint32_t dirty = 0;              // +0x6b8: bit 0 the slice changed, bit 1 the layer changed (ldset)
    uint16_t layer = 0;              // +0x6bc: the current layer
    uint8_t slice = 0;               // +0x6be: the current slice (cascade / layers_per_slice)
    float view_width = 0;            // +0x6f0: width / (slice + 1)
    float view_height = 0;           // +0x6f4
    float view_min_x = 0;            // +0x6f8: view_width > 0 ? 0 : view_width
    float view_min_y = 0;            // +0x6fc
    float view_max_x = 0;            // +0x700: fmaxnm(view_width, 0)
    float view_max_y = 0;            // +0x704
    uint64_t unk_708[8] = {};        // +0x708..+0x747: cleared per cascade
    uint64_t unk_748 = 0;            // +0x748: the address of +0x5e0 (shadow_target_address)
    uint8_t flags_750 = 0;           // +0x750: bit 1 reallocate (cleared after), bit 2 slices by +0x752
    uint8_t layers_per_slice = 0;    // +0x752: with flags_750 bit 2 and != 0: layer = k % it, slice = k / it
    // Added with the VSM pass (f_835688b0, now gsys::SunShadowTarget::DrawVarianceShadowMap; widths verified by line,
    // 2026-11-27):
    uint8_t unk_110 = 0;             // +0x110: f_8353fd20's w2; dta_alloc's w3 = 1 & ~it; or'ed into flags_750 bit 0
    const void* sampled_view = nullptr;   // +0x1d8: = &vsm_view after the VSM pass (the shadow's sampled texture)
    const ShadowDepthArray* depth_array = nullptr;   // +0x1e0: the cascades' depth array ("shadow_map_depth")
    void* vsm_target = nullptr;      // +0x2e0: the "vsm" target (f_8353fd20 writes it)
    uint64_t vsm_view = 0;           // +0x2e8: its texture view (f_809e8270 fills it; opaque here, only its address is
                                     // used: its width is not determined by f_835688b0)
};

/// The depth array texture object [T+0x1e0]: the fields the VSM pass reads (ldrh both; verified 2026-11-27)
struct ShadowDepthArray {
    uint16_t depth = 0;              // +0x44: layers
    uint16_t type = 0;               // +0x4a: the agl texture type (4: 2D array)
};

/// The delegate the cascade caller calls per cascade (F+0x15a0 -> F+0x15a8, vtable 0x84c2ef48)
struct CascadeDelegate {
    uint64_t invoke = 0;             // [[D]]: 0x806687e0 (sun_shadow_delegate_invoke)
    const void* object = nullptr;    // D+0x08 (F+0x15b0): the shadow module A
    uint64_t function = 0;           // D+0x10: 0x80668820 (sun_shadow_cascade_job_call)
    int64_t adjust = 0;              // D+0x18: 0
    uint64_t vfunction = 0;          // [[object + (adjust >> 1)] + function]: read when adjust bit 0
};

struct SunShadowPass {
    int32_t cascade_count = 0;       // +0x250
    uint32_t unk_270 = 0;            // +0x270: pass_sun_shadow_alloc's x3
    uint32_t record_count = 0;       // +0x388: the cascade records (an index at or past it reads record 0)
    const uint8_t* records = nullptr;   // +0x390: the cascade records' guest bytes (0x628 each)
    ShadowTarget* target = nullptr;  // +0x398 (an embedded object; here a pointer to its model)
    uint32_t unk_3e8 = 0;            // +0x3e8: 1: f_835688b0 after the cascades
    int32_t map_width = 0;           // +0x408
    int32_t map_height = 0;          // +0x428
    uint8_t unk_488 = 0;             // +0x488: != 0: the key's unk_b8 0x5a, else 0x5c
    uint8_t unk_4e8 = 0;             // +0x4e8: bit 0: the second texture (F+0x780) is bound
    uint8_t unk_528 = 0;             // +0x528: the third texture (F+0x880)
    const void* depth_texture = nullptr;   // +0x570 (target +0x1d8): the depth map texture bound into the views
    const void* texture_580 = nullptr;     // &F+0x580 (&target +0x1e8): depth_texture after the last cascade
    uint16_t depth_texture_kind = 0; // [+0x570]+0x4a: 1: bound to slot 0 instead of 1..3
    uint64_t allocated = 0;          // +0x578: 0: pass_sun_shadow_alloc first
    const void* texture_780 = nullptr;   // &F+0x780
    const void* texture_880 = nullptr;   // &F+0x880
    const CascadeDelegate* delegate = nullptr;   // +0x15a0
};

/// A per-core pass slot (A+0x600, 0x28 each)
struct PassSlot {
    int32_t kind = 0;                // +0x00: 5: the sun shadow; 10 + j: the other shadow entry j
    const PassQueue* queues = nullptr;   // +0x08: ViewElement::queues
    uint64_t unk_10 = 0;             // +0x10: 0xffffffff00000000
    ViewElement* view = nullptr;     // +0x18: the view whose passes the cascade job call calls
    uint8_t unk_20 = 0;              // +0x20: 0 (sun) / 1 (others)
};

/// An object of the other shadow entries' list (ShadowEntry::object)
struct ShadowEntryObject {
    uint64_t kind_function = 0;      // [[O]+0xd8]: (O) -> compared with the kind h[[g_84ea2678]]
    uint16_t texture_slot = 0;       // +0xf8: <= 0xd: bound to slot 0x1e + it
    uint32_t view_mask = 0;          // +0x190: bit v: drawn into view v
    int32_t map_width_bits = 0;      // +0x198: an integer (scvtf)
    int32_t map_height_bits = 0;     // +0x19c
};

/// An entry of the other shadows (A+0xef0, 0x68 each)
struct ShadowEntry {
    uint32_t shadow_count = 0;       // +0x00
    SunShadowPass* shadows = nullptr;   // +0x08 (0x15d0 each)
    ShadowEntryObject* object = nullptr;   // +0x30 (null: skipped)
};

/// The shadow module A (the calc context + 0xae0)
namespace ModuleFlag {
constexpr uint16_t kAllCascades = 1u << 9;      // the cascade keys' item mask 0xf (each record in every cascade pass)
constexpr int kKeyBit19Source = 12;             // into the key's pass flags bit 19
constexpr uint16_t kNoDepthClamp = 1u << 14;    // the key's pass flags 0x400000 (else 0x400010)
}

/// The module's owner fields ([A+8])
struct ShadowSettings {
    uint8_t unk_4e0 = 0;             // +0x4e0: 1: the sun shadow on (with create_depth_shadow)
    uint8_t other_shadows = 0;       // +0x500: 1: the other shadow entries are drawn first
    uint8_t create_depth_shadow = 0; // +0xa40: cfg "create_depth_shadow" (create_%s node 3, default 0): 1: the sun shadow on
    int32_t map_width_bits = 0;      // +0x1a18: the other shadows' reference width (an integer read as float bits)
    int32_t map_height_bits = 0;     // +0x1a38
    uint8_t unk_19f8 = 0;            // +0x19f8: bit 0: the sun shadow off
    uint8_t unk_520 = 0;             // +0x520: 1: the static depth shadow pass (index 0; render/pass_setup.h)
};

struct ShadowModule {
    const ShadowSettings* settings = nullptr;   // +0x008
    uint16_t flags = 0;              // +0x234: see ModuleFlag
    uint32_t shadow_count = 0;       // +0x278
    SunShadowPass* shadows = nullptr;   // +0x280 (0x15d0 each)
    uint32_t view_enable = 0;        // +0x360: bit v: the sun shadow is drawn for view v
    uint8_t cascade_enable = 0;      // +0x368: bit k: cascade k's jobs are called
    uint8_t override_on = 0;         // +0x370: bit 0: a view takes another shadow
    int8_t override_shadow = 0;      // +0x371: the shadow index the view takes
    int8_t override_view = 0;        // +0x372: the view
    uint32_t slot_count = 0;         // +0x5f8
    PassSlot* slots = nullptr;       // +0x600
    uint32_t entry_count = 0;        // +0xee8
    const ShadowEntry* entries = nullptr;   // +0xef0
    // Added with render/pass_setup.cpp (the static depth shadow pass, index 0):
    uint32_t unk_e08 = 0;            // +0xe08: the key's byte +0xb8 (f_80555e40)
    int32_t unk_e14 = 0;             // +0xe14: the key's scissor and viewport size (both axes)
    uint8_t unk_e2c = 0;             // +0xe2c: bits 0, 1: the pass is made (with flags bit 0, unk_520 and 54dc bit 2)
};

}  // namespace hr::port::shadow
