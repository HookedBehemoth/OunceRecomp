// A graphics volume's settings, read from its parameters.
#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_Env.h"
#include "nn/types.h"

namespace gsys {

extern const agl::utl::ParameterTypeId VolumeParamTypeId;       // (the engine's id object g_84cab918 names)
extern const agl::utl::ParameterTypeId SphereDirectivityParamTypeId;  // (g_84cab938)

extern const agl::utl::ParameterTypeId DirectivityParamTypeId;  // (g_84cab950)

/// A lead sound's directivity: its cone (field visitor f_83350d40)
struct DirectivityParam : agl::utl::InheritedParameterObj<DirectivityParam> {
    u8 reserved28[0x10] = {};
    f32 coneCompression = 0.0f;   // +0x38: ConeCompression
    f32 innerConeAngle = 0.0f;    // +0x3c: InnerConeAngle, in degrees
    f32 outerConeAngle = 0.0f;    // +0x40: OuterConeAngle
    f32 outerDirect = 0.0f;       // +0x44: OuterDirect (the _dB values are taken with isUsingDecibelMode)
    f32 outerDirectDb = 0.0f;     // +0x48: OuterDirect_dB
    f32 outerFilter0 = 0.0f;      // +0x4c: OuterFilter0
    f32 outerFilter1 = 0.0f;      // +0x50: OuterFilter1
    f32 outerRoom0 = 0.0f;        // +0x54: OuterRoom0
    f32 outerRoom0Db = 0.0f;      // +0x58: OuterRoom0_dB
    f32 outerRoom1 = 0.0f;        // +0x5c: OuterRoom1
    f32 outerRoom1Db = 0.0f;      // +0x60: OuterRoom1_dB
    u8 isEnabled = 0;             // +0x64: IsEnabled
    u8 isUsingDecibelMode = 0;    // +0x65: IsUsingDecibelMode
    u8 ownIsEnabled = 0;          // +0x66
    u8 ownIsUsingDecibelMode = 0; // +0x67
    u8 ownInnerConeAngle = 0;     // +0x68
    u8 ownOuterConeAngle = 0;     // +0x69
    u8 ownOuterDirect = 0;        // +0x6a
    u8 ownOuterRoom0 = 0;         // +0x6b
    u8 ownOuterRoom1 = 0;         // +0x6c
    u8 ownOuterDirectDb = 0;      // +0x6d
    u8 ownOuterRoom0Db = 0;       // +0x6e
    u8 ownOuterRoom1Db = 0;       // +0x6f
    u8 ownOuterFilter0 = 0;       // +0x70
    u8 ownOuterFilter1 = 0;       // +0x71
    u8 ownConeCompression = 0;    // +0x72
    u8 reserved73 = 0;
};
static_assert(NN_OFFSETOF(DirectivityParam, isUsingDecibelMode) == 0x65);
static_assert(NN_OFFSETOF(DirectivityParam, ownConeCompression) == 0x72);
static_assert(sizeof(DirectivityParam) == 0x78);
/// DirectivityParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order)
constexpr agl::utl::InheritTable<&DirectivityParamTypeId,
                                 agl::utl::Inherit<&DirectivityParam::isEnabled, &DirectivityParam::ownIsEnabled>,
                                 agl::utl::Inherit<&DirectivityParam::isUsingDecibelMode, &DirectivityParam::ownIsUsingDecibelMode>,
                                 agl::utl::Inherit<&DirectivityParam::innerConeAngle, &DirectivityParam::ownInnerConeAngle>,
                                 agl::utl::Inherit<&DirectivityParam::outerConeAngle, &DirectivityParam::ownOuterConeAngle>,
                                 agl::utl::Inherit<&DirectivityParam::outerDirect, &DirectivityParam::ownOuterDirect>,
                                 agl::utl::Inherit<&DirectivityParam::outerRoom0, &DirectivityParam::ownOuterRoom0>,
                                 agl::utl::Inherit<&DirectivityParam::outerRoom1, &DirectivityParam::ownOuterRoom1>,
                                 agl::utl::Inherit<&DirectivityParam::outerDirectDb, &DirectivityParam::ownOuterDirectDb>,
                                 agl::utl::Inherit<&DirectivityParam::outerRoom0Db, &DirectivityParam::ownOuterRoom0Db>,
                                 agl::utl::Inherit<&DirectivityParam::outerRoom1Db, &DirectivityParam::ownOuterRoom1Db>,
                                 agl::utl::Inherit<&DirectivityParam::outerFilter0, &DirectivityParam::ownOuterFilter0>,
                                 agl::utl::Inherit<&DirectivityParam::outerFilter1, &DirectivityParam::ownOuterFilter1>,
                                 agl::utl::Inherit<&DirectivityParam::coneCompression, &DirectivityParam::ownConeCompression>>
InheritedValues(const DirectivityParam*) { return {}; }

/// The same with the spheres of its distance (field visitor f_833515d0)
struct SphereDirectivityParam : agl::utl::InheritedParameterObj<SphereDirectivityParam, DirectivityParam> {
    f32 innerSphereRadius = 0.0f;  // +0x74: InnterSphereRadius (sic)
    f32 outerSphereRadius = 0.0f;  // +0x78: OuterSphereRadius
    u8 ownOuterSphereRadius = 0;   // +0x7c
    u8 ownInnerSphereRadius = 0;   // +0x7d
};
static_assert(NN_OFFSETOF(SphereDirectivityParam, innerSphereRadius) == 0x74);
static_assert(NN_OFFSETOF(SphereDirectivityParam, ownInnerSphereRadius) == 0x7d);
/// SphereDirectivityParam's inherited values with their own bytes (in the order of its field visitor, the own bytes'
/// order)
constexpr agl::utl::InheritTable<&SphereDirectivityParamTypeId,
                                 agl::utl::Inherit<&SphereDirectivityParam::outerSphereRadius, &SphereDirectivityParam::ownOuterSphereRadius>,
                                 agl::utl::Inherit<&SphereDirectivityParam::innerSphereRadius, &SphereDirectivityParam::ownInnerSphereRadius>>
InheritedValues(const SphereDirectivityParam*) { return {}; }

/// A volume's parameters: its sound's tunnel, curve, gate and lead sound values (field visitors f_8334b080 and, for
/// the directivities, f_8334aed0); only those libs reads are named
struct VolumeParam : agl::utl::InheritedParameterObj<VolumeParam> {
    u8 reserved28[0x150] = {};
    const DirectivityParam* pLeadSoundListenerDirectivity = nullptr;   // +0x178: with or without the spheres
    const SphereDirectivityParam* pLeadSoundSourceDirectivity = nullptr;   // +0x180
    u8 reserved188[4] = {};
    f32 gateVolumeDirect = 0.0f;                    // +0x18c: GateVolumeDirect
    f32 gateVolumeFilter1 = 0.0f;                   // +0x190: GateVolumeFilter1
    u8 reserved194[0x1d] = {};
    u8 ownLeadSoundSourceDirectivity = 0;           // +0x1b1
    u8 reserved1b2[2] = {};
    u8 ownGateVolumeDirect = 0;                     // +0x1b4
    u8 ownGateVolumeFilter1 = 0;                    // +0x1b5
    u8 reserved1b6[3] = {};
    u8 ownLeadSoundListenerDirectivity = 0;         // +0x1b9
};
static_assert(NN_OFFSETOF(VolumeParam, pLeadSoundListenerDirectivity) == 0x178);
static_assert(NN_OFFSETOF(VolumeParam, gateVolumeFilter1) == 0x190);
static_assert(NN_OFFSETOF(VolumeParam, ownLeadSoundListenerDirectivity) == 0x1b9);
/// VolumeParam's inherited values that libs reads, with their own bytes (in the own bytes' order)
constexpr agl::utl::InheritTable<&VolumeParamTypeId,
                                 agl::utl::Inherit<&VolumeParam::pLeadSoundSourceDirectivity, &VolumeParam::ownLeadSoundSourceDirectivity>,
                                 agl::utl::Inherit<&VolumeParam::gateVolumeDirect, &VolumeParam::ownGateVolumeDirect>,
                                 agl::utl::Inherit<&VolumeParam::gateVolumeFilter1, &VolumeParam::ownGateVolumeFilter1>,
                                 agl::utl::Inherit<&VolumeParam::pLeadSoundListenerDirectivity, &VolumeParam::ownLeadSoundListenerDirectivity>>
InheritedValues(const VolumeParam*) { return {}; }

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
    void ReadWithSpheres(const SphereDirectivityParam& param);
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
