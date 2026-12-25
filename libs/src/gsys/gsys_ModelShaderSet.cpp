#include "gsys/gsys_ModelShaderSet.h"

#include "agl/agl_DrawHolder.h"
#include "agl/agl_TextureData.h"
#include "engine/engine_Calls.h"

namespace gsys {

void ModelShaderBuffers::Finalize(const void* /*pDevice*/) {
    for (u32 i = 0; i < bufferCount; i++) pBuffers[i].Finalize();
    flags = ModelShaderBuffersFlag::None;
    pUnk30 = nullptr;
    pUnk38 = nullptr;
}

// (the block's destructor, agl_memory_pool_destruct, is inlined in the game)
void ModelShaderSet::Destruct() {
    // The memory of +0x88 and +0xb8 is deleted with the size 1, as the game deletes it
    constexpr u64 kDeleteSize = 1;
    pVirtuals = engine::pModelShaderSetVirtuals;
    if (pUnk088 != nullptr && NN_UTIL_HAS_ANY(buffers.flags, ModelShaderBuffersFlag::Made)) {
        buffers.Finalize(agl::GetRenderManager().pDevice);
    }
    if (pUnk088 != nullptr) agl::DeleteObject(pUnk088, kDeleteSize);
    if (pUnk0b8 != nullptr) agl::DeleteObject(pUnk0b8, kDeleteSize);
    memory.Destruct();
}

}  // namespace gsys
