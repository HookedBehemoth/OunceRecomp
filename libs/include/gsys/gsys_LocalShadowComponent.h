#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_LocalShadow.h"

// The actor component that owns a local depth shadow light: its parameters and their way into the light.

namespace gsys {

/// The $parent casts of the two parameter classes take these types
extern const agl::utl::ParameterTypeId LocalDepthShadowParamTypeId;
extern const agl::utl::ParameterTypeId LocalShadowBiasParamTypeId;

/// A light's own bias pair
struct LocalShadowBiasParam : agl::utl::InheritedParameterObj<LocalShadowBiasParam> {
    u8 reserved28[0x10] = {};
    f32 biasX = 0.0f;                            // +0x38
    f32 biasY = 0.0f;                            // +0x3c
    u8 ownBiasX = 0;                             // +0x40
    u8 ownBiasY = 0;                             // +0x41

};
static_assert(NN_OFFSETOF(LocalShadowBiasParam, biasX) == 0x38);
static_assert(NN_OFFSETOF(LocalShadowBiasParam, ownBiasY) == 0x41);
/// LocalShadowBiasParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&LocalShadowBiasParamTypeId,
                                 agl::utl::Inherit<&LocalShadowBiasParam::biasX, &LocalShadowBiasParam::ownBiasX>,
                                 agl::utl::Inherit<&LocalShadowBiasParam::biasY, &LocalShadowBiasParam::ownBiasY>>
InheritedValues(const LocalShadowBiasParam*) { return {}; }

/// The component's parameters. A value's own byte is the same name's; a value without it is the $parent's. The names
/// are the field visitor's (f_82d7ca10; boxPad is AabbSizeOffset, isOwnBias IsOverwritePolygonOffset). Its
/// LocalHeightDampStart is the word after LocalHeightDampEnd.
struct LocalDepthShadowParam : agl::utl::InheritedParameterObj<LocalDepthShadowParam> {
    u8 reserved28[0x10] = {};
    const LocalShadowBiasParam* pOwnBias = nullptr; // +0x38
    nn::util::Float3 boxPad = {};                // +0x40
    f32 alphaScale = 0.0f;                       // +0x4c
    f32 aoAlphaScale = 0.0f;                     // +0x50
    f32 distanceFadeEnd = 0.0f;                  // +0x54
    f32 distanceFadeStart = 0.0f;                // +0x58
    f32 length = 0.0f;                           // +0x5c
    f32 lengthInDungeon = 0.0f;                  // +0x60
    f32 localHeightDampEnd = 0.0f;               // +0x64
    f32 localHeightDampStart = 0.0f;             // +0x68
    f32 maxDistResScale = 0.0f;                  // +0x6c
    f32 minDistResScale = 0.0f;                  // +0x70
    f32 resolutionMagInDungeon = 0.0f;           // +0x74
    s32 type = 0;                                // +0x78
    f32 upperDampParamEnd = 0.0f;                // +0x7c
    f32 upperDampParamStart = 0.0f;              // +0x80
    u8 isAoFadeAboveCamera = 0;                  // +0x84
    u8 enableOverwriteUpperDampParam = 0;        // +0x85
    u8 enableUpperDmap = 0;                      // +0x86
    u8 enableUpperDmapForce = 0;                 // +0x87
    u8 isCalcBelowLengthWithRayCast = 0;         // +0x88
    u8 isCalcRayCastInDungeon = 0;               // +0x89
    u8 isDirBelow = 0;                           // +0x8a
    u8 isDirLocalYInDungeon = 0;                 // +0x8b
    u8 isDisableDynamicDepthShadow = 0;          // +0x8c
    u8 isEnabled = 0;                            // +0x8d
    u8 isForceDistanceFade = 0;                  // +0x8e
    u8 isHideShadowOnCalcSkip = 0;               // +0x8f
    u8 isOwnBias = 0;                            // +0x90
    u8 isSetAoAlphaScale = 0;                    // +0x91
    u8 isSetLengthInDungeon = 0;                 // +0x92
    u8 isSharpInDungeon = 0;                     // +0x93
    u8 ownType = 0;                              // +0x94
    u8 ownIsEnabled = 0;                         // +0x95
    u8 ownIsDisableDynamicDepthShadow = 0;       // +0x96
    u8 ownLength = 0;                            // +0x97
    u8 ownIsSetLengthInDungeon = 0;              // +0x98
    u8 ownLengthInDungeon = 0;                   // +0x99
    u8 ownBoxPad = 0;                            // +0x9a
    u8 ownAlphaScale = 0;                        // +0x9b
    u8 ownIsSetAoAlphaScale = 0;                 // +0x9c
    u8 ownAoAlphaScale = 0;                      // +0x9d
    u8 ownMinDistResScale = 0;                   // +0x9e
    u8 ownMaxDistResScale = 0;                   // +0x9f
    u8 ownIsOwnBias = 0;                         // +0xa0
    u8 ownOwnBias = 0;                           // +0xa1
    u8 ownIsDirBelow = 0;                        // +0xa2
    u8 ownIsCalcBelowLengthWithRayCast = 0;      // +0xa3
    u8 ownIsSharpInDungeon = 0;                  // +0xa4
    u8 ownIsHideShadowOnCalcSkip = 0;            // +0xa5
    u8 ownIsDirLocalYInDungeon = 0;              // +0xa6
    u8 ownIsCalcRayCastInDungeon = 0;            // +0xa7
    u8 ownResolutionMagInDungeon = 0;            // +0xa8
    u8 ownLocalHeightDampStart = 0;              // +0xa9
    u8 ownLocalHeightDampEnd = 0;                // +0xaa
    u8 ownEnableUpperDmap = 0;                   // +0xab
    u8 ownEnableUpperDmapForce = 0;              // +0xac
    u8 ownEnableOverwriteUpperDampParam = 0;     // +0xad
    u8 ownUpperDampParamStart = 0;               // +0xae
    u8 ownUpperDampParamEnd = 0;                 // +0xaf
    u8 ownIsAoFadeAboveCamera = 0;               // +0xb0
    u8 ownIsForceDistanceFade = 0;               // +0xb1
    u8 ownDistanceFadeStart = 0;                 // +0xb2
    u8 ownDistanceFadeEnd = 0;                   // +0xb3
};
static_assert(NN_OFFSETOF(LocalDepthShadowParam, pOwnBias) == 0x38);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, boxPad) == 0x40);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, alphaScale) == 0x4c);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, aoAlphaScale) == 0x50);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, distanceFadeEnd) == 0x54);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, distanceFadeStart) == 0x58);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, length) == 0x5c);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, lengthInDungeon) == 0x60);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, localHeightDampEnd) == 0x64);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, localHeightDampStart) == 0x68);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, maxDistResScale) == 0x6c);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, minDistResScale) == 0x70);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, resolutionMagInDungeon) == 0x74);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, type) == 0x78);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, upperDampParamEnd) == 0x7c);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, upperDampParamStart) == 0x80);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, isAoFadeAboveCamera) == 0x84);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, enableOverwriteUpperDampParam) == 0x85);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, enableUpperDmap) == 0x86);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, enableUpperDmapForce) == 0x87);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, isDirBelow) == 0x8a);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, isDirLocalYInDungeon) == 0x8b);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, isEnabled) == 0x8d);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, isForceDistanceFade) == 0x8e);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, isOwnBias) == 0x90);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, isSetAoAlphaScale) == 0x91);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, isSetLengthInDungeon) == 0x92);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, isSharpInDungeon) == 0x93);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownOwnBias) == 0xa1);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownBoxPad) == 0x9a);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownAlphaScale) == 0x9b);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownAoAlphaScale) == 0x9d);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownDistanceFadeEnd) == 0xb3);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownDistanceFadeStart) == 0xb2);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownLength) == 0x97);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownLengthInDungeon) == 0x99);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownLocalHeightDampEnd) == 0xaa);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownLocalHeightDampStart) == 0xa9);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownMaxDistResScale) == 0x9f);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownMinDistResScale) == 0x9e);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownResolutionMagInDungeon) == 0xa8);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownType) == 0x94);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownUpperDampParamEnd) == 0xaf);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownUpperDampParamStart) == 0xae);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownIsAoFadeAboveCamera) == 0xb0);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownEnableOverwriteUpperDampParam) == 0xad);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownEnableUpperDmap) == 0xab);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownEnableUpperDmapForce) == 0xac);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownIsDirBelow) == 0xa2);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownIsDirLocalYInDungeon) == 0xa6);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownIsEnabled) == 0x95);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownIsForceDistanceFade) == 0xb1);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownIsOwnBias) == 0xa0);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownIsSetAoAlphaScale) == 0x9c);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownIsSetLengthInDungeon) == 0x98);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownIsSharpInDungeon) == 0xa4);
/// LocalDepthShadowParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&LocalDepthShadowParamTypeId,
                                 agl::utl::Inherit<&LocalDepthShadowParam::type, &LocalDepthShadowParam::ownType>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::isEnabled,
                                                   &LocalDepthShadowParam::ownIsEnabled>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::isDisableDynamicDepthShadow,
                                                   &LocalDepthShadowParam::ownIsDisableDynamicDepthShadow>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::length, &LocalDepthShadowParam::ownLength>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::isSetLengthInDungeon,
                                                   &LocalDepthShadowParam::ownIsSetLengthInDungeon>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::lengthInDungeon,
                                                   &LocalDepthShadowParam::ownLengthInDungeon>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::boxPad, &LocalDepthShadowParam::ownBoxPad>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::alphaScale,
                                                   &LocalDepthShadowParam::ownAlphaScale>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::isSetAoAlphaScale,
                                                   &LocalDepthShadowParam::ownIsSetAoAlphaScale>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::aoAlphaScale,
                                                   &LocalDepthShadowParam::ownAoAlphaScale>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::minDistResScale,
                                                   &LocalDepthShadowParam::ownMinDistResScale>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::maxDistResScale,
                                                   &LocalDepthShadowParam::ownMaxDistResScale>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::isOwnBias,
                                                   &LocalDepthShadowParam::ownIsOwnBias>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::pOwnBias,
                                                   &LocalDepthShadowParam::ownOwnBias>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::isDirBelow,
                                                   &LocalDepthShadowParam::ownIsDirBelow>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::isCalcBelowLengthWithRayCast,
                                                   &LocalDepthShadowParam::ownIsCalcBelowLengthWithRayCast>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::isSharpInDungeon,
                                                   &LocalDepthShadowParam::ownIsSharpInDungeon>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::isHideShadowOnCalcSkip,
                                                   &LocalDepthShadowParam::ownIsHideShadowOnCalcSkip>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::isDirLocalYInDungeon,
                                                   &LocalDepthShadowParam::ownIsDirLocalYInDungeon>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::isCalcRayCastInDungeon,
                                                   &LocalDepthShadowParam::ownIsCalcRayCastInDungeon>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::resolutionMagInDungeon,
                                                   &LocalDepthShadowParam::ownResolutionMagInDungeon>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::localHeightDampStart,
                                                   &LocalDepthShadowParam::ownLocalHeightDampStart>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::localHeightDampEnd,
                                                   &LocalDepthShadowParam::ownLocalHeightDampEnd>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::enableUpperDmap,
                                                   &LocalDepthShadowParam::ownEnableUpperDmap>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::enableUpperDmapForce,
                                                   &LocalDepthShadowParam::ownEnableUpperDmapForce>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::enableOverwriteUpperDampParam,
                                                   &LocalDepthShadowParam::ownEnableOverwriteUpperDampParam>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::upperDampParamStart,
                                                   &LocalDepthShadowParam::ownUpperDampParamStart>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::upperDampParamEnd,
                                                   &LocalDepthShadowParam::ownUpperDampParamEnd>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::isAoFadeAboveCamera,
                                                   &LocalDepthShadowParam::ownIsAoFadeAboveCamera>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::isForceDistanceFade,
                                                   &LocalDepthShadowParam::ownIsForceDistanceFade>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::distanceFadeStart,
                                                   &LocalDepthShadowParam::ownDistanceFadeStart>,
                                 agl::utl::Inherit<&LocalDepthShadowParam::distanceFadeEnd,
                                                   &LocalDepthShadowParam::ownDistanceFadeEnd>>
InheritedValues(const LocalDepthShadowParam*) { return {}; }

/// A loaded parameter resource (engine layout over the fields used): reference counted
struct LocalShadowParamResource {
    u8 reserved000[0x150] = {};
    const LocalDepthShadowParam* pParam = nullptr;   // +0x150
    u8 reserved158[0xc] = {};
    s32 refCount = 0;                                // +0x164

    /// The last reference is gone: the resource is put up for unloading (engine code, not ported).
    void OnReleased();
};
static_assert(NN_OFFSETOF(LocalShadowParamResource, pParam) == 0x150);
static_assert(NN_OFFSETOF(LocalShadowParamResource, refCount) == 0x164);

/// A handle of a resource (engine layout over the field read)
struct LocalShadowParamHandle {
    u8 reserved00[0x18] = {};
    LocalShadowParamResource* pResource = nullptr;   // +0x18

    /// Finishes the resource's loading (engine function, not ported).
    void Resolve();
};
static_assert(NN_OFFSETOF(LocalShadowParamHandle, pResource) == 0x18);

/// The actor a component belongs to and its model part (engine layout over the fields read)
struct LocalShadowActor {
    u8 reserved000[0x260] = {};
    const void* unk260 = nullptr;                    // +0x260
};
struct LocalShadowModelPart {
    u8 reserved000[0x150] = {};
    const void* unk150 = nullptr;                    // +0x150
};
static_assert(NN_OFFSETOF(LocalShadowActor, unk260) == 0x260);
static_assert(NN_OFFSETOF(LocalShadowModelPart, unk150) == 0x150);

struct LocalDepthShadowSetupArg {
    LocalShadowActor* pActor = nullptr;              // +0x00
    const void* unk08 = nullptr;                     // +0x08
    u8 reserved10[0x28] = {};
    LocalShadowParamHandle* pParam = nullptr;        // +0x38
};
static_assert(NN_OFFSETOF(LocalDepthShadowSetupArg, pParam) == 0x38);

struct LocalDepthShadowComponent {
    static constexpr s32 NoLight = -1;

    /// Takes the parameters and, when they are enabled, a light of a manager set up by them. False: no parameters.
    bool Setup(const LocalDepthShadowSetupArg& arg);
    /// The light's own direction, made unit length.
    void SetDirection(const nn::util::Float3& direction);
    /// What is added to the size of the casters' box.
    void SetBoxPad(f32 x, f32 y, f32 z);

    u8 reserved00[8] = {};                           // +0x00: the virtual table
    u8 name[8] = {};                                 // +0x08: passed on to the missing parameters' report
    const LocalShadowModelPart* pModelPart = nullptr;   // +0x10
    LocalShadowActor* pActor = nullptr;              // +0x18
    LocalShadowParamResource* pResource = nullptr;   // +0x20
    s32 lightIndex = NoLight;                        // +0x28
    s32 managerIndex = 0;                            // +0x2c: 0: the first manager, else the second

private:
    const LocalDepthShadowParam& GetParam() const { return *pResource->pParam; }
    LocalShadowManager& GetManager() const;
    /// The light at lightIndex (an index past the manager's slots is the first)
    LocalShadowLight* GetLight() const;
    void SetResource(LocalShadowParamResource* pNew);
    void ApplyParam(LocalShadowLight& light) const;
    // Engine code, not ported: the report of missing parameters
    // (it only formats a name), the virtual function that runs with a new light, the manager's free light
    void ReportMissingParam() const;
    void OnLightCreated();
    static LocalShadowManager& GetManager(s32 index);
};
static_assert(sizeof(LocalDepthShadowComponent) == 0x30);
static_assert(NN_OFFSETOF(LocalDepthShadowComponent, pResource) == 0x20);
static_assert(NN_OFFSETOF(LocalDepthShadowComponent, managerIndex) == 0x2c);

}  // namespace gsys
