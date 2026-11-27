// Verified against model_probe_point_update 0x8050d9f0..0x8050ecf4 by line on 2026-11-27: 0 deviations fixed
// (1217 instructions, whole)
//
// The actor model component's update (a vtable entry at 0x84b6a600; no direct callers). x0 = the component C, A =
// [C+0x18] the actor, AM = [A+0x270] its model object. In order:
//   1. GameModelController_LightTimeTableParamKey (a string; its murmur3_32 hash) to f_8050ed00 for the model's unit
//      list and every child list (0x8050d9f0..0x8050dab0, 0x8050de6c..).
//   2. C+0x128 bits 19 / 20: water_volume_register_model (mode 0 / 1).
//   3. AM+0x2d0, the environment block: a record from the config's table (C+0x128 |= 0x800000, C+0xe8 = 1, C+0x120
//      |= 0x10000, C+0xa4 = the index; f_8050fb60 per unit, f_831e6570 per child), then every unit's (the model's and
//      the children's) Q+0x94 = the block's node value and, when f_80ba7590 & 1, f_80946670(its material set).
//   4. The controller parameters: a bool (key 0xfffb1039, name U) to the named material parameter [g_84caa1e8] (1.0
//      or 0.0) on the model's units and f_831f0050 on the children; the four GeneralInstanceParam floats (1.0 each
//      when absent) and the LOD coefficients (1.0 when absent).
//   5. Per unit, the model's then each child's: shape user param 7 = the four floats; then Q+0x40 =
//      LodStartDistCoef, Q+0x44 = LodMaxLevelDistScale, Q flags bit 6; C+0x128 |= 0x1000000 when the unit's
//      material set +0x2a has bit 2; model_lod_table_write.
//   6. Only while C+0xf0 == -1: a probe slot from the probe manager (vfunc +0x10) into C+0xf0, shape user param 6 =
//      {slot, 0, 0, 0} on every unit, and the slot's point (vfunc +0x18): the centre of the actor box (+0x3b8,
//      +0x3c4) through its 3x4 (+0x31c..+0x348), or, with the global flag or AM+0x3b0, the model's point. The point
//      is set on the allocating call only (0x8050e038 b.ne skips 0x8050e03c..0x8050e1ec): not each frame;
//      f_810a54c0 (the vtable entry before this one) frees the slot and resets C+0xf0 to -1, so the next call
//      allocates and sets it again. C+0xf0 is
//      -1 from the constructor f_809c53c0 (0x809c54d8) and back to -1 by f_810a54c0 (the vtable entry before this one,
//      0x84b6a5f8; 0x810a553c, only for a slot >= 1, which it then frees through the manager's vfunc +0x20): the next
//      update after that allocates and sets the point again (when f_810a54c0 runs: U).
//   7. Per model and child list: f_80511d50, f_8050ee60, f_800a8e20 (the tail, every call).
//
// What feeds hr: the slot and point (6), shape user params 6 / 7 (5, 6), Q+0x40 / +0x44 / bit 6 and Q+0x94 (the
// LOD table's inputs), and model_lod_table_write's tables. The rest is game logic behind hooks.
//
// The controller parameter object P = [[AM+0]+0x10] (null or -1: the default object g_84eb2260, built once by
// f_83ae19b0) keeps per type an array and a hash index (key murmur3_32 of the name, linear probing; the same probe
// as foliage/param_id_lookup.h's, here with a signed wrap compare). The names of the keys are found by hashing the
// image's strings (C); 0xfffb1039's name is not among them (U).
//
// The child lists (AM+0x1d0) are read as the engine reads them: the count and entries re-read each step and an index
// at or past the count reads entry 0 (csel lo).
#pragma once

#include <cstdint>

#include "port/model/lod_table_write.h"
#include "port/model/shape_item_setup_types.h"
#include "port/model/types.h"

namespace hr::port::model {

// ---- the controller parameters --------------------------------------------------------------------------------

/// The keys (murmur3_32 of the names)
namespace ControllerKey {
constexpr uint32_t kLightTimeTableParamKey = 0xe345550c;   // GameModelController_LightTimeTableParamKey (string)
constexpr uint32_t kMaterialSwitch = 0xfffb1039;           // a bool; the name U
constexpr uint32_t kGeneralInstanceParam[4] = {0x41135ccd, 0x54d26c4f, 0xda0c3444, 0x61ce2a57};   // floats
constexpr uint32_t kLodMaxLevelDistScale = 0x383b8778;     // GameModelController_LodMaxLevelDistScale (float)
constexpr uint32_t kLodStartDistCoef = 0xbddffe56;         // GameModelController_LodStartDistCoef (float)
}  // namespace ControllerKey

/// An index slot (8 bytes): key 0 is empty
struct ControllerIndexEntry {
    uint32_t key = 0;       // +0x00
    int32_t index = 0;      // +0x04: into the type's array; negative or past the count: absent
};

/// A hash index {+0 slots, +0xc capacity}
struct ControllerIndex {
    const ControllerIndexEntry* entries = nullptr;   // +0x00
    uint32_t capacity = 0;                           // +0x0c
};

/// A typed array {+0 count, +8 data}
template <class T>
struct ControllerArray {
    int32_t count = 0;      // +0x00
    const T* data = nullptr;   // +0x08
};

/// P (the fields read here)
struct ModelControllerParams {
    ControllerArray<const char*> strings;   // +0x10
    ControllerIndex string_index;           // +0x60
    ControllerArray<float> floats;          // +0x120
    ControllerIndex float_index;            // +0x150
    ControllerArray<uint8_t> bools;         // +0x198
    ControllerIndex bool_index;             // +0x1c8
};

/// The inlined probe (0x8050db08..0x8050db48 and its five copies): the key's slot or null (null entries or capacity 0:
/// null; an empty slot or a full wrap: null)
const ControllerIndexEntry* controller_index_find(const ControllerIndex& ix, uint32_t key);

/// The float results of step 4 (0x8050dc74..0x8050df24 with 0x8050e530..0x8050e558, 0x8050e7d4)
struct ControllerFloats {
    float instance_param[4] = {1, 1, 1, 1};   // sp+0x20..+0x2c: shape user param 7
    float lod_start_dist_coef = 1;            // s9: Q+0x40
    float lod_max_level_dist_scale = 1;       // s8: Q+0x44
};

/// Step 4's float lookups on P (the words and coefficients at 1.0 first, as the engine sets them before)
ControllerFloats controller_floats(const ModelControllerParams& p);

// ---- the objects ----------------------------------------------------------------------------------------------

/// [[ML+0x28] + 8·i]: the holder of a unit at +0 (one engine object in its two port views)
struct ProbeUnitRef {
    ModelUnitSetup* setup = nullptr;   // +0x00
    ModelUnit* unit = nullptr;         // +0x00 (the same object)
};

/// ML, a unit list (the model's: [AM+8] vfunc +0xf8, normally its +0x18; a child's: the child entry +0)
struct ProbeModelList {
    int32_t count = 0;                           // +0x20
    ProbeUnitRef* const* units = nullptr;        // +0x28
    const float* point = nullptr;                // +0x70: the model's point (its first 12 bytes), or null
                                                 //   (+0x228: passed to f_80511d50)
};

/// A child entry (0x28 bytes)
struct ProbeChildEntry {
    ProbeModelList* list = nullptr;   // +0x00
};

/// AM+0x1d0
struct ProbeChildList {
    int32_t count = 0;                        // +0x20
    const ProbeChildEntry* entries = nullptr;   // +0x28
};

/// [AM+0]
struct ProbeModelResource {
    const ModelControllerParams* params = nullptr;   // +0x10: null or -1: the default object
};

/// The environment block AM+0x2d0
struct ProbeEnvBlock {
    int32_t record_index = 0;   // +0x28: -1 none
    int32_t record_table = 0;   // +0x2c: 0 the config's table +0xba8, else +0xcc0
};

/// A record of the environment tables (opaque here)
struct ProbeEnvRecord;

/// [[[g_84c9e740]+0x1e8] + 0xba8 or 0xcc0]: the environment records (0x20 bytes each, the record at +0x10)
struct ProbeEnvSlot {
    ProbeEnvRecord* record = nullptr;   // +0x10
};
struct ProbeEnvTable {
    uint32_t count = 0;                      // +0xa88
    const ProbeEnvSlot* slots = nullptr;     // +0xa90
};

/// The model's engine object [AM+8] (opaque; its vfunc +0xf8 gives ML)
struct ProbeModelObject;

/// AM = [A+0x270]
struct ProbeActorModel {
    const ProbeModelResource* resource = nullptr;   // +0x00
    ProbeModelObject* object = nullptr;             // +0x08
    ProbeChildList* children = nullptr;             // +0x1d0
    ProbeEnvBlock* env = nullptr;                   // +0x2d0
    uint64_t point_from_model = 0;                  // +0x3b0: != 0: the point from the model
};

/// A = [C+0x18]
struct ProbeActor {
    ProbeActorModel* model = nullptr;   // +0x270 (the slot and point steps read it without a null check)
    float translation[3] = {};          // +0x31c
    float rows[3][3] = {};              // +0x328, +0x334, +0x340
    float box_min[3] = {};              // +0x3b8 (I: min; only the sum is read)
    float box_max[3] = {};              // +0x3c4
};

/// Bits of ProbeComponent::flags_128
namespace ProbeComponentFlag {
constexpr int kWaterVolume0Bit = 19;        // water_volume_register_model(.., 0)
constexpr int kWaterVolume1Bit = 20;        // water_volume_register_model(.., 1)
constexpr uint32_t kEnvRecord = 0x800000;   // set with an environment record
constexpr uint32_t kMaterialSetBit2 = 0x1000000;   // some unit's material set +0x2a has bit 2
}  // namespace ProbeComponentFlag

/// C (the fields read and written)
struct ProbeComponent {
    ProbeActor* actor = nullptr;   // +0x18
    int32_t env_record_index = 0;  // +0xa4: the block's index when it has a record
    uint8_t env_record_set = 0;    // +0xe8: 1 then
    int32_t probe_slot = -1;       // +0xf0: -1 until allocated
    uint32_t flags_120 = 0;        // +0x120: |= 0x10000 with a record
    uint32_t flags_128 = 0;        // +0x128: see ProbeComponentFlag
};

/// f_8050ed00's first argument (sp+0x38): the component, then the key's presence and hash
struct LightTimeTableKey {
    ProbeComponent* component = nullptr;   // +0x00
    uint8_t* present = nullptr;            // +0x08 -> sp+0x34: 1 when the key resolved
    uint32_t* hash = nullptr;              // +0x10 -> sp+0x30: murmur3_32 of the string (0 otherwise)
};

/// The globals read
struct ProbeUpdateEnv {
    const LodManagerParams* lod_manager = nullptr;      // [[g_84c9e740]+0x1e0] (also f_831f0050's and the tail's x0)
    const ProbeEnvTable* env_tables[2] = {};            // the config's +0xba8 (record_table 0), +0xcc0
    uint64_t switch_param_name = 0;                     // the 8 bytes at [g_84caa1e8] (set at run time; U)
};

/// The box {-1, -1, -1, 1, 1, 1} f_800a8e20 gets
constexpr float kTailBox[6] = {-1, -1, -1, 1, 1, 1};

// ---- hooks (integration-defined) --------------------------------------------------------------------------------

/// [AM+8] vfunc +0xf8 (0x84cd9d58, the default, returns its +0x18): ML, or null
ProbeModelList* probe_model_object_list(ProbeModelObject& object);
/// g_84eb2260, the default controller parameters (f_83ae19b0 builds it once under the guard g_84eb2bf8)
const ModelControllerParams& probe_default_controller_params();
/// f_8050ed00 0x8050ed00 (88 instructions): the light time table key on a unit list
void probe_light_time_table_apply(const LightTimeTableKey& key, ProbeModelList& list);
/// water_volume_register_model 0x808a5120 ([[[g_84c9e740]+0x1e8]+0xc60], A, mode)
void probe_water_volume_register(ProbeActor& actor, int32_t mode);
/// f_8050fb60 0x8050fb60 (148 instructions): (the record, the unit)
void probe_env_record_apply_unit(ProbeEnvRecord& record, ModelUnitSetup& unit);
/// f_831e6570 0x831e6570 (23 instructions): (the record, a child list)
void probe_env_record_apply_list(ProbeEnvRecord& record, ProbeModelList& list);
/// 0x8050e6d0..0x8050e6f4 with 0x8050eb14..0x8050ecf0: from [[E+0x20]+0x150] the walk up the nodes (+0x10, +0x18,
/// the RTTI casts g_84ca6268 / g_84ca6270) to one with +0x94 bit 0 or without a parent: its +0x78
int32_t probe_env_node_value(ProbeEnvBlock& env);
/// f_80ba7590 0x80ba7590 (65 instructions) (E): bit 0 selects f_80946670
uint32_t probe_env_block_flag(ProbeEnvBlock& env);
/// f_80946670 0x80946670 (27 instructions) (the unit's material set, 0, 0, -1)
void probe_material_set_80946670(MaterialSet* set, int32_t a, int32_t b, int32_t c);
/// f_831f0050 0x831f0050 (31 instructions) (M, a child list, the bool byte)
void probe_switch_apply_list(ProbeModelList& list, uint8_t value);
/// The unit's vfunc +0 with the type g_84ca3050 (an RTTI cast): the unit as a shape unit, or null
ModelUnitSetup* probe_unit_as_shape_unit(ModelUnitSetup& unit);
/// shape_user_param_write 0x800a8ae0 (194 instructions) (unit, k, 4 words): member 0xe + k
void shape_user_param_write(ModelUnitSetup& unit, int32_t k, const uint32_t words[4]);
/// The probe manager [[[g_84c9e740]+0x1e8]+0xc80] vfunc +0x10 (0x82d032e0): a free slot
int32_t probe_points_alloc();
/// The probe manager vfunc +0x18 (probe_points_set 0x82d03360) (slot, point)
void probe_points_set(int32_t slot, const float point[3]);
/// 0x8050e110..0x8050e138, 0x8050e790..0x8050e7c4: X = [[g_84c9e090]+0x68]; X != 0 and its entry [X+0xeb8] + 8 ·
/// [X+0xf18] (index below [X+0xeb0], count >= 1, non-null) has +0x254 == 1
bool probe_point_from_model_global();
/// f_835afb50 0x835afb50 (17 instructions) (ML)
void probe_model_point_prepare(ProbeModelList& list);
/// f_807e5bb0 0x807e5bb0 (90 instructions) (ML, out): out holds zeros on entry
void probe_model_point_compute(ProbeModelList& list, float out[3]);
/// f_80511d50 0x80511d50 (67 instructions) (M, ML, ML+0x228)
void probe_tail_80511d50(ProbeModelList& list);
/// f_8050ee60 0x8050ee60 (229 instructions) (M, ML, g_84c9ddc0, s0 = 0)
void probe_tail_8050ee60(ProbeModelList& list, float zero);
/// f_800a8e20 0x800a8e20 (441 instructions) (M, ML, box, g_84c9ddc0)
void probe_tail_800a8e20(ProbeModelList& list, const float box[6]);

// ---- the function ------------------------------------------------------------------------------------------------

/// The slot's point from the actor box (0x8050e144..0x8050e1d0): c = (max + min) · 0.5 per axis, then translation +
/// rows · c (fmadd per term)
void probe_box_centre_point(const ProbeActor& actor, float out[3]);

/// model_probe_point_update 0x8050d9f0 (C)
void model_probe_point_update(ProbeComponent& c, const ProbeUpdateEnv& env);

}  // namespace hr::port::model
