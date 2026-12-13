// The compute program of a GPU emitter. Its own translation unit: the vfx_compute test replays the result instead.
#include "nn/util/util_Memory.h"

#include <string>

#include "nn/gfx/gfx_Shader.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {
namespace {

// The stage argument the engine binds the program with
constexpr u32 ComputeProgramStages = 5;

// The view's block, into the core's ring buffer unless it is the one bound; false: the buffer is full
bool BindComputeViewBlock(nn::gfx::CommandBuffer* pCmd, ComputeInfo& info, s8 slot, u64 alignment) {
    if (slot == -1) return true;
    if (info.cacheViewSlot0 == slot && info.pView->blockHash == info.cacheViewHash) return true;

    u8 src[TemporaryBuffer::ViewBlockSize];
    nn::util::FillMemory(src, 0, sizeof(src));
    nn::util::CopyMemory(src, info.pView, sizeof(ViewParam));

    nn::gfx::GpuAddress address{};
    if (!info.pCoreRingBuffer->UploadBlock(&address, info.pCoreCursor, src, TemporaryBuffer::ViewBlockSize,
                                           static_cast<s32>(info.bufferSlot), alignment)) {
        return false;
    }
    pCmd->SetConstantBuffer(slot, nn::gfx::ShaderStage_Compute, address, TemporaryBuffer::ViewBlockSize);
    info.cacheViewHash = info.pView->blockHash;
    info.cacheViewSlot0 = slot;
    return true;
}

}  // namespace

const nn::gfx::Shader* EmitterOwner::BindComputeState(nn::gfx::CommandBuffer* pEngineCmd, Emitter* pEmitter,
                                                     ComputeInfo& info) const {
    nn::gfx::CommandBuffer command = nn::gfx::CommandBuffer::Wrap(*pEngineCmd);
    nn::gfx::CommandBuffer* pCmd = &command;
    const s32 variation = computeVariationIndices[info.program];
    if (variation < 0 || static_cast<u32>(variation) >= static_cast<u32>(computeShaders.count)) return nullptr;
    const nn::gfx::Shader* pShader = computeShaders.pItems[variation];
    if (pShader == nullptr) return nullptr;
    pCmd->SetShader(pShader, ComputeProgramStages);

    const ComputeVariation& record = computeVariations.pItems[variation];
    if (info.pView != nullptr && !BindComputeViewBlock(pCmd, info, record.viewSlot, viewBlockAlignment)) return nullptr;

    if (record.textureCSlot != -1 && info.textures.textureC.IsValid() && info.textures.samplerC.IsValid()) {
        pCmd->SetTextureAndSampler(record.textureCSlot, nn::gfx::ShaderStage_Compute, info.textures.textureC,
                                   info.textures.samplerC);
    }
    // f_812adc60
    for (CallbackObject* pObj : info.pSystem->ComputeProgramCallbacksRef()) {
        pObj->OnComputeProgram(pEngineCmd, pEmitter, pShader, info);
    }
    return pShader;
}

// f_812c5600: the work group's width
s32 GetComputeGroupSize(const nn::gfx::Shader* pShader) {
    s32 x = 0;
    s32 y = 0;
    s32 z = 0;
    nn::gfx::GetWorkGroupSize(pShader, &x, &y, &z);
    return x;
}

// f_812bd0f0, f_812bd130: in the compute stage
s8 FindComputeSlot(const nn::gfx::Shader* pShader, s32 kind, std::string_view name) {
    const std::string text(name);
    return static_cast<s8>(nn::gfx::FindInterfaceSlot(pShader, nn::gfx::ShaderStage_Compute, kind, text.c_str()));
}

}  // namespace nn::vfx
