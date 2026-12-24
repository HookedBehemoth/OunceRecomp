#include "gsys/gsys_Occluder.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_ProgramConstant.h"
#include "agl/agl_TextureDraw.h"

namespace gsys {

namespace {

constexpr u8 kDepthAlways = 8;
constexpr f32 kShownPart = 0.85f;      // of a cell's width and height
constexpr f32 kUseCamera = -1.0f;      // shownNear / shownFar: the camera's
constexpr u8 kCellMarkClosed = 1u << 0;
constexpr u8 kCellFlagsClosed = 3u;

}  // namespace

void GridOccluder::Draw(agl::DrawHolder& holder, const agl::RenderBuffer& buffer, const agl::Viewport& viewport) const {
    if ((flags & GridOccluderFlag::kDebugDraw) == 0) return;
    const agl::ShaderProgram& program = *agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::ClearQuad).pDefault;
    agl::record::BindProgram(program, holder);
    agl::DrawState state;
    agl::record::Initialize(state);
    state.flags = 0;
    state.colorMask = 0;
    state.depthTest = 1;
    state.depthWrite = 1;
    state.depthFunc = kDepthAlways;
    agl::record::Apply(state, holder);
    const agl::VertexArray& quad = agl::record::GetShapeVertexArrays().screenQuad;
    agl::record::BindVertexStates(quad, holder);
    agl::record::BindVertexBuffers(quad, holder);

    const agl::ViewportBounds& area = viewport.bounds;
    const s32 columns = currentProj.nx;
    const s32 rows = currentProj.ny;
    agl::DepthGridView camera;
    camera.Set(current);
    const f32 nearDepth = shownNear != kUseCamera ? shownNear : current.nearZ;
    const f32 farDepth = shownFar != kUseCamera ? shownFar : current.farZ;
    if (currentProj.ny < 1) return;

    const f32 cellWidth = (area.x1 - area.x0) / static_cast<f32>(columns);
    const f32 cellHeight = (area.y1 - area.y0) / static_cast<f32>(rows);
    const f32 width = cellWidth * kShownPart;
    const f32 height = cellHeight * kShownPart;
    const f32 marginX = (cellWidth - width) * 0.5f;
    const f32 marginY = (cellHeight - height) * 0.5f;
    const agl::IndexStream& mesh = agl::record::GetShapeMeshes().screenQuad.triangles;
    for (u32 row = 0; static_cast<s32>(row) < currentProj.ny; ++row) {
        const GridCell* pRow = pCells + static_cast<u32>(currentProj.nx) * row;
        for (s64 column = 0; column < currentProj.nx; ++column) {
            const GridCell& cell = pRow[column];
            if ((cell.marks & kCellMarkClosed) != 0 || (cell.flags & kCellFlagsClosed) != 0) continue;
            if (!(nearDepth < cell.depth && cell.depth < farDepth)) continue;
            const f32 depth = camera.depthScale * (1.0f - camera.depthNearDistance / (cell.depth + shownDepthOffset));
            const f32 clamped = depth < 0.0f ? 0.0f : (depth > 1.0f ? 1.0f : depth);
            const f32 z = current.depthRangeZeroToOne == 0 ? 1.0f - clamped : clamped;
            agl::record::SetConstantFloat(program, holder, agl::TextureConstant::QuadTriangleZ, z);
            const f32 x = static_cast<f32>(static_cast<u32>(column)) * cellWidth + marginX;
            const f32 y = ((static_cast<f32>(currentProj.ny) - 1.0f) - static_cast<f32>(row)) * cellHeight + marginY;
            agl::record::SetViewport(agl::record::MakeRectangle(x, y, width, height), holder, buffer);
            agl::record::DrawIndices(mesh, holder, mesh.primitive, 1);
        }
    }
}

}  // namespace gsys
