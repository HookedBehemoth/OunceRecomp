#include "ounce/ounce_RenderTargetPool.h"

#include "host/host_Log.h"
#include "nn/util/util_BitUtil.h"
#include "ounce/ounce_Picture.h"
#include "ounce/ounce_RenderScale.h"
#include "ounce/ounce_ShadowResolution.h"

namespace ounce {

namespace {

u64 GetRenderTargetPoolGrowth() {
    const f32 scale = GetBootRenderScale();
    const u64 shipped = scale > 1.0f ? nn::util::AlignUp(static_cast<u64>(static_cast<f32>(kShippedRenderTargetPool) * scale * scale), u64{1} << 20) : kShippedRenderTargetPool;
    return GetRenderTargetPoolSize(shipped, GetOutputSize(), GetWidePicture()) + GetShadowPoolGrowth() - kShippedRenderTargetPool;
}

}  // namespace

void GrowRenderTargetPool(u64* pSize) {
    if (*pSize != kShippedRenderTargetPool) return;
    *pSize += GetRenderTargetPoolGrowth();
    host::Log("graphics: render target pool %llu MB, of it %llu MB for the shadow resolutions", static_cast<unsigned long long>(*pSize >> 20),
              static_cast<unsigned long long>(GetShadowPoolGrowth() >> 20));
}

}  // namespace ounce
