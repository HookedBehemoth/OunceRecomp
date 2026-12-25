#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "nn/gfx/gfx_Enum.h"

// The texture objects of the render manager: their NVN textures and the ids they are registered under

namespace agl {

/// The description of a texture's shape (desc_texture_slot_c)
nn::gfx::TextureDesc MakeTextureDesc(const DynamicTextureShape& shape);
/// An NVN texture builder of that description (desc_texture_slot_c)
GUEST_REPLACE(desc_texture_slot_c) void FillTextureBuilder(const DynamicTextureShape& shape, NvnTextureBuilderObject* pBuilder);
/// The memory a texture of the description needs, and its stride (texdata_init_from_desc_b)
GUEST_REPLACE(texdata_init_from_desc_b) void MeasureTexture(DynamicTextureShape& shape);
/// What a block of the texture's memory is asked for with, of the attribute, from the heap
GPUMemBlockDesc MakeBlockDesc(const DynamicTextureShape& shape, detail::MemoryAttribute attribute, sead::Heap* pHeap);

/// An unused handle with an object: the one of the id, a new one for -1. Null: none is left (desc_texture_slot_b)
GUEST_REPLACE(desc_texture_slot_b) TextureHandle* TakeTextureHandle(RenderManager& manager, const s32& id);
/// Registers an object's texture: its id, -1: none is left (desc_register_texture)
GUEST_REPLACE(desc_register_texture) s32 RegisterTexture(RenderManager& manager, const NvnTextureObject* pNvnTexture, const NvnTextureViewObject* pView, const char* pName);
/// A new texture over the memory, seen through the view (null: as it is): its id, -1: none is left (desc_register_view)
GUEST_REPLACE(desc_register_view) s32 RegisterTextureView(RenderManager& manager, const GPUMemAddress& memory, const DynamicTextureShape& shape, const NvnTextureViewObject* pView,
                        const char* pName);
/// The registered textures with references, each its name (filtered: only those holding the manager's log filter) and its
/// NVN texture's format, width and height, all dropped: a log stripped from the game (texture_objects_log)
GUEST_REPLACE(texture_objects_log) void LogTextureObjects(RenderManager& manager, bool isFiltered);
/// Makes the objects of released textures usable again (desc_deferred_free_drain)
GUEST_REPLACE(desc_deferred_free_drain) void DrainReleasedTextures(RenderManager& manager, u32 list);
/// Gives up a registration's reference: once none is left, its id is released (with the frames that may use it)
void UnregisterTexture(RenderManager& manager, s32 id);
/// The object's NVN texture finalized, no longer counted (texture_object_finalize)
GUEST_REPLACE(texture_object_finalize) void FinalizeTextureObject(RenderManager& manager, TextureObject& object);
/// Gives up a handle's reference of its object: the last one finalizes it and adds it to the list (texture_handle_object_release)
GUEST_REPLACE(texture_handle_object_release) void ReleaseHandleObject(TextureHandle& handle, UnusedList<TextureObject>& unusedObjects);
/// Gives up a handle and its reference of its object; under the manager's lock
void ReleaseTextureHandle(RenderManager& manager, TextureHandle& handle);
/// Clears the texture when textures are cleared at their first use (f_834bf140)
void ClearTextureAtUse(RenderManager& manager, DrawHolder& holder, const DynamicTexture& texture, const f32 (&color)[4]);

}  // namespace agl
