// A program's block locations by name
#include <algorithm>
#include <cstring>

#include "agl/agl_ShaderReflection.h"

namespace agl {

namespace {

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
