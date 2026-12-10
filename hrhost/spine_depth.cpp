// The entries of the view's depths (hr_host.h)
#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_OcclusionQuery.h"
#include "gsys/gsys_CameraAlpha.h"
#include "gsys/gsys_DepthPasses.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_GBufferMerge.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_PipelineListener.h"
#include "gsys/gsys_SceneClear.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "gsys/gsys_DecalAo.h"
#include "gsys/gsys_Reprojection.h"
#include "gsys/gsys_SkyTables.h"
#include "gsys/gsys_SceneDepth.h"
#include "gsys/gsys_ShadingRateImage.h"
#include "gsys/gsys_ViewClusters.h"
#include "gsys/gsys_ViewSteps.h"
#include "gsys/gsys_XluZPrePass.h"
#include "hr_host.h"

#define SPINE_ENTRY extern "C" __attribute__((visibility("default")))

SPINE_ENTRY void hr_host_spine_exposure_read(void* analyzer, uint32_t flags, const void* player) {
    static_cast<gsys::SceneShadingAnalyzer*>(analyzer)->Update(flags, *static_cast<const gsys::EnvPlayer*>(player));
}
