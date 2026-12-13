#pragma once

#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Device.h"
#include "nn/gfx/gfx_ResourceBackend.h"

namespace nn::gfx {

/// The NVN device of an engine device
inline NvnDeviceObject* GetNvnDevice(const Device* pDevice) { return pDevice->pNvnDevice; }

/// nn::gfx's calls as NVN calls (nvn_Procs.h)
CommandBufferBackend& GetNvnBackend();
ResourceBackend& GetNvnResourceBackend();
void FillNvnTextureBuilder(NvnTextureBuilderObject* pBuilder, const Device* pDevice, const TextureDesc& desc);

/// A command buffer that the engine made, to record into it through NVN. The engine's own object stays as it is: libs'
/// CommandBuffer keeps its backend in words that the engine may use.
class NvnCommandBuffer : public CommandBuffer {
public:
    explicit NvnCommandBuffer(const CommandBuffer& engine);
    explicit NvnCommandBuffer(NvnCommandBufferObject* pNativeCommandBuffer, Device* pDevice = nullptr);
};

}  // namespace nn::gfx
