#include "nn/g3d/g3d_ResShaderProgram.h"

#include <algorithm>
#include <atomic>
#include <cstring>

#include "agl/agl_DrawContext.h"

namespace nn::g3d {

namespace {

constexpr s32 TaskStage = 6;
constexpr s32 MeshStage = 7;
constexpr u32 NoSlot = 0xffffffffu;
constexpr u32 SlotMask = 0xffu;

/// ResShaderVariation::pPrograms: the kinds of code
constexpr s32 SourceProgram = 0;
constexpr s32 IntermediateProgram = 1;
constexpr s32 BinaryProgram = 2;

bool MakeShader(const nn::gfx::Device* pDevice, const nn::gfx::ResShaderProgram* pProgram) {
    return pProgram != nullptr && nn::gfx::InitializeShader(pProgram->pShader, pDevice, pProgram) == 0;
}

u32 FindLocation(const ResShadingModelData& model, const nn::util::ResDic* pDic, const u32* pSlots, const char* pName, u32 length) {
    namespace LocationWord = agl::LocationWord;
    if (pDic == nullptr) return LocationWord::kNone;
    const s32 index = pDic->FindIndex(pName, length);
    if (index == nn::util::ResDic::Npos) return LocationWord::kNone;

    const u32* pRow = pSlots + index * model.rowSize;
    const auto getSlot = [&](s32 stage) {
        const u8 column = model.pStageColumns[stage];
        return column == ResShadingModelData::NoColumn ? NoSlot : pRow[column];
    };
    u32 slot0 = getSlot(0);
    u32 slot1 = getSlot(1);
    const u32 slot2 = getSlot(2);
    agl::LocationMode mode = agl::LocationMode::kGraphics;
    if (model.stageCount > MeshStage) {
        const u32 task = getSlot(TaskStage);
        const u32 mesh = getSlot(MeshStage);
        if (task != NoSlot || mesh != NoSlot) {
            slot0 = task;
            slot1 = mesh;
            mode = agl::LocationMode::kMesh;
        }
    }
    return (slot0 & SlotMask) | (slot1 & SlotMask) << LocationWord::kSlot1Shift |
           (slot2 & SlotMask) << LocationWord::kSlot2Shift | static_cast<u32>(mode) << LocationWord::kModeShift;
}

}  // namespace

u32 ResShaderProgram::FindSamplerLocation(const char* pName, u32 length) const {
    return FindLocation(*pModel, pModel->pSamplerDic, pSamplerSlots, pName, length);
}

u32 ResShaderProgram::FindUniformBlockLocation(const char* pName, u32 length) const {
    return FindLocation(*pModel, pModel->pUniformBlockDic, pUniformBlockSlots, pName, length);
}

u32 ResShaderProgram::FindStorageBlockLocation(const char* pName, u32 length) const {
    return FindLocation(*pModel, pModel->pStorageBlockDic, pStorageBlockSlots, pName, length);
}

const nn::gfx::Shader* ResShaderProgram::GetShader() const {
    using enum ResShaderProgramFlag;
    if (NN_UTIL_HAS_ANY(flags, Binary)) return pVariation->pPrograms[BinaryProgram]->pShader;
    if (NN_UTIL_HAS_ANY(flags, Intermediate)) return pVariation->pPrograms[IntermediateProgram]->pShader;
    if (NN_UTIL_HAS_ANY(flags, Source)) return pVariation->pPrograms[SourceProgram]->pShader;
    return nullptr;
}

void ResShaderOption::WriteDynamicKey(u32* pKey, s32 choice) const {
    u32& word = pKey[keyIndex - keyOffset];
    word = (word & ~mask) | static_cast<u32>(choice) << (shift & 31u);
}

s32 ResShadingModelData::FindProgram(const ResProgramRange& range, const u32* pDynamicKey) const {
    const u32 length = dynamicKeyLength;
    const u32 stride = staticKeyLength + length;
    const u32* pFound = range.pBegin;
    const auto words = static_cast<u64>(range.pEnd - range.pBegin);
    if (length != 0 && words >= stride) {
        for (u64 count = words / stride; count != 0;) {
            const u64 half = count / 2;
            const u32* pMiddle = pFound + half * stride;
            if (std::lexicographical_compare(pMiddle, pMiddle + length, pDynamicKey, pDynamicKey + length)) {
                pFound = pMiddle + stride;
                count -= half + 1;
            } else {
                count = half;
            }
        }
    }
    if (pFound == range.pEnd) return NoProgram;
    if (std::lexicographical_compare(pDynamicKey, pDynamicKey + length, pFound, pFound + length)) return NoProgram;
    return static_cast<s32>(static_cast<u64>(pFound - (pKeyTable + staticKeyLength)) / stride);
}

void ResShadingModelData::WriteInvalidDynamicKey(u32* pDynamicKey) const {
    if (dynamicKeyLength != 0) std::memset(pDynamicKey, 0xff, dynamicKeyLength * sizeof(u32));
}

void ResShadingModelData::SetupProgram(const nn::gfx::Device* pDevice, ResShadingModelData* pModel, s32 index) {
    using enum ResShaderProgramFlag;
    ResShaderProgram& program = pModel->pPrograms[index];
    nn::gfx::ResShaderProgram* const* ppCodes = program.pVariation->pPrograms;
    if (NN_UTIL_HAS_ANY(pModel->pArchive->flags, ResShaderArchiveFlag::BinaryUsable) && MakeShader(pDevice, ppCodes[BinaryProgram])) {
        program.flags = program.flags | Made | Binary;
    } else if (MakeShader(pDevice, ppCodes[IntermediateProgram])) {
        program.flags = program.flags | Made | Intermediate;
    } else if (MakeShader(pDevice, ppCodes[SourceProgram])) {
        program.flags = program.flags | Made | Source;
    }
    // (Update reads the flag without the mutex: what the program is made of is there before it)
    std::atomic_ref(program.flags).store(program.flags & ~NotMade, std::memory_order_release);
}

void ResShaderProgram::Update(const nn::gfx::Device* pDevice) {
    const auto isNotMade = [this] {
        const ResShaderProgramFlag now = std::atomic_ref(flags).load(std::memory_order_acquire);
        return NN_UTIL_HAS_ANY(now, ResShaderProgramFlag::NotMade);
    };
    if (!isNotMade()) return;
    ResShadingModelData& model = *pModel;
    nn::os::MutexType* pMutex = model.pMutex;
    if (pMutex != nullptr) nn::os::LockMutex(pMutex);
    if (isNotMade() && model.pArchive->pSetupProgram != nullptr) {
        model.pArchive->pSetupProgram(pDevice, &model, static_cast<s32>(this - model.pPrograms));
    }
    if (pMutex != nullptr) nn::os::UnlockMutex(pMutex);
}

bool ResShaderProgram::TryBinary(const nn::gfx::Device* pDevice) {
    using enum ResShaderProgramFlag;
    nn::gfx::ResShaderProgram* const* ppCodes = pVariation->pPrograms;
    const bool isMade = MakeShader(pDevice, ppCodes[BinaryProgram]);
    if (isMade) flags = flags | Made | Binary;
    if (NN_UTIL_HAS_ANY(flags, Made)) {
        if (NN_UTIL_HAS_ANY(flags, Binary)) nn::gfx::FinalizeShader(ppCodes[BinaryProgram]->pShader, pDevice);
        if (NN_UTIL_HAS_ANY(flags, Intermediate)) nn::gfx::FinalizeShader(ppCodes[IntermediateProgram]->pShader, pDevice);
        if (NN_UTIL_HAS_ANY(flags, Source)) nn::gfx::FinalizeShader(ppCodes[SourceProgram]->pShader, pDevice);
    }
    flags = None;
    return isMade;
}

void ResShaderArchive::Setup(const nn::gfx::Device* pDevice, nn::os::MutexType* pModelMutexes) {
    using enum ResShaderArchiveFlag;
    const auto getContainer = [](ResShadingModelData& model) {
        return static_cast<nn::gfx::ResShaderContainer*>(model.pShaderFile->GetFirstBlock());
    };
    pSetupProgram = &ResShadingModelData::SetupProgram;
    if (NN_UTIL_HAS_ANY(flags, HasBinary) && modelCount != 0 && !NN_UTIL_HAS_ANY(flags, BinaryUsable) && pModels[0].programCount != 0) {
        nn::gfx::ResShaderContainer* pContainer = getContainer(pModels[0]);
        pContainer->Initialize(pDevice);
        const bool isUsable = pModels[0].pPrograms[0].TryBinary(pDevice);
        pContainer->Finalize(pDevice);
        if (isUsable) flags = flags | BinaryUsable;
    }
    for (s32 i = 0; i < modelCount; ++i) {
        ResShadingModelData& model = pModels[i];
        nn::os::MutexType* pModelMutex = pModelMutexes != nullptr ? &pModelMutexes[i] : nullptr;
        if (pModelMutex != nullptr) nn::os::InitializeMutex(pModelMutex, false, 0);
        getContainer(model)->Initialize(pDevice);
        for (s32 j = 0; j < model.programCount; ++j) model.pPrograms[j].flags = model.pPrograms[j].flags | ResShaderProgramFlag::NotMade;
        if (model.pStageColumns == nullptr) {
            model.stageCount = sizeof(model.ownStageColumns);
            model.pStageColumns = model.ownStageColumns;
        }
        model.pMutex = pModelMutex;
    }
    pMutexes = pModelMutexes;
    flags = flags | ResShaderArchiveFlag::Setup;
}

bool ShaderSelector::UpdateProgram(const nn::gfx::Device* pDevice) {
    const ResShadingModelData& model = *pModelObj->pModel;
    const usize keySize = model.dynamicKeyLength * sizeof(u32);
    if (std::memcmp(pDynamicKey, pProgramKey, keySize) != 0) {
        const s32 index = model.FindProgram(pModelObj->range, pDynamicKey);
        if (index == ResShadingModelData::NoProgram) {
            model.WriteInvalidDynamicKey(pProgramKey);
            pProgram = nullptr;
            return false;
        }
        std::memmove(pProgramKey, pDynamicKey, keySize);
        pProgram = &model.pPrograms[index];
    }
    pProgram->Update(pDevice);
    return true;
}

void ShaderSelector::WriteDynamicKey(s32 option, s32 choice) {
    const ResShaderOption& entry = pModelObj->pModel->pDynamicOptions[option];
    entry.WriteDynamicKey(NN_UTIL_HAS_ANY(entry.flags, ResShaderOptionFlag::Uniform) ? pUniformKey : pDynamicKey, choice);
}

void ShaderSelector::ResetDynamicKey() {
    const ResShadingModelData& model = *pModelObj->pModel;
    for (s32 i = 0; i < model.dynamicOptionCount; ++i) WriteDynamicKey(i, model.pDynamicOptions[i].defaultChoice);
}

}  // namespace nn::g3d
