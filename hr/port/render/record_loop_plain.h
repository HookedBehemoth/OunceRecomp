// Verified against 0x800865a8..0x800865d8, 0x800894e8..0x8008b3c8 by line on 2026-11-27: 0 deviations fixed
// render_job_record 0x80084de0, its clone for job mask 0 (the "plain" record loop): 0x800865a8..0x800865d8 (entry),
//   0x800894e8..0x800896ec (the loop and the draw), 0x80089894..0x80089d20, 0x800897e4..0x80089890, 0x80089e40..
//   0x80089ef8, 0x80089f04..0x80089f10, 0x80089f84..0x80089f88, 0x80089fd8..0x80089fec, 0x8008b034..0x8008b0c8,
//   0x8008b1c0..0x8008b214, 0x8008b380..0x8008b388 (the state class bind), 0x80089d24..0x80089e3c, 0x80089f64..
//   0x80089f9c, 0x80089fe0..0x80089fe4, 0x8008b0cc..0x8008b138, 0x8008b248..0x8008b268, 0x8008b38c..0x8008b3ac (the
//   state group bind), 0x80089e54..0x80089e68, 0x80089f74..0x80089f78 (the class adjust).
//
// Translation unit: a part of render_job_record (render/job_record.{h,cpp}, the render/ neighbourhood 0x8007fe60..
// 0x800acf98). Separate file because the existing file is the verified inline clone; same likely unit (I): the
// render job recorder.
//
// A job whose mask is 0 runs this clone (job_mask_compute: no mask-function bit, no first view, PassKey::unk_0c ==
// 0xffff, no pass-word select bits, no queue bit). The sun shadow's cascade passes are such jobs (their key:
// shadow/cascade_pass_key.h). It differs from the ported inline clone (record_loop_inline) in two ways: no model
// block begin and bind, and the model's block count vfunc is called (when not the default) with its result unused.
// Its draw path after the material bind is the same sequence of operations as draw_path_choose (job_record.cpp), C
// (read operation by operation against draw_path_choose and its callees on 2026-11-27: every test, call order,
// argument and float op incl. the fused corner / rectangle ops): the gates, whole mesh and mesh kinds 0x800895c0..
// 0x800896ec, 0x80089fa0..0x8008a034, 0x8008b26c..0x8008b2a4; gate A / B, stored list, view list 0x8008a034..0x8008a214,
// 0x8008b2a8..0x8008b344, 0x8008b3b0..0x8008b3c8; the run loop 0x800896ec..0x800897e0; the occluder path 0x8008a218..
// 0x8008b030, 0x8008b218..0x8008b244, 0x8008b348..0x8008b37c. Differences: scheduling and register allocation only
// (the mode-0 rectangle's pyramid shifts x0 / y0 with lsr instead of asr: both are max(.,0), the same), so the port
// calls it.
// The two state binds (the group and the class) are ported here from this clone's copies: they set the NVN depth,
// stencil, blend, channel-mask and polygon state of each record's class, including the polygon offset per cascade.
#pragma once

#include <cstdint>

#include "port/render/job_record.h"
#include "port/render/job_record_types.h"

namespace hr::port::render {

// ---- the pass's observer (RenderPass +0x568) -----------------------------------------------------------------

/// The event the observer receives (x29-0xa8 here; pass_job_caller's sp+0x900)
struct PassObserverEvent {
    const void* holder = nullptr;        // +0x00: the job (state bind) / the pass caller's holder (begin, end)
    int32_t kind = 0;                    // +0x08: see ObserverEvent
    int32_t pass_kind = 0;               // +0x0c: the pass key's +0x34 (the cascade passes: 9 + k)
    const void* context = nullptr;       // +0x10: the draw context (state bind), else 0
    const void* state = nullptr;         // +0x18: the context's state block (ctx+0xf0) (state bind), else 0
    const void* pass = nullptr;          // +0x20: the pass (RenderPass / ViewElement)
    const void* pass_2 = nullptr;        // +0x28: 0 (state bind), the pass (begin, end)
};

/// PassObserverEvent::kind
namespace ObserverEvent {
constexpr int32_t kBegin = 0;       // pass_job_caller before pass_draw_inline
constexpr int32_t kStateClass = 2;  // the record loop's state class bind
constexpr int32_t kEnd = 4;         // pass_job_caller after pass_draw_inline
}  // namespace ObserverEvent

/// The observer object at pass+0x568: its vtable's two slots and the member function its default notify calls
struct PassObserver {
    uint64_t notify_function = 0;    // [[pass+0x568]]: slot 0, (obs, event)
    uint64_t enabled_function = 0;   // [[pass+0x568]+0x10]: slot 2, (obs) -> bit 0: notify
    const void* target = nullptr;    // +0x570 (obs+8): the member function's object (null: none)
    uint64_t member_function = 0;    // +0x578: the code address, or the vtable offset with member_adjust bit 0
    int64_t member_adjust = 0;       // +0x580: the this adjustment << 1 | virtual
    uint64_t member_vfunction = 0;   // [[target + (adjust >> 1)] + member_function]: read when member_adjust bit 0
};

/// The guest function addresses the observer's slots are compared with
struct ObserverDefaults {
    uint64_t no_observer = 0;      // g_84cb5d98: enabled_function == it: no observer, nothing called
    uint64_t always_enabled = 0;   // g_84caa400: enabled_function == it: not called, enabled
    uint64_t default_notify = 0;   // g_84caa3f8: notify_function == it: the member call inline (record loop only)
    uint64_t no_member = 0;        // g_84caa3d8: the member function == it: not called
};

/// Hook: an observer slot function (enabled_function) on the observer: bit 0 set: notify
uint32_t call_observer_enabled(uint64_t function, const PassObserver* observer);
/// Hook: an observer slot function (notify_function) on the observer with the event
void call_observer_notify(uint64_t function, const PassObserver* observer, const PassObserverEvent* event);
/// Hook: the observer's member function on its adjusted object with the event
void call_observer_member(uint64_t function, const void* object, const PassObserverEvent* event);

// ---- the state bind's inputs ---------------------------------------------------------------------------------

/// A polygon offset of RenderPass +0x4c8 + 8m (mode m: StateBindContext::polygon_offset_mode)
struct PolygonOffset {
    float units = 0;    // +0x0 (+0x4c8): the second argument of nvnCommandBufferSetPolygonOffsetClamp
    float factor = 0;   // +0x4 (+0x4cc): the first
};

/// The pass fields the binds read (RenderPass = render_job_record's x4: the view element of shadow/types.h)
struct PassBindState {
    const PolygonOffset* polygon_offsets = nullptr;   // +0x4c8: indexed by the mode (sign-extended)
    PassObserver observer;                            // +0x568
};

/// One render target's blend setup (ctx+0x118 + 6i)
struct BlendTarget {
    uint8_t src_color = 0;    // +0
    uint8_t src_alpha = 0;    // +1
    uint8_t dst_color = 0;    // +2
    uint8_t dst_alpha = 0;    // +3
    uint8_t color_eq = 0;     // +4
    uint8_t alpha_eq = 0;     // +5
};

/// NVN's DepthFunc (the values the bind stores; I: NVN's enum)
enum class DepthFunc : uint8_t { kLess = 2, kEqual = 3, kLequal = 4, kGreater = 5, kNotEqual = 6, kGequal = 7,
                                 kAlways = 8 };
/// NVN's Face (the cull face; I)
enum class CullFace : uint8_t { kNone = 0, kFront = 1, kBack = 2, kFrontAndBack = 3 };
/// NVN's PolygonMode (I)
enum class PolygonMode : uint8_t { kPoint = 0, kLine = 1, kFill = 2 };

/// The draw context's fields the binds read and write that render::DrawContext does not hold (offsets from ctx =
/// sp+0x108). The job's context setup (0x80085560..0x80085ba8, not ported) writes the inputs.
struct StateBindContext {
    uint8_t unk_3a = 0;                   // +0x3a: or-ed with group_bits (0x80089d5c)
    uint8_t polygon_offset_mode = 8;      // +0x58: the mode last loaded (8: none; the group bind resets it)
    uint8_t group_bits = 0;               // +0x59: the state group's cull / polygon / offset bits (see GroupBit)
    uint8_t unk_60 = 0xff;                // +0x60: reset to 0xff by the group bind (meaning unknown)
    int8_t cascade = 0;                   // +0x64: the pass key's +0x38 (the cascade k)
    uint32_t channel_mask = 0;            // +0x70: the render targets' channel mask, 4 bits each; 0: depth only
    uint64_t unk_78[2] = {};              // +0x78: reset to -1 by the group bind
    uint64_t unk_88[2] = {};              // +0x88: reset to -1 by the group bind
    int32_t unk_98 = -1;                  // +0x98: reset to -1 by both binds
    int32_t pass_kind = 0;                // +0x9c: the pass key's +0x34 (PassObserverEvent::pass_kind)
    float blend_color_source[4] = {};     // +0xa0: copied to blend_color by the class bind
    uint16_t unk_b2 = 0;                  // +0xb2: reset to 0 by the group bind
    uint64_t render_disabled = 0;         // +0xc0: != 0: the render was disabled; the group bind re-enables it
    int32_t unk_c8 = -1;                  // +0xc8: with render_disabled: 0 / 0: nothing to reset
    uint64_t unk_d0 = 0, unk_d8 = 0;      // +0xd0, +0xd8: reset to 0 by the group bind
    // +0xf0..: the class's state block (PassObserverEvent::state points here)
    uint8_t depth_test = 0;               // +0xf0
    uint8_t depth_write = 0;              // +0xf1
    uint8_t unk_f2 = 0;                   // +0xf2
    uint8_t stencil_test = 0;             // +0xf3: 1: the stencil values are set too
    uint32_t blend_targets = 0;           // +0xf4: bit i: target i blends
    float blend_color[4] = {};            // +0xf8
    uint32_t bound_channel_mask = 0;      // +0x10c
    uint32_t stencil_ref = 0;             // +0x110
    uint32_t stencil_value_mask = 0;      // +0x114
    BlendTarget blend[8];                 // +0x118
    float offset_factor = 0;              // +0x148
    float offset_units = 0;               // +0x14c
    float offset_clamp = 0;               // +0x150
    DepthFunc depth_func = DepthFunc::kLequal;   // +0x154
    CullFace cull_face = CullFace::kNone; // +0x155
    uint8_t unk_156 = 0;                  // +0x156
    uint8_t stencil_fail = 0;             // +0x157
    uint8_t stencil_depth_fail = 0;       // +0x158
    uint8_t stencil_depth_pass = 0;       // +0x159
    uint8_t stencil_func = 0;             // +0x15a
    PolygonMode polygon_mode = PolygonMode::kFill;   // +0x15b
    PolygonMode polygon_mode_last = PolygonMode::kFill;   // +0x15c: compared with the new mode with +0x15b
    uint8_t polygon_offset_enables = 0;   // +0x15d: bit 0: the offset on (all three enables); bits 0..2 compared
    uint8_t depth_clamp = 0;              // +0x15e
};

// ---- hooks: the NVN state calls (through the game's proc slots) ------------------------------------------------

struct NvnBlendState { uint64_t data = 0; };          // x29-0xa8
struct NvnColorState { uint32_t data = 0; };          // x29-0xc0
struct NvnChannelMaskState { uint32_t data = 0; };    // x29-0xbc
struct NvnDepthStencilState { uint64_t data = 0; };   // x29-0xb8
struct NvnPolygonState { uint32_t data = 0; };        // x29-0xc4

void nvn_blend_state_set_defaults(NvnBlendState* s);                                   // [g_84cae440]
void nvn_blend_state_set_blend_target(NvnBlendState* s, int32_t target);               // [g_84cae448]
void nvn_blend_state_set_blend_func(NvnBlendState* s, uint8_t src_color, uint8_t dst_color, uint8_t src_alpha,
                                    uint8_t dst_alpha);                                  // [g_84cae450]
void nvn_blend_state_set_blend_equation(NvnBlendState* s, uint8_t color, uint8_t alpha);  // [g_84cae458]
void nvn_color_state_set_defaults(NvnColorState* s);                                   // [g_84cae4b8]
void nvn_color_state_set_blend_enable(NvnColorState* s, int32_t target, uint8_t on);   // [g_84cae4c0]
void nvn_color_state_set_logic_op(NvnColorState* s, int32_t op);                       // [g_84cae4c8]
void nvn_command_buffer_bind_blend_state(uint64_t cmd, const NvnBlendState* s);        // [g_84cad970]
void nvn_command_buffer_bind_color_state(uint64_t cmd, const NvnColorState* s);        // [g_84cad978]
void nvn_command_buffer_set_blend_color(uint64_t cmd, const float* rgba);              // [g_84cad980]
void nvn_channel_mask_state_set_channel_mask(NvnChannelMaskState* s, int32_t target, uint8_t r, uint8_t g, uint8_t b,
                                             uint8_t a);                                 // [g_84cad1b8]
void nvn_command_buffer_bind_channel_mask_state(uint64_t cmd, const NvnChannelMaskState* s);   // [g_84cad1c0]
void nvn_depth_stencil_state_set_depth_test_enable(NvnDepthStencilState* s, uint8_t on);    // [g_84cae600]
void nvn_depth_stencil_state_set_depth_write_enable(NvnDepthStencilState* s, uint8_t on);   // [g_84cae608]
void nvn_depth_stencil_state_set_depth_func(NvnDepthStencilState* s, DepthFunc f);          // [g_84cae610]
void nvn_depth_stencil_state_set_stencil_test_enable(NvnDepthStencilState* s, uint8_t on);  // [g_84cae618]
void nvn_depth_stencil_state_set_stencil_func(NvnDepthStencilState* s, int32_t face, uint8_t func);   // [g_84cae620]
void nvn_depth_stencil_state_set_stencil_op(NvnDepthStencilState* s, int32_t face, uint8_t fail, uint8_t depth_fail,
                                            uint8_t depth_pass);                         // [g_84cae628]
void nvn_command_buffer_bind_depth_stencil_state(uint64_t cmd, const NvnDepthStencilState* s);   // [g_84cad988]
void nvn_command_buffer_set_stencil_value_mask(uint64_t cmd, int32_t face, uint32_t mask);   // [g_84cad990]
void nvn_command_buffer_set_stencil_mask(uint64_t cmd, int32_t face, uint32_t mask);         // [g_84cad998]
void nvn_command_buffer_set_stencil_ref(uint64_t cmd, int32_t face, uint32_t ref);           // [g_84cad9a0]
void nvn_polygon_state_set_cull_face(NvnPolygonState* s, CullFace f);                  // [g_84cad1c8]
void nvn_polygon_state_set_front_face(NvnPolygonState* s, int32_t f);                  // [g_84cad1d0]
void nvn_polygon_state_set_polygon_mode(NvnPolygonState* s, PolygonMode m);            // [g_84cad1d8]
void nvn_polygon_state_set_polygon_offset_enables(NvnPolygonState* s, int32_t enables);   // [g_84cad1e0]
void nvn_command_buffer_bind_polygon_state(uint64_t cmd, const NvnPolygonState* s);    // [g_84cad1e8]
void nvn_command_buffer_set_polygon_offset_clamp(uint64_t cmd, float factor, float units, float clamp);   // [g_84cad1f0]
void nvn_command_buffer_set_depth_clamp(uint64_t cmd, uint8_t on);                     // [g_84ca2dd0]
/// [[g_84cae868]](cmd, 1) = nvnCommandBufferSetRenderEnable, or the inline word 0x80010e2a when w[[g_84ca2dd8]] != 0
/// and room (0x8008b38c); cmd+0x10 = 1 stored first
void command_set_render_enable(uint64_t cmd);

// ---- the clone ----------------------------------------------------------------------------------------------

/// 0x80089d24..0x80089e3c: the state group bind (group: RecordState bit 4, only stored)
void bind_state_group_plain(DrawContext& ctx, StateBindContext& sb, uint32_t group);

/// 0x80089894..0x80089d20: the state class bind (state_class: the low 4 bits of the record state, with 0x40 or
/// StateClass::kUnadjusted or-ed in; compared by its low byte, the high bits read here)
void bind_state_class_plain(DrawContext& ctx, StateBindContext& sb, const PassBindState& pass,
                            const ObserverDefaults& observer, uint32_t state_class);

/// 0x800865a8..0x800865d8, 0x800894e8..0x800896ec: the loop over the job's records (count: the job's range)
void record_loop_plain(DrawContext& ctx, StateBindContext& sb, const PassBindState& pass,
                       const ObserverDefaults& observer, const QueueRecord* const* records, int32_t count,
                       uint32_t item_mask, uint32_t draw_flags, const RecordLoopDefaults& defaults);

}  // namespace hr::port::render
