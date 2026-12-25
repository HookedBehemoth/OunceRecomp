#include <algorithm>
#include "agl/agl_OcclusionDepth.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_SkyTables.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/util/util_Math.h"

namespace gsys {

namespace {

using nn::util::MatrixRowMajor4x3f;
using nn::util::MatrixRowMajor4x4f;

/// What the program is given
/// (the programs' Context block: the c names of its reflection, tools/dump/sharcb.py --blocks --block Context)
struct Uniforms {
    f32 inverseProjection[16] = {};
    f32 inverseView[12] = {};        // +0x40: its fourth element is the eye, the second with the world's altitude
    f32 fogScale = 0.0f;             // +0x70
    f32 fogOffset = 0.0f;
    f32 fogNear = 0.0f;
    f32 fogRange = 0.0f;
    f32 scatterFogCoeff[4] = {};     // +0x80
    f32 normalFogDistance[4] = {};   // +0x90: the same four as the scattering fog's for the second fog
    f32 normalFogCoeff[4] = {};      // +0xa0
    f32 fogColor[4] = {};            // +0xb0
    f32 sunIntensity = 0.0f;         // +0xc0
    f32 sunSize = 0.0f;
    f32 sunScale = 0.0f;
    f32 sunOffset = 0.0f;
    f32 scale = 0.0f;                // +0xd0
    f32 cloudParam = 0.0f;           // +0xd4
    f32 exposure = 0.4f;             // +0xd8
    f32 viewDirYOffset = 0.0f;       // +0xdc
    f32 zenithAngleScale = 0.0f;     // +0xe0
    f32 depthAtNear = 0.0f;          // +0xe4: clip space depths (the reflection calls the two cFarValue, cNearValue)
    f32 depthAtFar = 0.0f;
};
static_assert(NN_OFFSETOF(Uniforms, fogScale) == 0x70);
static_assert(NN_OFFSETOF(Uniforms, fogColor) == 0xb0);
static_assert(NN_OFFSETOF(Uniforms, scale) == 0xd0);
static_assert(sizeof(Uniforms) == 0xec);

f32 GetMinor(f32 a, f32 b, f32 c, f32 d) { return nn::util::math::fma(a, b, -(c * d)); }

/// (math_mtx44_inverse, with its order of operations)
bool Invert(f32 (&out)[16], const MatrixRowMajor4x4f& matrix) {
    const f32(&a)[4] = matrix.m[0];
    const f32(&b)[4] = matrix.m[1];
    const f32(&c)[4] = matrix.m[2];
    const f32(&d)[4] = matrix.m[3];
    const auto product = [&](s32 i, s32 k) { return b[i] * c[k]; };
    const auto sum = [&](s32 i, f32 x, s32 j, f32 y, s32 k, f32 z) { return nn::util::math::fma(d[k], z, nn::util::math::fma(d[j], y, d[i] * x)); };

    f32 minus = nn::util::math::fma(sum(0, product(3, 1), 1, product(0, 3), 3, product(1, 0)), a[2],
                         sum(0, product(1, 2), 1, product(2, 0), 2, product(0, 1)) * a[3]);
    minus = nn::util::math::fma(sum(0, product(2, 3), 2, product(3, 0), 3, product(0, 2)), a[1], minus);
    minus = nn::util::math::fma(sum(1, product(3, 2), 2, product(1, 3), 3, product(2, 1)), a[0], minus);
    f32 plus = nn::util::math::fma(sum(0, product(3, 2), 2, product(0, 3), 3, product(2, 0)), a[1],
                        sum(0, product(2, 1), 1, product(0, 2), 2, product(1, 0)) * a[3]);
    plus = nn::util::math::fma(sum(1, product(2, 3), 2, product(3, 1), 3, product(1, 2)), a[0], plus);
    plus = nn::util::math::fma(sum(0, product(1, 3), 1, product(3, 0), 3, product(0, 1)), a[2], plus);
    const f32 determinant = plus - minus;
    if (determinant == 0.0f) return false;

    // Of the third and fourth rows, by columns
    const f32 cd12 = GetMinor(d[1], c[2], d[2], c[1]), cd02 = GetMinor(d[0], c[2], d[2], c[0]), cd32 = GetMinor(d[3], c[2], d[2], c[3]);
    const f32 cd31 = GetMinor(d[3], c[1], d[1], c[3]), cd30 = GetMinor(d[3], c[0], d[0], c[3]), cd01 = GetMinor(d[0], c[1], d[1], c[0]);
    // Of the second and fourth
    const f32 bd21 = GetMinor(d[2], b[1], d[1], b[2]), bd02 = GetMinor(d[0], b[2], d[2], b[0]), bd30 = GetMinor(d[3], b[0], d[0], b[3]);
    const f32 bd32 = GetMinor(d[3], b[2], d[2], b[3]), bd13 = GetMinor(d[1], b[3], d[3], b[1]), bd10 = GetMinor(d[1], b[0], d[0], b[1]);
    // Of the second and third
    const f32 bc21 = product(2, 1) - product(1, 2), bc30 = product(3, 0) - product(0, 3), bc32 = product(3, 2) - product(2, 3);
    const f32 bc13 = product(1, 3) - product(3, 1), bc02 = product(0, 2) - product(2, 0), bc10 = product(1, 0) - product(0, 1);

    const f32 inverse = 1.0f / determinant;
    out[0] = inverse * nn::util::math::fma(cd32, b[1], -nn::util::math::fma(cd31, b[2], cd12 * b[3]));
    out[1] = inverse * nn::util::math::fma(-a[1], cd32, nn::util::math::fma(cd31, a[2], cd12 * a[3]));
    out[2] = inverse * nn::util::math::fma(bd32, a[1], nn::util::math::fma(bd13, a[2], bd21 * a[3]));
    out[3] = inverse * nn::util::math::fma(bc32, a[1], nn::util::math::fma(bc13, a[2], bc21 * a[3]));
    out[4] = inverse * nn::util::math::fma(-b[0], cd32, nn::util::math::fma(cd30, b[2], cd02 * b[3]));
    out[5] = inverse * nn::util::math::fma(cd32, a[0], -nn::util::math::fma(cd30, a[2], cd02 * a[3]));
    out[6] = inverse * nn::util::math::fma(-a[0], bd32, nn::util::math::fma(bd30, a[2], bd02 * a[3]));
    out[7] = inverse * nn::util::math::fma(-a[0], bc32, nn::util::math::fma(bc30, a[2], bc02 * a[3]));
    out[8] = inverse * nn::util::math::fma(cd31, b[0], -nn::util::math::fma(cd30, b[1], cd01 * b[3]));
    out[9] = inverse * nn::util::math::fma(-a[0], cd31, nn::util::math::fma(cd30, a[1], cd01 * a[3]));
    out[10] = inverse * nn::util::math::fma(bd10, a[3], -nn::util::math::fma(bd13, a[0], bd30 * a[1]));
    out[11] = inverse * nn::util::math::fma(bc10, a[3], -nn::util::math::fma(bc13, a[0], bc30 * a[1]));
    out[12] = inverse * nn::util::math::fma(-b[1], cd02, nn::util::math::fma(cd12, b[0], cd01 * b[2]));
    out[13] = inverse * nn::util::math::fma(cd02, a[1], -nn::util::math::fma(cd12, a[0], cd01 * a[2]));
    out[14] = -(nn::util::math::fma(bd10, a[2], nn::util::math::fma(bd21, a[0], bd02 * a[1])) * inverse);
    out[15] = -(nn::util::math::fma(bc10, a[2], nn::util::math::fma(bc21, a[0], bc02 * a[1])) * inverse);
    return true;
}

/// (the same for a view, with the game's order of operations)
bool Invert(f32 (&out)[12], const MatrixRowMajor4x3f& matrix) {
    const f32(&a)[4] = matrix.m[0];
    const f32(&b)[4] = matrix.m[1];
    const f32(&c)[4] = matrix.m[2];
    const f32 minor0 = GetMinor(b[1], c[2], b[2], c[1]);
    const f32 minor1 = GetMinor(b[2], c[0], c[2], b[0]);
    const f32 minor2 = GetMinor(b[0], c[1], b[1], c[0]);
    const f32 determinant = nn::util::math::fma(a[2], minor2, nn::util::math::fma(a[0], minor0, a[1] * minor1));
    if (determinant == 0.0f) return false;
    const f32 inverse = 1.0f / determinant;
    const f32 rows[3][3] = {
        {minor0 * inverse, -(GetMinor(a[1], c[2], a[2], c[1]) * inverse), GetMinor(a[1], b[2], a[2], b[1]) * inverse},
        {-(GetMinor(b[0], c[2], c[0], b[2]) * inverse), GetMinor(a[0], c[2], a[2], c[0]) * inverse, -(GetMinor(a[0], b[2], a[2], b[0]) * inverse)},
        {minor2 * inverse, -(GetMinor(a[0], c[1], a[1], c[0]) * inverse), GetMinor(a[0], b[1], a[1], b[0]) * inverse}};
    for (s32 i = 0; i < 3; i++) {
        std::copy(rows[i], rows[i] + 3, out + 4 * i);
        out[4 * i + 3] = nn::util::math::fma(-rows[i][2], c[3], nn::util::math::fma(-rows[i][0], a[3], -(b[3] * rows[i][1])));
    }
    return true;
}

Uniforms MakeUniforms(const RmSkyGround& sky, const EnvSkyFogSettings& view, const SkyCamera& camera, f32 scale) {
    constexpr f32 kLeast = 0.001f;
    constexpr f32 kSunUnit = 1e-4f;
    Uniforms made;
    Invert(made.inverseProjection, *camera.pProjection);
    Invert(made.inverseView, *camera.pView);
    made.inverseView[7] += sky.worldAltitude;

    const f32 depth = camera.farDistance - camera.nearDistance;
    const f32 range = sky.scatterFogFar - sky.scatterFogNear;
    const f32 secondRange = sky.adhocFogFar - sky.adhocFogNear;
    made.fogScale = 1.0f / range;
    made.fogOffset = sky.scatterFogNear * made.fogScale;
    made.fogNear = sky.scatterFogNear / depth;
    made.fogRange = depth / range;
    made.scatterFogCoeff[0] = sky.scatterFogAttenuation;
    made.scatterFogCoeff[1] = sky.scatterFogHorizontal;
    made.scatterFogCoeff[2] = sky.scatterFogDensity;
    made.normalFogDistance[0] = 1.0f / secondRange;
    made.normalFogDistance[1] = sky.adhocFogNear * made.normalFogDistance[0];
    made.normalFogDistance[2] = sky.adhocFogNear / depth;
    made.normalFogDistance[3] = depth / secondRange;
    const bool hasFog = sky.adhocFogColor.w > 0.0f;
    made.normalFogCoeff[0] = hasFog ? sky.adhocFogAttenuationGround : 0.0f;
    made.normalFogCoeff[1] = hasFog ? sky.adhocFogAttenuationSky : 0.0f;
    made.normalFogCoeff[2] = hasFog ? sky.adhocFogAttenuationSkyMinScale : 1.0f;
    made.normalFogCoeff[3] = sky.adhocFogColor.w;
    made.fogColor[0] = sky.adhocFogColor.x;
    made.fogColor[1] = sky.adhocFogColor.y;
    made.fogColor[2] = sky.adhocFogColor.z;
    made.fogColor[3] = 1.0f;

    const f32 sunSize = nn::util::math::fmax(sky.sunSize, kLeast);
    made.sunIntensity = sky.sunIntensity / nn::util::math::fmax(sky.sunColorScale, kLeast);
    made.sunSize = sky.sunSize;
    made.sunScale = sky.sunLerp / (sunSize * kSunUnit);
    made.sunOffset = nn::util::math::fma(sunSize, -kSunUnit, 1.0f) * made.sunScale;
    made.scale = scale;
    made.cloudParam = view.cloudParam;
    made.viewDirYOffset = sky.viewDirYOffset;
    made.zenithAngleScale = sky.zenithAngleScale;

    const u32 depthMode = agl::s_GraphicsDepthMode;
    const f32 least = depthMode == 0 ? -1.0f : 0.0f;
    const f32 most = depthMode < 2 ? 1.0f : 0.0f;
    const bool isPerspective = camera.pProjection->m[3][2] < -0.5f;
    const bool isReversed = (isPerspective ? camera.pProjection->m[2][3] : camera.pProjection->m[2][2]) > 0.0f;
    made.depthAtNear = isReversed ? least : most;
    made.depthAtFar = isReversed ? most : least;
    return made;
}

const agl::ShaderProgram& GetSkyProgram(const RmSkyGround& sky, const EnvSkyFogSettings& view) {
    const agl::ShaderProgram& base = sky.pOwnProgram != nullptr ? *sky.pOwnProgram : sky.GetProgram(RmSkyGround::Program_Sky);
    const agl::ShaderProgramVariations& variations = *base.pVariations;
    const bool options[] =
        {NN_UTIL_HAS_ANY(sky.flags, RmSkyGroundFlag::TableOption1), sky.adhocFogAttenuationSky > 0.0f &&
                            sky.adhocFogColor.w > 0.0f,
                            NN_UTIL_HAS_ANY(sky.flags, RmSkyGroundFlag::SkyOption7), view.pTexture9 != nullptr,
                            NN_UTIL_HAS_ANY(sky.flags, RmSkyGroundFlag::SkyOption4)};
    u32 index = 0;
    for (u32 i = 0; i < sizeof options; i++) index += options[i] ? variations.GetOptionStride(i) : 0u;
    return *variations.GetVariation(index);
}

}  // namespace

void DrawSky(RmSkyGround& sky, agl::DrawHolder& holder, u32 viewSlot, const SkyCamera& camera, f32 scale, bool testsDepth) {
    constexpr RmSkyGroundFlag kOn = static_cast<RmSkyGroundFlag>(7);
    if ((sky.flags & (kOn | RmSkyGroundFlag::TablesKept)) != kOn) return;
    EnvSkyFogSettings& view = sky.pFogSettings[viewSlot < sky.viewCount ? viewSlot : 0];
    if (view.enabledA != 1 || !NN_UTIL_HAS_ANY(sky.flags, RmSkyGroundFlag::Unk5) || view.isDrawn != 1) return;

    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = testsDepth ? 1 : 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    state.depthFunc = static_cast<u8>(nn::gfx::CompareFunc::Equal);
    agl::record::Apply(state, holder);

    const agl::ShaderProgram& program = GetSkyProgram(sky, view);
    agl::record::BindProgram(program, holder);
    const auto bindTexture = [&](u32 slot, agl::TextureSamplerData& sampler) {
        agl::record::BindTexture(program, holder, slot, sampler);
    };
    if (view.pTexture9 != nullptr) bindTexture(9, *view.pTexture9);
    bindTexture(2, sky.GetTexture238());
    bindTexture(3, sky.GetTexture428());
    bindTexture(4, sky.GetTexture330());
    bindTexture(5, view.table);
    bindTexture(6, view.GetTableB());
    bindTexture(7, view.GetTableC());
    if (view.pTexture8 != nullptr) bindTexture(8, *view.pTexture8);

    const auto bindBlock = [&](u32 slot, const agl::UniformBlock& block) {
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(block, holder, program.GetUniformBlockLocation(slot), 0);
    };
    bindBlock(0, sky.GetDimsBlock());
    bindBlock(2, view.GetAtmosphereBlock());
    const Uniforms uniforms = MakeUniforms(sky, view, camera, scale);
    bindBlock(1, agl::GetUniformRing().Allocate(&uniforms, sizeof uniforms));

    const agl::VertexArray& quad = agl::record::GetShapeVertexArrays().screenQuad;
    agl::record::BindVertexStates(quad, holder);
    agl::record::BindVertexBuffers(quad, holder);
    const auto& mesh = agl::record::GetShapeMeshes().screenQuad.triangles;
    agl::record::DrawIndices(mesh, holder, mesh.primitive, 1);
}

namespace {

/// What the sky model's program reads
struct SkyModelUniforms {
    nn::util::Float4 colorA = {};
    nn::util::Float4 colorB = {};               // +0x10
    nn::util::MatrixRowMajor4x4f worldToClip = {};   // +0x20: the projection, the view, the sphere's place and size
};
static_assert(sizeof(SkyModelUniforms) == 0x60);

}  // namespace

void DrawSkyModel(const SkyModelDraw& draw, agl::DrawHolder& holder, const sead::Frustum& frustum, const SkyModel& model,
                  u32 depthTestOff) {
    constexpr f32 kFarScale = -0.95f;   // (inside out)
    using nn::util::math::fma;
    const f32 scale = frustum.farZ * kFarScale;
    const auto& eye = frustum.inverseView.m;
    const f32 sphere[3][4] = {{scale, 0.0f, 0.0f, eye[0][3]}, {0.0f, scale, 0.0f, eye[1][3]}, {0.0f, 0.0f, scale, eye[2][3]}};

    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthWrite = 0;
    state.depthTest = static_cast<u8>(depthTestOff ^ 1);
    state.depthFunc = static_cast<u8>(nn::gfx::CompareFunc::Lequal);
    state.flags &= ~nn::util::ToUnderlying(agl::DrawState::BlendTarget::Target0);
    agl::record::Apply(state, holder);
    agl::record::BindProgram(*draw.pProgram, holder);

    // The projection times the view, then times the sphere's matrix, each row as the game's vector multiply-adds
    const auto& projection = frustum.projection.m;
    const auto& view = frustum.view.m;
    f32 clip[4][4];
    for (s32 i = 0; i < 4; i++) {
        for (s32 j = 0; j < 4; j++) {
            const f32 start = j == 3 ? projection[i][3] : 0.0f;
            clip[i][j] = fma(view[2][j], projection[i][2], fma(view[1][j], projection[i][1], fma(view[0][j], projection[i][0], start)));
        }
    }
    SkyModelUniforms uniforms;
    for (s32 i = 0; i < 4; i++) {
        for (s32 j = 0; j < 4; j++) {
            const f32 start = j == 3 ? clip[i][3] : 0.0f;
            uniforms.worldToClip.m[i][j] = fma(sphere[2][j], clip[i][2], fma(sphere[1][j], clip[i][1], fma(sphere[0][j], clip[i][0], start)));
        }
    }
    const f32 intensity = model.intensity;
    uniforms.colorA = {model.colorA.x * intensity, model.colorA.y * intensity, model.colorA.z * intensity, model.colorA.w * intensity};
    uniforms.colorB = {model.colorB.x * intensity, model.colorB.y * intensity, model.colorB.z * intensity, model.colorB.w * intensity};
    agl::UniformBlock* pBlock = nullptr;
    agl::UniformRing::Allocate(pBlock, &uniforms, sizeof(uniforms));
    const agl::ShaderProgram& program = *draw.pProgram;
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlockAt(*pBlock, holder, program.pUniformLocations[0].location, 0);

    const agl::VertexArray& vertices = agl::record::GetShapeVertexArrays().sphereLevels;
    agl::record::BindVertexStates(vertices, holder);
    agl::record::BindVertexBuffers(vertices, holder);
    const agl::IndexStream& sphereMesh = agl::record::GetShapeMeshes().sphere.levels[1].triangles;
    agl::record::DrawIndices(sphereMesh, holder, sphereMesh.primitive, 1);
}

}  // namespace gsys
