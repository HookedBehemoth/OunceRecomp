#include "agl/agl_PrimitiveDraw.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_TextureDraw.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace agl::record {

namespace {

constexpr u32 kConstant_Color = 3;
constexpr u32 kConstant_Positions = 4;

const ShaderProgram& GetImmProgram() { return GetSystemProgram(SystemShaderProgram::DrawImm); }

}  // namespace

bool SetConstantPositions(const ShaderProgram& program, DrawHolder& holder, u32 index, const nn::util::Float3* pPositions, s32 count) {
    ResolveProgram(program.state.lock, program);
    const u32& offset = program.pSlots38[program.slots38Count > index ? index : 0u].location;
    if (offset == LocationWord::kNone) return false;
    nn::util::Float4 positions[kMaxConstantPositions];
    for (s32 i = 0; i < count; i++) {
        positions[i].x = pPositions[i].x;
        positions[i].y = pPositions[i].y;
        positions[i].z = pPositions[i].z;
        positions[i].w = 0.0f;
    }
    constexpr u32 kOnePositionWords = 3;
    const u32 words = count == 1 ? kOnePositionWords : static_cast<u32>(count) * 4;
    SetConstantWords(offset, holder, words, positions);
    return true;
}

void DrawImmLine(f32 width, DrawHolder& holder, const nn::util::Float3& from, const nn::util::Float3& to, const nn::util::Float4& color) {
    const ShaderProgram& program = GetImmProgram();
    SetConstantVec4Copy(program, holder, kConstant_Color, &color.x);
    const nn::util::Float3 positions[2] = {from, to};
    SetConstantPositions(program, holder, kConstant_Positions, positions, 2);
    SetLineWidth(nullptr, holder, width);
    nn::gfx::CommandBuffer(holder.pCommands).Draw(nn::gfx::PrimitiveTopology_LineList, 2, 0);
}

void DrawImmTriangle(DrawHolder& holder, const nn::util::Float3& a, const nn::util::Float3& b, const nn::util::Float3& c,
                     const nn::util::Float4& color) {
    const ShaderProgram& program = GetImmProgram();
    SetConstantVec4Copy(program, holder, kConstant_Color, &color.x);
    const nn::util::Float3 positions[3] = {a, b, c};
    SetConstantPositions(program, holder, kConstant_Positions, positions, 3);
    nn::gfx::CommandBuffer(holder.pCommands).Draw(nn::gfx::PrimitiveTopology_TriangleList, 3, 0);
}

void DrawImmPoint(DrawHolder& holder, const nn::util::Float3& position, const nn::util::Float4& color, f32 size) {
    const ShaderProgram& program = GetImmProgram();
    SetConstantVec4Copy(program, holder, kConstant_Color, &color.x);
    const nn::util::Float3 positions[2] = {position, {size, 0.0f, 0.0f}};
    SetConstantPositions(program, holder, kConstant_Positions, positions, 2);
    nn::gfx::CommandBuffer(holder.pCommands).Draw(nn::gfx::PrimitiveTopology_PointList, 1, 0);
}

}  // namespace agl::record
