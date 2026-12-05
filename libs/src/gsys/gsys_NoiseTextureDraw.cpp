#include <algorithm>

#include "agl/agl_CompressedCopy.h"
#include "agl/agl_DirtyWord.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_UniformRing.h"
#include "gsys/gsys_NoiseTexture.h"
#include "nn/gfx/gfx_Enum.h"

// The noises are drawn. The engine makes all of them three-dimensional and with one level; only those are drawn here

namespace gsys {

namespace {

enum ProgramIndex : s32 { Program_Gradient = 220, Program_Caustics = 222, Program_Cellular = 223 };

/// The program of a noise of this type, for a three-dimensional texture
const agl::ShaderProgram& GetNoiseProgram(ProgramIndex index, s32 type) {
    const agl::ShaderProgramVariations& programs = *agl::record::GetSystemProgram(index).pVariations;
    return *programs.GetVariation(static_cast<u32>(std::max(type * static_cast<s32>(programs.GetOptionStride(0)), 0)));
}

template <typename Values>
void BindValues(agl::DrawHolder& holder, const agl::ShaderProgram& program, const char* pName, const Values& values) {
    const u32 location = program.FindUniformBlockLocation(pName);
    agl::record::BindBlock(holder, agl::GetUniformRing().Allocate(&values, sizeof values), location, 0);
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
    agl::DrawState state;
    record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    state.colorMask |= kAllColors;
    state.cullMode = static_cast<u8>(nn::gfx::Face::None);
    record::Apply(holder, state);

    const auto& shown = reinterpret_cast<const agl::RegisteredTextureData&>(texture);
    record::LocalColorTarget target;
    record::LocalBuffer buffer;
    buffer.buffer.SetRenderTargetColor(0, &target.Get());
    const auto& indices = reinterpret_cast<const agl::IndexStream&>(record::GetShapeMeshes().screenQuad);
    const u32 sliceCount = std::max<u32>(shown.shape.depth, 1);
    for (u32 slice = 0; slice < sliceCount; slice++) {
        reinterpret_cast<agl::TargetData&>(target.Get()).Show(shown, 0, slice);
        buffer.SetSize(record::GetSize(target.Get()));
        record::BeginTargets(holder, buffer.buffer, kTargetsUsed);
        record::SetViewport(holder, buffer.viewport, buffer.buffer);

        CommonValues values;
        values.scale = coordScale.ref();
        values.offset = coordOffset.ref();
        values.z = (static_cast<f32>(slice) + 0.5f) / static_cast<f32>(sliceCount);
        BindValues(holder, program, "ProceduralNoiseCommon", values);

        record::BindVertexStates(holder, record::GetShapeVertexArrays().screenQuad);
        record::BindVertexBuffers(holder, record::GetShapeVertexArrays().screenQuad);
        record::DrawIndices(holder, indices, indices.primitive, 1);
        record::PopTarget(holder);
    }
    record::Barrier(holder, reinterpret_cast<const record::BarrierTarget&>(texture), {nn::gfx::BarrierBit_OrderFragments});
}

void CausticsNoiseTexture::Draw(agl::DrawHolder& holder) const {
    const agl::ShaderProgram& program = GetNoiseProgram(Program_Caustics, noiseType.ref());
    agl::record::BindProgram(holder, program);
    BindValues(holder, program, "CausticsNoiseParam",
               CausticsValues{valueScale.ref(), featureIntensity.ref(), power.ref(), colorShift.ref(), smoothness.ref()});
    DrawSlices(holder, program);
}

void CellularNoiseTexture::Draw(agl::DrawHolder& holder) const {
    const agl::ShaderProgram& program = GetNoiseProgram(Program_Cellular, 0);
    agl::record::BindProgram(holder, program);
    BindValues(holder, program, "CellularNoiseParam", CellularValues{randomScale.ref()});
    DrawSlices(holder, program);
}

void GradientNoiseTexture::Draw(agl::DrawHolder& holder) const {
    const agl::ShaderProgram& program = GetNoiseProgram(Program_Gradient, noiseType.ref());
    agl::record::BindProgram(holder, program);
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
        agl::record::CompressTextureLevels(holder, reinterpret_cast<const agl::RegisteredTextureData&>(noise.texture),
                                           reinterpret_cast<const agl::RegisteredTextureData&>(entry.compressed));
    };
    draw(Caustics, static_cast<CausticsNoiseTexture*>(nullptr));
    draw(Cellular, static_cast<CellularNoiseTexture*>(nullptr));
    draw(Gradient, static_cast<GradientNoiseTexture*>(nullptr));
}

}  // namespace gsys
