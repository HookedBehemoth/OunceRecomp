#include "gsys/gsys_Stars.h"

#include <cmath>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"

namespace gsys {

namespace {

/// What the star draws are given. The game fills it from the view's camera
struct StarContext {
    f32 rotation[4] = {};        // +0x00: a quaternion
    const void* pView = nullptr;
    const void* pProjection = nullptr;
    f32 toWorld[12] = {};        // +0x20
    u8 reserved50[0xc] = {};
    f32 distance = 0.0f;         // +0x5c
    u8 reserved60[0x10] = {};
    const void* pTexture = nullptr;   // +0x70
    u32 textureValue = 0;        // +0x78
    u32 width = 0;               // +0x7c: of the target
    u32 height = 0;              // +0x80
    u32 reserved84 = 0;
};
static_assert(NN_OFFSETOF(StarContext, toWorld) == 0x20);
static_assert(NN_OFFSETOF(StarContext, distance) == 0x5c);
static_assert(NN_OFFSETOF(StarContext, pTexture) == 0x70);
static_assert(NN_OFFSETOF(StarContext, width) == 0x7c);

/// A view's camera: its view matrix is first (its first part)
struct Camera {
    u8 viewMatrix[0x1a8] = {};
    u8 projection[0x40] = {};   // +0x1a8
};
static_assert(NN_OFFSETOF(Camera, projection) == 0x1a8);

}  // namespace

void Stars::Draw(agl::DrawHolder& holder, RmViewRecord& view) {
    constexpr f32 kHalfDegree = 0.00872664712369442f;   // in radians
    constexpr f32 kDistance = 100000000.0f;
    if (isOn != 1) return;
    const engine::Calls& calls = engine::GetCalls();
    const auto& targets = reinterpret_cast<const agl::record::ViewTargets&>(view);
    Camera& camera = *reinterpret_cast<Camera*>(const_cast<agl::record::ViewTargets::Options*>(targets.pOptions));
    StarContext context;
    calls.star_context_make(&context, &camera, &camera.projection);
    const agl::record::ShownTexture& target = agl::record::GetShown(*targets.pBuffer->GetRenderTargetColor(0));
    context.width = target.GetWidth();
    context.height = target.GetHeight();
    if (hasTexture == 1 && (flags & 1) == 0) {
        context.pTexture = texture;
        context.textureValue = textureValue;
    }
    const f32 half = angle * kHalfDegree;
    const f32 sine = std::sin(half);
    context.distance = kDistance;
    context.rotation[0] = sine * 0.0f;
    context.rotation[1] = sine;
    context.rotation[2] = sine * 0.0f;
    context.rotation[3] = std::cos(half);
    if (hasField == 1) calls.star_field_draw(nullptr, &holder, &context, fieldData);
    if (hasSingle == 1) calls.vfx_star_ctx(single, &holder, &context, singleData);
}

}  // namespace gsys
