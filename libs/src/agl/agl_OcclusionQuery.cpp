#include "agl/agl_OcclusionQuery.h"
#include "agl/agl_GameLayer.h"
#include "agl/agl_TextureData.h"
#include "sead/sead_Heap.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Memory.h"

namespace agl {

namespace {

constexpr u32 kReportSlotShift = 5;   // 32 bytes a report

enum class QueryShape : u8 { Cylinder, Box, Sphere };

/// The query's class, told by its table of virtual functions
QueryShape GetShape(const OcclusionQuery& query) {
    const auto* pTable = *reinterpret_cast<u8* const*>(&query) - kVirtualTableHeader;
    if (pTable == engine::pCylinderQueryVtable) return QueryShape::Cylinder;
    if (pTable == engine::pBoxQueryVtable) return QueryShape::Box;
    if (pTable == engine::pSphereQueryVtable) return QueryShape::Sphere;
    engine::Fatal("an occlusion query of an unknown class");   // DEVIATION(engine-classes-known-only)
    return QueryShape::Cylinder;
}

/// A variation of the queries' program
const ShaderProgram& GetQueryProgram(u32 index) {
    const ShaderProgramVariations& programs = record::GetSystemProgramVariations(SystemShaderProgram::OcclusionQuery);
    return programs.pPrograms[index < programs.count ? index : 0];
}

void WriteMember(const UniformBlock& block, u32 element, s32 member, const nn::util::Float4& value) {
    u8* pElement = block.GetMemberAddress(member) + static_cast<u64>(block.GetAlignedSize()) * element;
    nn::util::CopyMemory(pElement, &value, sizeof(value));
}

OcclusionQueryUniform GetUniform(const CylinderQuery& query) {
    const nn::util::Float3& p = query.position;
    return {{p.x, p.y, p.z, query.height}, {query.radius + query.radius, 0.0f, 0.0f, 0.0f}};
}

OcclusionQueryUniform GetUniform(const BoxQuery& query) {
    const nn::util::Float3& min = query.min;
    const nn::util::Float3& max = query.max;
    return {{(max.x + min.x) * 0.5f, (max.y + min.y) * 0.5f, (max.z + min.z) * 0.5f, 0.0f},
            {max.x - min.x, max.y - min.y, max.z - min.z, 0.0f}};
}

void ApplyQueryState(DrawHolder& holder, u32 blendTargets, u32 colorMask) {
    DrawState state;
    record::Initialize(state);
    state.depthTest = 1;
    state.depthWrite = 0;
    state.flags = blendTargets;
    state.colorMask = colorMask;
    state.depthClamp = 1;
    record::Apply(state, holder);
}

}  // namespace

bool OcclusionQuery::IsInside(const nn::util::Float3& camera) const {
    switch (GetShape(*this)) {
    case QueryShape::Cylinder:
        return false;
    case QueryShape::Box: {
        const auto& box = static_cast<const BoxQuery&>(*this);
        return box.min.x <= camera.x && camera.x <= box.max.x && box.min.y <= camera.y && camera.y <= box.max.y &&
               box.min.z <= camera.z && camera.z <= box.max.z;
    }
    case QueryShape::Sphere: {
        const auto& sphere = static_cast<const SphereQuery&>(*this);
        const f32 x = camera.x - sphere.center.x;
        const f32 y = camera.y - sphere.center.y;
        const f32 z = camera.z - sphere.center.z;
        return nn::util::math::fma(z, z, nn::util::math::fma(x, x, y * y)) < sphere.radius * sphere.radius;
    }
    }
    return false;
}

void OcclusionQuery::WriteElement(const UniformBlock& block, u32 element) const {
    constexpr s32 kMember_Place = 0;
    constexpr s32 kMember_Size = 1;
    OcclusionQueryUniform uniform;
    switch (GetShape(*this)) {
    case QueryShape::Cylinder:
        uniform = GetUniform(static_cast<const CylinderQuery&>(*this));
        break;
    case QueryShape::Box:
        uniform = GetUniform(static_cast<const BoxQuery&>(*this));
        break;
    case QueryShape::Sphere: {
        const auto& sphere = static_cast<const SphereQuery&>(*this);
        WriteMember(block, element, kMember_Place,
                    {sphere.center.x, sphere.center.y, sphere.center.z, sphere.radius + sphere.radius});
        return;
    }
    }
    WriteMember(block, element, kMember_Place, uniform.place);
    WriteMember(block, element, kMember_Size, uniform.size);
}

const ShaderProgram* OcclusionQuery::GetProgram() const {
    constexpr u32 kCylinderProgram = 1;
    switch (GetShape(*this)) {
    case QueryShape::Cylinder: return &GetQueryProgram(kCylinderProgram);
    case QueryShape::Box: return record::GetSystemProgramVariations(SystemShaderProgram::OcclusionQuery).pDefault;
    case QueryShape::Sphere: return record::GetSystemProgramVariations(SystemShaderProgram::OcclusionQuery).pPrograms;
    }
    return nullptr;
}

namespace {

void BindShape(const OcclusionQuery& query, DrawHolder& holder, const UniformBlock& viewBlock, const VertexArray& array) {
    const ShaderProgram& program = *query.GetProgram();
    record::BindProgram(program, holder);
    record::ResolveProgram(program.state.lock, program);
    record::BindBlock(viewBlock, holder, program.GetUniformBlockLocation(0), 0);
    record::BindVertexStates(array, holder);
    record::BindVertexBuffers(array, holder);
}

/// The object's element of the objects block (the program's block objectsSlot) and the shape's mesh
void DrawShape(const OcclusionQuery& query, DrawHolder& holder, const UniformBlock& objectsBlock, s32 index,
               u32 objectsSlot, const IndexStream& mesh) {
    const ShaderProgram& program = *query.GetProgram();
    record::ResolveProgram(program.state.lock, program);
    record::BindBlock(objectsBlock, holder, program.GetUniformBlockLocation(objectsSlot), index);
    record::DrawIndices(mesh, holder, mesh.primitive, 1);
}

constexpr u32 kBoxesSlot = 1;
constexpr u32 kSpheresSlot = 2;
constexpr u32 kCylindersSlot = 3;

}  // namespace

void CylinderQuery::Bind(DrawHolder& holder, const UniformBlock& viewBlock) const {
    BindShape(*this, holder, viewBlock, record::GetShapeVertexArrays().cylinder);
}

void BoxQuery::Bind(DrawHolder& holder, const UniformBlock& viewBlock) const {
    BindShape(*this, holder, viewBlock, record::GetShapeVertexArrays().box);
}

void SphereQuery::Bind(DrawHolder& holder, const UniformBlock& viewBlock) const {
    BindShape(*this, holder, viewBlock, record::GetShapeVertexArrays().sphereLevelPositions);
}

void CylinderQuery::Draw(DrawHolder& holder, const UniformBlock& objectsBlock, s32 index) const {
    const u32 level = meshKind < 3u ? meshKind : 0u;
    DrawShape(*this, holder, objectsBlock, index, kCylindersSlot, record::GetShapeMeshes().cylinder.triangles[level]);
}

void BoxQuery::Draw(DrawHolder& holder, const UniformBlock& objectsBlock, s32 index) const {
    DrawShape(*this, holder, objectsBlock, index, kBoxesSlot, record::GetShapeMeshes().box.triangles);
}

void SphereQuery::Draw(DrawHolder& holder, const UniformBlock& objectsBlock, s32 index) const {
    const u32 level = meshKind < 3u ? meshKind : 0u;
    DrawShape(*this, holder, objectsBlock, index, kSpheresSlot, record::GetShapeMeshes().sphere.levels[level].points);
}

void OcclusionQuery::Bind(DrawHolder& holder, const UniformBlock& viewBlock) const {
    switch (GetShape(*this)) {
    case QueryShape::Cylinder: return static_cast<const CylinderQuery&>(*this).Bind(holder, viewBlock);
    case QueryShape::Box: return static_cast<const BoxQuery&>(*this).Bind(holder, viewBlock);
    case QueryShape::Sphere: return static_cast<const SphereQuery&>(*this).Bind(holder, viewBlock);
    }
}

void OcclusionQuery::Draw(DrawHolder& holder, const UniformBlock& objectsBlock, s32 index) const {
    switch (GetShape(*this)) {
    case QueryShape::Cylinder: return static_cast<const CylinderQuery&>(*this).Draw(holder, objectsBlock, index);
    case QueryShape::Box: return static_cast<const BoxQuery&>(*this).Draw(holder, objectsBlock, index);
    case QueryShape::Sphere: return static_cast<const SphereQuery&>(*this).Draw(holder, objectsBlock, index);
    }
}

void OcclusionQuery::DrawBox(DrawHolder& holder) {
    constexpr u32 kBoxProgram = 2;
    const VertexArray& box = record::GetShapeVertexArrays().sphereLevelPositions;
    record::BindVertexStates(box, holder);
    record::BindVertexBuffers(box, holder);
    record::BindProgram(GetQueryProgram(kBoxProgram), holder);
    record::DrawIndices(record::GetShapeMeshes().box.triangles, holder, nn::gfx::DrawPrimitive::Points, 1);
}

void OcclusionQuerySet::UpdateObjects() {
    if (!NN_UTIL_HAS_ANY(flags, Flag::Camera)) return;
    blockCopy = static_cast<u8>(1 - blockCopy);
    objectsBlock.SetCurrentCopy(blockCopy);
    for (s32 i = 0; i < queries.size(); ++i) {
        OcclusionQuery& query = *queries[i];
        query.WriteElement(objectsBlock, static_cast<u32>(i));
        query.AdvanceRow();
        objectsBlock.FlushElement(static_cast<u32>(i));
    }
}

bool OcclusionQuerySet::DrawTests(DrawHolder& holder, u32 viewIndex) {
    if (!NN_UTIL_HAS_ALL(flags, Flag::Enabled)) return false;
    ApplyQueryState(holder, 0, NN_UTIL_HAS_ANY(flags, Flag::ColorTarget) ? 0xfu : 0u);
    return Draw(holder, viewIndex, true);
}

bool OcclusionQuerySet::Draw(DrawHolder& holder, u32 viewIndex, bool report) {
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.SetPointSize(pointSize);
    const s32 count = queries.size();
    if (count == 0) return false;

    const OcclusionQueryView& view = views.get(static_cast<s32>(viewIndex));
    const u16 viewBit = static_cast<u16>(1u << (viewIndex & 31u));
    const ShaderProgram* pBoundProgram = nullptr;
    for (s32 i = 0; i < count; ++i) {
        OcclusionQuery& query = *queries[i];
        if ((query.nearViews & viewBit) == 0) continue;
        if (report) cmd.ResetCounter(nn::gfx::CounterType::SamplesPassed);

        if (query.IsInside(view.position)) {
            OcclusionQuery::DrawBox(holder);
            pBoundProgram = nullptr;
        } else {
            if (pBoundProgram != query.GetProgram()) {
                query.Bind(holder, view.block);
                pBoundProgram = query.GetProgram();
            }
            query.Draw(holder, objectsBlock, i);
        }

        if (report) {
            const u32 slot = static_cast<u32>(query.slotsPerRow) * query.row;
            query.GetSlotFlags(slot) |= 1;
            const u64 offset = static_cast<u64>(slot) << kReportSlotShift;
            cmd.ReportCounter(nn::gfx::CounterType::SamplesPassed, nn::gfx::Buffer::GetAddress(&query.reportBuffer) + offset);
        }
    }
    cmd.Barrier(nn::gfx::BarrierBit_OrderIndirectData);
    return true;
}

void OcclusionQueryContext::DrawQueries(DrawHolder& holder, const OcclusionDepthView& view, bool hasColorTarget) {
    OcclusionQuerySet* pSet = pQuerySet;
    if (pSet == nullptr) return;
    pSet->flags = pSet->flags & ~OcclusionQuerySetFlag::ColorTarget;
    if (hasColorTarget) pSet->flags = pSet->flags | OcclusionQuerySetFlag::ColorTarget;
    if (pSet->DrawTests(holder, view.index)) status = status | Status::Drawn;
    status = status | Status::Ran;
}

void OcclusionQueryContext::DrawLateQueries(DrawHolder& holder, const OcclusionDepthView& view) {
    if (!NN_UTIL_HAS_ANY(status, Status::Ran)) DrawQueries(holder, view, false);
}

void OcclusionQueryContext::ShowQueries(DrawHolder& holder, const OcclusionDepthView& view) {
    if (pQuerySet == nullptr || !NN_UTIL_HAS_ALL(pQuerySet->flags, OcclusionQuerySetFlag::Shown)) return;
    constexpr u32 kFirstTarget = 1;
    // (ORed into the constructor's mask, which has every channel already)
    DrawState defaults;
    record::Initialize(defaults);
    ApplyQueryState(holder, kFirstTarget, defaults.colorMask | nn::gfx::ChannelMask_Rgba);
    pQuerySet->Draw(holder, view.index, false);
}

void OcclusionQuery::Destruct() {
    *reinterpret_cast<const void**>(this) = engine::pOcclusionQueryVirtuals;
    if (NN_UTIL_HAS_ANY(state, cull::OcclusionQueryReportsState::OwnsMemory)) {
        if (pSlotFlags != nullptr) sead::DeleteArray(pSlotFlags);
        // (+0x30..+0x50 is a GPUMemAddress: its block ended and given back, its offset, pool and block cleared)
        ReleaseGpuMemory(&reportOffset);
    }
    if (NN_UTIL_HAS_ANY(state, cull::OcclusionQueryReportsState::BufferLive)) {
        GetRenderManager().FinalizeBuffer(&reportBuffer, RenderManager::ObjectKind_QueryBuffer);
    }
}

void OcclusionQuery::DestructAndDelete() {
    Destruct();
    DeleteObject(this, AllocationSize);
}

}  // namespace agl
