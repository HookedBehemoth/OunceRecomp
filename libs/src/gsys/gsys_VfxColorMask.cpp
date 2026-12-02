#include "gsys/gsys_VfxDraw.h"
#include "nvn/nvn_State.h"

namespace gsys {

// Four bits a target: red, green, blue, alpha
void SetVfxColorWriteMask(nn::gfx::CommandBuffer* pCmd, u32 mask) {
    constexpr s32 TargetCount = 8;
    nvn::ChannelMaskState channels;
    for (s32 i = 0; i < TargetCount; ++i) {
        const u32 bits = mask >> (4 * i);
        channels.SetChannelMask(i, (bits & 1u) != 0, (bits & 2u) != 0, (bits & 4u) != 0, (bits & 8u) != 0);
    }
    static_cast<nvn::CommandBuffer*>(pCmd->GetNativeCommandBuffer())->BindChannelMaskState(&channels);
}

}  // namespace gsys
