#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_LocalShadow.h"

// The actor component that owns a local depth shadow light: its parameters and their way into the light.

namespace gsys {

/// The $parent casts of the two parameter classes take these types
extern const agl::utl::ParameterTypeId LocalDepthShadowParamTypeId;
extern const agl::utl::ParameterTypeId LocalShadowBiasParamTypeId;

/// A light's own bias pair
struct LocalShadowBiasParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x10] = {};
    f32 biasX = 0.0f;                            // +0x38
    f32 biasY = 0.0f;                            // +0x3c
    u8 ownBiasX = 0;                             // +0x40
    u8 ownBiasY = 0;                             // +0x41

    f32 GetBiasX() const {
        return agl::utl::GetInheritedValue(this, &LocalShadowBiasParam::biasX, &LocalShadowBiasParam::ownBiasX,
                                           LocalShadowBiasParamTypeId);
    }
    f32 GetBiasY() const {
        return agl::utl::GetInheritedValue(this, &LocalShadowBiasParam::biasY, &LocalShadowBiasParam::ownBiasY,
                                           LocalShadowBiasParamTypeId);
    }
};
static_assert(NN_OFFSETOF(LocalShadowBiasParam, biasX) == 0x38);
static_assert(NN_OFFSETOF(LocalShadowBiasParam, ownBiasY) == 0x41);

/// The component's parameters. A value's own byte is the same name's; a value without it is the $parent's.
struct LocalDepthShadowParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x10] = {};
    const LocalShadowBiasParam* pOwnBias = nullptr; // +0x38
    nn::util::Float3 boxPad = {};                // +0x40
    f32 unk4c = 0.0f;                            // +0x4c
    f32 unk50 = 0.0f;                            // +0x50
    f32 distanceFadeEnd = 0.0f;                  // +0x54
    f32 distanceFadeStart = 0.0f;                // +0x58
    f32 length = 0.0f;                           // +0x5c
    f32 lengthInDungeon = 0.0f;                  // +0x60
    f32 heightDampStart = 0.0f;                  // +0x64
    f32 heightDampEnd = 0.0f;                    // +0x68
    f32 unk6c = 0.0f;                            // +0x6c
    f32 unk70 = 0.0f;                            // +0x70
    f32 unk74 = 0.0f;                            // +0x74
    s32 type = 0;                                // +0x78
    f32 unk7c = 0.0f;                            // +0x7c
    f32 unk80 = 0.0f;                            // +0x80
    u8 isAoFadeAboveCamera = 0;                  // +0x84
    u8 unk85 = 0;                                // +0x85
    u8 unk86 = 0;                                // +0x86
    u8 unk87 = 0;                                // +0x87
    u8 reserved88[0x2] = {};
    u8 isDirBelow = 0;                           // +0x8a
    u8 isDirLocalYInDungeon = 0;                 // +0x8b
    u8 reserved8c[0x1] = {};
    u8 isEnabled = 0;                            // +0x8d
    u8 isForceDistanceFade = 0;                  // +0x8e
    u8 reserved8f[0x1] = {};
    u8 isOwnBias = 0;                            // +0x90
    u8 unk91 = 0;                                // +0x91
    u8 isSetLengthInDungeon = 0;                 // +0x92
    u8 isSharpInDungeon = 0;                     // +0x93
    u8 ownType = 0;                              // +0x94
    u8 ownIsEnabled = 0;                         // +0x95
    u8 reserved96[0x1] = {};
    u8 ownLength = 0;                            // +0x97
    u8 ownIsSetLengthInDungeon = 0;              // +0x98
    u8 ownLengthInDungeon = 0;                   // +0x99
    u8 ownBoxPad = 0;                            // +0x9a
    u8 ownUnk4c = 0;                             // +0x9b
    u8 ownUnk91 = 0;                             // +0x9c
    u8 ownUnk50 = 0;                             // +0x9d
    u8 ownUnk70 = 0;                             // +0x9e
    u8 ownUnk6c = 0;                             // +0x9f
    u8 ownIsOwnBias = 0;                         // +0xa0
    u8 ownOwnBias = 0;                           // +0xa1
    u8 ownIsDirBelow = 0;                        // +0xa2
    u8 reserveda3[0x1] = {};
    u8 ownIsSharpInDungeon = 0;                  // +0xa4
    u8 reserveda5[0x1] = {};
    u8 ownIsDirLocalYInDungeon = 0;              // +0xa6
    u8 reserveda7[0x1] = {};
    u8 ownUnk74 = 0;                             // +0xa8
    u8 ownHeightDampEnd = 0;                     // +0xa9
    u8 ownHeightDampStart = 0;                   // +0xaa
    u8 ownUnk86 = 0;                             // +0xab
    u8 ownUnk87 = 0;                             // +0xac
    u8 ownUnk85 = 0;                             // +0xad
    u8 ownUnk80 = 0;                             // +0xae
    u8 ownUnk7c = 0;                             // +0xaf
    u8 ownIsAoFadeAboveCamera = 0;               // +0xb0
    u8 ownIsForceDistanceFade = 0;               // +0xb1
    u8 ownDistanceFadeStart = 0;                 // +0xb2
    u8 ownDistanceFadeEnd = 0;                   // +0xb3

    const LocalShadowBiasParam* const& GetOwnBias() const { return Get(&LocalDepthShadowParam::pOwnBias, &LocalDepthShadowParam::ownOwnBias); }
    const nn::util::Float3& GetBoxPad() const { return Get(&LocalDepthShadowParam::boxPad, &LocalDepthShadowParam::ownBoxPad); }
    const f32& GetUnk4c() const { return Get(&LocalDepthShadowParam::unk4c, &LocalDepthShadowParam::ownUnk4c); }
    const f32& GetUnk50() const { return Get(&LocalDepthShadowParam::unk50, &LocalDepthShadowParam::ownUnk50); }
    const f32& GetDistanceFadeEnd() const { return Get(&LocalDepthShadowParam::distanceFadeEnd, &LocalDepthShadowParam::ownDistanceFadeEnd); }
    const f32& GetDistanceFadeStart() const { return Get(&LocalDepthShadowParam::distanceFadeStart, &LocalDepthShadowParam::ownDistanceFadeStart); }
    const f32& GetLength() const { return Get(&LocalDepthShadowParam::length, &LocalDepthShadowParam::ownLength); }
    const f32& GetLengthInDungeon() const { return Get(&LocalDepthShadowParam::lengthInDungeon, &LocalDepthShadowParam::ownLengthInDungeon); }
    const f32& GetHeightDampStart() const { return Get(&LocalDepthShadowParam::heightDampStart, &LocalDepthShadowParam::ownHeightDampStart); }
    const f32& GetHeightDampEnd() const { return Get(&LocalDepthShadowParam::heightDampEnd, &LocalDepthShadowParam::ownHeightDampEnd); }
    const f32& GetUnk6c() const { return Get(&LocalDepthShadowParam::unk6c, &LocalDepthShadowParam::ownUnk6c); }
    const f32& GetUnk70() const { return Get(&LocalDepthShadowParam::unk70, &LocalDepthShadowParam::ownUnk70); }
    const f32& GetUnk74() const { return Get(&LocalDepthShadowParam::unk74, &LocalDepthShadowParam::ownUnk74); }
    const s32& GetType() const { return Get(&LocalDepthShadowParam::type, &LocalDepthShadowParam::ownType); }
    const f32& GetUnk7c() const { return Get(&LocalDepthShadowParam::unk7c, &LocalDepthShadowParam::ownUnk7c); }
    const f32& GetUnk80() const { return Get(&LocalDepthShadowParam::unk80, &LocalDepthShadowParam::ownUnk80); }
    const u8& GetIsAoFadeAboveCamera() const { return Get(&LocalDepthShadowParam::isAoFadeAboveCamera, &LocalDepthShadowParam::ownIsAoFadeAboveCamera); }
    const u8& GetUnk85() const { return Get(&LocalDepthShadowParam::unk85, &LocalDepthShadowParam::ownUnk85); }
    const u8& GetUnk86() const { return Get(&LocalDepthShadowParam::unk86, &LocalDepthShadowParam::ownUnk86); }
    const u8& GetUnk87() const { return Get(&LocalDepthShadowParam::unk87, &LocalDepthShadowParam::ownUnk87); }
    const u8& GetIsDirBelow() const { return Get(&LocalDepthShadowParam::isDirBelow, &LocalDepthShadowParam::ownIsDirBelow); }
    const u8& GetIsDirLocalYInDungeon() const { return Get(&LocalDepthShadowParam::isDirLocalYInDungeon, &LocalDepthShadowParam::ownIsDirLocalYInDungeon); }
    const u8& GetIsEnabled() const { return Get(&LocalDepthShadowParam::isEnabled, &LocalDepthShadowParam::ownIsEnabled); }
    const u8& GetIsForceDistanceFade() const { return Get(&LocalDepthShadowParam::isForceDistanceFade, &LocalDepthShadowParam::ownIsForceDistanceFade); }
    const u8& GetIsOwnBias() const { return Get(&LocalDepthShadowParam::isOwnBias, &LocalDepthShadowParam::ownIsOwnBias); }
    const u8& GetUnk91() const { return Get(&LocalDepthShadowParam::unk91, &LocalDepthShadowParam::ownUnk91); }
    const u8& GetIsSetLengthInDungeon() const { return Get(&LocalDepthShadowParam::isSetLengthInDungeon, &LocalDepthShadowParam::ownIsSetLengthInDungeon); }
    const u8& GetIsSharpInDungeon() const { return Get(&LocalDepthShadowParam::isSharpInDungeon, &LocalDepthShadowParam::ownIsSharpInDungeon); }

private:
    template <typename T>
    const T& Get(T LocalDepthShadowParam::*pValue, u8 LocalDepthShadowParam::*pOwn) const {
        return agl::utl::GetInheritedValue(this, pValue, pOwn, LocalDepthShadowParamTypeId);
    }
};
static_assert(NN_OFFSETOF(LocalDepthShadowParam, pOwnBias) == 0x38);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, boxPad) == 0x40);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, unk4c) == 0x4c);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, unk50) == 0x50);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, distanceFadeEnd) == 0x54);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, distanceFadeStart) == 0x58);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, length) == 0x5c);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, lengthInDungeon) == 0x60);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, heightDampStart) == 0x64);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, heightDampEnd) == 0x68);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, unk6c) == 0x6c);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, unk70) == 0x70);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, unk74) == 0x74);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, type) == 0x78);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, unk7c) == 0x7c);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, unk80) == 0x80);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, isAoFadeAboveCamera) == 0x84);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, unk85) == 0x85);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, unk86) == 0x86);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, unk87) == 0x87);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, isDirBelow) == 0x8a);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, isDirLocalYInDungeon) == 0x8b);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, isEnabled) == 0x8d);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, isForceDistanceFade) == 0x8e);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, isOwnBias) == 0x90);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, unk91) == 0x91);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, isSetLengthInDungeon) == 0x92);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, isSharpInDungeon) == 0x93);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownOwnBias) == 0xa1);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownBoxPad) == 0x9a);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownUnk4c) == 0x9b);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownUnk50) == 0x9d);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownDistanceFadeEnd) == 0xb3);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownDistanceFadeStart) == 0xb2);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownLength) == 0x97);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownLengthInDungeon) == 0x99);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownHeightDampStart) == 0xaa);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownHeightDampEnd) == 0xa9);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownUnk6c) == 0x9f);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownUnk70) == 0x9e);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownUnk74) == 0xa8);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownType) == 0x94);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownUnk7c) == 0xaf);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownUnk80) == 0xae);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownIsAoFadeAboveCamera) == 0xb0);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownUnk85) == 0xad);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownUnk86) == 0xab);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownUnk87) == 0xac);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownIsDirBelow) == 0xa2);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownIsDirLocalYInDungeon) == 0xa6);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownIsEnabled) == 0x95);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownIsForceDistanceFade) == 0xb1);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownIsOwnBias) == 0xa0);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownUnk91) == 0x9c);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownIsSetLengthInDungeon) == 0x98);
static_assert(NN_OFFSETOF(LocalDepthShadowParam, ownIsSharpInDungeon) == 0xa4);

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
    static s32 CreateLight(LocalShadowManager& manager, const void* arg, u32 arg2, s32 type, const void* arg4);
};
static_assert(sizeof(LocalDepthShadowComponent) == 0x30);
static_assert(NN_OFFSETOF(LocalDepthShadowComponent, pResource) == 0x20);
static_assert(NN_OFFSETOF(LocalDepthShadowComponent, managerIndex) == 0x2c);

}  // namespace gsys
