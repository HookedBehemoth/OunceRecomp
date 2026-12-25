#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_ResTextureFile.h"

namespace ui2d {

/// A file of the 2D library's textures, used where it was loaded: its pool, every texture and view, then their
/// descriptor slots
GUEST_REPLACE(texdata_load_in_place_a) nn::gfx::ResTextureFile* LoadTextureFile(void* pData);

}  // namespace ui2d
