// UNVERIFIED. vfx_compute_pass 0x80664620 and vfx_compute_2x1 0x81260fc0; see the header.
#include "port/vfx/compute.h"

#include <cmath>
#include <cstring>

#include "port/math/a64_arith.h"
#include "port/vfx/emitter_buffers.h"
#include "port/vfx/gfx_bind.h"

namespace hr::port::vfx {

namespace {

template <class T> T rd(const void* p, size_t off) {
    T v;
    std::memcpy(&v, static_cast<const uint8_t*>(p) + off, sizeof v);
    return v;
}
template <class T> void wr(void* p, size_t off, T v) { std::memcpy(static_cast<uint8_t*>(p) + off, &v, sizeof v); }

/// fcvtps w, s: toward +inf, saturating, NaN 0
int32_t fcvtps(float x) {
    if (a64::is_nan(x)) return 0;
    const double c = std::ceil((double)x);
    if (c >= 2147483647.0) return INT32_MAX;
    if (c <= -2147483648.0) return INT32_MIN;
    return (int32_t)c;
}

/// A walk of a system callback list (count ldrsw, cbz; the items read once)
template <class F> void walk(const VfxCallbackList& l, F f) {
    const int64_t n = l.count;
    VfxCallbackObject* const* it = l.items;
    for (int64_t i = 0; i < n; i++) f(it[i]);
}

}  // namespace

void vfx_compute_2x1(VfxEmitter* em, VfxCmd8 cmd, VfxComputeInfo& info, VfxComputeHooks& hooks, VfxBindHooks& bind) {
    if (rd<float>(em, 0xdc) <= 0.0f) return;                              // b.ls (unordered runs)
    if ((rd<uint64_t>(em, 0x98) & info.method_mask) == 0) return;
    auto owner = [em] { return rd<const uint8_t*>(em, 0x88); };
    if (hooks.compute_program_bind(owner(), cmd, em, info)) {              // B2
        // B3..B8: the owner's ring buffer at copy 0
        const auto* ring = reinterpret_cast<const VfxRingBuffer*>(owner() + 0xc8);
        const uint8_t* d = owner() + 0x50;
        int32_t kind = rd<int32_t>(d, 4);
        if (kind == 4) {
            if ((int8_t)d[0] >= 0) vfx_ring_buffer_bind_storage(ring, cmd, (int8_t)d[0], GfxStage::kCompute, 0, bind);
        } else if (kind == 3) {
            if ((int8_t)d[0] >= 0) vfx_ring_buffer_bind_uniform(ring, cmd, (int8_t)d[0], GfxStage::kCompute, 0, bind);
        }
        // B9..B14: em+0x1b8 at info.copy
        const auto* eb = reinterpret_cast<const VfxEmitterBuffer*>(reinterpret_cast<uint8_t*>(em) + 0x1b8);
        d = owner() + 0x58;
        int32_t copy = info.copy;
        kind = rd<int32_t>(d, 4);
        if (kind == 4) {
            if ((int8_t)d[0] >= 0) vfx_emitter_buffer_bind_storage(eb, cmd, (int8_t)d[0], GfxStage::kCompute, copy, bind);
        } else if (kind == 3) {
            if ((int8_t)d[0] >= 0) vfx_emitter_buffer_bind_uniform(eb, cmd, (int8_t)d[0], GfxStage::kCompute, copy, bind);
        }
        // B15..B20: the block em+0x510, 0x1d0 bytes
        d = owner() + 0x60;
        copy = info.copy;
        kind = rd<int32_t>(d, 4);
        if ((kind == 4 || kind == 3) && (int8_t)d[0] >= 0) {
            const uint64_t off = copy > 0 ? rd<uint64_t>(em, 0x520) * (uint64_t)(uint32_t)copy : 0;
            const VfxBufferRange range{off + rd<uint64_t>(em, 0x510), rd<uint64_t>(em, 0x518)};
            if (kind == 3) vfx_emitter_ubo_write(cmd, (int8_t)d[0], GfxStage::kCompute, range, 0x1d0, bind);
            else gfx_bind_storage(cmd, (int8_t)d[0], GfxStage::kCompute, range, 0x1d0, bind);
        }
        // B21..B26: em+0x288 at copy 0
        const auto* e288 = reinterpret_cast<const VfxEmitterBuffer*>(reinterpret_cast<uint8_t*>(em) + 0x288);
        d = owner() + 0x68;
        kind = rd<int32_t>(d, 4);
        if (kind == 4) {
            if ((int8_t)d[0] >= 0) vfx_emitter_buffer_bind_storage(e288, cmd, (int8_t)d[0], GfxStage::kCompute, 0, bind);
        } else if (kind == 3) {
            if ((int8_t)d[0] >= 0) vfx_emitter_buffer_bind_uniform(e288, cmd, (int8_t)d[0], GfxStage::kCompute, 0, bind);
        }
        // B27 / B28: f_812ac840, f_812adce0
        if (info.system->compute_bind.count != 0)
            walk(info.system->compute_bind, [&](VfxCallbackObject* o) { hooks.callback_compute_bind(o, cmd, em, info); });
        // B29..B31: the emitter's modules
        {
            const int64_t n = rd<int32_t>(em, 0x670);
            const uint8_t* idx = rd<const uint8_t*>(em, 0x668);
            for (int64_t i = 0; i < n; i++) {
                const uint8_t k = idx[i];
                hooks.emitter_module_380(rd<const void* const*>(em, 0x38)[k], cmd, info);
            }
        }
        // B32..B34: the renderers
        {
            const int64_t n = rd<int32_t>(em, 0x718);
            const uint8_t* idx = rd<const uint8_t*>(em, 0x710);
            for (int64_t i = 0; i < n; i++) {
                const uint8_t k = idx[i];
                hooks.renderer_compute_3a0(rd<VfxRenderer* const*>(em, 0x50)[k], cmd, info);
                hooks.renderer_compute_4f8(rd<VfxRenderer* const*>(em, 0x50)[k], cmd, info);
            }
        }
        // B35 / B36: f_812ac830 tests +0xd38, f_812adce0 walks +0xd48 (its own +0xd50 test)
        if (info.system->compute_program.count != 0 && info.system->compute_bind.count != 0)
            walk(info.system->compute_bind, [&](VfxCallbackObject* o) { hooks.callback_compute_bind(o, cmd, em, info); });
        // B37: the dispatch
        const float n = (float)rd<int32_t>(em, 0x7c);
        const float g = (float)rd<int32_t>(owner(), 0x70);
        hooks.nvn_dispatch_compute(cmd, fcvtps(a64::fdiv(n, g)), 1, 1);
    }
    // B38 / B39: f_812ac850, f_812add60
    if (info.system->compute_post.count != 0)
        walk(info.system->compute_post, [&](VfxCallbackObject* o) { hooks.callback_compute_post(o, cmd, em, info); });
    const float e8 = rd<float>(em, 0xe8);                                 // B40
    wr<uint32_t>(em, 0xdc, 0);
    wr<float>(em, 0xe0, e8);
}

void vfx_compute_pass(VfxSystem* sys, VfxCmd8 cmd, int32_t program, int32_t copy, uint64_t method_mask,
                      const VfxComputeView& vc, int32_t core, VfxComputeHooks& hooks, VfxBindHooks& bind) {
    VfxComputeInfo info{};
    info.head[0] = sys->core_slot_900[core];
    info.head[1] = sys->core_texture_918[core];
    info.head[2] = sys->value_8a8, info.head[3] = sys->value_8b0, info.head[4] = sys->value_8b8;
    info.method_mask = method_mask;
    info.view = vc.view, info.system = sys, info.camera = vc.camera;
    info.core = core, info.program = program, info.copy = copy;
    info.cache_q0 = 0, info.cache_w8 = -1, info.q80 = 0;
    info.slot_708 = (uint32_t)sys->slot_708;
    info.core_block_718 = sys->core_block_718 + (int64_t)core * 0x1d0;
    const uint8_t* t748 = reinterpret_cast<const uint8_t*>(sys->core_table_748);
    info.core_entry_748 = rd<uint64_t*>(t748, (size_t)((int64_t)core * 0x18)) + (int64_t)sys->slot_708;
    const int64_t groups = sys->compute_group_count;
    if (groups == 0) return;
    const uint8_t* g = sys->compute_groups;
    const uint8_t* end = g + groups * 0x18;
    for (int64_t k = 0; g != end; g += 0x18, k++) {
        if (sys->compute_counts[k] < 1) continue;                          // B3
        for (int64_t j = 0; j < (int64_t)sys->compute_counts[k]; j++) {   // B5 (re-read)
            VfxEmitter* em = rd<VfxEmitter* const*>(g, 0)[j];
            const uint8_t* e = reinterpret_cast<const uint8_t*>(em);
            if (e[0x24] != 1) continue;
            if (e[0x25] & 1) continue;
            walk(sys->compute_begin, [&](VfxCallbackObject* o) { hooks.callback_compute_begin(o, cmd, em, info); });
            if (sys->compute_check.count != 0) {
                bool all = true;
                walk(sys->compute_check, [&](VfxCallbackObject* o) {
                    all = hooks.callback_compute_check(o, cmd, em, info) && all;
                });
                if (all) continue;                                         // B14
            }
            if (em->kind == 2) vfx_compute_2x1(em, cmd, info, hooks, bind);   // f_805ea950
            walk(sys->compute_end, [&](VfxCallbackObject* o) { hooks.callback_compute_end(o, cmd, em, info); });
        }
    }
}

}  // namespace hr::port::vfx
