// The stars of the night sky: the field, drawn over the whole picture, and the single ones.
#include "gsys/gsys_Stars.h"

#include <algorithm>
#include <cmath>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "nn/util/util_Matrix.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

namespace {

constexpr s32 kProgram_SingleStars = 218;
constexpr s32 kProgram_StarField = 219;
constexpr u32 kOption_Data = 1;   // (option 0: the texture that hides stars. The game never sets one)

/// A view's camera (its first part)
struct Camera {
    nn::util::MatrixRowMajor4x3f viewMatrix{};
    u8 reserved030[0x1a8 - 0x30] = {};
    nn::util::MatrixRowMajor4x4f projection{};   // +0x1a8
};
static_assert(NN_OFFSETOF(Camera, projection) == 0x1a8);

/// The block of the single stars' program
struct SingleStarBlock {
    nn::util::MatrixRowMajor4x4f viewProjection{};
    nn::util::MatrixRowMajor4x3f toWorld{};   // +0x40
    f32 starParam0 = 0.0f;                    // +0x70
    f32 starParam1 = 0.0f;
    f32 size = 0.0f;
    f32 depth = 0.0f;
    f32 randomParam[4] = {};                  // +0x80
    f32 ground[4] = {};                       // +0x90
    f32 pixel[2] = {};                        // +0xa0: one by the target's size
    u8 padA8[8] = {};
    f32 rotation[4] = {};                     // +0xb0
    f32 twinkle[3] = {};                      // +0xc0
    f32 time = 0.0f;
    s32 count = 0;                            // +0xd0
    u8 padD4[12] = {};
};
static_assert(NN_OFFSETOF(SingleStarBlock, starParam0) == 0x70);
static_assert(NN_OFFSETOF(SingleStarBlock, rotation) == 0xb0);
static_assert(NN_OFFSETOF(SingleStarBlock, count) == 0xd0);
static_assert(sizeof(SingleStarBlock) == 0xe0);

/// The block of the star field's program
struct StarFieldBlock {
    nn::util::MatrixRowMajor4x3f toWorld{};
    f32 vector70[3] = {};                     // +0x30
    f32 valueB8 = 0.0f;
    f32 valueD8 = 0.0f;                       // +0x40: made smaller
    f32 valueF8 = 0.0f;
    u32 pad48 = 0;
    f32 value98 = 0.0f;
    f32 vector118[3] = {};                    // +0x50
    f32 value140 = 0.0f;
    f32 ground[4] = {};                       // +0x60
    f32 rotation[4] = {};                     // +0x70
};
static_assert(NN_OFFSETOF(StarFieldBlock, vector118) == 0x50);
static_assert(NN_OFFSETOF(StarFieldBlock, rotation) == 0x70);
static_assert(sizeof(StarFieldBlock) == 0x80);

const agl::ShaderProgram& GetProgram(s32 index, bool hasData) {
    const agl::ShaderProgramVariations& variations = *agl::record::GetSystemProgram(index).pVariations;
    return *variations.GetVariation(hasData ? variations.GetOptionStride(kOption_Data) : 0);
}

/// The stars add up, behind what was drawn
void ApplyState(agl::DrawHolder& holder) {
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 1;
    state.depthWrite = 0;
    state.unk02 = 0;
    state.depthFunc = static_cast<u8>(nn::gfx::DepthFunc::Equal);
    state.depthClamp = 0;
    state.flags |= 1u;
    state.colorMask |= 0xfu;
    state.blend[0].srcColor = state.blend[0].srcAlpha = static_cast<u8>(nn::gfx::BlendFunc::SrcAlpha);
    state.blend[0].dstColor = state.blend[0].dstAlpha = static_cast<u8>(nn::gfx::BlendFunc::One);
    state.blend[0].colorEquation = static_cast<u8>(nn::gfx::BlendEquation::Add);
    state.blend[0].alphaEquation = static_cast<u8>(nn::gfx::BlendEquation::Max);
    agl::record::Apply(holder, state);
}

/// White, as nothing hides the stars
void BindOccluder(agl::DrawHolder& holder, const agl::ShaderProgram& program) {
    struct SystemTextures {
        u8 reserved00[0x40] = {};
        agl::TextureSampler* pWhite = nullptr;   // +0x40
    };
    static_assert(NN_OFFSETOF(SystemTextures, pWhite) == 0x40);
    const auto& textures = **static_cast<const SystemTextures* const*>(engine::GetAddresses().pSystemTextures);
    agl::record::BindTextureAt(holder, program.FindTextureLocation("uOccluderTex"), *textures.pWhite);
}

/// How large a star has to be for its area, in a picture of this size
f32 CalcStarSize(const nn::util::MatrixRowMajor4x4f& projection, f32 area, s32 width, s32 height) {
    constexpr f32 kScale = 1000.0f;
    nn::util::MatrixRowMajor4x4f inverse{};
    nn::util::MatrixInverse(&inverse, projection);
    const auto& m = inverse.m;
    // the picture's width and height at the near end, and its distance
    const f32 distance = m[2][0] + m[2][1] - m[2][2] + m[2][3];
    const f32 across = (m[0][0] + m[0][1] - m[0][2] + m[0][3]) - (-m[0][1] - m[0][0] - m[0][2] + m[0][3]);
    const f32 upward = (m[1][0] + m[1][1] - m[1][2] + m[1][3]) - (-m[1][1] - m[1][0] - m[1][2] + m[1][3]);
    const f32 pixels = distance * distance * static_cast<f32>(width) * static_cast<f32>(height);
    return std::sqrt(area / (std::fabs(across) * std::fabs(upward) / pixels * kScale));
}

/// The depth of the far end
f32 GetFarDepth(const nn::util::MatrixRowMajor4x4f& projection) {
    constexpr u32 kDepthMode_Symmetric = 0;   // depths from -1 to 1
    constexpr u32 kDepthMode_LastZeroToOne = 1;
    constexpr f32 kIsPerspective = -0.5f;
    const u32 mode = agl::GetGraphicsDepthMode();
    const bool isReversed = (projection.m[3][2] < kIsPerspective ? projection.m[2][3] : projection.m[2][2]) > 0.0f;
    if (isReversed) return mode == kDepthMode_Symmetric ? -1.0f : 0.0f;
    return mode <= kDepthMode_LastZeroToOne ? 1.0f : 0.0f;
}

}  // namespace

struct StarContext {
    const Camera* pCamera = nullptr;
    f32 rotation[4] = {};   // a quaternion
    nn::util::MatrixRowMajor4x3f toWorld{};
    f32 ground[4] = {};
    s32 width = 0;          // of the target
    s32 height = 0;
};

namespace {

/// From the picture to a direction in the world: the camera's place does not count
nn::util::MatrixRowMajor4x3f CalcToWorld(const Camera& camera) {
    nn::util::MatrixRowMajor4x3f turn = camera.viewMatrix;
    for (auto& row : turn.m) row[3] = 0.0f;
    nn::util::MatrixRowMajor4x3f turnBack{};
    nn::util::MatrixInverse(&turnBack, turn);
    nn::util::MatrixRowMajor4x4f inverse{};
    nn::util::MatrixInverse(&inverse, camera.projection);
    nn::util::MatrixRowMajor4x3f toWorld{};
    for (s32 r = 0; r < 3; ++r) {
        for (s32 c = 0; c < 4; ++c) {
            for (s32 k = 0; k < 3; ++k) toWorld.m[r][c] += turnBack.m[r][k] * inverse.m[k][c];
        }
    }
    return toWorld;
}

}  // namespace

void Stars::DrawField(agl::DrawHolder& holder, const StarContext& context) const {
    constexpr f32 kScaleD8 = 1.5e-5f;
    const agl::ShaderProgram& program = GetProgram(kProgram_StarField, field.option != 0);
    agl::record::BindProgram(holder, program);
    ApplyState(holder);
    BindOccluder(holder, program);

    StarFieldBlock block;
    block.toWorld = context.toWorld;
    std::copy(std::begin(field.vector70), std::end(field.vector70), block.vector70);
    block.valueB8 = field.valueB8;
    block.valueD8 = field.valueD8 * kScaleD8;
    block.valueF8 = field.valueF8;
    block.value98 = field.value98;
    std::copy(std::begin(field.vector118), std::end(field.vector118), block.vector118);
    block.value140 = field.value140;
    std::copy(std::begin(context.ground), std::end(context.ground), block.ground);
    std::copy(std::begin(context.rotation), std::end(context.rotation), block.rotation);
    agl::record::BindBlock(holder, agl::GetUniformRing().Allocate(&block, sizeof(block)),
                           program.FindUniformBlockLocation("StarFieldCtx"), 0);
    nn::gfx::CommandBuffer(holder.pCommands).DrawArrays(static_cast<u32>(nn::gfx::DrawPrimitive::Triangles), 0, 3);
}

void Stars::DrawSingle(agl::DrawHolder& holder, const StarContext& context) const {
    const bool hasData = hasStarData == 1 && (flags & Flag_NoStarData) == 0;
    const agl::ShaderProgram& program = GetProgram(kProgram_SingleStars, hasData);
    agl::record::BindProgram(holder, program);
    ApplyState(holder);

    const s32 count = hasData ? std::min(single.count, starDataCount) : single.count;
    const Camera& camera = *context.pCamera;
    SingleStarBlock block;
    nn::util::MatrixMultiply(&block.viewProjection, camera.projection, camera.viewMatrix);
    block.toWorld = context.toWorld;
    block.starParam0 = single.starParam0;
    block.starParam1 = single.starParam1;
    block.size = CalcStarSize(camera.projection, single.area, context.width, context.height);
    block.depth = GetFarDepth(camera.projection);
    block.randomParam[0] = single.randomParam0;
    block.randomParam[1] = single.randomParam1;
    block.randomParam[2] = single.randomParam2;
    block.randomParam[3] = single.randomParam3;
    std::copy(std::begin(context.ground), std::end(context.ground), block.ground);
    block.pixel[0] = 1.0f / static_cast<f32>(context.width);
    block.pixel[1] = 1.0f / static_cast<f32>(context.height);
    std::copy(std::begin(context.rotation), std::end(context.rotation), block.rotation);
    block.twinkle[0] = single.twinkle0;
    block.twinkle[1] = single.twinkle1;
    block.twinkle[2] = single.twinkle2;
    block.time = time;
    block.count = std::max(count, 0);
    agl::record::BindBlock(holder, agl::GetUniformRing().Allocate(&block, sizeof(block)),
                           program.FindUniformBlockLocation("StarCtx"), 0);
    if (hasData) agl::record::BindBlock(holder, starData, program.FindStorageBlockLocation("StarData"), 0);
    BindOccluder(holder, program);
    if (count >= 1) {
        nn::gfx::CommandBuffer(holder.pCommands).DrawArrays(static_cast<u32>(nn::gfx::DrawPrimitive::Points), 0, count);
    }
}

void Stars::Draw(agl::DrawHolder& holder, RmViewRecord& view) {
    constexpr f32 kHalfDegree = 0.00872664712369442f;   // in radians
    constexpr f32 kGroundHeight = 10000001024.0f;
    constexpr f32 kDistance = 100000000.0f;
    if (isOn != 1) return;
    const auto& targets = reinterpret_cast<const agl::record::ViewTargets&>(view);
    const agl::record::ShownTexture& target = agl::record::GetShown(*targets.pBuffer->GetRenderTargetColor(0));
    StarContext context;
    context.pCamera = reinterpret_cast<const Camera*>(targets.pOptions);
    context.toWorld = CalcToWorld(*context.pCamera);
    context.ground[1] = kGroundHeight;
    context.ground[3] = kDistance;
    context.width = static_cast<s32>(target.GetWidth());
    context.height = static_cast<s32>(target.GetHeight());
    const f32 half = angle * kHalfDegree;
    context.rotation[1] = std::sin(half);
    context.rotation[3] = std::cos(half);
    if (field.isOn == 1) DrawField(holder, context);
    if (single.isOn == 1) DrawSingle(holder, context);
}

}  // namespace gsys
