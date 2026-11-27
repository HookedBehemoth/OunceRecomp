// Verified against 0x800865a8..0x800865d8, 0x800894e8..0x8008b3c8 by line on 2026-11-27: 0 deviations fixed
// render_job_record's mask-0 clone (the plain record loop) and its two state binds; the overview and the spans are
// in render/record_loop_plain.h. Exactness: the integer widths and signedness are the code's (the state class is a
// 32-bit value whose high bits the class bind tests; the polygon offset mode is compared as 32 bits with a zero-
// extended byte and indexes sign-extended); every store and call is in the code's order. No float arithmetic here:
// the polygon offsets and the blend color are copied.
#include "port/render/record_loop_plain.h"

namespace hr::port::render {

namespace {

/// The pass word bits the class bind reads (DrawContext::pass_word; named by their use, meaning beyond it unknown)
namespace StateWord {
constexpr uint64_t kDepthWriteOn = 1u << 2;        // or-ed into the depth write
constexpr uint64_t kNoDepthWrite = 1u << 3;        // the depth write off
constexpr uint64_t kDepthWriteBits = kDepthWriteOn | kNoDepthWrite;   // either: context flag kClassBit1 off
constexpr int kDepthWriteOnBit = 2;
constexpr int kDepthClampBit = 4;                  // the depth clamp on
constexpr int kNoDepthTestBit = 5;
constexpr uint64_t kNoDepthTest = 1u << kNoDepthTestBit;   // depth test off, func kAlways
constexpr int kReverseDepthBit = 6;                // the depth funcs kGequal / kGreater for kLequal / kLess
constexpr uint64_t kBlendSources = 0x1f000;        // any: the blend targets are DrawContext::unk_61's
constexpr int kNoStateWritesBit = 17;              // the class bind sets no NVN state (ctx+2 bit 1)
constexpr uint64_t kNoClassBit0 = 1u << 18;
}  // namespace StateWord

/// The state class bits the class bind reads (the record state's low 4 bits, | StateClass::kAdjust or kUnadjusted)
namespace ClassBit {
constexpr uint32_t kClassBit0Source = 0x6;          // any: context flag kClassBit0 (unless StateWord::kNoClassBit0)
constexpr uint32_t kNotDefaultDepthWrite = 0xffffff86u;   // none: the depth write starts on
constexpr uint32_t kBlendSources = 0x46;            // any: the blend targets are DrawContext::unk_61's
constexpr int kOffsetMode3Bit = 3;                  // the polygon offset mode 3 (passes other than 8)
constexpr int kEqualDepthBit = 31;                  // StateClass::kUnadjusted's top bit: the depth func kEqual
}  // namespace ClassBit

/// DrawContext::flags bits the binds write (meaning unknown beyond the use)
namespace BindFlag {
constexpr uint32_t kClassBit0 = 1u << 0;            // the class bind: ClassBit::kClassBit0Source
constexpr uint32_t kClassBit1 = 1u << 1;            // the class bind: no StateWord::kDepthWriteBits
constexpr uint32_t kClassBits = kClassBit0 | kClassBit1;
constexpr int kNoCullBit = 9;                       // the group bind: group bits 0..1 forced to 3 (no culling)
constexpr uint32_t kGroupCleared = 0xb000;          // bits 12, 13, 15: cleared by the group bind
}  // namespace BindFlag

/// StateBindContext::group_bits (| unk_3a)
namespace GroupBit {
constexpr uint32_t kCullBits = 0x3;      // 0: cull both, 3: none, 1 / 2: one face (kFlipCull swaps)
constexpr uint32_t kOffset = 0x4;        // the polygon offset enables
constexpr int kOffsetBit = 2;
constexpr uint32_t kFlipCull = 0x8;
constexpr int kPolygonModeShift = 4;     // bits 4..5: 1 line, 2 point, else fill
constexpr uint32_t kPolygonModeMask = 0x3;
}  // namespace GroupBit

constexpr uint8_t kPassByteEqualDepth = 4;     // DrawContext::pass_byte 4: depth func kNotEqual, depth write off
constexpr uint8_t kPassByteDepthOnly = 5;      // pass byte 5: depth write on, the func by the channel mask
constexpr uint8_t kPassByteShadow = 8;         // pass byte 8 (the sun shadow cascades): offset mode 4 + cascade
constexpr int32_t kOffsetModeShadowBase = 4;
constexpr int32_t kLogicOpCopy = 3;            // NVN LogicOp COPY (I)
constexpr int32_t kFrontFaceCcw = 1;           // NVN FrontFace CCW (I)
constexpr int32_t kFaceFrontAndBack = 3;       // the stencil calls' face
constexpr uint32_t kStencilMaskAll = 0xff;
constexpr int32_t kOffsetEnablesAll = 7;       // point | line | fill
constexpr int kBlendTargets = 8;

/// 0x80089978..0x80089990, 0x80089e6c..0x80089ef8, 0x8008b1e4..0x8008b214: the observer's state class event. A
/// non-default notify is called; the default one calls the observer's member function inline.
void observer_state_class_event(const DrawContext& ctx, StateBindContext& sb, const PassBindState& pass,
                                const ObserverDefaults& defaults) {
    const PassObserver& obs = pass.observer;
    const uint64_t enabled = obs.enabled_function;                        // [[pass+0x568]+0x10]
    if (enabled == defaults.no_observer) return;                          // 0x8008998c b.ne
    if (enabled != defaults.always_enabled) {                             // 0x80089e80
        if (!(call_observer_enabled(enabled, &obs) & 1)) return;          // 0x8008b1e8; tbz w0
    }
    PassObserverEvent event;                                              // 0x80089e84..0x80089ea8
    event.pass = ctx.pass;
    event.pass_2 = nullptr;
    event.context = &ctx;
    event.holder = ctx.job;
    event.kind = ObserverEvent::kStateClass;
    event.pass_kind = sb.pass_kind;
    event.state = &sb.depth_test;                                         // [sp+0x60] = ctx+0xf0
    const uint64_t notify = obs.notify_function;                          // [[pass+0x568]]
    if (notify != defaults.default_notify) {                              // 0x80089ebc
        call_observer_notify(notify, &obs, &event);                       // 0x8008b204
        return;
    }
    if (obs.target == nullptr) return;                                    // 0x80089ec4
    const int64_t adjust = obs.member_adjust;
    uint64_t fn = obs.member_function;
    const uint64_t is_virtual = (uint64_t)adjust & 1;
    if ((is_virtual | fn) == 0) return;                                   // 0x80089ed8
    const void* object = static_cast<const uint8_t*>(obs.target) + (adjust >> 1);   // add x0, x9, x11, asr #1
    if (is_virtual) fn = obs.member_vfunction;                            // 0x8008b20c
    if (fn == defaults.no_member) return;                                 // 0x80089ef0
    call_observer_member(fn, object, &event);                             // 0x8008b204
}

}  // namespace

/// The state group bind. It re-enables rendering when the context had it disabled, then derives from the group bits
/// (the context's, | unk_3a; all cull bits when kNoCullBit) the polygon offset enable bit, the cull face and the
/// polygon mode, storing each only when it changed. Finally it invalidates the class state (class 0xff, offset mode
/// 8) so the class bind runs and reloads the offsets. The group value itself is only stored (ctx+0x5b).
void bind_state_group_plain(DrawContext& ctx, StateBindContext& sb, uint32_t group) {
    // 0x80089d24..0x80089d4c, 0x8008b0cc..0x8008b114: the render enable
    const int32_t c8 = sb.unk_c8;
    const uint64_t disabled = sb.render_disabled;
    ctx.state_group = (int8_t)(uint8_t)group;                             // strb w10, [sp, #0x163]
    uint32_t nothing = c8 == 0;
    if (disabled != 0) nothing = 0;
    if (!(nothing & 1)) {
        if (disabled != 0) command_set_render_enable(ctx.job->command_buffer);   // 0x8008b0d4..0x8008b0fc / 0x8008b38c
        sb.render_disabled = 0;
        sb.unk_c8 = -1;
    }
    // 0x80089d50..0x80089da4: the offset enable bit (bits 0..2 compared with it, bit 0 written)
    uint32_t bits = sb.group_bits;
    const uint32_t flags = ctx.flags;
    if (flags >> BindFlag::kNoCullBit & 1) bits |= GroupBit::kCullBits;   // 0x80089fe0
    bits = bits | sb.unk_3a;
    const uint32_t offset = bits & GroupBit::kOffset;
    const uint32_t enables = sb.polygon_offset_enables;
    bool update = ((enables ^ (offset >> GroupBit::kOffsetBit)) & 1) != 0;
    if (!update) update = (((uint32_t)(offset != 0) ^ ((enables & 2) >> 1)) & 1) != 0;
    if (!update) update = (uint32_t)(offset != 0) != ((enables & 4) >> 2);
    if (update) sb.polygon_offset_enables = (uint8_t)((enables & 0xfe) | (offset >> GroupBit::kOffsetBit));
    // 0x80089da8..0x80089dc0, 0x80089f64..0x80089f9c, 0x8008b248..0x8008b268: the cull face
    uint32_t cull;
    const uint32_t c = bits & GroupBit::kCullBits;
    if (c == 0) cull = (uint32_t)CullFace::kFrontAndBack;
    else if (c == 3) cull = (uint32_t)CullFace::kNone;
    else if (c == 1) cull = (bits & GroupBit::kFlipCull) == 0 ? (uint32_t)CullFace::kBack : (uint32_t)CullFace::kFront;
    else cull = (bits & GroupBit::kFlipCull) != 0 ? (uint32_t)CullFace::kBack : (uint32_t)CullFace::kFront;
    if (cull != (uint32_t)sb.cull_face) sb.cull_face = (CullFace)cull;
    // 0x80089dc4..0x80089df4, 0x8008b118..0x8008b138: the polygon mode
    const uint32_t m = bits >> GroupBit::kPolygonModeShift & GroupBit::kPolygonModeMask;
    uint32_t mode;
    if (m == 1) mode = (uint32_t)PolygonMode::kLine;
    else if (m == 2) mode = (uint32_t)PolygonMode::kPoint;
    else mode = (uint32_t)PolygonMode::kFill;
    bool same = mode == (uint32_t)sb.polygon_mode_last;
    if (mode != (uint32_t)sb.polygon_mode) same = false;
    if (!same) {
        sb.polygon_mode = (PolygonMode)mode;
        sb.polygon_mode_last = (PolygonMode)mode;
    }
    // 0x80089df8..0x80089e30: the class state invalidated
    sb.unk_b2 = 0;
    const uint32_t cleared = flags & ~BindFlag::kGroupCleared;
    sb.polygon_offset_mode = 8;
    ctx.state_class = 0xff;
    sb.unk_60 = 0xff;
    sb.unk_d0 = 0;
    sb.unk_d8 = 0;
    sb.unk_78[0] = ~0ull;
    sb.unk_78[1] = ~0ull;
    sb.unk_88[0] = ~0ull;
    sb.unk_88[1] = ~0ull;
    sb.unk_98 = -1;
    ctx.flags = cleared;
}

/// The state class bind. Phases: the class's depth state from the pass word, the pass byte, the class bits and the
/// channel mask (depth test, write, func, clamp), the blend targets and color; the observer's event; the polygon
/// offset mode (pass byte 8: 4 + the cascade, so each sun shadow cascade takes its own offsets from the pass) and,
/// when it changed, the offsets; then, unless the pass word says not to, every NVN state object is built and bound
/// (blend per target, color, blend color, channel masks, depth / stencil, polygon, offset clamp, depth clamp).
void bind_state_class_plain(DrawContext& ctx, StateBindContext& sb, const PassBindState& pass,
                            const ObserverDefaults& observer, uint32_t state_class) {
    // 0x80089894..0x800898c8: the context's class bits
    const uint64_t word = ctx.pass_word;
    const uint32_t bit0_source = state_class & ClassBit::kClassBit0Source;   // ands w24, w20, #6
    ctx.state_class = (uint8_t)state_class;
    uint32_t bit0 = bit0_source != 0;
    if (word & StateWord::kNoClassBit0) bit0 = 0;
    const uint32_t bit1 = (word & StateWord::kDepthWriteBits) != 0 ? 0u : BindFlag::kClassBit1;   // 0x80089fd8
    ctx.flags = (bit1 | (ctx.flags & ~BindFlag::kClassBits)) | bit0;
    // 0x800898cc..0x80089934, 0x8008b034..0x8008b070, 0x8008b1c0, 0x8008b380: the depth func and write
    uint32_t func = (word >> StateWord::kReverseDepthBit & 1) ? (uint32_t)DepthFunc::kGequal : (uint32_t)DepthFunc::kLequal;
    uint32_t write = (state_class & ClassBit::kNotDefaultDepthWrite) == 0;
    if (state_class >> ClassBit::kEqualDepthBit & 1) func = (uint32_t)DepthFunc::kEqual;   // 0x80089f84
    const uint8_t pass_byte = ctx.pass_byte;
    const uint32_t channels = sb.channel_mask;                           // ldr w9, [sp, #0x178]
    if (pass_byte == kPassByteDepthOnly) {                               // 0x8008b048
        uint32_t with = (uint32_t)DepthFunc::kLequal, without = (uint32_t)DepthFunc::kLess;
        if (word >> StateWord::kReverseDepthBit & 1) {                   // 0x8008b380
            with = (uint32_t)DepthFunc::kGequal;
            without = (uint32_t)DepthFunc::kGreater;
        }
        func = channels == 0 ? without : with;                           // csel w11, w11, w10, eq
        write = 1;
    } else {
        if (pass_byte == kPassByteEqualDepth) {                          // 0x8008b03c
            func = (uint32_t)DepthFunc::kNotEqual;
            write = 0;
        }
        func = channels != 0 ? func : (uint32_t)DepthFunc::kLess;        // 0x80089904 csel ne
        if ((word >> StateWord::kReverseDepthBit & 1) && channels == 0) func = (uint32_t)DepthFunc::kGreater;   // 0x8008b1c0
    }
    if (word & StateWord::kNoDepthTest) write = 0;                       // 0x80089918
    const uint32_t test = (word & StateWord::kNoDepthTest) == 0;         // cset w12, eq
    write = write | (uint32_t)((word & StateWord::kDepthWriteOn) >> StateWord::kDepthWriteOnBit);
    sb.depth_test = (uint8_t)test;
    if (word & StateWord::kNoDepthWrite) write = 0;
    sb.depth_write = (uint8_t)write;
    if (word >> StateWord::kNoDepthTestBit & 1) func = (uint32_t)DepthFunc::kAlways;   // 0x80089fe8
    // 0x80089938..0x80089974: the clamp, the blend targets and color
    const uint32_t clamp = (uint32_t)(word >> StateWord::kDepthClampBit & 1);
    const bool blend_word = (word & StateWord::kBlendSources) != 0;
    const uint8_t targets = ctx.unk_61;
    sb.bound_channel_mask = channels;
    sb.depth_func = (DepthFunc)(uint8_t)func;
    sb.depth_clamp = (uint8_t)clamp;
    const bool blend = blend_word || (state_class & ClassBit::kBlendSources) != 0;   // ccmp w10, #0, #0, eq; csel ne
    sb.blend_targets = blend ? targets : 0u;
    for (int i = 0; i < 4; i++) sb.blend_color[i] = sb.blend_color_source[i];   // ldp / stp (16 bytes)
    // 0x80089978..0x8008998c: the observer
    observer_state_class_event(ctx, sb, pass, observer);
    // 0x80089990..0x800899cc, 0x80089e40..0x80089e50, 0x8008b1c8: the polygon offset mode
    int32_t mode;
    if (pass_byte == kPassByteShadow) {
        mode = (int32_t)sb.cascade + kOffsetModeShadowBase;              // ldrsb; add w8, w8, #4
    } else {
        mode = (bit0_source & 0xff) != 0 ? 2 : 1;                        // cinc ne
        if (state_class >> ClassBit::kOffsetMode3Bit & 1) mode = 3;
    }
    if ((uint32_t)mode != (uint32_t)sb.polygon_offset_mode) {            // ldrb; cmp w8, w9
        sb.polygon_offset_mode = (uint8_t)mode;
        const PolygonOffset& o = pass.polygon_offsets[mode];             // x9 + w8, sxtw #3
        const float factor = o.factor;                                   // [+0x4cc]
        const float units = o.units;                                     // [+0x4c8]
        sb.offset_clamp = 0.0f;                                          // str wzr
        sb.offset_factor = factor;
        sb.offset_units = units;
    }
    // 0x800899d0..0x80089d10: the NVN state
    if (!(word >> StateWord::kNoStateWritesBit & 1)) {                   // ldrb [sp+0x10a]; tbnz #1
        const uint64_t cmd = ctx.job->command_buffer;
        NvnBlendState blend_state;
        NvnColorState color;
        nvn_blend_state_set_defaults(&blend_state);
        nvn_color_state_set_defaults(&color);
        if (sb.blend_targets != 0) {                                     // 0x80089a0c -> 0x80089f04
            for (int32_t i = 0; i < kBlendTargets; i++) {                // 0x800897e4..0x80089890
                if (!(sb.blend_targets >> i & 1)) continue;
                const BlendTarget& t = sb.blend[i];
                nvn_color_state_set_blend_enable(&color, i, 1);
                nvn_blend_state_set_blend_target(&blend_state, i);
                nvn_blend_state_set_blend_func(&blend_state, t.src_color, t.dst_color, t.src_alpha, t.dst_alpha);
                nvn_blend_state_set_blend_equation(&blend_state, t.color_eq, t.alpha_eq);
                nvn_command_buffer_bind_blend_state(cmd, &blend_state);
            }
        }
        nvn_color_state_set_logic_op(&color, kLogicOpCopy);              // 0x80089a10
        nvn_command_buffer_bind_color_state(cmd, &color);
        nvn_command_buffer_set_blend_color(cmd, sb.blend_color);
        NvnChannelMaskState mask;                                        // 0x80089a58..0x80089b94: 4 bits per target
        for (int32_t i = 0; i < kBlendTargets; i++) {
            const uint32_t m = sb.bound_channel_mask >> (4 * i);
            nvn_channel_mask_state_set_channel_mask(&mask, i, (uint8_t)(m & 1), (uint8_t)(m >> 1 & 1),
                                                    (uint8_t)(m >> 2 & 1), (uint8_t)(m >> 3 & 1));
        }
        nvn_command_buffer_bind_channel_mask_state(cmd, &mask);
        NvnDepthStencilState ds;                                         // 0x80089b98..0x80089c4c
        nvn_depth_stencil_state_set_depth_test_enable(&ds, sb.depth_test);
        nvn_depth_stencil_state_set_depth_write_enable(&ds, sb.depth_write);
        nvn_depth_stencil_state_set_depth_func(&ds, sb.depth_func);
        nvn_depth_stencil_state_set_stencil_test_enable(&ds, sb.stencil_test);
        nvn_depth_stencil_state_set_stencil_func(&ds, kFaceFrontAndBack, sb.stencil_func);
        nvn_depth_stencil_state_set_stencil_op(&ds, kFaceFrontAndBack, sb.stencil_fail, sb.stencil_depth_fail,
                                               sb.stencil_depth_pass);
        nvn_command_buffer_bind_depth_stencil_state(cmd, &ds);
        if (sb.stencil_test == 1) {                                      // 0x8008b074..0x8008b0c4
            nvn_command_buffer_set_stencil_value_mask(cmd, kFaceFrontAndBack, sb.stencil_value_mask);
            nvn_command_buffer_set_stencil_mask(cmd, kFaceFrontAndBack, kStencilMaskAll);
            nvn_command_buffer_set_stencil_ref(cmd, kFaceFrontAndBack, sb.stencil_ref);
        }
        NvnPolygonState poly;                                            // 0x80089c5c..0x80089cd8
        nvn_polygon_state_set_cull_face(&poly, sb.cull_face);
        nvn_polygon_state_set_front_face(&poly, kFrontFaceCcw);
        nvn_polygon_state_set_polygon_mode(&poly, sb.polygon_mode);
        nvn_polygon_state_set_polygon_offset_enables(&poly, (sb.polygon_offset_enables & 1) ? kOffsetEnablesAll : 0);
        nvn_command_buffer_bind_polygon_state(cmd, &poly);
        nvn_command_buffer_set_polygon_offset_clamp(cmd, sb.offset_factor, sb.offset_units, sb.offset_clamp);
        nvn_command_buffer_set_depth_clamp(cmd, sb.depth_clamp);
    }
    sb.unk_98 = -1;                                                      // 0x80089d14..0x80089d1c
}

/// The plain loop. Per record in the pass (its pass mask & the key's item mask): rebind the state group and class
/// when they change, call the model's block count vfunc when it is not the default (its result unused), then either
/// let the item draw itself (a non-default drawer) or, below the item's LOD limit, set the geometry mode, bind the
/// material (draw_material_bind: the pass byte's program, for the cascades the depth-only one) and draw by the path
/// choice, adding the triangles. The exit 0x80086694 (the job's end) is the caller's.
void record_loop_plain(DrawContext& ctx, StateBindContext& sb, const PassBindState& pass,
                       const ObserverDefaults& observer, const QueueRecord* const* records, int32_t count,
                       uint32_t item_mask, uint32_t draw_flags, const RecordLoopDefaults& defaults) {
    if (count < 1) return;                                               // 0x800865b0
    const int64_t end = (int64_t)(uint32_t)count;
    int64_t i = 0;
    while (true) {
        // 0x800894f4..0x80089530: the record's pass, state group and class
        const QueueRecord& record = *records[i];
        if ((record.pass_mask & item_mask) == 0) {
            ++i;                                                         // 0x800894e8
            if (i == end) return;
            continue;
        }
        uint32_t state = record.state;
        const uint32_t group = state >> RecordState::kGroupBit & 1;
        uint32_t pass_mask = record.pass_mask;
        if ((int32_t)group != (int32_t)ctx.state_group) {                // ldrsb; 0x80089514
            bind_state_group_plain(ctx, sb, group);
            state = record.state;                                        // 0x80089e34 (reloaded)
            pass_mask = record.pass_mask;
        }
        uint32_t state_class = state & RecordState::kClassMask;
        if (ctx.state_class_mask & pass_mask) {                          // 0x80089524
            if (state >> RecordState::kClassAdjustBit & 1)
                state_class |= (ctx.flags >> StateClass::kAdjustShift) & StateClass::kAdjust;   // 0x80089e58
            else state_class |= StateClass::kUnadjusted;                 // 0x80089f74
        }
        if (ctx.state_class != (uint8_t)state_class)                     // cmp w8, w20, uxtb
            bind_state_class_plain(ctx, sb, pass, observer, state_class);
        // 0x80089534..0x80089550, 0x80089efc: the model's block count vfunc (result unused)
        const ShapeItem& item = *record.item;
        const DrawModel& model = *item.model;
        if (model.blocks_per_view_function != defaults.blocks_per_view_function) model_blocks_per_view(&model);
        ++i;
        // 0x80089564..0x8008965c, 0x8008966c..0x80089680, 0x80089f14..0x80089f60: the draw
        const uint32_t lod = record.state >> RecordState::kLodShift & RecordState::kLodMask;
        if (item.drawer != defaults.item_drawer) {
            item_draw_self(&item, &ctx, lod, draw_flags);                // 0x8008967c
        } else if (lod < (uint32_t)(item.lod_limit_bits >> ShapeItem::kLodLimitShift & ShapeItem::kLodLimitMask)) {
            const uint8_t mode = item.shape->geometry_mode;
            if (mode != ctx.geometry_mode) {                             // 0x800895a0
                ctx.geometry_mode = mode;
                command_set_geometry_mode(ctx.job->command_buffer, mode);   // 0x80089f30
                if (mode == GeometryMode::kMode1 || (ctx.flags & ContextFlag::kGeometryMode1))   // 0x80089f40 ccmp
                    ctx.flags = (ctx.flags & ~ContextFlag::kGeometryMode1) |
                                (mode == GeometryMode::kMode1 ? ContextFlag::kGeometryMode1 : 0u);
            }
            if (draw_material_bind(&ctx, &item, 0) & 1) {                // 0x800895b8
                int32_t triangles = 0;
                if (draw_path_choose(ctx, item, lod, draw_flags, &triangles))   // the clone's copy: 0x800895c0..
                    ctx.triangle_count = ctx.triangle_count + triangles; // 0x80089650..0x80089658
            }
        }
        if (i == end) return;                                            // 0x80089660 (0x80086694)
    }
}

}  // namespace hr::port::render
