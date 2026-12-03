#include "agl/agl_OutputObject.h"

#include <algorithm>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "nvn/nvn_Enum.h"

namespace agl {

namespace {

struct TableBlock {
    f32 unk00 = 0.0f;
    f32 unk04 = 0.0f;
    f32 unk08[2] = {};
    f32 size = 0.0f;
    f32 step = 0.0f;
    f32 unk18[2] = {};
};
static_assert(sizeof(TableBlock) == 0x20);

}  // namespace

void OutputObject::Draw(DrawHolder& holder, u32 index, RenderBuffer& buffer, const RegisteredTextureData& picture) {
    constexpr s32 kProgram_Table = 14;
    if (isOn == 0) return;
    TextureSamplerData& input = pInputs[index < inputCount ? index : 0];
    input.Show(picture);

    DrawState state;
    record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    record::Apply(holder, state);
    Viewport viewport;
    viewport.vtable = reinterpret_cast<u64>(engine::GetAddresses().pViewportVtable) + kVirtualTableHeader;
    viewport.bounds =
        CalcViewportBounds(buffer.GetVirtualWidth(), buffer.GetVirtualHeight(), *static_cast<const s32*>(engine::GetAddresses().pViewportMode));
    record::BeginTargets(holder, buffer, 1);
    record::SetViewport(holder, viewport, buffer);

    const u32 size = std::max<u32>(table.shape.width, 1);
    TableBlock block;
    block.unk00 = unk1c0c;
    block.unk04 = unk1c10;
    block.size = static_cast<f32>(size);
    block.step = 1.0f / static_cast<f32>(size - 1);
    const ShaderProgram& program = record::GetSystemProgram(kProgram_Table);
    record::BindProgram(holder, program);
    const UniformBlock& uniforms = GetUniformRing().Allocate(&block, sizeof block);
    record::ResolveProgram(program.state.lock, program);
    record::BindBlock(holder, uniforms, program.GetUniformBlockLocation(0), 0);
    record::BindTexture(holder, program, 0, reinterpret_cast<TextureSampler&>(input));
    record::BindTexture(holder, program, 1, reinterpret_cast<TextureSampler&>(table));
    const auto& indices = reinterpret_cast<const IndexStream&>(record::GetShapeMeshes().sphere);
    record::BindVertexStates(holder, record::GetShapeVertexArrays().sphere);
    record::BindVertexBuffers(holder, record::GetShapeVertexArrays().sphere);
    record::DrawIndices(holder, indices, indices.primitive, 1);
    record::PopTarget(holder);
}

}  // namespace agl
