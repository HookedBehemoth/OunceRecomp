#include "ss_shadow_port.h"

#include <cstring>

#include "gsys/gsys_ScreenSpaceShadow.h"

namespace hr {

SsShadowBlocks ss_shadow_blocks(const SceneInputs::SsShadow& settings, const float (&view)[12], const float (&projection)[16],
                                float near_z, float far_z, uint32_t width, uint32_t height) {
    constexpr uint32_t kContextBytes = 0x80, kSizeBytes = 0x30;   // (as the shader binds them)
    static_assert(sizeof(gsys::ScreenSpaceShadowContext) <= kContextBytes && sizeof(gsys::ScreenSpaceShadowSize) <= kSizeBytes);
    SsShadowBlocks out;
    out.context.assign(kContextBytes, 0);
    out.size.assign(kSizeBytes, 0);

    const agl::UniformBlockMember member;
    const agl::UniformBlockLayout layout{&member};
    std::vector<uint8_t> memory(2 * agl::kUniformBlockAlignment, 0);
    agl::detail::MemoryPool pool;
    pool.InitializeMapped(memory.data(), 0);
    agl::GPUMemBlockBase block;
    block.SetUp(memory.data(), &pool, memory.size());

    gsys::ScreenSpaceShadow shadow;
    shadow.contextBlock.SetLayout(&layout);
    shadow.contextBlock.SetMemBlock(&block);
    shadow.contextBlock.SetSize(kContextBytes);
    shadow.contextBlock.SetElementCount(1);
    shadow.contextBlock.SetCopies(2);
    shadow.flags = gsys::ScreenSpaceShadow::Flag_Enabled;
    shadow.rayLength = settings.ray;
    shadow.stepCount = settings.samples;
    shadow.unk324 = settings.thickness;
    shadow.unk328 = settings.bias;
    shadow.nearDistance = settings.start;
    shadow.farDistance = settings.end;

    sead::Frustum camera;
    std::memcpy(&camera.view, view, sizeof camera.view);
    std::memcpy(&camera.projection, projection, sizeof camera.projection);
    camera.nearZ = near_z;
    camera.farZ = far_z;
    shadow.UpdateView({settings.light[0], settings.light[1], settings.light[2]}, camera);

    std::memcpy(out.context.data(), shadow.contextBlock.GetMemberAddress(0), sizeof(gsys::ScreenSpaceShadowContext));
    const gsys::ScreenSpaceShadowSize size = shadow.GetSizeBlock(width, height);
    std::memcpy(out.size.data(), &size, sizeof size);
    return out;
}

}  // namespace hr
