// A program's block locations by name
#include <algorithm>
#include <cstring>

#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"

namespace agl {

namespace {

constexpr s32 StageCount = 7;
constexpr s32 SlotNone = -1;
constexpr usize NameLengthMax = 0x3f;

// The stages in the order the engine asks them
enum Stage : s32 {
    Stage_Vertex,
    Stage_Fragment,
    Stage_Geometry,
    Stage_Compute,
    Stage_Task,
    Stage_Mesh,
    Stage_Stage8,
};
constexpr u16 StageBits[StageCount] = {1u << 0, 1u << 1, 1u << 2, 1u << 5, 1u << 6, 1u << 7, 1u << 8};

// The stage's reflection: none when the program's kind has no such stage
const ShaderStageReflection* GetReflection(const ShaderProgram& program, s32 stage) {
    const ShaderProgramKind kind = program.kind;
    switch (stage) {
    case Stage_Vertex:
        return kind == ShaderProgramKind::kGraphics ? program.stages[0].pReflection : nullptr;
    case Stage_Geometry:
        return kind == ShaderProgramKind::kGraphics ? program.stages[1].pReflection : nullptr;
    case Stage_Fragment:
        return kind <= ShaderProgramKind::kMesh ? program.stages[2].pReflection : nullptr;
    case Stage_Compute:
        return kind == ShaderProgramKind::kCompute ? program.stages[0].pReflection : nullptr;
    case Stage_Task:
        return kind == ShaderProgramKind::kMesh ? program.stages[0].pReflection : nullptr;
    case Stage_Mesh:
        return kind == ShaderProgramKind::kMesh ? program.stages[1].pReflection : nullptr;
    default:
        return kind == ShaderProgramKind::kStage8 ? program.stages[0].pReflection : nullptr;
    }
}

// program_block_lookup
s32 FindSlot(const ShaderBlockReflection* pBlocks, u32 count, const char* pName) {
    char arrayName[NameLengthMax + 1];
    const char* pBracket = std::strchr(pName, '[');
    if (pBracket != nullptr) {
        const usize length = std::min(static_cast<usize>(pBracket - pName), NameLengthMax);
        std::memcpy(arrayName, pName, length);
        arrayName[length] = '\0';
    }
    for (u32 i = 0; i < count; i++) {
        if (std::strcmp(pBlocks[i].pName, pName) == 0) return pBlocks[i].slot;
        if (pBracket != nullptr && std::strcmp(pBlocks[i].pName, arrayName) == 0) return pBlocks[i].slot;
    }
    return SlotNone;
}

// A location being put together from its stages' slots
class LocationBuilder {
public:
    void Add(s32 stage, s32 slot) {
        switch (stage) {
        case Stage_Vertex:
        case Stage_Geometry:
            if (m_Mode != LocationMode::kGraphics) {
                if (slot == SlotNone) return;
                if (m_Mode != LocationMode::kMesh) m_Slot2 = 0xff;
                m_Slot0 = m_Slot1 = 0xff;
                m_Mode = LocationMode::kGraphics;
            }
            (stage == Stage_Vertex ? m_Slot0 : m_Slot1) = static_cast<u8>(slot);
            break;
        case Stage_Fragment:
            if (m_Mode != LocationMode::kGraphics && m_Mode != LocationMode::kMesh) {
                if (slot == SlotNone) return;
                m_Slot0 = m_Slot1 = 0xff;
                m_Mode = LocationMode::kGraphics;
            }
            m_Slot2 = static_cast<u8>(slot);
            break;
        case Stage_Task:
        case Stage_Mesh:
            if (m_Mode != LocationMode::kMesh) {
                if (slot == SlotNone) return;
                if (m_Mode != LocationMode::kGraphics) m_Slot2 = 0xff;
                m_Slot0 = m_Slot1 = 0xff;
                m_Mode = LocationMode::kMesh;
            }
            (stage == Stage_Task ? m_Slot0 : m_Slot1) = static_cast<u8>(slot);
            break;
        default: {
            const LocationMode mode = stage == Stage_Compute ? LocationMode::kCompute : LocationMode::kStage8;
            if (m_Mode != mode) {
                if (slot == SlotNone) return;
                m_Slot1 = m_Slot2 = 0xff;
                m_Mode = mode;
            }
            m_Slot0 = static_cast<u8>(slot);
            break;
        }
        }
    }

    u32 GetLocation() const {
        return static_cast<u32>(m_Slot0) | static_cast<u32>(m_Slot1) << LocationWord::kSlot1Shift |
               static_cast<u32>(m_Slot2) << LocationWord::kSlot2Shift |
               static_cast<u32>(m_Mode) << LocationWord::kModeShift;
    }

private:
    u8 m_Slot0 = 0xff;
    u8 m_Slot1 = 0xff;
    u8 m_Slot2 = 0xff;
    LocationMode m_Mode = LocationMode::kGraphics;
};

template <typename FindStageSlot>
u32 FindLocation(const ShaderProgram& program, FindStageSlot findStageSlot) {
    LocationBuilder builder;
    for (s32 stage = 0; stage < StageCount; stage++) {
        if (program.createState.lock != 0) program.createState.Update(program);
        s32 slot = SlotNone;
        if ((StageBits[stage] & program.stageMask) != 0) {
            if (program.createState.lock != 0) program.createState.Update(program);
            const ShaderStageReflection* pReflection = GetReflection(program, stage);
            if (pReflection != nullptr) slot = findStageSlot(*pReflection);
        }
        builder.Add(stage, slot);
    }
    return builder.GetLocation();
}

}  // namespace

u32 ShaderProgram::FindUniformBlockLocation(const char* pName) const {
    return FindLocation(*this, [&](const ShaderStageReflection& reflection) {
        return FindSlot(reflection.pUniformBlocks, reflection.uniformBlockCount, pName);
    });
}

u32 ShaderProgram::FindStorageBlockLocation(const char* pName) const {
    return FindLocation(*this, [&](const ShaderStageReflection& reflection) {
        return FindSlot(reflection.pStorageBlocks, reflection.storageBlockCount, pName);
    });
}

}  // namespace agl
