#include "agl/agl_Draw.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_TextureData.h"
#include "engine/engine_Calls.h"

namespace agl {

void VertexBuffer::Destruct() {
    pVirtuals = engine::pVertexBufferVirtuals;
    if (memory.pPool == nullptr) return;
    GetRenderManager().FinalizeBuffer(&buffer, RenderManager::ObjectKind_VertexBuffer);
    for (Element& element : elements) element.enabled = 0;
    memory.offset = 0;
    memory.pPool = nullptr;
    memory.pBlock = nullptr;
    unk118 = 0;
    size = 0;
}

void IndexStream::Destruct() {
    pVirtuals = engine::pIndexStreamVirtuals;
    if (memory.pPool == nullptr) return;
    GetRenderManager().FinalizeBuffer(&buffer, RenderManager::ObjectKind_IndexBuffer);
    memory.offset = 0;
    memory.pPool = nullptr;
    memory.pBlock = nullptr;
    indexCount = 0;
    unk34 = 0;
}

void IndexStream::DestructAndDelete() {
    pVirtuals = engine::pIndexStreamVirtuals;
    if (memory.pPool != nullptr) GetRenderManager().FinalizeBuffer(&buffer, RenderManager::ObjectKind_IndexBuffer);
    DeleteObject(this, AllocationSize);
}

}  // namespace agl
