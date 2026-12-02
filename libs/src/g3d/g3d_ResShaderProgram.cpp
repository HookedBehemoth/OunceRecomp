#include "nn/g3d/g3d_ResShaderProgram.h"

#include "agl/agl_DrawContext.h"

namespace nn::g3d {

namespace {

constexpr s32 TaskStage = 6;
constexpr s32 MeshStage = 7;
constexpr u32 NoSlot = 0xffffffffu;
constexpr u32 SlotMask = 0xffu;

}  // namespace

u32 ResShaderProgram::FindStorageBlockLocation(const char* pName, u32 length) const {
    namespace LocationWord = agl::LocationWord;
    if (pModel->pStorageBlockDic == nullptr) return LocationWord::kNone;
    const s32 block = pModel->pStorageBlockDic->FindIndex(pName, length);
    if (block == nn::util::ResDic::Npos) return LocationWord::kNone;

    const u32* pRow = pStorageBlockSlots + block * pModel->rowSize;
    const auto getSlot = [&](s32 stage) {
        const u8 column = pModel->pStageColumns[stage];
        return column == ResShadingModelData::NoColumn ? NoSlot : pRow[column];
    };
    u32 slot0 = getSlot(0);
    u32 slot1 = getSlot(1);
    const u32 slot2 = getSlot(2);
    agl::LocationMode mode = agl::LocationMode::kGraphics;
    if (pModel->stageCount > MeshStage) {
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

}  // namespace nn::g3d
