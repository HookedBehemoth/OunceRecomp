// A graphics volume's settings, read from its parameters.
#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_Env.h"
#include "nn/types.h"
#include "settings/BgmLostWoodParam.h"
#include "settings/DirectivityParam.h"
#include "settings/DirectivityWithBackLobeParam.h"

namespace gsys {

using game::sound::DirectivityParam;
using game::sound::DirectivityWithBackLobeParam;
using game::sound::BgmLostWoodParam;

/// Numbers by the hash of their name, in a table with open addressing.
struct VolumeFlagMap {
    struct Slot {
        u32 nameHash = 0;   // 0: free
        u32 value = 0;
    };

    u8 reserved00[0xb0] = {};
    const Slot* pSlots = nullptr;   // +0xb0
    u8 reservedb8[4] = {};
    u32 slotCount = 0;              // +0xbc

    /// The number's low byte, 0xff: none
    u8 Find(u32 nameHash) const;
};
static_assert(NN_OFFSETOF(VolumeFlagMap, slotCount) == 0xbc);

/// A volume's lead sound directivity, from its parameters
struct Directivity {
    u8 reserved00[8] = {};
    f32 outerDirect = 0.0f;      // +0x08: OuterDirect (or OuterDirect_dB, as the next two, in decibel mode)
    f32 outerRoom0 = 0.0f;       // +0x0c: OuterRoom0
    f32 outerRoom1 = 0.0f;       // +0x10: OuterRoom1
    f32 outerFilter0 = 0.0f;     // +0x14: OuterFilter0
    f32 outerFilter1 = 0.0f;     // +0x18: OuterFilter1
    u32 innerConeAngle = 0;      // +0x1c: a full turn is 2^32
    u32 outerConeAngle = 0;      // +0x20
    u8 reserved24[4] = {};
    u8 isUsingDecibelMode = 0;   // +0x28
    u8 reserved29[3] = {};
    u8 hasConeCompression = 0;   // +0x2c
    u8 reserved2d[3] = {};
    f32 coneCompression = 0.0f;  // +0x30: 0 to 1
    u8 reserved34[0xc] = {};
    f32 innerSphereRadius = 0.0f;   // +0x40
    f32 outerSphereRadius = 0.0f;   // +0x44

    /// The values without the spheres (f_80b02db0). Angles in the wrong order and a compression out of range change
    /// nothing.
    void ReadBase(const DirectivityParam& param);
    void ReadWithSpheres(const DirectivityWithBackLobeParam& param);
    void ReadWithoutSpheres(const DirectivityParam& param);
};

/// A graphics volume.
struct GraphicsVolume {
    static constexpr s32 FlagCount = 8;

    u8 reserved000[0x30] = {};
    const VolumeFlagMap* pFlagMap = nullptr;         // +0x30: null: no flags
    u8 reserved038[0xd8] = {};
    GameBancParamResource* pSource = nullptr;        // +0x110
    u8 reserved118[0x10] = {};
    Directivity directivity;                         // +0x128
    u8 reserved170[0x30] = {};
    u32 directivityKind = 0;                         // +0x1a0: 1: the source's, 2: the listener's
    u8 reserved1a4[4] = {};
    f32 gateVolumeDirect = 0.0f;                     // +0x1a8
    f32 gateVolumeFilter1 = 0.0f;                    // +0x1ac
    u8 reserved1b0[0x32] = {};
    u8 useListenerDirectivity = 0;                   // +0x1e2: 1
    u8 reserved1e3[5] = {};
    GameBancParamResource* pResource = nullptr;      // +0x1e8: the parameters in use
    u8 reserved1f0[8] = {};
    u8 flags[FlagCount] = {};                        // +0x1f8: numbers from the map, 0xff: none

    /// Reads everything again (gfx_volume_flags_read).
    void ReadParams(ResourceReleaseQueue* pReleaseQueue);

private:
    void ReadDirectivity();
};
static_assert(NN_OFFSETOF(Directivity, hasConeCompression) == 0x2c);
static_assert(NN_OFFSETOF(Directivity, innerSphereRadius) == 0x40);
static_assert(NN_OFFSETOF(GraphicsVolume, pSource) == 0x110);
static_assert(NN_OFFSETOF(GraphicsVolume, directivity) == 0x128);
static_assert(NN_OFFSETOF(GraphicsVolume, directivityKind) == 0x1a0);
static_assert(NN_OFFSETOF(GraphicsVolume, useListenerDirectivity) == 0x1e2);
static_assert(NN_OFFSETOF(GraphicsVolume, flags) == 0x1f8);

}  // namespace gsys
