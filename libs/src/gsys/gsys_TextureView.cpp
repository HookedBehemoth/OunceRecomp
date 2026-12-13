// The registration of a shadow texture's view: agl's
#include "agl/agl_TextureRegistry.h"
#include "gsys/gsys_SunShadow.h"

namespace gsys {

static_assert(sizeof(ShadowViewDescriptor) == sizeof(agl::GPUMemAddress));

s32 TextureViewManager::RegisterView(const ShadowViewDescriptor& descriptor, const void* pExtra, const NvnTextureViewObject* pArg, const char* pName, u32) {
    return agl::RegisterTextureView(reinterpret_cast<agl::RenderManager&>(*this), reinterpret_cast<const agl::GPUMemAddress&>(descriptor),
                                    *static_cast<const agl::DynamicTextureShape*>(pExtra), pArg, pName);
}

}  // namespace gsys
