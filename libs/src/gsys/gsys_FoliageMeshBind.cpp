// The foliage mesh draws' binds by a name's index
#include "gsys/gsys_Foliage.h"

namespace gsys {

void BindMeshUniformBlock(agl::JobHolder& holder, const MeshDrawRecord& record, s32 name,
                          const agl::UniformBlock& block, s32 element) {
    block.Bind(holder, record.pProgram->pLocations->GetUniformLocation(name), element);
}

void BindMeshStorageBlockList(agl::JobHolder& holder, const MeshDrawRecord& record, s32 name,
                              const StorageBlockList& list, s32 element) {
    list.GetCurrentBlock().Bind(holder, record.pProgram->pLocations->GetStorageLocation(name), element);
}

void BindMeshStorageBlock(agl::JobHolder& holder, const MeshDrawRecord& record, s32 name,
                          const agl::ShaderStorageBlock& block, s32 element) {
    block.Bind(holder, record.pProgram->pLocations->GetStorageLocation(name), element);
}

}  // namespace gsys
