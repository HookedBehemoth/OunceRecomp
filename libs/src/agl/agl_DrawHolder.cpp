#include "agl/agl_DrawHolder.h"

#include "agl/agl_GameLayer.h"
#include "agl/agl_ComputeList.h"

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace agl {

namespace {

constexpr usize kVtableHeader = 0x10;   // (a vtable symbol's address to its first function)

void* GetVtable(void* pSymbol) { return static_cast<u8*>(pSymbol) + kVtableHeader; }

}  // namespace

GraphicsDevice& GetGraphicsDevice() { return **static_cast<GraphicsDevice**>(engine::GetAddresses().pGraphicsDevice); }
RenderManager& GetRenderManager() { return **static_cast<RenderManager**>(engine::GetAddresses().pRenderManager); }

DrawHolder::DrawHolder() {
    const engine::Addresses& addresses = engine::GetAddresses();
    pVtable = GetVtable(addresses.pHolderVtable);
    stateKind = 2;
    pGfxDevice = GetGraphicsDevice().pGfxDevice;
    pTargetsOwner = this;
    targetCapacity = MaxTargets;
    ppTargets = targets;
    for (const void*& label : labels) label = addresses.pEmptyString;
    rasterBits = Raster_Off;
    flags187 = 1u << 2;
    worker = static_cast<u8>(engine::WorkerIndex());
    Detach();
}

DrawHolder::~DrawHolder() {
    const engine::Addresses& addresses = engine::GetAddresses();
    pVtable = GetVtable(addresses.pHolderVtable);
    if (rasterMode != 0 || rasterBits != Raster_Off) {
        if ((GetRenderManager().flags & RenderManager::Flag_ConservativeRaster) != 0) {
            nn::gfx::CommandBuffer(pCommands).SetConservativeRasterEnable(false);
        }
        rasterMode = 0;
        rasterBits = Raster_Off;
    }
    if ((flags187 & Flag187_Finish) != 0) FinishHolder(this);
    if ((flags187 & Flag187_Submit) != 0) EndComputeList(*this);
    stateKind = 0;
    pVtable = GetVtable(addresses.pHolderBaseVtable);
}

void DrawHolder::Detach() {
    pList = pLastList = nullptr;
    pCommands = GetGraphicsDevice().pImmediateCommands;
    listIndex = -1;
}

void DrawHolder::SetRecordingMode(u8 mode) {
    if (mode <= 2) nn::gfx::CommandBuffer(nvnCommands).SetRecordingMode(mode);
    recordingMode = mode;
}

void RenderManager::SetConservativeRaster(DrawHolder& holder, u32 mode, u32 bits) const {
    if ((flags & Flag_ConservativeRaster) == 0) return;
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    if (mode == 0) {
        cmd.SetConservativeRasterEnable(false);
        return;
    }
    cmd.SetConservativeRasterEnable(true);
    cmd.SetConservativeRasterMode(mode, bits);
}

}  // namespace agl
