#include "gsys/gsys_MapFrame.h"

#include <algorithm>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_UniformRing.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

void MapFrame::Fill(agl::DrawHolder& holder, const agl::ShaderProgram& program, const Values& values) const {
    constexpr u32 kGroupShift = 3;   // a group is 8 by 8 texels
    const agl::UniformBlock& block = agl::GetUniformRing().Allocate(&values, sizeof values);
    agl::record::BindProgram(holder, program);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetUniformBlockLocation(0), 0);
    agl::record::Image image(texture);
    agl::record::BindImage(holder, program, image.Get());
    const s32 height = std::max<s32>(texture.shape.height, 1);
    nvn::GetProcs().CommandBufferDispatchCompute(holder.pCommands, texture.shape.width >> kGroupShift, height >> kGroupShift, 1);
    agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(texture), {nvn::BarrierBits_OrderPrimitives});
}

}  // namespace gsys
