#include "gsys/gsys_MotionBlur.h"

#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordTexture.h"
#include "gsys/gsys_SceneDispatch.h"

namespace gsys {

namespace {

constexpr s32 kProgram = 259;

/// The first member of the pass's block
struct MotionBlurBlock {
    u32 width;
    u32 height;
    f32 value;
};

template <typename T>
const T& GetObject(const void* pSlot) { return **static_cast<const T* const*>(pSlot); }

const agl::ShaderProgram& GetProgram(const MotionBlur& blur) {
    struct Programs {
        u8 reserved00[0x10] = {};
        const agl::ShaderProgram* const* ppPrograms = nullptr;   // +0x10
    };
    const agl::ShaderProgramVariations& variations =
        *GetObject<Programs>(engine::GetAddresses().pScaledDrawPrograms).ppPrograms[kProgram]->pVariations;
    const s32 index = blur.quality * static_cast<s32>(variations.GetOptionStride(0)) +
                      blur.isSecondKind * static_cast<s32>(variations.GetOptionStride(1));
    return *variations.GetVariation(index < 1 ? 0u : static_cast<u32>(index));
}

void WaitForTexture(agl::DrawHolder& holder, const agl::RegisteredTextureData& texture) {
    constexpr u32 kTargetWrites = 2;
    agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(texture.memory), {kTargetWrites});
}

}  // namespace

void MotionBlur::Draw(agl::DrawHolder& holder, const Textures& textures) {
    const u32 width = textures.pColor->GetWidth();
    const u32 height = textures.pColor->GetHeight();
    agl::DynamicTextureDesc desc;
    desc.pName = "aglMotionBlur::tmp_tex";
    desc.format = textures.pColor->format;
    desc.width = width;
    desc.height = height;
    agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::MotionBlur);

    // (the textures it reads are in the system's tables)
    auto& block = *reinterpret_cast<MotionBlurBlock*>(pBlock->GetMemberData(0));
    block.width = width;
    block.height = height;
    block.value = value;

    agl::record::BindProgram(holder, GetProgram(*this));
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = 0;
    state.colorMask = 0xff;
    agl::record::Apply(holder, state);

    agl::record::LocalColorTarget target;
    target.SetTexture(&texture);
    agl::record::LocalBuffer buffer;
    buffer.SetSize({static_cast<f32>(width), static_cast<f32>(height)});
    buffer.buffer.SetRenderTargetColor(0, &target.Get());
    agl::record::SetViewport(holder, buffer.viewport, buffer.buffer);
    WaitForTexture(holder, *textures.pWaitedFor);
    agl::record::BeginTargets(holder, buffer.buffer, 0);

    const auto& arrays = GetObject<agl::PrimitiveShapeVertexArrays>(engine::GetAddresses().pPrimitiveVertexArrays).screenQuad;
    agl::record::BindVertexStates(holder, arrays);
    agl::record::BindVertexBuffers(holder, arrays);
    const auto& meshes = GetObject<agl::PrimitiveShapeMeshes>(engine::GetAddresses().pPrimitiveMeshes);
    const auto& quad = reinterpret_cast<const agl::IndexStream&>(meshes.screenQuad);
    agl::record::DrawIndices(holder, quad, quad.primitive, 1);
    agl::record::PopTarget(holder);
    WaitForTexture(holder, texture);
    CopyTexture(holder, texture, *textures.pColor);
    void* pTexture = &texture;
    agl::record::FreeTexture(pTexture);
}

}  // namespace gsys
