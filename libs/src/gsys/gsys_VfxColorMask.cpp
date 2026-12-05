#include "gsys/gsys_VfxDraw.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

// Four bits a target: red, green, blue, alpha
void SetVfxColorWriteMask(nn::gfx::CommandBuffer* pCmd, u32 mask) {
    nn::gfx::CommandBuffer::Wrap(*pCmd).BindChannelMasks(mask);
}

}  // namespace gsys
