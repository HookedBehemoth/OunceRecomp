// The compute program of a GPU emitter. Its own translation unit: the vfx_compute test replays the result instead.
#include "nn/util/util_Memory.h"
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

void System::InvokeComputeProgram(nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, const nn::gfx::Shader* pShader,
                                  ComputeInfo& info) {
    for (CallbackObject* pObj : m_ComputeProgram) {
        pObj->OnComputeProgram(pCmd, pEmitter, pShader, info);
    }
}

const nn::gfx::Shader* EmitterOwner::BindComputeState(nn::gfx::CommandBuffer* pCmd, ComputeInfo& info) const {
    const s32 variation = computeVariationIndices[info.program];
    if (variation < 0 || static_cast<u32>(variation) >= computeShaderCount) return nullptr;
    const nn::gfx::Shader* pShader = ppComputeShaders[variation];
    if (pShader == nullptr) return nullptr;
    pCmd->SetShader(pShader, ComputeProgramStages);

    const ComputeVariation& record = pComputeVariations[variation];
    if (info.pView != nullptr && !BindComputeViewBlock(pCmd, info, record.viewSlot, viewBlockAlignment)) return nullptr;

    if (record.textureCSlot != -1 && info.textures.textureC.IsValid() && info.textures.samplerC.IsValid()) {
        pCmd->SetTextureAndSampler(record.textureCSlot, nn::gfx::ShaderStage_Compute, info.textures.textureC,
                                   info.textures.samplerC);
    }
    return pShader;
}

bool EmitterOwner::BindComputeProgram(nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, ComputeInfo& info) const {
    const nn::gfx::Shader* pShader = BindComputeState(pCmd, info);
    if (pShader == nullptr) return false;
    if (info.pSystem->HasComputeProgramCallbacks()) info.pSystem->InvokeComputeProgram(pCmd, pEmitter, pShader, info);
    return true;
}

}  // namespace nn::vfx
