// The foliage's binds by block name
#include "agl/agl_DrawRecord.h"
#include "gsys/gsys_Foliage.h"

namespace gsys {

void BindUniformBlockByName(agl::DrawHolder& holder, const agl::ShaderProgram& program, const char* pName, s32 slotHint,
                            const agl::UniformBlock& block, s32 element) {
    agl::record::ResolveProgram(program.state.lock, program);
    u32 location = program.GetUniformBlockLocation(static_cast<u32>(slotHint));
    if (location == agl::LocationWord::kNone) location = program.FindUniformBlockLocation(pName);
    agl::record::BindBlock(block, holder, location, element);
}

void BindStorageBlockByName(agl::DrawHolder& holder, const agl::ShaderProgram& program, const char* pName,
                            const agl::ShaderStorageBlock& block, const char*) {
    agl::record::BindBlock(block, holder, program.FindStorageBlockLocation(pName), 0);
}

void BindStorageBlockListByName(agl::DrawHolder& holder, const agl::ShaderProgram& program, const char* pName,
                                const StorageBlockList& list, s32 element) {
    agl::record::BindBlock(list.GetCurrentBlock(), holder, program.FindStorageBlockLocation(pName), element);
}

}  // namespace gsys
