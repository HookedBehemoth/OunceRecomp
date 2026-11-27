// Verified by line on 2026-11-27 (see draw_method.h for the fixes)
// Sections (see draw_method.h for the unit):
//   vfx_group_has_emitters   0x8027be40..0x8027be8c
//   vfx_draw_by_method       0x8027bfe0..0x8027c308
//   f_8027c310 / vfx_core_texture_set 0x8027c310..0x8027c32c (inline in draw_method.h)
//   vfx_draw_scene_method    0x8027c330..0x8027c868
//   vfx_draw_method          0x8027c880..0x8027c9d4
//   draw_method_dispatch     0x8027c9e0..0x8027cdb4 (f_83539260 at 0x8027cb00 is a bare ret: not called here)
//   vfx_draw_list_reset      0x8027cdc0..0x8027cddc
//   vfx_draw_list_sort       0x8027ce10..0x8027ce6c
//   vfx_draw_list_build      0x8027ce80..0x8027d03c
// NaN: the list key's fcsel gt keeps a NaN sum (not > 0).
#include "port/vfx/draw_method.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"
#include "port/math/a64_arith.h"
#include "port/math/a64_fused.h"
#include "port/vfx/eset_draw.h"

namespace hr::port::vfx {
namespace {

/// The view set record of scene_method (cmp count, index; csel hi; umaddl)
const uint8_t* view_set_record(const VfxViewSet& views, uint32_t index) {
    return views.records + (uint64_t)(index < views.count ? index : 0) * kViewSetRecordSize;
}
/// The view set record of by_method (csel lo, then smaddl: the clamped index is sign-extended)
const uint8_t* view_set_record_signed(const VfxViewSet& views, uint32_t index) {
    return views.records + (int64_t)(int32_t)(index < views.count ? index : 0) * (int64_t)kViewSetRecordSize;
}

/// The texture table entry's current texture (cmp count, current; csel hi)
uint64_t table_texture(const VfxTextureTable& t) {
    const uint32_t i = t.count > t.current ? t.current : 0;
    return t.textures[i];
}

/// The target-set index of scene_method (B42..B57 and B48..B63): kind 0 by the method, else by the kind
uint32_t target_set_index(uint32_t kind, uint32_t method, uint8_t view_flags) {
    if (kind == 0) {
        if (method == 0x17) return 2;
        if (method == 8) return 1;
        return (view_flags >> 3) & 1;
    }
    if (kind == 3) return 2;
    if (kind == 2) return 1;
    return 0;
}

}  // namespace

// ---- vfx_group_has_emitters (0x8027be40..0x8027be8c) ----

bool vfx_group_has_emitters(const VfxSystem* sys, int32_t group, uint64_t mask) {
    const int32_t n = sys->mask_entry_count;
    if (n == 0) return false;
    // the loop runs n times (x9 = n*0x80 - 0x80 counts down; ldrsw: a negative n runs until x9 reaches 0 mod 2^64)
    for (int64_t left = (int64_t)n * 0x80 - 0x80, i = 0;; left -= 0x80, ++i) {
        if (sys->mask_entries[i].group_masks[group] & mask) return true;
        if (left == 0) return false;
    }
}

// ---- vfx_draw_by_method (0x8027bfe0..0x8027c308) ----

void vfx_draw_by_method(const VfxFogSet& fog, VfxGfxContext* gfx, uint32_t index, uint32_t method, VfxDrawView& view,
                        const VfxViewSet& views, uint32_t width, uint32_t height, VfxManager& mgr, VfxHooks& hooks) {
    if (fog.active != 1) return;
    if ((3 & ~(uint32_t)view.flags) != 0) return;                          // bics: bits 0 and 1
    const uint32_t mask = 1u << (method & 31);
    if (!(mgr.method_enable & mask)) return;
    if (!vfx_group_has_emitters(mgr.system, 0, mask) &&
        !vfx_group_has_emitters(mgr.system, vfx_last_group(mgr.system), mask))
        return;

    const uint32_t fog_index = index < fog.count ? index : 0;              // w19
    VfxSystem* sys = mgr.system;                                           // x26
    const uint8_t* rec = view_set_record_signed(views, index);
    vfx_core_slot_set(sys, hooks.core_number(), load<int32_t>(rec, 0x3be0));

    uint32_t table_index;
    if (method == 0x16) {
        const uint8_t* fog_rec = fog.records + (int64_t)(int32_t)fog_index * (int64_t)kFogRecordSize;   // smaddl
        const uint8_t* target = load<const uint8_t*>(fog_rec, 0x18);
        const int32_t tex = load<int32_t>(target, 0x68);
        vfx_core_texture_set(sys, hooks.core_number(), tex);
        table_index = 0x1d;
    } else {
        const int32_t tex = load<int32_t>(view_set_record_signed(views, index), 0xd60);
        vfx_core_texture_set(sys, hooks.core_number(), tex);
        table_index = 0x1e;
    }

    // the camera block (sp+0x10)
    VfxCameraBlock cb;
    std::memset(&cb, 0, sizeof cb);
    const uint8_t* V = view.camera;
    std::memcpy(cb.view, V + 0x480, 0x30);
    std::memcpy(cb.projection, V + 0x628, 0x40);
    const float(&m)[3][4] = cb.view;
    // 0x8027c1b8..0x8027c218: fmul, fmla, fnmadd per axis, in math/a64_arith.h's A64 operations (NaN results are A64's;
    // fnmadd negates n and a before the fused step, so an exact zero sum is +0, not -0)
    cb.eye[0] = a64::fnmadd(m[2][3], m[2][0], a64::fmadd(m[1][0], m[1][3], a64::fmul(m[0][0], m[0][3])));
    cb.eye[1] = a64::fnmadd(m[2][1], m[2][3], a64::fmadd(m[1][3], m[1][1], a64::fmul(m[0][1], m[0][3])));
    cb.eye[2] = a64::fnmadd(m[2][2], m[2][3], a64::fmadd(m[1][3], m[1][2], a64::fmul(m[0][2], m[0][3])));
    cb.width = (float)width;                                               // ucvtf
    cb.height = (float)height;
    cb.near_84 = load<float>(V, 0x6a8);                                    // stur x11 = [V+0x6a8] (8 bytes)
    cb.far_88 = load<float>(V, 0x6ac);
    cb.value_8c = load<float>(V, 0x6b4);
    cb.value_90 = load<float>(V, 0x6b0);
    cb.value_94 = load<float>(V, 0x6bc);
    cb.value_98 = load<float>(V, 0x6c8);
    cb.value_9c = load<float>(V, 0x6cc);
    cb.camera_extra = V + 0x4e0;
    cb.unk_a8 = -1;
    cb.gfx = gfx;
    cb.view_index = index;                                                 // w25, unclamped
    cb.method = method;
    cb.variation = 0;
    cb.unk_c4 = 0;
    const uint32_t ti = table_index < view.texture_table_count ? table_index : 0;
    cb.texture = table_texture(view.texture_tables[ti]);
    cb.target_d0 = -1;
    cb.target_d4 = -1;
    cb.unk_d8 = 0;
    cb.groups = view.groups;
    cb.pass_ctx = nullptr;
    cb.unk_f0 = 0;

    draw_method_dispatch(mgr, gfx, view.groups->groups, view.groups->count, mask, cb, true, hooks);
}

// ---- vfx_draw_scene_method (0x8027c330..0x8027c868) ----

void vfx_draw_scene_method(VfxDrawView& view, VfxGfxContext* gfx, const VfxViewSet& views, uint32_t method,
                           uint32_t variation, VfxPassContext* ctx, uint32_t kind, const VfxManager* gate_mgr,
                           VfxManager* mgr, VfxHooks& hooks) {
    if ((3 & ~(uint32_t)view.flags) != 0) return;
    if (!gate_mgr) return;
    const uint32_t mask = 1u << (method & 31);
    if (!(gate_mgr->method_enable & mask)) return;
    {
        const VfxGroupSet* g = view.groups;
        bool any = false;
        for (int32_t i = 0; i < g->count && !any; ++i)
            any = vfx_group_has_emitters(gate_mgr->system, g->groups[i], mask);
        if (!any && !vfx_group_has_emitters(gate_mgr->system, vfx_last_group(gate_mgr->system), mask)) return;
    }

    const VfxGroupSet* groups = view.groups;                               // [sp]
    const uint8_t view_index = view.index;                                 // w19
    const int32_t group_count = groups->count;                             // w25
    if (!mgr) return;                                                      // B39: the engine faults at 0x8027c5d8

    // the target set T and the core's slots (B9..B22, B34, B35, B46, B48..B64)
    const uint8_t* rec = view_set_record(views, view_index);
    const uint8_t* target;
    if (ctx && (ctx->flags & 0x80)) {
        uint32_t idx = 0x13;
        if (mgr->flags & kMgrAltTargets) {
            const bool b9 = kind == 0 ? (method == 0x17 || method == 8 || ((view.flags >> 3) & 1))
                                      : (kind - 2 <= 1);
            idx = b9 ? 0x15 : 0x14;
        }
        target = load<const uint8_t*>(ctx->targets, 0x20 + idx * 8);
    } else if (!(mgr->flags & kMgrAltTargets)) {
        target = rec + 0x2e0;
    } else {
        target = rec + (size_t)target_set_index(kind, method, view.flags) * 0xa18 + 0x5e0;
    }
    VfxSystem* sys = mgr->system;                                          // x28
    vfx_core_slot_set(sys, hooks.core_number(), load<int32_t>(rec, 0x4080));
    vfx_core_texture_set(sys, hooks.core_number(), load<int32_t>(target, 0x68));

    // the camera block (sp+0x20)
    VfxCameraBlock cb;
    std::memset(&cb, 0, sizeof cb);
    cb.unk_d8 = 0;
    cb.groups = groups;
    cb.width = 0;                                                          // stur xzr [sp,#0x9c]
    cb.height = 0;
    cb.value_98 = 0;
    cb.value_9c = 0;
    cb.gfx = nullptr;
    cb.unk_f0 = 0;
    cb.view_index = view_index;
    cb.method = method;
    cb.near_84 = f32_from_bits(0x3dcccccd);
    cb.far_88 = 1.0f;
    cb.value_8c = 1.0f;
    cb.value_90 = 1.0f;
    cb.variation = variation;
    cb.unk_c4 = 0;
    cb.value_94 = 1.0f;
    cb.unk_a8 = -1;
    cb.texture = 0;
    cb.target_d0 = -1;
    cb.target_d4 = -1;

    const uint32_t cam = ctx ? ctx->camera_index : 0;
    const uint8_t* R = view.camera + (size_t)cam * 0x480;
    std::memcpy(cb.view, R, 0x30);
    std::memcpy(cb.projection, R + 0x1a8, 0x40);
    const float(&m)[3][4] = cb.view;
    const float n13 = a64::fneg(m[1][3]);                                  // fneg s3
    // 0x8027c58c..0x8027c5c4: fmul, then fmls twice (fmls d, n, m = FPMulAdd(d, -n, m): a64 fmsub(n, m, d))
    cb.eye[0] = a64::fmsub(m[2][0], m[2][3], a64::fmsub(m[0][0], m[0][3], a64::fmul(n13, m[1][0])));
    cb.eye[1] = a64::fmsub(m[2][3], m[2][1], a64::fmsub(m[0][3], m[0][1], a64::fmul(n13, m[1][1])));
    cb.eye[2] = a64::fmsub(m[2][3], m[2][2], a64::fmsub(m[0][3], m[0][2], a64::fmul(n13, m[1][2])));
    cb.camera_extra = R + 0x60;

    const uint32_t mflags = mgr->flags;                                    // [x0+0x1378], x0 = mgr
    const uint32_t u = (mflags & kMgrAltTargets) ? target_set_index(kind, method, view.flags) : 0;
    const uint8_t* vr = rec + (size_t)(u * 0x4a0);                         // mul w12: 32-bit
    cb.width = load<float>(vr, 0x3a18) - load<float>(vr, 0x3a10);
    cb.height = load<float>(vr, 0x3a1c) - load<float>(vr, 0x3a14);
    cb.near_84 = load<float>(R, 0x228);
    cb.far_88 = load<float>(R, 0x22c);
    cb.value_8c = load<float>(R, 0x234);
    cb.value_90 = load<float>(R, 0x230);
    cb.value_94 = load<float>(R, 0x23c);
    cb.value_98 = load<float>(R, 0x248);
    cb.value_9c = load<float>(R, 0x24c);
    cb.gfx = gfx;                                                          // 0x8027c654
    cb.pass_ctx = ctx;                                                     // 0x8027c658
    cb.texture = table_texture(view.texture_tables[0]);
    if (ctx && (ctx->flags & 0x80)) {
        const uint32_t off = !(mflags & kMgrAltTargets) ? 0x130 : (u == 0 ? 0x140 : 0x150);
        cb.texture = ctx->texture;
        cb.target_d0 = (int8_t)ctx->targets[0x2a9];
        cb.target_d4 = (int8_t)ctx->targets[off + 0x189];
    }

    draw_method_dispatch(*mgr, gfx, groups->groups, group_count, mask, cb, (view.flags >> 2) & 1, hooks);
}

// ---- draw_method_dispatch (0x8027c9e0..0x8027cdb4) ----

void draw_method_dispatch(VfxManager& mgr, VfxGfxContext* gfx, const int32_t* groups, int32_t count, uint32_t mask,
                          VfxCameraBlock& cb, bool last_group, VfxHooks& hooks) {
    if (mgr.flags & kMgrNoDraw) return;

    const int32_t c1 = hooks.core_number();
    if (!(mgr.profile_off[c1] & 1)) {
        mgr.profile_slot[c1] = 2;
        mgr.profile_start[c1] = hooks.system_tick();
    }
    const int32_t core = hooks.core_number();                              // w23

    if (mgr.bind_function != 0) {
        if (mgr.bind_function == kSysbindSystemFunction) {
            hooks.sysbind_system(cb);
            if (cb.gfx->geometry_mode_locked != 1) {
                VfxPassContext* L = cb.pass_ctx;
                if (!L) {
                    hooks.set_geometry_processing_mode_off(cb.gfx->nvn_command_buffer);
                } else if (L->geometry_mode_dirty) {
                    L->geometry_mode_dirty = 0;
                    hooks.set_geometry_processing_mode_off(L->gfx->nvn_command_buffer);
                    if (L->flags & (1u << 14)) L->flags &= 0xffffbfffu;
                }
            }
        } else {
            hooks.system_bind_other(mgr.bind_function, mgr.system, cb);
        }
    }
    // !(flags bit 17): f_83539260(sys, cmd + 8, CB+0x30, CB, CB+0x70, bit 18, ...) is a bare ret

    // the view parameters (sp+0x20)
    VfxViewParam block;
    std::memset(&block, 0, sizeof block);
    block.near_default = f32_from_bits(0x3dcccccd);
    block.far_default = f32_from_bits(0x447a0000);
    block.fov_default[0] = f32_from_bits(0x3fc90fdb);
    block.fov_default[1] = f32_from_bits(0x3fc90fdb);
    block.unk_038 = 0;
    block.epsilon_default = f32_from_bits(0x3a83126f);
    float view_columns[4][4], projection_columns[4][4];
    for (int k = 0; k < 4; ++k) {
        for (int r = 0; r < 3; ++r) view_columns[k][r] = cb.view[r][k];
        view_columns[k][3] = 0;
        for (int r = 0; r < 4; ++r) projection_columns[k][r] = cb.projection[r][k];
    }
    const int32_t w = fcvtzs_w(cb.width), h = fcvtzs_w(cb.height);
    hooks.view_param_build(block, w > 1 ? w : 1, h > 1 ? h : 1, view_columns, projection_columns, cb.near_84,
                           cb.far_88);
    hooks.view_param_finish(block, mgr.system->view_param_finish_s0, cb.value_90);
    block.view_index = cb.view_index;
    block.unk_01c = 0;
    const VfxDrawContext ctx{&block, &cb, cb.variation};

    const uint64_t mask64 = mask;                                          // mov w25, w25
    for (int32_t k = 0; k < count; ++k)
        vfx_draw_list_build(mgr.system, (uint8_t)groups[k], mask64, mgr.eset_mask, ctx, core, hooks);
    if (last_group) {
        VfxSystem* sys = mgr.system;
        vfx_draw_list_build(sys, vfx_last_group(sys) & 0xff, mask64, mgr.eset_mask, ctx, core, hooks);
    }
    VfxSystem* sys = mgr.system;
    vfx_draw_list_sort(sys, core, hooks);
    vfx_draw_method(sys, reinterpret_cast<VfxCmd8>(gfx) + 8, sys->draw_pass, mask64, ctx, core, hooks);
    vfx_draw_list_reset(sys, core);

    const int32_t c3 = hooks.core_number();
    if (!(mgr.profile_off[c3] & 1)) {
        const uint64_t t = hooks.system_tick();
        const int32_t k = mgr.profile_slot[c3];
        mgr.profile_ticks[k] += t - mgr.profile_start[c3];
        mgr.profile_slot[c3] = -1;
    }
}

// ---- vfx_draw_list_reset / _sort (0x8027cdc0..0x8027ce6c) ----

void vfx_draw_list_reset(VfxSystem* sys, int32_t core) {
    VfxDrawEntryVector* v = sys->draw_lists[core].entries;
    v->end = v->begin;
}

void vfx_draw_list_sort(VfxSystem* sys, int32_t core, VfxHooks& hooks) {
    VfxDrawEntryVector* v = sys->draw_lists[core].entries;
    if (v->begin == v->end) return;
    // asr #4 of the byte difference, clz x (64 for 0), lsl #1, eor #0x7e
    const int64_t n = (int64_t)((uintptr_t)v->end - (uintptr_t)v->begin) >> 4;
    const uint64_t clz = n == 0 ? 64 : (uint64_t)__builtin_clzll((uint64_t)n);
    const uint64_t depth = (clz << 1) ^ 0x7e;
    hooks.draw_list_sort(v->begin, v->end, depth);
}

// ---- vfx_draw_list_build (0x8027ce80..0x8027d03c) ----

void vfx_draw_list_build(VfxSystem* sys, int32_t group, uint64_t method_mask, uint64_t group_mask,
                         const VfxDrawContext& ctx, int32_t core, VfxHooks& hooks) {
    const VfxGroupRange& range = sys->group_ranges[group];
    int64_t i = range.begin;
    if (i >= range.end) return;
    const VfxGroupEsets& ge = sys->group_esets[group];
    for (; i < (int64_t)range.end; ++i) {                                  // end re-read (ldrsw) each step
        VfxEmitterSet* e = ge.esets[i];
        if (!e) continue;
        if (e->alive != 1) continue;
        if (e->stopped & 1) continue;
        if (!(e->group_mask & group_mask)) continue;
        if (!(e->method_mask & method_mask)) continue;
        if (e->handle != -1) continue;                                     // f_81271130
        const float s9 = e->sort_offset ? *e->sort_offset : 0.0f;
        const VfxViewParam* P = ctx.view;
        const float s10 = e->sort_bias;
        const float s11 = P->sort_offset;
        VfxDrawEntryVector* v = sys->draw_lists[core].entries;
        hooks.draw_list_emplace(*v);
        VfxDrawEntry* entry = v->end - 1;                                  // x28 - 0x10
        entry->eset = e;
        float key;
        if (sys->draw_key_function) {
            const VfxDrawKeyArgs args{sys, ctx.view, ctx.camera};
            key = hooks.draw_list_key(sys->draw_key_function, e, args);
        } else {
            // 0x8027cf0c..0x8027cf24: fmul v0.4s (n the eset's axis; lane 3: eset +0xac * 0), ext #8, fadd 2s (n the
            // upper lanes), faddp, three fadd; on math/a64_arith.h, NaN results A64's
            const float l0 = a64::fmul(e->sort_axis[0], P->sort_axis[0]);
            const float l1 = a64::fmul(e->sort_axis[1], P->sort_axis[1]);
            const float l2 = a64::fmul(e->sort_axis[2], P->sort_axis[2]);
            const float l3 = a64::fmul(e->sort_axis[3], 0.0f);
            const float sum = a64::fadd(a64::fadd(l2, l0), a64::fadd(l3, l1));
            const float s0 = a64::fadd(s10, a64::fadd(s9, a64::fadd(s11, sum)));
            key = s0 > 0.0f ? 0.0f : s0;                                   // fcsel gt: NaN kept
        }
        entry->key = key;
        entry->zero = 0;
    }
}

// ---- vfx_draw_method (0x8027c880..0x8027c9d4) ----

void vfx_draw_method(VfxSystem* sys, VfxCmd8 cmd, int32_t pass, uint64_t mask, const VfxDrawContext& ctx, int32_t core,
                     VfxHooks& hooks) {
    VfxMethodInfo mi;
    std::memset(&mi, 0, sizeof mi);
    mi.core_slot = sys->core_slot_900[core];
    mi.core_texture = sys->core_texture_918[core];
    mi.value_8a8 = sys->value_8a8;
    mi.value_8b0 = sys->value_8b0;
    mi.value_8b8 = sys->value_8b8;
    mi.view = ctx.view;
    mi.system = sys;
    mi.camera = ctx.camera;
    mi.variation = ctx.variation;
    mi.cache.q0 = 0;
    std::memset(reinterpret_cast<uint8_t*>(&mi.cache) + 8, 0xff, sizeof mi.cache - 8);   // +0x50..+0x77 = -1
    mi.core_block_718 = sys->core_block_718 + (int64_t)core * 0x1d0;
    mi.core_entry_748 = sys->core_table_748[(int64_t)core * 3] + sys->slot_708;
    mi.slot_708 = (uint32_t)sys->slot_708;
    mi.core_block_760 = sys->core_block_760 + (int64_t)core * 16;

    auto count = [&] {
        const VfxDrawEntryVector* v = sys->draw_lists[core].entries;
        return (int32_t)(uint32_t)(((uintptr_t)v->end - (uintptr_t)v->begin) >> 4);
    };
    if (count() < 1) return;
    for (int64_t i = 0;; ++i) {
        VfxDrawEntry* entries = sys->draw_lists[core].entries->begin;      // re-read after every draw
        vfx_draw(entries[i].eset, cmd, pass, mask, mi, core, hooks);
        if (i + 1 >= count()) return;
    }
}

}  // namespace hr::port::vfx
