// The scene's environment values: a value by its index, blended while the settings change.
#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_CloudScroll.h"
#include "gsys/gsys_EnvPaletteName.h"
#include "nn/os/os_Mutex.h"
#include "sead/sead_SafeString.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

template <typename T>
struct ParamResource;
struct RmScene;
struct WorldParam;

/// One set of environment settings (game logic). (Slots 0 to 5 are not used here.)
struct EnvValueSource {
    virtual ~EnvValueSource() = default;
    virtual void unkSlot10() = 0;
    virtual void unkSlot18() = 0;
    virtual void unkSlot20() = 0;
    virtual void unkSlot28() = 0;
    virtual bool GetFlag(s32 index, u32 kind) const = 0;                  // +0x30
    virtual f32 GetValue(s32 index, u32 kind) const = 0;                  // +0x38
    virtual nn::util::Float3 GetVector(s32 index, u32 kind) const = 0;    // +0x40
    virtual nn::util::Float4 GetColor(s32 index, u32 kind) const = 0;     // +0x48
};

/// How two settings' values are blended (f_803e7020 tells an index's)
enum class EnvBlendType : s32 {
    Linear = 0,
    Step = 2,
    Luminance = 3,   // colors only
    Log = 4,
    Power = 5,
};
EnvBlendType GetEnvBlendType(s32 index);
/// The value between two settings' (0: the previous, 1: the next)
f32 BlendEnvValues(EnvBlendType type, f32 previous, f32 next, f32 blend);

/// The settings in use: the blend goes from the previous ones to the next ones.
struct SceneEnvValues {
    void* pHeap = nullptr;
    u8 reserved008[8] = {};
    EnvValueSource* pBase = nullptr;       // +0x10: null: every value is 1
    EnvValueSource* pNext = nullptr;       // +0x18: null: the base
    EnvValueSource* pPrevious = nullptr;   // +0x20: null: the base
    nn::os::MutexType mutex;               // +0x28
    EnvPaletteName nextName;               // +0x48
    EnvPaletteName previousName;           // +0x168
    u8 jumps = 0;                          // +0x288: the frame's: the palette comes at once
    u8 pad289[3] = {};
    f32 blend = 0.0f;                      // +0x28c: 0: the previous, 1: the next

    /// Blends on to the frame's palette and updates the settings in use (wm_palette_select_update)
    void Update(const EnvPaletteRequest& request);

    f32 Get(s32 index, u32 kind);
    /// Gray when there are no settings
    nn::util::Float4 GetColor(s32 index, u32 kind);
    /// 0 when there are no settings
    nn::util::Float3 GetVector(s32 index, u32 kind);
    /// (a flag never blends: the next settings')
    bool GetFlag(s32 index, u32 kind);

private:
    f32 Blend(s32 index, u32 kind) const;
    void BlendByWeight(const EnvPaletteRequest& request);
    void BlendBySpeed(const EnvPaletteRequest& request);
    void Push(const EnvPaletteName& name);
    void Load(EnvValueSource** ppSource, const EnvPaletteName& name);
};
static_assert(NN_OFFSETOF(SceneEnvValues, previousName) == 0x168);
static_assert(NN_OFFSETOF(SceneEnvValues, mutex) == 0x28);
static_assert(NN_OFFSETOF(SceneEnvValues, blend) == 0x28c);

/// The settings of a name, in the heap (null: there is no such palette), and their end (not ported)
EnvValueSource* CreateEnvValueSource(const EnvPaletteName& name, void* pHeap);
void DestroyEnvValueSource(EnvValueSource* pSource);
/// The frame of the settings in use and of the scene's own (f_808a45b0, f_834378d0)
void UpdateEnvValueSources(SceneEnvValues& values, const EnvPaletteRequest& request);

extern const agl::utl::ParameterTypeId EnvSettingsParamTypeId;

/// The parameter resource of the second value object's settings. The number in a name is the index the game asks with.
/// setsXX: whether the settings have the group of values with the flag index XX.
struct EnvSettingsParam : agl::utl::InheritedParameterObj<EnvSettingsParam> {
    u8 reserved028[0x10] = {};
    nn::util::Float4 color3a{};       // +0x038
    nn::util::Float3 vector38{};      // +0x048
    f32 value36 = 0.0f;               // +0x054
    f32 value3e = 0.0f;               // +0x058
    f32 value3c = 0.0f;               // +0x05c
    f32 value3d = 0.0f;               // +0x060
    f32 value62 = 0.0f;               // +0x064
    f32 value61 = 0.0f;               // +0x068
    f32 value60 = 0.0f;               // +0x06c
    f32 value29 = 0.0f;               // +0x070
    nn::util::Float4 color28{};       // +0x074
    f32 value2b = 0.0f;               // +0x084
    f32 value2a = 0.0f;               // +0x088
    f32 value27 = 0.0f;               // +0x08c
    f32 value31 = 0.0f;               // +0x090
    nn::util::Float4 color30{};       // +0x094
    f32 value32 = 0.0f;               // +0x0a4
    f32 value2f = 0.0f;               // +0x0a8
    nn::util::Float3 vector51{};      // +0x0ac
    nn::util::Float3 vector50{};      // +0x0b8
    f32 value01 = 0.0f;               // +0x0c4
    f32 value03 = 0.0f;               // +0x0c8
    f32 value05 = 0.0f;               // +0x0cc
    f32 value23 = 0.0f;               // +0x0d0
    f32 value07 = 0.0f;               // +0x0d4
    f32 value0b = 0.0f;               // +0x0d8
    f32 value09 = 0.0f;               // +0x0dc
    f32 value4d = 0.0f;               // +0x0e0
    f32 value4c = 0.0f;               // +0x0e4
    f32 value4b = 0.0f;               // +0x0e8
    f32 value49 = 0.0f;               // +0x0ec
    f32 value48 = 0.0f;               // +0x0f0
    f32 value46 = 0.0f;               // +0x0f4
    f32 value41 = 0.0f;               // +0x0f8
    f32 value42 = 0.0f;               // +0x0fc
    nn::util::Float3 vector44{};      // +0x100
    u8 reserved10c[0x4] = {};
    f32 value5e = 0.0f;               // +0x110
    f32 value4e = 0.0f;               // +0x114
    nn::util::Float4 color66{};       // +0x118
    u8 reserved128[0x10] = {};
    f32 value13 = 0.0f;               // +0x138
    f32 value1b = 0.0f;               // +0x13c
    f32 value12 = 0.0f;               // +0x140
    f32 value18 = 0.0f;               // +0x144
    f32 value20 = 0.0f;               // +0x148
    f32 value1a = 0.0f;               // +0x14c
    f32 value22 = 0.0f;               // +0x150
    f32 value19 = 0.0f;               // +0x154
    f32 value21 = 0.0f;               // +0x158
    f32 value0e = 0.0f;               // +0x15c
    f32 value15 = 0.0f;               // +0x160
    f32 value1d = 0.0f;               // +0x164
    f32 value17 = 0.0f;               // +0x168
    f32 value1f = 0.0f;               // +0x16c
    f32 value16 = 0.0f;               // +0x170
    f32 value1e = 0.0f;               // +0x174
    f32 value0f = 0.0f;               // +0x178
    f32 value11 = 0.0f;               // +0x17c
    f32 value10 = 0.0f;               // +0x180
    u8 reserved184[0x4] = {};
    f32 value5a = 0.0f;               // +0x188
    nn::util::Float4 color5b{};       // +0x18c
    f32 value57 = 0.0f;               // +0x19c
    f32 value56 = 0.0f;               // +0x1a0
    u8 reserved1a4[0x1c] = {};
    u8 sets4f = 0;                    // +0x1c0
    u8 sets00 = 0;                    // +0x1c1
    u8 sets02 = 0;                    // +0x1c2
    u8 sets04 = 0;                    // +0x1c3
    u8 reserved1c4[0x1] = {};
    u8 sets24 = 0;                    // +0x1c5
    u8 sets25 = 0;                    // +0x1c6
    u8 sets2c = 0;                    // +0x1c7
    u8 sets2d = 0;                    // +0x1c8
    u8 sets33 = 0;                    // +0x1c9
    u8 sets52 = 0;                    // +0x1ca
    u8 sets63 = 0;                    // +0x1cb
    u8 sets67 = 0;                    // +0x1cc
    u8 sets53 = 0;                    // +0x1cd
    u8 sets54 = 0;                    // +0x1ce
    u8 sets06 = 0;                    // +0x1cf
    u8 sets0a = 0;                    // +0x1d0
    u8 sets08 = 0;                    // +0x1d1
    u8 sets3f = 0;                    // +0x1d2
    u8 sets43 = 0;                    // +0x1d3
    u8 sets4a = 0;                    // +0x1d4
    u8 sets47 = 0;                    // +0x1d5
    u8 sets34 = 0;                    // +0x1d6
    u8 sets39 = 0;                    // +0x1d7
    u8 sets37 = 0;                    // +0x1d8
    u8 sets35 = 0;                    // +0x1d9
    u8 sets3b = 0;                    // +0x1da
    u8 sets5f = 0;                    // +0x1db
    u8 sets26 = 0;                    // +0x1dc
    u8 sets2e = 0;                    // +0x1dd
    u8 sets45 = 0;                    // +0x1de
    u8 sets5d = 0;                    // +0x1df
    u8 sets0c = 0;                    // +0x1e0
    u8 reserved1e1[0x2] = {};
    u8 sets14 = 0;                    // +0x1e3
    u8 sets1c = 0;                    // +0x1e4
    u8 sets0d = 0;                    // +0x1e5
    u8 ownSets00 = 0;                 // +0x1e6
    u8 ownValue01 = 0;                // +0x1e7
    u8 ownSets02 = 0;                 // +0x1e8
    u8 ownValue03 = 0;                // +0x1e9
    u8 ownSets04 = 0;                 // +0x1ea
    u8 ownValue05 = 0;                // +0x1eb
    u8 reserved1ec[0x2] = {};
    u8 ownSets06 = 0;                 // +0x1ee
    u8 ownValue07 = 0;                // +0x1ef
    u8 ownSets08 = 0;                 // +0x1f0
    u8 ownValue09 = 0;                // +0x1f1
    u8 ownSets0a = 0;                 // +0x1f2
    u8 ownValue0b = 0;                // +0x1f3
    u8 reserved1f4[0x2] = {};
    u8 ownSets0c = 0;                 // +0x1f6
    u8 ownSets0d = 0;                 // +0x1f7
    u8 ownValue0e = 0;                // +0x1f8
    u8 ownValue0f = 0;                // +0x1f9
    u8 ownValue10 = 0;                // +0x1fa
    u8 ownValue11 = 0;                // +0x1fb
    u8 ownValue12 = 0;                // +0x1fc
    u8 ownValue13 = 0;                // +0x1fd
    u8 ownSets14 = 0;                 // +0x1fe
    u8 ownValue15 = 0;                // +0x1ff
    u8 ownValue16 = 0;                // +0x200
    u8 ownValue17 = 0;                // +0x201
    u8 ownValue18 = 0;                // +0x202
    u8 ownValue19 = 0;                // +0x203
    u8 ownValue1a = 0;                // +0x204
    u8 ownValue1b = 0;                // +0x205
    u8 ownSets1c = 0;                 // +0x206
    u8 ownValue1d = 0;                // +0x207
    u8 ownValue1e = 0;                // +0x208
    u8 ownValue1f = 0;                // +0x209
    u8 ownValue20 = 0;                // +0x20a
    u8 ownValue21 = 0;                // +0x20b
    u8 ownValue22 = 0;                // +0x20c
    u8 ownValue23 = 0;                // +0x20d
    u8 ownSets24 = 0;                 // +0x20e
    u8 ownSets25 = 0;                 // +0x20f
    u8 ownSets26 = 0;                 // +0x210
    u8 ownValue27 = 0;                // +0x211
    u8 ownColor28 = 0;                // +0x212
    u8 ownValue29 = 0;                // +0x213
    u8 ownValue2a = 0;                // +0x214
    u8 ownValue2b = 0;                // +0x215
    u8 ownSets2c = 0;                 // +0x216
    u8 ownSets2d = 0;                 // +0x217
    u8 ownSets2e = 0;                 // +0x218
    u8 ownValue2f = 0;                // +0x219
    u8 ownColor30 = 0;                // +0x21a
    u8 ownValue31 = 0;                // +0x21b
    u8 ownValue32 = 0;                // +0x21c
    u8 ownSets33 = 0;                 // +0x21d
    u8 ownSets34 = 0;                 // +0x21e
    u8 ownSets35 = 0;                 // +0x21f
    u8 ownValue36 = 0;                // +0x220
    u8 ownSets37 = 0;                 // +0x221
    u8 ownVector38 = 0;               // +0x222
    u8 ownSets39 = 0;                 // +0x223
    u8 ownColor3a = 0;                // +0x224
    u8 ownSets3b = 0;                 // +0x225
    u8 ownValue3c = 0;                // +0x226
    u8 ownValue3d = 0;                // +0x227
    u8 ownValue3e = 0;                // +0x228
    u8 ownSets3f = 0;                 // +0x229
    u8 reserved22a[0x1] = {};
    u8 ownValue41 = 0;                // +0x22b
    u8 ownValue42 = 0;                // +0x22c
    u8 ownSets43 = 0;                 // +0x22d
    u8 ownVector44 = 0;               // +0x22e
    u8 ownSets45 = 0;                 // +0x22f
    u8 ownValue46 = 0;                // +0x230
    u8 ownSets47 = 0;                 // +0x231
    u8 ownValue48 = 0;                // +0x232
    u8 ownValue49 = 0;                // +0x233
    u8 ownSets4a = 0;                 // +0x234
    u8 ownValue4b = 0;                // +0x235
    u8 ownValue4c = 0;                // +0x236
    u8 ownValue4d = 0;                // +0x237
    u8 ownValue4e = 0;                // +0x238
    u8 ownSets4f = 0;                 // +0x239
    u8 ownVector50 = 0;               // +0x23a
    u8 ownVector51 = 0;               // +0x23b
    u8 ownSets52 = 0;                 // +0x23c
    u8 ownSets53 = 0;                 // +0x23d
    u8 ownSets54 = 0;                 // +0x23e
    u8 reserved23f[0x1] = {};
    u8 ownValue56 = 0;                // +0x240
    u8 ownValue57 = 0;                // +0x241
    u8 reserved242[0x2] = {};
    u8 ownValue5a = 0;                // +0x244
    u8 ownColor5b = 0;                // +0x245
    u8 reserved246[0x2] = {};
    u8 ownSets5d = 0;                 // +0x248
    u8 ownValue5e = 0;                // +0x249
    u8 ownSets5f = 0;                 // +0x24a
    u8 ownValue60 = 0;                // +0x24b
    u8 ownValue61 = 0;                // +0x24c
    u8 ownValue62 = 0;                // +0x24d
    u8 ownSets63 = 0;                 // +0x24e
    u8 reserved24f[0x2] = {};
    u8 ownColor66 = 0;                // +0x251
    u8 ownSets67 = 0;                 // +0x252
    u8 reserved253[0x5] = {};
};
static_assert(NN_OFFSETOF(EnvSettingsParam, color3a) == 0x38);
static_assert(NN_OFFSETOF(EnvSettingsParam, vector44) == 0x100);
static_assert(NN_OFFSETOF(EnvSettingsParam, color5b) == 0x18c);
static_assert(NN_OFFSETOF(EnvSettingsParam, sets4f) == 0x1c0);
static_assert(NN_OFFSETOF(EnvSettingsParam, sets0d) == 0x1e5);
static_assert(NN_OFFSETOF(EnvSettingsParam, ownSets00) == 0x1e6);
static_assert(NN_OFFSETOF(EnvSettingsParam, ownSets67) == 0x252);
/// EnvSettingsParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&EnvSettingsParamTypeId,
                                 agl::utl::Inherit<&EnvSettingsParam::sets00, &EnvSettingsParam::ownSets00>,
                                 agl::utl::Inherit<&EnvSettingsParam::value01, &EnvSettingsParam::ownValue01>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets02, &EnvSettingsParam::ownSets02>,
                                 agl::utl::Inherit<&EnvSettingsParam::value03, &EnvSettingsParam::ownValue03>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets04, &EnvSettingsParam::ownSets04>,
                                 agl::utl::Inherit<&EnvSettingsParam::value05, &EnvSettingsParam::ownValue05>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets06, &EnvSettingsParam::ownSets06>,
                                 agl::utl::Inherit<&EnvSettingsParam::value07, &EnvSettingsParam::ownValue07>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets08, &EnvSettingsParam::ownSets08>,
                                 agl::utl::Inherit<&EnvSettingsParam::value09, &EnvSettingsParam::ownValue09>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets0a, &EnvSettingsParam::ownSets0a>,
                                 agl::utl::Inherit<&EnvSettingsParam::value0b, &EnvSettingsParam::ownValue0b>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets0c, &EnvSettingsParam::ownSets0c>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets0d, &EnvSettingsParam::ownSets0d>,
                                 agl::utl::Inherit<&EnvSettingsParam::value0e, &EnvSettingsParam::ownValue0e>,
                                 agl::utl::Inherit<&EnvSettingsParam::value0f, &EnvSettingsParam::ownValue0f>,
                                 agl::utl::Inherit<&EnvSettingsParam::value10, &EnvSettingsParam::ownValue10>,
                                 agl::utl::Inherit<&EnvSettingsParam::value11, &EnvSettingsParam::ownValue11>,
                                 agl::utl::Inherit<&EnvSettingsParam::value12, &EnvSettingsParam::ownValue12>,
                                 agl::utl::Inherit<&EnvSettingsParam::value13, &EnvSettingsParam::ownValue13>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets14, &EnvSettingsParam::ownSets14>,
                                 agl::utl::Inherit<&EnvSettingsParam::value15, &EnvSettingsParam::ownValue15>,
                                 agl::utl::Inherit<&EnvSettingsParam::value16, &EnvSettingsParam::ownValue16>,
                                 agl::utl::Inherit<&EnvSettingsParam::value17, &EnvSettingsParam::ownValue17>,
                                 agl::utl::Inherit<&EnvSettingsParam::value18, &EnvSettingsParam::ownValue18>,
                                 agl::utl::Inherit<&EnvSettingsParam::value19, &EnvSettingsParam::ownValue19>,
                                 agl::utl::Inherit<&EnvSettingsParam::value1a, &EnvSettingsParam::ownValue1a>,
                                 agl::utl::Inherit<&EnvSettingsParam::value1b, &EnvSettingsParam::ownValue1b>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets1c, &EnvSettingsParam::ownSets1c>,
                                 agl::utl::Inherit<&EnvSettingsParam::value1d, &EnvSettingsParam::ownValue1d>,
                                 agl::utl::Inherit<&EnvSettingsParam::value1e, &EnvSettingsParam::ownValue1e>,
                                 agl::utl::Inherit<&EnvSettingsParam::value1f, &EnvSettingsParam::ownValue1f>,
                                 agl::utl::Inherit<&EnvSettingsParam::value20, &EnvSettingsParam::ownValue20>,
                                 agl::utl::Inherit<&EnvSettingsParam::value21, &EnvSettingsParam::ownValue21>,
                                 agl::utl::Inherit<&EnvSettingsParam::value22, &EnvSettingsParam::ownValue22>,
                                 agl::utl::Inherit<&EnvSettingsParam::value23, &EnvSettingsParam::ownValue23>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets24, &EnvSettingsParam::ownSets24>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets25, &EnvSettingsParam::ownSets25>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets26, &EnvSettingsParam::ownSets26>,
                                 agl::utl::Inherit<&EnvSettingsParam::value27, &EnvSettingsParam::ownValue27>,
                                 agl::utl::Inherit<&EnvSettingsParam::color28, &EnvSettingsParam::ownColor28>,
                                 agl::utl::Inherit<&EnvSettingsParam::value29, &EnvSettingsParam::ownValue29>,
                                 agl::utl::Inherit<&EnvSettingsParam::value2a, &EnvSettingsParam::ownValue2a>,
                                 agl::utl::Inherit<&EnvSettingsParam::value2b, &EnvSettingsParam::ownValue2b>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets2c, &EnvSettingsParam::ownSets2c>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets2d, &EnvSettingsParam::ownSets2d>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets2e, &EnvSettingsParam::ownSets2e>,
                                 agl::utl::Inherit<&EnvSettingsParam::value2f, &EnvSettingsParam::ownValue2f>,
                                 agl::utl::Inherit<&EnvSettingsParam::color30, &EnvSettingsParam::ownColor30>,
                                 agl::utl::Inherit<&EnvSettingsParam::value31, &EnvSettingsParam::ownValue31>,
                                 agl::utl::Inherit<&EnvSettingsParam::value32, &EnvSettingsParam::ownValue32>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets33, &EnvSettingsParam::ownSets33>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets34, &EnvSettingsParam::ownSets34>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets35, &EnvSettingsParam::ownSets35>,
                                 agl::utl::Inherit<&EnvSettingsParam::value36, &EnvSettingsParam::ownValue36>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets37, &EnvSettingsParam::ownSets37>,
                                 agl::utl::Inherit<&EnvSettingsParam::vector38, &EnvSettingsParam::ownVector38>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets39, &EnvSettingsParam::ownSets39>,
                                 agl::utl::Inherit<&EnvSettingsParam::color3a, &EnvSettingsParam::ownColor3a>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets3b, &EnvSettingsParam::ownSets3b>,
                                 agl::utl::Inherit<&EnvSettingsParam::value3c, &EnvSettingsParam::ownValue3c>,
                                 agl::utl::Inherit<&EnvSettingsParam::value3d, &EnvSettingsParam::ownValue3d>,
                                 agl::utl::Inherit<&EnvSettingsParam::value3e, &EnvSettingsParam::ownValue3e>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets3f, &EnvSettingsParam::ownSets3f>,
                                 agl::utl::Inherit<&EnvSettingsParam::value41, &EnvSettingsParam::ownValue41>,
                                 agl::utl::Inherit<&EnvSettingsParam::value42, &EnvSettingsParam::ownValue42>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets43, &EnvSettingsParam::ownSets43>,
                                 agl::utl::Inherit<&EnvSettingsParam::vector44, &EnvSettingsParam::ownVector44>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets45, &EnvSettingsParam::ownSets45>,
                                 agl::utl::Inherit<&EnvSettingsParam::value46, &EnvSettingsParam::ownValue46>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets47, &EnvSettingsParam::ownSets47>,
                                 agl::utl::Inherit<&EnvSettingsParam::value48, &EnvSettingsParam::ownValue48>,
                                 agl::utl::Inherit<&EnvSettingsParam::value49, &EnvSettingsParam::ownValue49>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets4a, &EnvSettingsParam::ownSets4a>,
                                 agl::utl::Inherit<&EnvSettingsParam::value4b, &EnvSettingsParam::ownValue4b>,
                                 agl::utl::Inherit<&EnvSettingsParam::value4c, &EnvSettingsParam::ownValue4c>,
                                 agl::utl::Inherit<&EnvSettingsParam::value4d, &EnvSettingsParam::ownValue4d>,
                                 agl::utl::Inherit<&EnvSettingsParam::value4e, &EnvSettingsParam::ownValue4e>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets4f, &EnvSettingsParam::ownSets4f>,
                                 agl::utl::Inherit<&EnvSettingsParam::vector50, &EnvSettingsParam::ownVector50>,
                                 agl::utl::Inherit<&EnvSettingsParam::vector51, &EnvSettingsParam::ownVector51>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets52, &EnvSettingsParam::ownSets52>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets53, &EnvSettingsParam::ownSets53>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets54, &EnvSettingsParam::ownSets54>,
                                 agl::utl::Inherit<&EnvSettingsParam::value56, &EnvSettingsParam::ownValue56>,
                                 agl::utl::Inherit<&EnvSettingsParam::value57, &EnvSettingsParam::ownValue57>,
                                 agl::utl::Inherit<&EnvSettingsParam::value5a, &EnvSettingsParam::ownValue5a>,
                                 agl::utl::Inherit<&EnvSettingsParam::color5b, &EnvSettingsParam::ownColor5b>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets5d, &EnvSettingsParam::ownSets5d>,
                                 agl::utl::Inherit<&EnvSettingsParam::value5e, &EnvSettingsParam::ownValue5e>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets5f, &EnvSettingsParam::ownSets5f>,
                                 agl::utl::Inherit<&EnvSettingsParam::value60, &EnvSettingsParam::ownValue60>,
                                 agl::utl::Inherit<&EnvSettingsParam::value61, &EnvSettingsParam::ownValue61>,
                                 agl::utl::Inherit<&EnvSettingsParam::value62, &EnvSettingsParam::ownValue62>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets63, &EnvSettingsParam::ownSets63>,
                                 agl::utl::Inherit<&EnvSettingsParam::color66, &EnvSettingsParam::ownColor66>,
                                 agl::utl::Inherit<&EnvSettingsParam::sets67, &EnvSettingsParam::ownSets67>>
InheritedValues(const EnvSettingsParam*) { return {}; }

/// The settings already worked out, with the groups of values they set
struct EnvSettingsResult {
    static constexpr u64 Sets00 = 1ull << 0;
    static constexpr u64 Sets02 = 1ull << 1;
    static constexpr u64 Sets04 = 1ull << 2;
    static constexpr u64 Sets06 = 1ull << 3;
    static constexpr u64 Sets08 = 1ull << 4;
    static constexpr u64 Sets0a = 1ull << 5;
    static constexpr u64 Sets0c = 1ull << 6;
    static constexpr u64 Sets0d = 1ull << 7;
    static constexpr u64 Sets14 = 1ull << 8;
    static constexpr u64 Sets1c = 1ull << 9;
    static constexpr u64 Sets24 = 1ull << 10;
    static constexpr u64 Sets25 = 1ull << 11;
    static constexpr u64 Sets2c = 1ull << 12;
    static constexpr u64 Sets2d = 1ull << 13;
    static constexpr u64 Sets26 = 1ull << 14;
    static constexpr u64 Sets2e = 1ull << 15;
    static constexpr u64 Sets33 = 1ull << 16;
    static constexpr u64 Sets34 = 1ull << 17;
    static constexpr u64 Sets35 = 1ull << 18;
    static constexpr u64 Sets37 = 1ull << 19;
    static constexpr u64 Sets39 = 1ull << 20;
    static constexpr u64 Sets3b = 1ull << 21;
    static constexpr u64 Sets3f = 1ull << 22;
    static constexpr u64 Sets43 = 1ull << 23;
    static constexpr u64 Sets45 = 1ull << 24;
    static constexpr u64 Sets47 = 1ull << 25;
    static constexpr u64 Sets4a = 1ull << 26;
    static constexpr u64 Sets4f = 1ull << 27;
    static constexpr u64 Sets52 = 1ull << 28;
    static constexpr u64 Sets53 = 1ull << 29;
    static constexpr u64 Sets54 = 1ull << 30;
    static constexpr u64 Sets5d = 1ull << 31;
    static constexpr u64 Sets5f = 1ull << 32;
    static constexpr u64 Sets63 = 1ull << 33;
    static constexpr u64 Sets67 = 1ull << 34;

    nn::util::Float4 color28{};      // +0x00
    nn::util::Float4 color30{};      // +0x10
    nn::util::Float4 color5b{};      // +0x20
    nn::util::Float4 color3a{};      // +0x30
    nn::util::Float4 color66{};      // +0x40
    u8 reserved050[0x20] = {};
    nn::util::Float3 vector44{};     // +0x70
    nn::util::Float3 vector50{};     // +0x7c
    nn::util::Float3 vector51{};     // +0x88
    nn::util::Float3 vector38{};     // +0x94
    u8 reserved0a0[0xc] = {};
    f32 value01 = 0.0f;               // +0x0ac
    f32 value03 = 0.0f;               // +0x0b0
    f32 value05 = 0.0f;               // +0x0b4
    f32 value07 = 0.0f;               // +0x0b8
    f32 value09 = 0.0f;               // +0x0bc
    f32 value0b = 0.0f;               // +0x0c0
    f32 value0e = 0.0f;               // +0x0c4
    f32 value0f = 0.0f;               // +0x0c8
    f32 value10 = 0.0f;               // +0x0cc
    f32 value11 = 0.0f;               // +0x0d0
    f32 value12 = 0.0f;               // +0x0d4
    f32 value13 = 0.0f;               // +0x0d8
    f32 value15 = 0.0f;               // +0x0dc
    f32 value16 = 0.0f;               // +0x0e0
    f32 value17 = 0.0f;               // +0x0e4
    f32 value18 = 0.0f;               // +0x0e8
    f32 value19 = 0.0f;               // +0x0ec
    f32 value1a = 0.0f;               // +0x0f0
    f32 value1b = 0.0f;               // +0x0f4
    f32 value1d = 0.0f;               // +0x0f8
    f32 value1e = 0.0f;               // +0x0fc
    f32 value1f = 0.0f;               // +0x100
    f32 value20 = 0.0f;               // +0x104
    f32 value21 = 0.0f;               // +0x108
    f32 value22 = 0.0f;               // +0x10c
    f32 value23 = 0.0f;               // +0x110
    f32 value27 = 0.0f;               // +0x114
    f32 value29 = 0.0f;               // +0x118
    f32 value2a = 0.0f;               // +0x11c
    f32 value2b = 0.0f;               // +0x120
    f32 value2f = 0.0f;               // +0x124
    f32 value31 = 0.0f;               // +0x128
    f32 value32 = 0.0f;               // +0x12c
    f32 value36 = 0.0f;               // +0x130
    f32 value3c = 0.0f;               // +0x134
    f32 value3d = 0.0f;               // +0x138
    f32 value3e = 0.0f;               // +0x13c
    f32 value41 = 0.0f;               // +0x140
    f32 value42 = 0.0f;               // +0x144
    f32 value46 = 0.0f;               // +0x148
    f32 value48 = 0.0f;               // +0x14c
    f32 value49 = 0.0f;               // +0x150
    f32 value4b = 0.0f;               // +0x154
    f32 value4c = 0.0f;               // +0x158
    f32 value4d = 0.0f;               // +0x15c
    f32 value4e = 0.0f;               // +0x160
    f32 value56 = 0.0f;               // +0x164
    f32 value57 = 0.0f;               // +0x168
    f32 value5a = 0.0f;               // +0x16c
    f32 value5e = 0.0f;               // +0x170
    f32 value60 = 0.0f;               // +0x174
    f32 value61 = 0.0f;               // +0x178
    f32 value62 = 0.0f;               // +0x17c
    u64 flags = 0;                   // +0x180: Sets*
};
static_assert(NN_OFFSETOF(EnvSettingsResult, vector44) == 0x70);
static_assert(NN_OFFSETOF(EnvSettingsResult, flags) == 0x180);

struct EnvSettingsResource {
    u8 reserved000[0x150] = {};
    const EnvSettingsParam* pParam = nullptr;   // +0x150
};
static_assert(NN_OFFSETOF(EnvSettingsResource, pParam) == 0x150);

/// One of the second value object's settings
struct EnvSettings {
    const EnvSettingsResult* pResult = nullptr;       // +0x000: null: the resource's
    const EnvSettingsResource* pResource = nullptr;   // +0x008
    sead::FixedSafeString<0x100> name;                // +0x010: of the settings, empty: none
    nn::util::Float4 defaultColor{};                  // +0x120: without a result and a resource

    /// Whether the settings have the group of values with this flag index (no for an index that is not a flag)
    bool HasFlag(s32 index) const;
    nn::util::Float4 GetColor(s32 index) const;       // black for an index that is not a color
    nn::util::Float3 GetVector(s32 index) const;      // 0 for an index that is not a vector
    bool HasValue(s32 index) const;
    f32 GetValue(s32 index) const;                    // 0 for an index that is not a value
    bool IsSet() const { return pResult != nullptr || GetParam() != nullptr; }
    /// The settings with this name: a result of the manager's, or with usesFile the file's (f_811f6b40, not ported)
    void Load(const sead::SafeString& settingsName, bool usesFile);
    void Clear();

private:
    /// A value of the result when there is one, else the parameters' (0 without them)
    template <f32 EnvSettingsParam::*OfParam>
    f32 GetValueOf(f32 EnvSettingsResult::*pOfResult) const;
    template <nn::util::Float4 EnvSettingsParam::*OfParam>
    nn::util::Float4 GetColorOf(nn::util::Float4 EnvSettingsResult::*pOfResult) const;
    template <nn::util::Float3 EnvSettingsParam::*OfParam>
    nn::util::Float3 GetVectorOf(nn::util::Float3 EnvSettingsResult::*pOfResult) const;
    /// Whether the result has the group's flag, else whether the parameters set the group
    template <u8 EnvSettingsParam::*Sets>
    bool HasGroup(u64 flag) const {
        if (pResult != nullptr) return (pResult->flags & flag) != 0;
        if (pResource == nullptr || pResource->pParam == nullptr) return false;
        return (pResource->pParam->Inherited<Sets>() & 1) != 0;
    }
    const EnvSettingsParam* GetParam() const { return pResource != nullptr ? pResource->pParam : nullptr; }
};
static_assert(sizeof(EnvSettings) == 0x130);

/// How two of these settings' values are blended
EnvBlendType GetEnvSettingsBlendType(s32 index);

/// The scene's second value object: settings on top of the scene's
struct EnvValues448 {
    EnvSettings next;        // +0x000
    EnvSettings previous;    // +0x130
    f32 blend = 0.0f;        // +0x260

    /// 0 when neither sets the value (f_803e57d0; the kind is not read)
    f32 Get(s32 index, u32 kind) const;
    /// White when neither sets the color
    nn::util::Float4 GetColor(s32 index) const;
    /// 0 when neither sets the vector
    nn::util::Float3 GetVector(s32 index) const;
    /// Whether one of them has the flag
    bool HasFlag(s32 index) const { return next.HasFlag(index) || previous.HasFlag(index); }
    /// Blends between two settings, loading the ones that are not there yet
    void Set(const sead::SafeString& previousName, const sead::SafeString& nextName, f32 weight, bool usesFile);
};
static_assert(NN_OFFSETOF(EnvSettings, defaultColor) == 0x120);
static_assert(NN_OFFSETOF(EnvValues448, previous) == 0x130);
static_assert(NN_OFFSETOF(EnvValues448, blend) == 0x260);

/// The scene's world parameters.
struct EnvWorldParams {
    /// The adjusted values' indices
    enum Adjusted : s32 {
        Adjusted_1 = 1,
        Adjusted_2 = 2,
        Adjusted_Exposure = 0xd,
        Adjusted_11 = 0x11,
        Adjusted_12 = 0x12,
        Adjusted_13 = 0x13,
    };

    static constexpr u32 Flag_Active = 1u << 1;
    static constexpr u32 Flag_SunIsUp = 1u << 2;
    static constexpr u32 Flag_MoonIsUp = 1u << 3;
    static constexpr u32 Flag_ShowsSun = 1u << 4;
    static constexpr u32 Flag_ShowsMoon = 1u << 5;
    static constexpr u32 Flag_A18Replaced = 1u << 6;
    static constexpr u32 Flag_SunInClouds = 1u << 7;         // the same two for what the clouds hide
    static constexpr u32 Flag_MoonInClouds = 1u << 8;
    static constexpr u32 Flag_WasSunInClouds = 1u << 9;      // the frame before
    static constexpr u32 Flag_WasMoonInClouds = 1u << 10;
    static constexpr u32 Flag_ShowsSkyObject = 1u << 11;
    static constexpr u32 Flag_LightOverridden = 1u << 12;    // the override settings gave the main light's direction

    u8 reserved000[8] = {};
    nn::os::MutexType mutex;      // +0x8
    u32 flags = 0;                // +0x28
    u8 pad02c[4] = {};
    const ParamResource<WorldParam>* pParamResource = nullptr;   // +0x30
    nn::util::Float3 sunAxis{};   // +0x38: the sun turns about it
    nn::util::Float3 moonAxis{};  // +0x44
    nn::util::Float3 noonBase{};  // +0x50: what is turned: where the sun rises
    u8 pad05c[4] = {};
    SceneEnvValues values;        // +0x60
    CloudScroll clouds;           // +0x2f0
    EnvValues448 values448;       // +0x448
    f32 adjustedExposure = 0.0f;  // +0x6b0: in EV
    f32 exposure = 0.0f;          // +0x6b4: in EV

    /// 0 for any other index
    f32 GetAdjusted(s32 index, RmScene& scene);

private:
    f32 GetExposure(RmScene& scene);
};
static_assert(NN_OFFSETOF(EnvWorldParams, noonBase) == 0x50);
static_assert(NN_OFFSETOF(EnvWorldParams, values) == 0x60);
static_assert(NN_OFFSETOF(EnvWorldParams, clouds) == 0x2f0);
static_assert(NN_OFFSETOF(EnvWorldParams, values448) == 0x448);
static_assert(NN_OFFSETOF(EnvWorldParams, exposure) == 0x6b4);

}  // namespace gsys
