// The scene's environment values: a value by its index, blended while the settings change.
#pragma once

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

/// The scene's second value object, and a value of it (f_803e57d0, not ported)
struct EnvValues448 {
    u8 unk000 = 0;
};
f32 GetEnvValue448(const EnvValues448& values, s32 index, u32 kind);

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
    u8 reserved449[0x26b] = {};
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
