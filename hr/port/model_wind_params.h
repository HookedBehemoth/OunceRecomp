// Verified against 0x82dfb5d0 .. 0x82dfb6d8, 0x82dfbca8 .. 0x82dfbcb8, 0x82dfbd20 .. 0x82dfbd2c, 0x82dfc08c .. 0x82dfc2c8, 0x82dfca8c, 0x82dfcb1c .. 0x82dfcb28, 0x82dfcd3c .. 0x82dfcd48 by line on 2026-11-27: 1 deviation fixed, 1 listed
//   Fixed: model_wind_params_update: the model count ML+0x20 is read once before each write loop (ldr w19 at
//   0x82dfc208 / 0x82dfc278), not on every iteration. Checked: w26 / s10 / s11 have no writer in the list loop
//   0x82dfb6d8 .. 0x82dfbcb8 besides the vector block (callee-saved over the blr at 0x82dfbbd0).
//   Listed: the guard at 0x82dfc12c .. 0x82dfc174 (first use stores g_84c9dbd8 + 0x10 into [g_84ca5b28]) is not
//   ported; chemical_type_id is an input.
// The per-actor wind words of a model's materials: p_world_wind_affect_ratio (c5 +0x35c) and the second wind word
// (I: p_local_wind_intensity), in model_component_calc 0x82dfa8a0.
//
//   0x82dfb5d0..0x82dfb6d8 (inside the component list loop, which runs to 0x82dfbcb8): the average vector v
//   0x82dfc08c..0x82dfc2c8, 0x82dfca8c, 0x82dfcb1c, 0x82dfcb24, 0x82dfcd3c: the ratio, |v|, the gates, the writes
//
// Caller: model_component_calc (the component a0 = x27 there; the list head at x25 = the same component). The rest of
// that function is not ported; these two pieces read only the fields below (C: the registers w26, s10, s11 that carry
// v are not written between 0x82dfb6d8 and 0x82dfc1a8; d9 / s8 are the ratio / |v| from 0x82dfc17c).
//
// Fields read (offset, owner; docs/graphics/blocks-camera.md "c5 +0x35c" has the prose):
//   comp+0x18 q → actor; actor+0x270 q A                                                          game logic
//   A+0x08 q U: vfunc +0xf8 (default g_84cd9d58: ML = [U+0x18]) the model list ML                engine (model)
//   ML+0x20 w the count, ML+0x28 q → q[i] → q the ModelUnit                                     engine (model)
//   [[g_84c9e740]+0x1e0] q non-zero (U: a system that must exist)                                game logic
//   comp+0x28 q → +0x150 q the first ChemicalParam node n (no null check)                       game logic (param)
//   n+0x10 q, n+0x18 q r (r+0 q the parent, r+0xc w its generation), n+0x20 w, b n+0x69 bit 0
//   (the node holds its own values), f n+0x64 (I: GlobalWindAffectRatio, default 1.0)            game logic (param)
//   A+0x460 q D: w D+0xa8 bit 14, f D+0x11c4 (the scale)                                         game logic (U what)
//   A+0x1b0 q G: w G+0x154 bit 1 (both words 0)                                                  game logic (U what)
//   comp+0x15c f, comp+0x160 f: the caches (read and written)                                    the component
//   comp+0x40 the list sentinel, +0x48 the head, w +0x54 the link offset; element E = [link - off + 0x10]:
//   b E+0x261 (signed), the record E+0x70 + 0xf8 b (b in 0..1, else E+0x70): f +0x28, +0x2c, +0x30   game logic
//   g_84caa238, g_84caa228 q: the two params' names (static data, the f_809856a0 name)               static
//
// hr: no counterpart; hr/model.cpp 92 keeps the bfres value (STOPGAP(world-wind-affect-ratio)), 0 on the HF trees,
// flags and Player_Child, where the game writes 1.0.
#pragma once

#include <cstdint>

#include "port/material_param_set.h"

namespace hr::port {

struct WindParamNode;

/// The ChemicalParam node's parent link control block (r)
struct WindParamLink {
    const void* q00_object = nullptr;
    uint32_t w0c_generation = 0;
};

/// A game::component::ChemicalParam node (I: the field visitor chemical_param_fields_visit 0x82d48ab0)
struct WindParamNode {
    uint64_t q10 = 0;
    const WindParamLink* q18 = nullptr;
    uint32_t w20 = 0;
    float f64_ratio = 1.0f;     // GlobalWindAffectRatio (I)
    uint8_t b69 = 0;            // bit 0: holds its own values
};

/// One element record of the component's list (E+0x70 + 0xf8 b): the vector at +0x28
struct WindListRecord {
    uint32_t w28_x = 0;         // read as bits first (0x7fc00000: no vector), then as a float
    float f2c_y = 0, f30_z = 0;
};

/// One list element E: b E+0x261 picks the record
struct WindListElement {
    int8_t b261 = 0;
    const WindListRecord* r70[2] = {nullptr, nullptr};   // E+0x70, E+0x70 + 0xf8
};

/// A+0x460 (D)
struct WindScaleSource {
    uint32_t wa8 = 0;
    float f11c4 = 1.0f;
};

/// The model list ML
struct WindModelList {
    int32_t w20_count = 0;
    MatModelUnit* const* q28_units = nullptr;   // [[ML+0x28] + 8 i] → +0 (the double load at 0x82dfc22c, 0x82dfc230)
};

/// A = [actor+0x270] and the rest of the inputs
struct WindInputs {
    bool have_a = false;                       // A != 0
    bool have_u = false;                       // [A+8] != 0
    uint64_t u_vf_f8 = 0x0;                    // [[A+8]]+0xf8; equal to default_vf_f8: ML = [U+0x18]
    uint64_t default_vf_f8 = 0x1;              // [g_84cd9d58]
    WindModelList* u_q18 = nullptr;            // [U+0x18]
    bool system_e740 = false;                  // [[g_84c9e740]+0x1e0] != 0
    const WindParamNode* node = nullptr;       // [[comp+0x28]+0x150]
    const void* chemical_type_id = nullptr;    // g_84ca5b28 after its guard (g_84c9dbd8 + 0x10)
    const WindScaleSource* d = nullptr;        // [A+0x460]
    bool have_g = false;                       // [A+0x1b0] != 0
    uint32_t g_w154 = 0;
    uint64_t name_ratio = 0;                   // [g_84caa238]
    uint64_t name_local = 0;                   // [g_84caa228]
};

/// HOOK (virtual) [[A+8]] vfunc +0xf8 when not the default: the model list (null: nothing is written)
WindModelList* hook_model_list_get(uint64_t fn);

/// HOOK (virtual) the parent object's vfunc 0 (object, &g_84ca5b28): the object as a ChemicalParam node, or null
const WindParamNode* hook_chemical_param_cast(const void* object, const void* type_id);

/// The vector state the list walk leaves (w26 bits, s11, s10)
struct WindVector {
    uint32_t x_bits = 0x7fc00000u;   // the default NaN: no vector yet
    float y = 0, z = 0;
};

/// 0x82dfb5d0..0x82dfb6d8: the vector over the list's elements, in list order
WindVector wind_vector_average(const WindListElement* const* elements, int count);

/// 0x82dfc08c..0x82dfc2c8: the ratio and |v| written to every material of the actor's models, with the caches
void model_wind_params_update(const WindInputs& in, const WindVector& v, float& cache_15c, float& cache_160);

}  // namespace hr::port
