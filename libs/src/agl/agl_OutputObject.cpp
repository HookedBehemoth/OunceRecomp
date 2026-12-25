#include "agl/agl_OutputObject.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_Enum.h"

namespace agl {

namespace {

struct TableBlock {
    f32 coordScale = 0.0f;
    f32 coordOffset = 0.0f;
    f32 layer = 0.0f;
    f32 reserved0c = 0.0f;
    f32 size = 0.0f;
    f32 step = 0.0f;
    f32 reserved18[2] = {};
};
static_assert(sizeof(TableBlock) == 0x20);

/// The layers as the table's program reads them
struct LayerBlock {
    struct Entry {
        u32 type = 0;
        u32 firstPoint = 0;
        u64 unk08 = 0;
    };

    void Add(const OutputObject& output, const OutputObject::Layer& layer);

    Entry entries[OutputObject::LayerCount];
    nn::util::Float4 points[OutputObject::ValueCount];
    u32 entryCount = 0;

private:
    void AddGroups(const OutputObject& output, const OutputObject::Layer& layer, s32 first, s32 groupCount, s32 groupSize);

    u32 m_PointCount = 0;   // (not read by the program: past the block's size)
};
constexpr usize kLayerBlockSize = 0x344;
static_assert(NN_OFFSETOF(LayerBlock, points) == 0xc0);
static_assert(NN_OFFSETOF(LayerBlock, entryCount) == 0x340);

void LayerBlock::Add(const OutputObject& output, const OutputObject::Layer& layer) {
    using Output = OutputObject;
    Entry& entry = entries[entryCount++];
    entry.type = layer.type;
    entry.firstPoint = m_PointCount;
    const auto first = static_cast<u32>(layer.first);
    const auto getValue = [&](u32 index) { return output.values[index < Output::ValueCount ? index : 0].value; };
    switch (layer.type) {
    case Output::LayerType_Curves: {
        constexpr s32 kSteps = 8;
        const Output::CurveSet& set = output.curveSets[first < Output::CurveSetCount ? first : 0];
        for (s32 i = 0; i < kSteps; i++) {
            const f32 t = static_cast<f32>(i) / static_cast<f32>(kSteps - 1);
            points[m_PointCount++] = {set.curves[0].Calc(t), set.curves[1].Calc(t), set.curves[2].Calc(t), set.curves[3].Calc(t)};
        }
        points[m_PointCount] = points[m_PointCount - 1];
        m_PointCount++;
        break;
    }
    case Output::LayerType_ColorGroups:
        points[m_PointCount++] = getValue(first);
        AddGroups(output, layer, layer.first + 1, 3, 3);
        break;
    case Output::LayerType_RangeGroups:
        AddGroups(output, layer, layer.first, 6, 2);
        break;
    default:
        if (layer.type < Output::LayerType_Curves || layer.type == Output::LayerType_OneValue) points[m_PointCount++] = getValue(first);
        break;
    }
}

/// A group that is not used has the values that change nothing
void LayerBlock::AddGroups(const OutputObject& output, const OutputObject::Layer& layer, s32 first, s32 groupCount, s32 groupSize) {
    constexpr nn::util::Float4 kUnused[3] = {{1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 0.5f, 0.0f, 0.0f}};
    const u32 used = (layer.flags & OutputObject::Layer::Flag_HasGroups) != 0 ? layer.flags >> 1 : 0u;
    for (s32 group = 0; group < groupCount; group++) {
        for (s32 i = 0; i < groupSize; i++) {
            const auto index = static_cast<u32>(first + group * groupSize + i);
            const bool isUsed = (used >> group & 1) != 0;
            points[m_PointCount++] = isUsed ? output.values[index < OutputObject::ValueCount ? index : 0].value : kUnused[i];
        }
    }
}

}  // namespace

void OutputObject::DrawTable(DrawHolder& holder) {
    constexpr u32 kAllTargets = 0xff;
    if (isOn == 0 || !NN_UTIL_HAS_ANY(flags, OutputObjectFlag::Changed | OutputObjectFlag::IsMade)) return;
    if (record::IsPlanningTextures(holder)) return;
    flags = flags & ~OutputObjectFlag::Changed;

    LayerBlock layerBlock{};   // (zeroed: the game leaves the points past the last as its stack had them)
    for (const LayerSlot& slot : slots) {
        if (slot.layer == None || layers[slot.layer].first == None) continue;
        layerBlock.Add(*this, layers[slot.layer]);
    }

    DrawState state;
    record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = 0;
    record::Apply(state, holder);
    const Viewport viewport = record::MakeViewport(buffer);
    record::SetViewport(viewport, holder, buffer);
    const ShaderProgram& program = record::GetSystemProgram(SystemShaderProgram::ColorCorrectionMap);
    record::BindProgram(program, holder);
    const UniformBlock& uniforms = GetUniformRing().Allocate(&layerBlock, kLayerBlockSize);
    record::ResolveProgram(program.state.lock, program);
    record::BindBlock(uniforms, holder, program.GetUniformBlockLocation(1), 0);

    const u32 size = nn::util::Max<u32>(tableTexture.shape.width, 1);
    const u32 sliceCount = nn::util::Max<u32>(tableTexture.shape.depth, 1);
    const auto& indices = record::GetShapeMeshes().quad.triangles;
    for (u32 slice = 0; slice < sliceCount; slice += TargetCount) {
        for (u32 i = 0; i < TargetCount; i++) {
            TargetData& target = targets[i];
            if (target.layer != slice + i) {
                target.dirty |= TargetData::Dirty_Layer;
                target.layer = static_cast<u16>(slice + i);
            }
            if (target.level != 0) {
                target.dirty |= TargetData::Dirty_Level;
                target.level = 0;
            }
            buffer.SetRenderTargetColor(static_cast<s32>(i), &target);
        }
        record::BeginTargets(buffer, holder, kAllTargets);
        TableBlock block;
        block.layer = static_cast<f32>(slice);
        block.size = static_cast<f32>(size);
        block.step = 1.0f / static_cast<f32>(size - 1);
        const UniformBlock& sliceUniforms = GetUniformRing().Allocate(&block, sizeof block);
        record::ResolveProgram(program.state.lock, program);
        record::BindBlock(sliceUniforms, holder, program.GetUniformBlockLocation(0), 0);
        record::BindVertexStates(record::GetShapeVertexArrays().quadPositions, holder);
        record::BindVertexBuffers(record::GetShapeVertexArrays().quadPositions, holder);
        record::DrawIndices(indices, holder, indices.primitive, 1);
        record::PopTarget(holder);
    }
    record::Barrier(buffer, holder, {nn::gfx::BarrierBit_OrderFragments});
}

void OutputObject::Draw(DrawHolder& holder, u32 index, RenderBuffer& buffer, const TextureData& picture) {
    if (isOn == 0) return;
    TextureSamplerData& input = pInputs[index < inputCount ? index : 0];
    input.Show(picture);

    DrawState state;
    record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    record::Apply(state, holder);
    const Viewport viewport = record::MakeViewport(buffer);
    record::BeginTargets(buffer, holder, 1);
    record::SetViewport(viewport, holder, buffer);

    const u32 size = nn::util::Max<u32>(table.shape.width, 1);
    TableBlock block;
    block.coordScale = tableCoordScale;
    block.coordOffset = tableCoordOffset;
    block.size = static_cast<f32>(size);
    block.step = 1.0f / static_cast<f32>(size - 1);
    const ShaderProgram& program = record::GetSystemProgram(SystemShaderProgram::ColorCorrection);
    record::BindProgram(program, holder);
    const UniformBlock& uniforms = GetUniformRing().Allocate(&block, sizeof block);
    record::ResolveProgram(program.state.lock, program);
    record::BindBlock(uniforms, holder, program.GetUniformBlockLocation(0), 0);
    record::BindTexture(program, holder, 0, input);
    record::BindTexture(program, holder, 1, table);
    const auto& indices = record::GetShapeMeshes().quad.triangles;
    record::BindVertexStates(record::GetShapeVertexArrays().quadPositions, holder);
    record::BindVertexBuffers(record::GetShapeVertexArrays().quadPositions, holder);
    record::DrawIndices(indices, holder, indices.primitive, 1);
    record::PopTarget(holder);
}

}  // namespace agl
