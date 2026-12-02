// The scene's environment values: a value by its index, blended while the settings change.
#pragma once

#include "agl/agl_Parameter.h"
#include "nn/os/os_Mutex.h"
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
    u8 reserved000[0x10] = {};
    const EnvValueSource* pBase = nullptr;       // +0x10: null: every value is 1
    const EnvValueSource* pNext = nullptr;       // +0x18: null: the base
    const EnvValueSource* pPrevious = nullptr;   // +0x20: null: the base
    nn::os::MutexType mutex;                     // +0x28
    u8 reserved048[0x244] = {};
    f32 blend = 0.0f;                            // +0x28c: 0: the previous, 1: the next

    f32 Get(s32 index, u32 kind);
    /// Gray when there are no settings
    nn::util::Float4 GetColor(s32 index, u32 kind);
    /// 0 when there are no settings
    nn::util::Float3 GetVector(s32 index, u32 kind);
    /// (a flag never blends: the next settings')
    bool GetFlag(s32 index, u32 kind);

private:
    f32 Blend(s32 index, u32 kind) const;
};
static_assert(NN_OFFSETOF(SceneEnvValues, mutex) == 0x28);
static_assert(NN_OFFSETOF(SceneEnvValues, blend) == 0x28c);

extern const agl::utl::ParameterTypeId EnvSettingsParamTypeId;

/// The parameter resource of the second value object's settings. The number in a name is the index the game asks with.
/// setsXX: whether the settings have the group of values with the flag index XX.
struct EnvSettingsParam : agl::utl::ParameterObjHeader {
    u8 reserved028[0x10] = {};
    nn::util::Float4 color3a{};       // +0x038
    nn::util::Float3 vector38{};      // +0x048
    u8 reserved054[0x20] = {};
    nn::util::Float4 color28{};       // +0x074
    u8 reserved084[0x10] = {};
    nn::util::Float4 color30{};       // +0x094
    u8 reserved0a4[0x8] = {};
    nn::util::Float3 vector51{};      // +0x0ac
    nn::util::Float3 vector50{};      // +0x0b8
    u8 reserved0c4[0x3c] = {};
    nn::util::Float3 vector44{};      // +0x100
    u8 reserved10c[0xc] = {};
    nn::util::Float4 color66{};       // +0x118
    u8 reserved128[0x64] = {};
    nn::util::Float4 color5b{};       // +0x18c
    u8 reserved19c[0x24] = {};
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
    u8 reserved1e7[0x1] = {};
    u8 ownSets02 = 0;                 // +0x1e8
    u8 reserved1e9[0x1] = {};
    u8 ownSets04 = 0;                 // +0x1ea
    u8 reserved1eb[0x3] = {};
    u8 ownSets06 = 0;                 // +0x1ee
    u8 reserved1ef[0x1] = {};
    u8 ownSets08 = 0;                 // +0x1f0
    u8 reserved1f1[0x1] = {};
    u8 ownSets0a = 0;                 // +0x1f2
    u8 reserved1f3[0x3] = {};
    u8 ownSets0c = 0;                 // +0x1f6
    u8 ownSets0d = 0;                 // +0x1f7
    u8 reserved1f8[0x6] = {};
    u8 ownSets14 = 0;                 // +0x1fe
    u8 reserved1ff[0x7] = {};
    u8 ownSets1c = 0;                 // +0x206
    u8 reserved207[0x7] = {};
    u8 ownSets24 = 0;                 // +0x20e
    u8 ownSets25 = 0;                 // +0x20f
    u8 ownSets26 = 0;                 // +0x210
    u8 reserved211[0x1] = {};
    u8 ownColor28 = 0;                // +0x212
    u8 reserved213[0x3] = {};
    u8 ownSets2c = 0;                 // +0x216
    u8 ownSets2d = 0;                 // +0x217
    u8 ownSets2e = 0;                 // +0x218
    u8 reserved219[0x1] = {};
    u8 ownColor30 = 0;                // +0x21a
    u8 reserved21b[0x2] = {};
    u8 ownSets33 = 0;                 // +0x21d
    u8 ownSets34 = 0;                 // +0x21e
    u8 ownSets35 = 0;                 // +0x21f
    u8 reserved220[0x1] = {};
    u8 ownSets37 = 0;                 // +0x221
    u8 ownVector38 = 0;               // +0x222
    u8 ownSets39 = 0;                 // +0x223
    u8 ownColor3a = 0;                // +0x224
    u8 ownSets3b = 0;                 // +0x225
    u8 reserved226[0x3] = {};
    u8 ownSets3f = 0;                 // +0x229
    u8 reserved22a[0x3] = {};
    u8 ownSets43 = 0;                 // +0x22d
    u8 ownVector44 = 0;               // +0x22e
    u8 ownSets45 = 0;                 // +0x22f
    u8 reserved230[0x1] = {};
    u8 ownSets47 = 0;                 // +0x231
    u8 reserved232[0x2] = {};
    u8 ownSets4a = 0;                 // +0x234
    u8 reserved235[0x4] = {};
    u8 ownSets4f = 0;                 // +0x239
    u8 ownVector50 = 0;               // +0x23a
    u8 ownVector51 = 0;               // +0x23b
    u8 ownSets52 = 0;                 // +0x23c
    u8 ownSets53 = 0;                 // +0x23d
    u8 ownSets54 = 0;                 // +0x23e
    u8 reserved23f[0x6] = {};
    u8 ownColor5b = 0;                // +0x245
    u8 reserved246[0x2] = {};
    u8 ownSets5d = 0;                 // +0x248
    u8 reserved249[0x1] = {};
    u8 ownSets5f = 0;                 // +0x24a
    u8 reserved24b[0x3] = {};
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
    u8 reserved0a0[0xe0] = {};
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
    u8 reserved010[0x110] = {};
    nn::util::Float4 defaultColor{};                  // +0x120: without a result and a resource

    /// Whether the settings have the group of values with this flag index (no for an index that is not a flag)
    bool HasFlag(s32 index) const;
    nn::util::Float4 GetColor(s32 index) const;       // black for an index that is not a color
    nn::util::Float3 GetVector(s32 index) const;      // 0 for an index that is not a vector
    bool HasValue(s32 index) const;
    f32 GetValue(s32 index) const;                    // f_83431d30 (not ported)

private:
    bool HasGroup(u64 flag, u8 EnvSettingsParam::*pSets, u8 EnvSettingsParam::*pOwn) const;
    const EnvSettingsParam* GetParam() const { return pResource != nullptr ? pResource->pParam : nullptr; }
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
    /// White when neither sets the color
    nn::util::Float4 GetColor(s32 index) const;
    /// 0 when neither sets the vector
    nn::util::Float3 GetVector(s32 index) const;
    /// Whether one of them has the flag
    bool HasFlag(s32 index) const { return next.HasFlag(index) || previous.HasFlag(index); }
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

    static constexpr u8 Flag_Active = 1u << 1;
    static constexpr u8 Flag_A18Replaced = 1u << 6;
    static constexpr u8 Flag29_ShowsSkyObject = 1u << 3;

    u8 reserved000[8] = {};
    nn::os::MutexType mutex;      // +0x8
    u8 flags28 = 0;               // +0x28
    u8 flags29 = 0;               // +0x29
    u8 reserved02a[6] = {};
    const ParamResource<WorldParam>* pParamResource = nullptr;   // +0x30
    u8 reserved038[0x28] = {};
    SceneEnvValues values;        // +0x60
    u8 reserved2f0[0x24] = {};
    nn::util::Float2 unk314{};    // +0x314
    u8 reserved31c[0x12c] = {};
    EnvValues448 values448;       // +0x448
    f32 adjustedExposure = 0.0f;  // +0x6b0: in EV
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
