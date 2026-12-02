#include "local_shadow_draw.h"

#include <cstdio>
#include <cstring>
#include <memory>

#include "gsys/gsys_LocalShadow.h"
#include "nn/util/util_Matrix.h"
#include "port_check.h"

namespace hr {
namespace {

constexpr size_t kLightBytesBegin = 0x100;   // (Light::bytes start here in the game's light)

/// The game's light, with hr's own virtual tables
std::unique_ptr<gsys::LocalShadowLight> make_light(const std::vector<uint8_t>& bytes) {
    auto light = std::make_unique<gsys::LocalShadowLight>();
    uint8_t vtable[8];
    std::memcpy(vtable, static_cast<const void*>(&light->projection), sizeof vtable);
    std::memcpy(reinterpret_cast<uint8_t*>(light.get()) + kLightBytesBegin, bytes.data(), bytes.size());
    std::memcpy(static_cast<void*>(&light->projection), vtable, sizeof vtable);
    return light;
}

/// The options of the program local_depth_shadow, the last varying fastest (PCF_TYPE, glass, jitter, shadow, AO type
/// of 4, distance fade)
uint32_t variation_of(const gsys::LocalShadowLight& light, uint32_t manager_flags) {
    const bool jitter = (manager_flags & gsys::LocalManagerFlag::kJitter) != 0 && light.type != gsys::LocalLightType::kNoJitter;
    uint32_t v = uint32_t(light.pcfType);
    v = v * 2 + (light.glass != 0.0f);
    v = v * 2 + jitter;
    v = v * 2 + (light.shadowAlpha > 0.0f);
    v = v * 4 + uint32_t(light.aoType);
    return v * 2 + ((light.flags & gsys::LocalLightFlag::kPixelDistFadeout) != 0);
}

}  // namespace

std::vector<SceneInputs::LocalShadowDraw> local_shadow_draws(const SceneInputs::LocalShadowInputs& in, const SceneInputs::LocalShadowLists& lists,
                                                const float (&view)[12], const float (&projection)[16], uint32_t width,
                                                uint32_t height, std::string& log) {
    std::vector<SceneInputs::LocalShadowDraw> out;
    gsys::LocalShadowMainCamera camera;
    std::memcpy(&camera.view, view, sizeof camera.view);
    std::memcpy(&camera.projection, projection, sizeof camera.projection);
    nn::util::MatrixInverse(&camera.invView, camera.view);
    camera.nearZ = in.near_z, camera.farZ = in.far_z, camera.fovy = in.fovy, camera.aspect = in.aspect;
    gsys::ResolveTargetSize size;
    size.width = width, size.height = height;

    nn::util::MatrixRowMajor4x3f previous = sead::Frustum::kIdentity43;
    for (const SceneInputs::LocalShadowInputs::Light& given : in.lights) {
        if (given.bytes.size() != sizeof(gsys::LocalShadowLight) - kLightBytesBegin) {
            log += " light " + std::to_string(given.index) + ": " + std::to_string(given.bytes.size()) + " bytes;";
            continue;
        }
        const auto light = make_light(given.bytes);
        if ((light->flags & gsys::LocalLightFlag::kDrawDepth) == 0 || (light->aoType == 0 && light->shadowAlpha <= 0.0f)) continue;
        const nn::util::MatrixRowMajor4x4f game = light->shadowMatrix;
        light->UpdateCamera(0, previous);
        port_check("local shadow: a light's shadow matrix", in.present, &light->shadowMatrix, sizeof game, &game, sizeof game);

        SceneInputs::LocalShadowDraw d;
        std::memcpy(d.view, &light->camera.view, sizeof d.view);
        const nn::util::MatrixRowMajor4x4f& proj = light->projection.GetProjectionMatrix(0);
        std::memcpy(d.proj, &proj, sizeof d.proj);
        nn::util::MatrixRowMajor4x4f view_proj;
        nn::util::MatrixMultiply(&view_proj, proj, light->camera.view);
        std::memcpy(d.view_proj, &view_proj, sizeof d.view_proj);
        const float* bias = in.default_bias;
        if (light->flags & gsys::LocalLightFlag::kOwnBias) bias = &light->ownBias.x;
        if (in.wind_mode == gsys::LocalWindMode::kOn && (in.wind_on & 1) && (light->flags & gsys::LocalLightFlag::kWindBias)) bias = in.wind_bias;
        d.bias_slope = bias[0], d.bias_constant = bias[1];
        d.variation = variation_of(*light, in.flags);
        d.write_shadow = light->shadowAlpha > 0.0f;
        d.write_ao = light->aoType != 0;
        gsys::LocalShadowBlock block;
        gsys::FillLocalShadowBlock(&block, *light, camera, size);
        d.block.assign(reinterpret_cast<const uint8_t*>(&block), reinterpret_cast<const uint8_t*>(&block + 1));

        const int32_t per_list = in.lights_per_list_index >= 0 && in.lights_per_list_index < 4 ? gsys::kLocalShadowLightsPerList[in.lights_per_list_index] : 1;
        const size_t list = size_t(given.index / per_list) < in.pass_list.size() ? size_t(given.index / per_list) : 0;
        for (const SceneInputs::LocalShadowLists::ViewList& v : lists.views)
            if (list < in.pass_list.size() && v.queue == in.pass_list[list].queue && v.view_slot == given.index % per_list) d.shapes = v.shapes;
        char b[160];
        std::snprintf(b, sizeof b, " light %d type %d: variation %u, %zu shapes, alpha %g, ao %d x %g;", given.index, light->type, d.variation,
                      d.shapes.size(), light->shadowAlpha, light->aoType, light->aoScale);
        log += b;
        out.push_back(std::move(d));
    }
    return out;
}

}  // namespace hr
