// Verified against 0x806687e0..0x80669450 by line on 2026-11-27: 0 deviations fixed
// The sun shadow pass and its cascade job calls; the overview and the spans are in shadow/sun_shadow_pass.h.
// Exactness: the integer widths and signedness are the code's (the core index clamped unsigned, the shadow index
// compares hi / ls / le as written, the job order compared signed); the other shadows' map size keeps the code's float
// ops (scvtf of the integer words, the two reciprocals, fmul, the fcsel gt clamps with their NaN sides, fcvtzs);
// crc32x is CRC-32 (not CRC-32C) over the key's 14 doublewords.
#include "port/shadow/sun_shadow_pass.h"

#include <cstring>

#include "port/a64.h"
#include "port/shadow/cascade_pass_key.h"
#include "port/shadow/sun_shadow_cascades.h"

namespace hr::port::shadow {

namespace {

constexpr int32_t kSunShadowSlotKind = 5;          // PassSlot::kind of the sun shadow
constexpr int32_t kEntrySlotKindBase = 10;         // PassSlot::kind of other shadow entry j: 10 + j
constexpr uint64_t kWholeRange = 0xffffffff00000000ull;   // start 0, count -1
constexpr uint32_t kTextureTableMode = 2;
constexpr uint16_t kDepthTextureKindSlot0 = 1;     // SunShadowPass::depth_texture_kind: bound to slot 0
constexpr int kSlotDepth0 = 0, kSlotDepth = 1, kSlotTexture780 = 2, kSlotTexture880 = 3;
constexpr int kEntrySlotBase = 0x1e;               // other shadow entries: slot 0x1e + texture_slot
constexpr uint16_t kEntrySlotMax = 0xd;
constexpr int32_t kMinMapSize = 0x20;
constexpr uint32_t kMapSizeAlign = 0x7ffffff8u;    // (size + 7) & it
constexpr size_t kKeyCopyBytes = 0x88;
constexpr size_t kKeyMatchBytes = 0x70;
constexpr int kKeyMatchWords = 14;

/// The core index (0x80668830..0x8066884c / 0x80669088..0x806690a4 / 0x80669188..0x8066919c, 0x80668894,
/// 0x806693d4, 0x8066944c: three copies of the same code): the TLS value - 1, or the core number when it is 0
uint32_t current_core(uint32_t tls_slot) {
    const uint64_t v = os_get_tls_value(tls_slot);
    if (v == 0) return (uint32_t)os_get_current_core_number();
    return (uint32_t)v - 1;
}

/// The core's pass slot: A+0x600 + (core < count ? core : 0) · 0x28 (csel lo, smaddl)
PassSlot& core_slot(const ShadowModule& a, uint32_t core) {
    const uint32_t c = core < a.slot_count ? core : 0u;
    return a.slots[(int32_t)c];
}

/// crc32x (CRC-32, polynomial 0x04c11db7 reflected) of one doubleword
uint32_t crc32x(uint32_t crc, uint64_t data) {
    crc ^= (uint32_t)data;
    for (int i = 0; i < 32; i++) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
    uint32_t hi = (uint32_t)(data >> 32);
    crc ^= hi;
    for (int i = 0; i < 32; i++) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
    return crc;
}

/// 0x80668abc..0x80668b70: the jobs sorted by order, ascending (a cocktail sort, in place): a forward pass carrying
/// the larger element up to the bound, its last swap the new bound; a backward pass from there down to the low
/// bound + 1, its last swap the new low bound; until no swap moves a bound.
void jobs_sort(RecordedJob** jobs, int32_t count) {
    int32_t lo = 0;
    int32_t hi = count - 1;
    while (lo < hi) {                                                      // 0x80668acc b.ge
        // 0x80668ad4..0x80668b28: forward
        const uint32_t lo_start = (uint32_t)lo;
        RecordedJob* carried = jobs[lo_start];
        int32_t position = lo;
        int32_t last = lo;
        for (uint64_t n = (uint64_t)(uint32_t)hi - lo_start, p = lo_start + 1; n != 0; n--, p++) {
            RecordedJob* next = jobs[p];
            if (carried->order > next->order) {                            // b.gt (signed)
                jobs[p - 1] = next;                                        // stp x16, x12, [x13, #-8]
                jobs[p] = carried;
                last = position;
            } else {
                carried = next;
            }
            position++;
        }
        if (last <= lo) return;                                            // 0x80668b30 b.le
        // 0x80668b34..0x80668b70: backward
        lo = last;
        for (int64_t j = (int64_t)(uint32_t)last; j > (int64_t)lo_start; j--) {
            RecordedJob* left = jobs[j - 1];
            RecordedJob* right = jobs[j];
            if (right->order < left->order) {                              // b.ge skips
                jobs[j - 1] = right;
                jobs[j] = left;
                lo = (int32_t)j;
            }
        }
        if (lo == last) return;                                            // 0x80668b70 b.ne
        hi = last;
    }
}

/// The observer's begin / end events of pass_job_caller (0x80668d44..0x80668de0, 0x80668f74..0x80668fb8)
void observer_pass_event(ViewElement& view, PassHolder& holder, int32_t kind, int32_t pass_kind,
                         const render::ObserverDefaults& defaults) {
    const render::PassObserver& obs = view.observer;
    const uint64_t enabled = obs.enabled_function;
    if (enabled == defaults.no_observer) return;
    if (!(render::call_observer_enabled(enabled, &obs) & 1)) return;
    render::PassObserverEvent event;
    event.kind = kind;                                                     // str wzr / w9 (4), [sp, #0x908]
    event.context = nullptr;
    event.state = nullptr;
    event.pass = &view;
    event.pass_2 = &view;
    event.pass_kind = pass_kind;
    event.holder = &holder;
    render::call_observer_notify(obs.notify_function, &obs, &event);       // [[V+0x568]] (no default test)
}

}  // namespace

/// The delegate (a pointer to member on an object): nothing without an object or a function; the object is adjusted
/// by adjust >> 1, a virtual function is read from its vtable; then tail-called with the argument unchanged.
void sun_shadow_delegate_invoke(const CascadeDelegate& delegate, CascadeArg* arg) {
    if (delegate.object == nullptr) return;                                // 0x806687e4
    uint64_t fn = delegate.function;
    const int64_t adjust = delegate.adjust;
    const uint64_t is_virtual = (uint64_t)adjust & 1;
    if ((is_virtual | fn) == 0) return;                                    // 0x806687f4
    const void* object = static_cast<const uint8_t*>(delegate.object) + (adjust >> 1);
    if (is_virtual) fn = delegate.vfunction;                               // 0x80668808
    call_delegate_function(fn, object, arg);                               // br x2
}

/// The cascade's jobs: when the module enables cascade k (A+0x368 bit k), pass entry k + 1 of the view the core's
/// pass slot holds (pass_sun_shadow set it) is called.
void sun_shadow_cascade_job_call(const ShadowModule& a, const CascadeArg& arg, const PassCallConstants& constants) {
    const uint32_t core = current_core(constants.tls_slot);               // 0x80668830..0x8066884c
    const uint32_t k = (uint32_t)arg.cascade;
    if (!((uint32_t)a.cascade_enable >> (k & 31) & 1)) return;             // lsr w9, w9, w8; tbz
    const PassSlot& slot = core_slot(a, core);
    pass_job_caller(*slot.view, *arg.holder, (int32_t)(k + 1), constants); // tail call
}

/// Phases: the pass entry's on bit (off: nothing); the queue by the index and the call key (the entry's key plus the
/// queue, the whole range, the out word); the gates (records for the item mask, the view's kNoJobs); the job
/// record by the key's crc32 and its first 0x70 bytes; found with jobs: sorted by order, the recorded ones' command
/// lists called in that order, the record's out value stored; not found: pass_draw_inline between the observer's
/// begin and end events. Returns the on bit.
uint32_t pass_job_caller(ViewElement& view, PassHolder& holder, int32_t index, const PassCallConstants& constants) {
    // 0x806688e8..0x80668920
    PassEntry& entry = view.passes[index];                                 // smull (signed)
    const uint8_t on = entry.flags;
    if (!(on & PassEntry::kOn)) return on & 1u;
    // 0x80668924..0x806689c8, 0x80668cbc..0x80668ce0, 0x80668d14..0x80668d34, 0x80668f64: the queue and the key
    const uint32_t q = pass_queue_index(index, view.unk_54dc);
    PassQueue* queue = view.queues + q;                                    // [V+0x600] + q << 8
    uint32_t* out = &entry.out;
    PassCallKey key;
    std::memset(&key, 0, sizeof key);                                      // (+0xac, +0xdc: never written)
    std::memcpy(&key, &entry.key, kKeyCopyBytes);
    key.unk_d8 = 0;
    key.key.unk_88 = constants.key_vtable + 0x10;
    std::memcpy(key.key.viewport, entry.key.viewport, sizeof key.key.viewport);   // +0x90..+0x9f
    key.key.unk_a0 = entry.key.unk_a0;                                     // ldr x8, [x21, #0xa0] (+0xa0, +0xa4)
    key.key.depth_near = entry.key.depth_near;
    key.key.depth_far = entry.key.depth_far;                               // ldr w8, [x21, #0xa8]
    key.key.unk_b0 = entry.key.unk_b0;                                     // ldp x8, x9, [x21, #0xb0]
    key.key.unk_b8 = entry.key.unk_b8;
    key.key.unk_b9 = entry.key.unk_b9;
    key.key.unk_ba = entry.key.unk_ba;
    key.key.job_hint_mode = entry.key.job_hint_mode;
    key.queue = queue;
    key.range = kWholeRange;
    key.out = out;                                                         // [sp+0x18], [sp+0xf8]
    const uint64_t unk_5e8 = view.unk_5e8;
    bool present = (queue->present_mask & key.key.item_mask) != 0;
    if (queue->record_count <= 0) present = false;                         // b.le
    if (!present) return on & 1u;
    if (view.flags & ViewElementFlag::kNoJobs) return on & 1u;            // 0x806689d4
    // 0x806689dc..0x80668a98: the job record
    const int32_t records = queue->key_record_count;
    const QueueKeyRecord* found = nullptr;
    if (records >= 1) {
        uint64_t words[kKeyMatchWords];
        std::memcpy(words, &key, sizeof words);
        uint32_t crc = 0xffffffffu;
        for (int w = 0; w < kKeyMatchWords; w++) crc = crc32x(crc, words[w]);
        const uint64_t limit = queue->key_record_limit;
        for (uint64_t j = 0; j != (uint64_t)(uint32_t)records; j++) {
            const QueueKeyRecord& r = queue->key_records[j < limit ? j : 0];   // csel lo; madd
            if ((r.crc ^ crc) != 0xffffffffu) continue;                    // cmn w8, #1
            if (std::memcmp(r.key, &key, kKeyMatchBytes) != 0) continue;
            found = &r;
            break;
        }
    }
    if (found == nullptr) {                                                // 0x80668d44..0x80668de0
        const int32_t pass_kind = key.key.pass_kind;                       // x26 >> 32 ([sp+0x5c])
        observer_pass_event(view, holder, render::ObserverEvent::kBegin, pass_kind, constants.observer);
        uint64_t range = kWholeRange;                                      // [sp+0x900]
        pass_draw_inline(queue, &holder, &key, &view, &range, 0, out, unk_5e8);
        observer_pass_event(view, holder, render::ObserverEvent::kEnd, pass_kind, constants.observer);
        return on & 1u;
    }
    // 0x80668a9c..0x80668b74: the record's jobs, sorted
    if (found->job_count < 1) return on & 1u;
    RecordedJob** jobs = found->jobs;
    if (found->job_count >= 2) {
        jobs_sort(jobs, found->job_count);
        jobs = found->jobs;                                                // reloaded
    }
    // 0x80668b78..0x80668c80, 0x80668ce4..0x80668d40: the recorded command lists
    const int32_t n = found->job_count;
    if (n != 0) {
        RecordedJob* copy[0xff];                                           // sp+0x108 (0x7f8 bytes: 255 jobs)
        uint64_t handles[0xff];                                            // sp+0x900
        std::memcpy(copy, jobs, (size_t)((int64_t)(n - 1) * 8 + 8));
        if (n >= 1) {
            int32_t m = 0;
            for (int64_t j = 0; j < (int64_t)n; j++) {                     // (unrolled by 4 in the code)
                if (copy[j]->flags & RecordedJob::kRecorded) handles[m++] = copy[j]->command_handle;
            }
            if (m > 0) command_call_commands(holder.command_buffer, m, handles);   // 0x80668c50..0x80668c80
        }
    }
    if (out != nullptr) *out = found->out_value;                           // 0x80668c84..0x80668c90
    return on & 1u;
}

/// Phases: with the other shadow entries on, each entry object drawn into this view gets its shadow's map size from
/// the view's rect (scaled, at least 32, rounded up to 8), its targets, its cascades, and its depth map bound to
/// slot 0x1e + its slot when its kind is the bound kind. Then the sun shadow when the settings have it on and the
/// module enables the view: the view's shadow (or the override's), the core's pass slot set to this view, the
/// targets allocated once, the cascades; finally the depth map (and with F's flags the two further textures) bound
/// into the view's table. A view borrowing another view's shadow only binds its texture.
void pass_sun_shadow(ShadowModule& a, PassHolder& holder, ViewElement& view, const PassCallConstants& constants) {
    const PassQueue* queues = view.queues;                                 // x23 = [V+0x600]
    const CascadeEndConstants& end = constants.cascade_end;
    // 0x80668fec..0x80669008, 0x8066917c..0x80669398: the other shadow entries
    if (a.settings->other_shadows == 1) {
        const int32_t width_bits = a.settings->map_width_bits;            // ldr s9 (an integer in s9)
        const int32_t height_bits = a.settings->map_height_bits;          // ldr s8
        const uint32_t core = current_core(constants.tls_slot);
        PassSlot& slot = core_slot(a, core);
        slot.queues = queues;                                              // stp x23, x8, [x24, #8]
        slot.unk_10 = kWholeRange;
        slot.view = &view;
        slot.unk_20 = 1;
        const int32_t entries = (int32_t)a.entry_count;                    // w26
        if (entries >= 1) {
            const float rw = (float)width_bits;                            // scvtf s0, s9
            const float rh = (float)height_bits;                           // scvtf s2, s8
            const float one = 1.0f;
            const float inv_w = one / rw;                                  // fdiv s8, s1, s0
            const float inv_h = one / rh;                                  // fdiv s10, s1, s2
            for (uint64_t j = 0; j != (uint64_t)(uint32_t)entries; j++) {
                const uint64_t count = a.entry_count;                      // reloaded
                const ShadowEntry& e = a.entries[j < count ? j : 0];       // csel lo; madd
                ShadowEntryObject* obj = e.object;
                if (obj == nullptr) continue;
                const uint32_t bit = 1u << (view.view_slot & 31);
                if ((int32_t)(bit & obj->view_mask) <= 0) continue;        // tst; b.le
                slot.kind = (int32_t)((uint32_t)j + kEntrySlotKindBase);   // str w9, [x24]
                const float* r = view.viewport_rect;
                const float dx = r[6] - r[4];                              // [+0x18] - [+0x10]
                const float dy = r[7] - r[5];                              // [+0x1c] - [+0x14]
                const uint32_t v = view.view_slot;
                SunShadowPass& f2 = e.shadows[e.shadow_count > v ? v : 0u];   // csel hi; umaddl
                float sx = inv_w * dx;                                     // fmul s0, s8, s0
                float sy = inv_h * dy;
                sx = sx > one ? one : sx;                                  // fcsel gt (NaN: sx)
                sy = sy > one ? one : sy;
                const float s = sx > sy ? sx : sy;                         // fcsel gt (NaN: sy)
                const float ew = (float)obj->map_width_bits;               // scvtf
                int32_t w = fcvtzs_w(s * ew);
                const float eh = (float)obj->map_height_bits;
                w = w > kMinMapSize ? w : kMinMapSize;                     // csel gt
                f2.map_width = (int32_t)((uint32_t)(w + 7) & kMapSizeAlign);
                int32_t h = fcvtzs_w(s * eh);
                h = h > kMinMapSize ? h : kMinMapSize;
                f2.map_height = (int32_t)((uint32_t)(h + 7) & kMapSizeAlign);
                // 0x806692e4..0x80669328: the entry's shadow (re-read), its targets and cascades
                const uint32_t v2 = view.view_slot;
                SunShadowPass& f3 = e.shadows[e.shadow_count > v2 ? v2 : 0u];
                const int32_t c = f3.cascade_count > 1 ? f3.cascade_count : 1; // csinc gt
                const int32_t n = c < (int32_t)f3.record_count ? c : (int32_t)f3.record_count;   // csel lt
                pass_sun_shadow_alloc(f3.target, &holder, n, f3.unk_270);
                pass_sun_shadow_cascade_caller(f3, holder, end);
                // 0x8066932c..0x80669384: the depth map bound when the object's kind is the bound kind
                const int32_t kind = call_shadow_entry_kind(obj->kind_function, obj);
                if (kind != constants.entry_kind) continue;
                const uint16_t s16 = obj->texture_slot;
                if (s16 > kEntrySlotMax) continue;                         // b.hi
                if (view.view_flags & ViewFlag::kKeepTextures) continue;
                const int64_t t = (int64_t)s16 + kEntrySlotBase;
                view.textures[t] = f2.depth_texture;
                view.texture_states[t] = (uint8_t)(view.texture_states[t] & ~TextureState::kStale);
            }
        }
    }
    // 0x8066900c..0x80669054: the sun shadow's gates
    const ShadowSettings& st = *a.settings;
    if (st.create_depth_shadow != 1) return;
    if (st.unk_4e0 != 1) return;
    if (st.unk_19f8 & 1) return;
    const uint32_t v = view.view_slot;
    if (!(a.view_enable >> (v & 31) & 1)) return;
    // 0x80669058..0x8066908c, 0x80669430..0x80669448: the view's shadow
    const uint32_t count = a.shadow_count;
    SunShadowPass* f;
    if ((a.override_on & 1) && (int32_t)v == (int32_t)a.override_view) {
        const int32_t o = a.override_shadow;                               // ldrsb
        f = count <= (uint32_t)o ? a.shadows : a.shadows + o;              // csel ls; smaddl
    } else {
        f = count <= v ? a.shadows : a.shadows + v;
    }
    SunShadowPass* own = a.shadows + (count > v ? v : 0u);                 // csel hi; umaddl
    const uint16_t kind = f->depth_texture_kind;                           // h[[F+0x570]+0x4a]
    if (f != own) {
        // 0x8066939c..0x806693d0: borrowed: the texture only
        const int32_t o = a.override_shadow;
        if (o < 0) return;                                                 // tbnz #31
        if ((int32_t)count <= o) return;                                   // b.le
        const int slot = kind == kDepthTextureKindSlot0 ? kSlotDepth0 : kSlotDepth;
        if (view.view_flags & ViewFlag::kKeepTextures) return;
        view.textures[slot] = f->depth_texture;                            // x8 (read at 0x80669078)
        view.texture_states[slot] = (uint8_t)(view.texture_states[slot] & ~TextureState::kStale);
        return;
    }
    // 0x80669090..0x8066911c, 0x806693d4: the slot, the targets, the cascades
    const uint32_t core = current_core(constants.tls_slot);
    PassSlot& slot = core_slot(a, core);
    slot.kind = kSunShadowSlotKind;
    slot.view = &view;
    slot.unk_20 = 0;
    slot.queues = queues;
    slot.unk_10 = kWholeRange;
    system_texture_table_write(&view, kTextureTableMode);
    if (f->allocated == 0) {
        const int32_t c = f->cascade_count > 1 ? f->cascade_count : 1;     // csinc gt
        const int32_t n = c < (int32_t)f->record_count ? c : (int32_t)f->record_count;   // csel lt
        pass_sun_shadow_alloc(f->target, &holder, n, f->unk_270);
    }
    pass_sun_shadow_cascade_caller(*f, holder, end);
    // 0x80669120..0x80669150, 0x806693dc..0x8066942c: the textures
    const uint8_t flags = view.view_flags;
    if (kind == kDepthTextureKindSlot0) {
        if (flags & ViewFlag::kKeepTextures) return;
        view.textures[kSlotDepth0] = f->depth_texture;
        view.texture_states[kSlotDepth0] = (uint8_t)(view.texture_states[kSlotDepth0] & ~TextureState::kStale);
        return;
    }
    if (flags & ViewFlag::kKeepTextures) return;
    view.textures[kSlotDepth] = f->depth_texture;
    view.texture_states[kSlotDepth] = (uint8_t)(view.texture_states[kSlotDepth] & ~TextureState::kStale);
    if (f->unk_4e8 & 1) {                                                  // 0x806693f0
        view.textures[kSlotTexture780] = f->texture_780;
        view.texture_states[kSlotTexture780] = (uint8_t)(view.texture_states[kSlotTexture780] & ~TextureState::kStale);
        if (f->unk_528 != 1) return;                                       // cmp w8, #1
    } else if (!(f->unk_528 & 1)) {
        return;
    }
    view.textures[kSlotTexture880] = f->texture_880;                       // 0x80669410
    view.texture_states[kSlotTexture880] = (uint8_t)(view.texture_states[kSlotTexture880] & ~TextureState::kStale);
}

}  // namespace hr::port::shadow
