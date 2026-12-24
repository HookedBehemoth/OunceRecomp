
#include "agl/agl_CompressedCopy.h"
#include "agl/agl_DirtyWord.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_TextureLevels.h"
#include "agl/agl_UniformRing.h"
#include "gsys/gsys_NoiseTexture.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/util/util_MinMax.h"

// The noises are drawn. The engine makes all of them three-dimensional and with one level

namespace gsys {

namespace {

/// The program of a noise of this type, for a three-dimensional texture
const agl::ShaderProgram& GetNoiseProgram(agl::SystemShaderProgram index, s32 type) {
    const agl::ShaderProgramVariations& programs = agl::record::GetSystemProgramVariations(index);
    return *programs.GetVariation(static_cast<u32>(nn::util::Max(type * static_cast<s32>(programs.GetOptionStride(0)), 0)));
}

template <typename Values>
void BindValues(agl::DrawHolder& holder, const agl::ShaderProgram& program, const char* pName, const Values& values) {
    const u32 location = program.FindUniformBlockLocation(pName);
    agl::record::BindBlock(agl::GetUniformRing().Allocate(&values, sizeof values), holder, location, 0);
}

struct CausticsValues {
    f32 valueScale = 0.0f;
    f32 featureIntensity = 0.0f;
    f32 power = 0.0f;
    f32 colorShift = 0.0f;
    f32 smoothness = 0.0f;
    u32 unused[3] = {};
};
struct CellularValues {
    f32 randomScale = 0.0f;
    u32 unused[3] = {};
};
struct GradientValues {
    f32 valueScale = 0.0f;
    f32 featureIntensity = 0.0f;
    u32 unused[2] = {};
};
struct CommonValues {
    nn::util::Float3 scale = {};
    f32 z = 0.0f;   // the slice's middle, 0 to 1
    nn::util::Float3 offset = {};
    u32 unused = 0;
    s32 face = 0;   // of a cube
};

}  // namespace

void NoiseTexture::DrawSlices(agl::DrawHolder& holder, const agl::ShaderProgram& program) const {
    namespace record = agl::record;
    constexpr u32 kTargetsUsed = 1;
    constexpr u32 kAllColors = 0xf;
    constexpr u32 kCubeFaceCount = 6;
    const u16 type = texture.shape.type;
    const bool isCube = (type & ~1u) == agl::DynamicTextureShape::Type_Cube;   // (a cube array: its first cube)
    if (!isCube && type != agl::DynamicTextureShape::Type_3d && type != agl::DynamicTextureShape::Type_2d) return;
    agl::DrawState state;
    record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    state.colorMask |= kAllColors;
    state.cullMode = static_cast<u8>(nn::gfx::Face::None);
    record::Apply(state, holder);

    const agl::TextureData& shown = texture;
    record::LocalColorTarget target;
    record::LocalBuffer buffer;
    buffer.buffer.SetRenderTargetColor(0, &target.Get());
    const auto& indices = record::GetShapeMeshes().screenQuad.triangles;
    const bool is3d = shown.shape.type == agl::DynamicTextureShape::Type_3d;
    const u32 layerCount = isCube ? kCubeFaceCount : is3d ? nn::util::Max<u32>(shown.shape.depth, 1) : 1;
    for (u32 layer = 0; layer < layerCount; layer++) {
        target.Get().Show(shown, 0, layer);
        buffer.SetSize(record::GetSize(target.Get()));
        record::BeginTargets(buffer.buffer, holder, kTargetsUsed);
        record::SetViewport(buffer.viewport, holder, buffer.buffer);

        CommonValues values;
        values.scale = coordScale.ref();
        values.offset = coordOffset.ref();
        if (is3d) values.z = (static_cast<f32>(layer) + 0.5f) / static_cast<f32>(layerCount);
        if (isCube) values.face = static_cast<s32>(layer);
        BindValues(holder, program, "ProceduralNoiseCommon", values);

        record::BindVertexStates(record::GetShapeVertexArrays().screenQuad, holder);
        record::BindVertexBuffers(record::GetShapeVertexArrays().screenQuad, holder);
        record::DrawIndices(indices, holder, indices.primitive, 1);
        record::PopTarget(holder);
    }
    record::Barrier(texture, holder, {nn::gfx::BarrierBit_OrderFragments});
    record::DrawTextureLevels(texture, holder);
}

void CausticsNoiseTexture::Draw(agl::DrawHolder& holder) const {
    const agl::ShaderProgram& program = GetNoiseProgram(agl::SystemShaderProgram::NoiseCaustics, noiseType.ref());
    agl::record::BindProgram(program, holder);
    BindValues(holder, program, "CausticsNoiseParam",
               CausticsValues{valueScale.ref(), featureIntensity.ref(), power.ref(), colorShift.ref(), smoothness.ref()});
    DrawSlices(holder, program);
}

void CellularNoiseTexture::Draw(agl::DrawHolder& holder) const {
    const agl::ShaderProgram& program = GetNoiseProgram(agl::SystemShaderProgram::NoiseCellular, 0);
    agl::record::BindProgram(program, holder);
    BindValues(holder, program, "CellularNoiseParam", CellularValues{randomScale.ref()});
    DrawSlices(holder, program);
}

void GradientNoiseTexture::Draw(agl::DrawHolder& holder) const {
    const agl::ShaderProgram& program = GetNoiseProgram(agl::SystemShaderProgram::NoiseGradient, noiseType.ref());
    agl::record::BindProgram(program, holder);
    BindValues(holder, program, "GradientNoiseParam", GradientValues{valueScale.ref(), featureIntensity.ref()});
    DrawSlices(holder, program);
}

void NoiseTextureSet::Draw(agl::DrawHolder& holder) {
    const auto draw = [&](s32 index, auto* pKind) {
        NoiseTextureEntry& entry = entries.get(index);
        NoiseTexture& noise = *entry.pNoise;
        if (!agl::UpdateDirty(noise.dirty, [](u32) {})) return;
        static_cast<decltype(pKind)>(&noise)->Draw(holder);
        if (entry.memory.pPool == nullptr) return;
        agl::record::CompressTextureLevels(holder, noise.texture, entry.compressed);
    };
    draw(Caustics, static_cast<CausticsNoiseTexture*>(nullptr));
    draw(Cellular, static_cast<CellularNoiseTexture*>(nullptr));
    draw(Gradient, static_cast<GradientNoiseTexture*>(nullptr));
}

}  // namespace gsys
