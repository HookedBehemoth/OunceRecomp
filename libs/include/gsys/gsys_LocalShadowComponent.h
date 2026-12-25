#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_LocalShadow.h"
#include "settings/LocalDepthShadowParam.h"
#include "settings/PolygonOffset.h"

// The actor component that owns a local depth shadow light: its parameters and their way into the light.

namespace gsys {

/// The $parent casts of the two parameter classes take these types

using game::gfx::PolygonOffset;
using game::component::LocalDepthShadowParam;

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
