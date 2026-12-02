// The foliage's binds by block name
#include "agl/agl_Draw.h"
#include "gsys/gsys_Foliage.h"

namespace gsys {

void BindUniformBlockByName(agl::JobHolder& holder, const agl::ShaderProgram& program, const char* pName, s32 slotHint,
                            const agl::UniformBlock& block, s32 element) {
    if (program.state.lock != 0) program.state.Update(program);
    u32 location = program.GetUniformBlockLocation(static_cast<u32>(slotHint));
    if (location == agl::LocationWord::kNone) location = program.FindUniformBlockLocation(pName);
    block.Bind(&holder.commandBuffer, location, element);
}

void BindStorageBlockByName(agl::JobHolder& holder, const agl::ShaderProgram& program, const char* pName,
                            const agl::ShaderStorageBlock& block, const char*) {
    block.Bind(&holder.commandBuffer, program.FindStorageBlockLocation(pName), 0);
}

void BindStorageBlockListByName(agl::JobHolder& holder, const agl::ShaderProgram& program, const char* pName,
                                const StorageBlockList& list, s32 element) {
    list.GetCurrentBlock().Bind(&holder.commandBuffer, program.FindStorageBlockLocation(pName), element);
}

}  // namespace gsys
