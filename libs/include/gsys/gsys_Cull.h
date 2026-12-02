#pragma once

#include "gsys/gsys_ModelViews.h"
#include "nn/types.h"

// The view setup of the cull (cull_view_setup). The cull's model, instance, view, cascade and LOD objects are in gsys_ModelViews.h and gsys_ModelUnit.h.

namespace gsys {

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
