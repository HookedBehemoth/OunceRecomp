// nn::gfx::ResTextureFile::ResCast (gfx_res_texture_file): a texture file relocated on its first use
#include "nn/gfx/gfx_ResTextureFile.h"

namespace nn::gfx {

ResTextureFile* ResTextureFile::ResCast(void* pFile) {
    auto* pResFile = static_cast<ResTextureFile*>(pFile);
    if (!pResFile->fileHeader.IsRelocated()) pResFile->fileHeader.GetRelocationTable()->Relocate();
    return pResFile;
}

}  // namespace nn::gfx
