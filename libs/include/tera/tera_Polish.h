#pragma once

#include "agl/agl_TextureTexels.h"
#include "tera/tera_System.h"

namespace agl {
struct DrawHolder;
}

namespace tera {

// The polish of a terrain texture once it is loaded (the stream manager's request listener 4, a tool's): its
// dependencies drawn into it, or a copy of the parent's quarter, a read back, and the levels drawn. -1: not ready (the
// hold is dropped), 0: not yet, 3: done
GUEST_REPLACE(terrain_tera_polish) s32 PolishTexture(void* pOwner, agl::DrawHolder& holder, const StreamNotice& notice);

// The engine's: the parent's quarter (childIndex) of its texture into the node's (mode 3; region width -1: all)
GUEST_CALL(tera_polish_from_parent) void PolishFromParent(Node* parent, agl::DrawHolder& holder, const Descriptor* desc,
                                                          Node* node, s32 mode, u32 childIndex,
                                                          const agl::TexelRegion* region, void* unk);
// The engine's: the node's texture's edges from its neighbours (mode 4 does nothing)
GUEST_CALL(tera_polish_edges) u32 PolishEdges(Node* node, agl::DrawHolder& holder, const Descriptor* desc, s32 mode,
                                              u32 unk);
// The engine's: the node's texels read back to the CPU
GUEST_CALL(terrain_polish_readback_caller) void ReadBackPolished(Node* node, const Descriptor* desc);
// The engine's: each level of a texture drawn into another
GUEST_CALL(texture_levels_copy_draw) void CopyTextureLevels(const agl::TextureData& source, agl::DrawHolder& holder,
                                                           const agl::TextureData& target);

}  // namespace tera
