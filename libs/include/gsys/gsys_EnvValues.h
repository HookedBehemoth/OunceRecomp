// The scene's environment values: a value by its index, blended while the settings change.
#pragma once

#include "agl/agl_Parameter.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"

namespace gsys {

struct RmScene;

/// One set of environment settings (game logic). (Slots 0 to 6 are not used here.)
struct EnvValueSource {
    virtual ~EnvValueSource() = default;
    virtual void unkSlot10() = 0;
    virtual void unkSlot18() = 0;
    virtual void unkSlot20() = 0;
    virtual void unkSlot28() = 0;
    virtual void unkSlot30() = 0;
    virtual f32 GetValue(s32 index, u32 kind) const = 0;   // +0x38
};

/// How two settings' values are blended (f_803e7020 tells an index's)
enum class EnvBlendType : s32 {
    Linear = 0,
    Step = 2,
    Log = 4,
    Power = 5,
};
EnvBlendType GetEnvBlendType(s32 index);
/// The value between two settings' (0: the previous, 1: the next)
f32 BlendEnvValues(EnvBlendType type, f32 previous, f32 next, f32 blend);

/// The settings in use: the blend goes from the previous ones to the next ones.
struct SceneEnvValues {
    u8 reserved000[0x10] = {};
    const EnvValueSource* pBase = nullptr;       // +0x10: null: every value is 1
    const EnvValueSource* pNext = nullptr;       // +0x18: null: the base
    const EnvValueSource* pPrevious = nullptr;   // +0x20: null: the base
    nn::os::MutexType mutex;                     // +0x28
    u8 reserved048[0x244] = {};
    f32 blend = 0.0f;                            // +0x28c: 0: the previous, 1: the next

    f32 Get(s32 index, u32 kind);

private:
    f32 Blend(s32 index, u32 kind) const;
};
static_assert(NN_OFFSETOF(SceneEnvValues, mutex) == 0x28);
static_assert(NN_OFFSETOF(SceneEnvValues, blend) == 0x28c);

extern const agl::utl::ParameterTypeId EnvSettingsParamTypeId;

/// The parameter resource of the second value object's settings. (The flags: whether it sets a group of values.)
struct EnvSettingsParam : agl::utl::ParameterObjHeader {
    u8 reserved028[0x1a2] = {};
    u8 sets56 = 0;        // +0x1ca: the values 0x56, 0x57, 0x5a
    u8 reserved1cb[7] = {};
    u8 sets41 = 0;        // +0x1d2: 0x41, 0x42, 0x4d
    u8 reserved1d3 = 0;
    u8 sets4b = 0;        // +0x1d4: 0x4b, 0x4c
    u8 sets48 = 0;        // +0x1d5: 0x48, 0x49
    u8 sets36 = 0;        // +0x1d6: 0x36, with sets36b
    u8 reserved1d7[2] = {};
    u8 sets36b = 0;       // +0x1d9
    u8 sets3c = 0;        // +0x1da: 0x3c to 0x3e
    u8 sets60 = 0;        // +0x1db: 0x60 to 0x62
    u8 sets27 = 0;        // +0x1dc: 0x27, 0x29 to 0x2b
    u8 sets2f = 0;        // +0x1dd: 0x2f, 0x31, 0x32
    u8 sets46 = 0;        // +0x1de: 0x46
    u8 sets5e = 0;        // +0x1df: 0x5e
    u8 reserved1e0[0x30] = {};
    u8 ownSets27 = 0;     // +0x210
    u8 reserved211[7] = {};
    u8 ownSets2f = 0;     // +0x218
    u8 reserved219[5] = {};
    u8 ownSets36 = 0;     // +0x21e
    u8 ownSets36b = 0;    // +0x21f
    u8 reserved220[5] = {};
    u8 ownSets3c = 0;     // +0x225
    u8 reserved226[3] = {};
    u8 ownSets41 = 0;     // +0x229
    u8 reserved22a[5] = {};
    u8 ownSets46 = 0;     // +0x22f
    u8 reserved230 = 0;
    u8 ownSets48 = 0;     // +0x231
    u8 reserved232[2] = {};
    u8 ownSets4b = 0;     // +0x234
    u8 reserved235[7] = {};
    u8 ownSets56 = 0;     // +0x23c
    u8 reserved23d[0xb] = {};
    u8 ownSets5e = 0;     // +0x248
    u8 reserved249 = 0;
    u8 ownSets60 = 0;     // +0x24a
};
static_assert(NN_OFFSETOF(EnvSettingsParam, sets56) == 0x1ca);
static_assert(NN_OFFSETOF(EnvSettingsParam, sets5e) == 0x1df);
static_assert(NN_OFFSETOF(EnvSettingsParam, ownSets27) == 0x210);
static_assert(NN_OFFSETOF(EnvSettingsParam, ownSets41) == 0x229);
static_assert(NN_OFFSETOF(EnvSettingsParam, ownSets60) == 0x24a);

/// The settings already worked out, with the groups of values they set
struct EnvSettingsResult {
    static constexpr u64 Sets27 = 1ull << 14;
    static constexpr u64 Sets2f = 1ull << 15;
    static constexpr u64 Sets36 = 1ull << 17;
    static constexpr u64 Sets36b = 1ull << 18;
    static constexpr u64 Sets3c = 1ull << 21;
    static constexpr u64 Sets41 = 1ull << 22;
    static constexpr u64 Sets46 = 1ull << 24;
    static constexpr u64 Sets48 = 1ull << 25;
    static constexpr u64 Sets4b = 1ull << 26;
    static constexpr u64 Sets56 = 1ull << 28;
    static constexpr u64 Sets5e = 1ull << 31;
    static constexpr u64 Sets60 = 1ull << 32;

    u8 reserved000[0x180] = {};
    u64 flags = 0;              // +0x180
};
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
    u8 reserved010[0x120] = {};

    bool HasValue(s32 index) const;
    f32 GetValue(s32 index) const;                    // f_83431d30 (not ported)

private:
    bool HasGroup(u64 flag, u8 EnvSettingsParam::*pSets, u8 EnvSettingsParam::*pOwn) const;
};
static_assert(sizeof(EnvSettings) == 0x130);

/// How two of these settings' values are blended (f_83440f80, not ported)
EnvBlendType GetEnvSettingsBlendType(s32 index);

/// The scene's second value object: settings on top of the scene's
struct EnvValues448 {
    EnvSettings next;        // +0x000
    EnvSettings previous;    // +0x130
    f32 blend = 0.0f;        // +0x260

    /// 0 when neither sets the value (f_803e57d0; the kind is not read)
    f32 Get(s32 index, u32 kind) const;
};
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

    u8 reserved000[0x60] = {};
    SceneEnvValues values;        // +0x60
    u8 reserved2f0[0x158] = {};
    EnvValues448 values448;       // +0x448
    u8 reserved6b0[4] = {};
    f32 exposure = 0.0f;          // +0x6b4: in EV

    /// 0 for any other index
    f32 GetAdjusted(s32 index, RmScene& scene);

private:
    f32 GetExposure(RmScene& scene);
};
static_assert(NN_OFFSETOF(EnvWorldParams, values) == 0x60);
static_assert(NN_OFFSETOF(EnvWorldParams, values448) == 0x448);
static_assert(NN_OFFSETOF(EnvWorldParams, exposure) == 0x6b4);

}  // namespace gsys
