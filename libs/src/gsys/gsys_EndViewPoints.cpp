// The end pass's points: one point a request in the view's list (pass_end_view_images' draw)

#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_UniformRing.h"
#include "gsys/gsys_EndViewPoints.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/os/os_Mutex.h"

namespace gsys {

namespace {

constexpr u32 kDirty_Wrap = 1u << 1;
constexpr u32 kDirty_Filter = 1u << 2;
constexpr u8 kMipFilter = 1;
constexpr u8 kWrapMode1 = 1;
constexpr u32 kPrimitive_Points = 0;   // (NVN's)
// The program's options from the first texture's type: 2 (an array), 4 (a cube), else
constexpr u32 kOption_Texture0Type2 = 8;
constexpr u32 kOption_Texture0Type4 = 0xc;
constexpr u32 kOption_Texture0 = 4;
constexpr u32 kOption_Texture1 = 2;
constexpr u32 kOption_Texture2 = 1;
constexpr u16 kTextureType2 = 2;
constexpr u16 kTextureType4 = 4;

/// What a point's program reads
struct PointUniforms {
    nn::util::Float3 values = {};
    f32 zero = 0.0f;
    nn::util::Float2 invSize = {};   // +0x10: 1 / the inputs' size
    u8 unk18[8] = {};                // (the game uploads its stack's bytes here, unwritten)
};
static_assert(sizeof(PointUniforms) == 0x20);

}  // namespace

void EndViewPoints::Draw(agl::DrawHolder& holder, const Inputs& inputs, u32 viewSlot) {
    EndViewPointView& view = pViews[viewSlot < viewCount ? static_cast<s32>(viewSlot) : 0];
    if (view.pointCount < 1) return;
    nn::os::LockMutex(&mutex);
    agl::record::LocalBuffer target;
    target.SetSize({1.0f, 1.0f});
    agl::record::PushTarget(holder, target.buffer, "Empty");
    agl::record::SetTargets(target.buffer, holder, 0, 0);
    agl::record::SetViewport(target.viewport, holder, target.buffer);

    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.colorMask = 0;
    state.flags = 0;
    agl::record::Apply(state, holder);

    u32 options = 0;
    const bool drawsTexture0 = inputs.pTexture0 != nullptr &&
        NN_UTIL_HAS_ANY(view.flags, EndViewPointViewFlag::Texture0);
    if (drawsTexture0) {
        const u16 type = inputs.pTexture0->shape.type;
        options = type == kTextureType2 ? kOption_Texture0Type2 : type == kTextureType4 ? kOption_Texture0Type4 : kOption_Texture0;
    }
    const bool drawsTexture1 = inputs.pTexture1 != nullptr &&
        NN_UTIL_HAS_ANY(view.flags, EndViewPointViewFlag::Texture1);
    const bool drawsTexture2 = inputs.pTexture2 != nullptr &&
        NN_UTIL_HAS_ANY(view.flags, EndViewPointViewFlag::Texture2);
    options |= (drawsTexture1 ? kOption_Texture1 : 0u) | (drawsTexture2 ? kOption_Texture2 : 0u);
    const agl::ShaderProgram& program = *pPrograms->pVariations->GetVariation(options);
    agl::record::BindProgram(program, holder);
    {
        agl::record::Sampler sampler(true);
        agl::TextureSamplerData& data = sampler.Get();
        data.desc.mipFilter = kMipFilter;
        data.desc.magFilter = inputs.filter;
        data.desc.minFilter = inputs.filter;
        __atomic_fetch_or(&data.dirty, kDirty_Filter, __ATOMIC_RELAXED);
        if (inputs.wrapMode == 1) {
            data.desc.wrap[2] = kWrapMode1;
            data.desc.wrap[0] = kWrapMode1;
            data.desc.wrap[1] = kWrapMode1;
            __atomic_fetch_or(&data.dirty, kDirty_Wrap, __ATOMIC_RELAXED);
        }
        if (drawsTexture0) {
            data.Show(*inputs.pTexture0);
            agl::record::BindTexture(program, holder, 0, data);
        }
        if (drawsTexture1) {
            data.Show(*inputs.pTexture1);
            agl::record::BindTexture(program, holder, 1, data);
        }
        if (drawsTexture2) {
            data.Show(*inputs.pTexture2);
            agl::record::BindTexture(program, holder, 2, data);
        }
        PointUniforms uniforms;
        uniforms.invSize = {1.0f / static_cast<f32>(inputs.width), 1.0f / static_cast<f32>(inputs.height)};
        nn::gfx::CommandBuffer cmd(holder.pCommands);
        for (s32 i = 0; i < view.pointCount; i++) {
            const EndViewPoint& point = *view.ppPoints[i];
            uniforms.values = point.values;
            uniforms.zero = 0.0f;
            agl::UniformBlock* pBlock = nullptr;
            agl::UniformRing::Allocate(pBlock, &uniforms, sizeof(uniforms));
            agl::record::ResolveProgram(program.state.lock, program);
            agl::record::BindBlockAt(*pBlock, holder, program.pUniformLocations[0].location, 0);
            const u8 element = point.elements[view.elementIndex];
            agl::record::ResolveProgram(program.state.lock, program);
            agl::record::BindBlock(view.storage, holder, program.pStorageLocations[0].location, element);
            nn::gfx::CommandBuffer(holder.pCommands).DrawArrays(kPrimitive_Points, 0, 1);
        }
    }
    agl::record::PopTarget(holder);
    nn::os::UnlockMutex(&mutex);
}

}  // namespace gsys
