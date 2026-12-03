#include "gsys/gsys_VfxDraw.h"
#include "nvn/nvn_Procs.h"
#include "nvn/nvn_State.h"

namespace gsys {

// Four bits a target: red, green, blue, alpha
void SetVfxColorWriteMask(nn::gfx::CommandBuffer* pCmd, u32 mask) {
    constexpr s32 TargetCount = 8;
    const nvn::Procs& procs = nvn::GetProcs();
    nvn::ChannelMaskState channels{};
    for (s32 i = 0; i < TargetCount; ++i) {
        const u32 bits = mask >> (4 * i);
        procs.ChannelMaskStateSetChannelMask(&channels, i, bits & 1u, bits >> 1 & 1u, bits >> 2 & 1u, bits >> 3 & 1u);
    }
    procs.CommandBufferBindChannelMaskState(pCmd->GetNativeCommandBuffer(), &channels);
}

}  // namespace gsys
