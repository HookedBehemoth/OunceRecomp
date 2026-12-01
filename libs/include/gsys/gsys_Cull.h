#pragma once

#include "gsys/gsys_ModelViews.h"
#include "nn/types.h"

// The view setup of the cull (cull_view_setup) and the sun shadow's cascade tests as the draw path runs them. The
// cull's model, instance, view and LOD objects are in gsys_ModelViews.h and gsys_ModelUnit.h.

namespace gsys {

// ---- Shadow cascade box & sphere tests (cull/cascade_box, cascade_sphere) ----

struct SunShadowCullSet {
    s32 cascadeCount = 0;
    u32 planesCount = 0;
    const ShadowCascadePlanes* pCascadePlanes = nullptr;
};

struct ShadowCullContext {
    u32 shadowCount = 0;
    const SunShadowCullSet* pShadows = nullptr;
    const f32* pCascadeSkipLimits = nullptr;  // one per cascade
};

u32 TestCascadeBox(const ShadowCullContext& ctx, f32 sizeMetric, u32 view, const f32 box[6], u32 mask);
u32 TestCascadeSphere(const ShadowCullContext& ctx, u32 view, u32 activeMask, const f32 sphere[4]);

// ---- Cull view slot setup (cull/view_setup) ---------------------------------

struct CullViewList {
    u32 counter = 0;
    u32 count = 0;
    ModelView* pViews = nullptr;
};

struct ViewSetupSettings {
    u8 enableViewCull = 0;
    u8 enableStaticShadow = 0;
    u8 enableDynamicCull = 0;
    u8 disableDynamicCull = 0;
};

struct ViewSetupScene {
    u8 useAltNearDepth = 0;
    const ViewSetupSettings* pSettings = nullptr;
    u16 sceneStateFlags = 0;
    u32 activeViewMask = 0;
    u32 primaryViewMask = 0;
    u8 staticShadowBits = 0;
    u8 enablePass5Flag = 0;
    u8 enableShadowFlag = 0;
    const void* pShadowResource = nullptr;
    u8 lodMode = 0;
    u32 cullMaskBits = 0;
    const void* pNearOverride = nullptr;
};

struct ViewSetupViewData {
    u8 viewIndex = 0;
    const ViewCameraRecord* pCameraRecords = nullptr;
    f32 nearDepthAlt = 0.0f;
    f32 viewDepth = 0.0f;
    u16 flags = 0;
};

struct ViewSetupRecords {
    f32 nearDepth = 0.0f;
    const GridOccluder* pOccluder = nullptr;
};

ModelView& SetupCullView(CullViewList& list, const ViewSetupScene& scene, const ViewSetupViewData& vd,
                         const ViewSetupRecords& vr);

}  // namespace gsys
