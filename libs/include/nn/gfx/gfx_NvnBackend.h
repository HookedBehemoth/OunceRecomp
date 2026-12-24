#pragma once

#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Device.h"
#include "nn/gfx/gfx_ResourceBackend.h"

namespace nn::gfx {

/// The NVN device of an engine device
inline NvnDeviceObject* GetNvnDevice(const Device* pDevice) { return pDevice->pNvnDevice; }

/// nn::gfx's calls about objects as NVN calls (nvn_Procs.h)
ResourceBackend& GetNvnResourceBackend();
void FillNvnTextureBuilder(NvnTextureBuilderObject* pBuilder, const Device* pDevice, const TextureDesc& desc);

}  // namespace nn::gfx
