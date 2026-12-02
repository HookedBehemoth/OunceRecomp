#include "agl/agl_DrawHolder.h"

#include "engine/engine_Calls.h"
#include "nvn/nvn_Procs.h"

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
    worker = static_cast<u8>(engine::GetCalls().worker_index());
    Detach();
}

DrawHolder::~DrawHolder() {
    const engine::Calls& calls = engine::GetCalls();
    const engine::Addresses& addresses = engine::GetAddresses();
    pVtable = GetVtable(addresses.pHolderVtable);
    if (rasterMode != 0 || rasterBits != Raster_Off) {
        if ((GetRenderManager().flags & RenderManager::Flag_ConservativeRaster) != 0) {
            nvn::GetProcs().CommandBufferSetConservativeRasterEnable(pCommands, 0);
        }
        rasterMode = 0;
        rasterBits = Raster_Off;
    }
    if ((flags187 & Flag187_Finish) != 0) calls.draw_holder_finish(this);
    if ((flags187 & Flag187_Submit) != 0) {
        const bool isWaited = jobKind == Job_WaitedA || jobKind == Job_WaitedB;
        const u8 kind = jobKind;
        if (pLastList != nullptr) {
            calls.job_gpu_sync(GetRenderManager().jobs, this, kind, listIndex, isWaited ? 1u : 0u);
        } else {
            pList = nullptr;
            pCommands = GetGraphicsDevice().pImmediateCommands;
        }
        if (isWaited) {
            flags187 |= Flag187_WaitedJob;
        } else {
            jobKind = 0;
            flags187 &= static_cast<u8>(~Flag187_Submit);
        }
    }
    stateKind = 0;
    pVtable = GetVtable(addresses.pHolderBaseVtable);
}

void DrawHolder::Detach() {
    pList = pLastList = nullptr;
    pCommands = GetGraphicsDevice().pImmediateCommands;
    listIndex = -1;
}

}  // namespace agl
