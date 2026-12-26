#include "gsys/gsys_SkyAtmosphere.h"
#include "nn/util/util_Math.h"

#include <limits>

#include "nn/util/util_Matrix.h"

namespace gsys {

namespace {

constexpr f32 kMetersPerKm = 1000.0f;
constexpr f32 kKmPerMeter = 0.001f;
constexpr f32 kMinLength = 9.094947e-14f;

/// The camera is kept this far (in km) off the ground and the atmosphere's top
constexpr f32 kRadiusMargin = 0.001f;

SkyTableSize MakeTableSize(u32 width, u32 height) {
    const f32 w = static_cast<f32>(width);
    const f32 h = static_cast<f32>(height);
    return {w, h, 1.0f / w, 1.0f / h};
}

SkySampleCount MakeSampleCount(u32 count) {
    const f32 n = static_cast<f32>(count);
    return {n, 1.0f / n, 1.0f / (n - 1.0f), 1.0f / (n * 0.5f - 1.0f)};
}

/// The direction against v (0 when v is too short; past the float range it is scaled down first)
nn::util::Float3 CalcOpposite(nn::util::Float3 v) {
    f32 length = nn::util::math::sqrt(nn::util::math::fma(v.z, v.z, nn::util::math::fma(v.x, v.x, v.y * v.y)));
    if (!(length > kMinLength)) return {0.0f, 0.0f, 0.0f};
    if (length == std::numeric_limits<f32>::infinity()) {
        constexpr f32 Scale = 3.1298223e-20f;
        v = {v.x * Scale, v.y * Scale, v.z * Scale};
        length = nn::util::math::sqrt(nn::util::math::fma(v.z, v.z, nn::util::math::fma(v.x, v.x, v.y * v.y)));
    }
    const f32 inverse = 1.0f / length;
    return {inverse * -v.x, inverse * -v.y, inverse * -v.z};
}

f32 Saturate(f32 x) {
    const f32 limited = x > 1.0f ? 1.0f : x;
    return x < 0.0f ? 0.0f : limited;
}

}  // namespace

void WriteSkyDimsBlock(RmSkyGround& sky) {
    SkyDimsBlock block;
    block.transmittance = MakeTableSize(sky.transmittanceWidth, sky.transmittanceHeight);
    block.irradiance = MakeTableSize(sky.irradianceWidth, sky.irradianceHeight);
    block.bakedInscatter = MakeTableSize(sky.bakedInscatterWidth, sky.bakedInscatterHeight);
    block.bakedRangeTransmittance = MakeTableSize(sky.bakedRangeTransmittanceWidth, sky.bakedRangeTransmittanceHeight);
    block.viewZenithAngle = MakeSampleCount(sky.viewZenithAngleSamples);
    block.sunZenithAngle = MakeSampleCount(sky.sunZenithAngleSamples);
    block.sunViewAngle = MakeSampleCount(sky.sunViewAngleSamples);
    block.altitude = MakeSampleCount(sky.altitudeSamples);
    block.planetRadius = sky.planetRadius;
    block.atmosphereRadius = sky.atmosphereRadius;
    agl::UniformBlock& uniformBlock = sky.GetDimsBlock();
    nn::util::CopyMemory(uniformBlock.GetMemberAddress(0), &block, sizeof(block));
}

void WriteSkyAtmosphereBlock(RmSkyGround& sky, u32 viewIndex, f32 cameraHeight, f32 nearZ, f32 farZ) {
    EnvSkyFogSettings& view = sky.pFogSettings[viewIndex < sky.viewCount ? viewIndex : 0];
    if (view.enabledA != 1) return;

    const f32 ground = sky.planetRadius;
    const f32 top = sky.atmosphereRadius;
    const f32 altitude = cameraHeight + sky.worldAltitude;
    const f32 height = altitude / ((top - ground) * kMetersPerKm);
    view.cameraRadius = ground + altitude / kMetersPerKm;
    const f32 sine = ground / view.cameraRadius;
    view.horizonCosine = -nn::util::math::sqrt(Saturate(nn::util::math::fma(-sine, sine, 1.0f)));

    // the camera's radius, from its height along the longest path through the atmosphere, kept inside it
    // (each difference of two squares rounded once: near the ground nearly all of it cancels)
    const f32 ground2 = ground * ground;
    const f32 longest2 = nn::util::math::fma(top, top, -ground2);
    f32 margin = kRadiusMargin;
    if (height > 0.0f) margin = height >= 1.0f ? -kRadiusMargin : 0.0f;
    const f32 radius = margin + nn::util::math::sqrt(nn::util::math::fma(ground, ground, longest2 * (height * height)));
    const f32 toHorizon = nn::util::math::sqrt(nn::util::math::fma(radius, radius, -ground2));

    view.atmosphereBlockCopy = 1 - view.atmosphereBlockCopy;
    agl::UniformBlock& uniformBlock = view.GetAtmosphereBlock();
    uniformBlock.SetCurrentCopy(view.atmosphereBlockCopy);
    auto& block = *reinterpret_cast<SkyAtmosphereBlock*>(uniformBlock.GetMemberAddress(0));
    block.rayleigh = sky.rayleigh;
    block.mie = sky.mie;
    block.symmetricalPropertyMie = sky.symmetricalPropertyMie;
    block.amplifierRayleigh = sky.amplifierRayleigh;
    block.amplifierMie = sky.amplifierMie;
    block.toSun = CalcOpposite(sky.sunDirection);
    block.sunColorScale = sky.sunColorScale;
    block.sunColor = {sky.sunColor.x * sky.sunColorScale, sky.sunColor.y * sky.sunColorScale, sky.sunColor.z * sky.sunColorScale};
    block.height = height;
    block.toTop = top - radius;
    block.toHorizonMax = toHorizon + nn::util::math::sqrt(longest2);
    block.toGround = radius - ground;
    block.toHorizon = toHorizon;
    block.nearZ = nearZ;
    block.farZ = farZ;
    block.depthRange = farZ - nearZ;
    block.inverseDepthRangeKm = 1.0f / (block.depthRange * kKmPerMeter);
    block.groundColor = {sky.groundColor.x, sky.groundColor.y, sky.groundColor.z};
    block.groundTransparency = sky.groundColor.w < 0.0f ? 1.0f : 1.0f - (sky.groundColor.w > 1.0f ? 1.0f : sky.groundColor.w);
    block.fade = sky.colorKeys[6].sunMoonSwitch;
    block.effectiveBelowHorizon = view.effectiveBelowHorizon;
    block.modifySunColor = sky.modifySunColor;
    for (s32 i = 0; i < 7; ++i) block.colorKeys[i] = sky.colorKeys[i].color;
}

namespace {

/// The height of a view's camera: row 1 of the inverse's translation (for a matrix without an inverse the game's register
/// still holds m[1][2])
f32 CalcCameraHeight(const nn::util::MatrixRowMajor4x3f& view) {
    using nn::util::math::fma;
    const auto& m = view.m;
    const f32 c00 = fma(m[1][1], m[2][2], -(m[1][2] * m[2][1]));
    const f32 c01 = fma(m[1][2], m[2][0], -(m[2][2] * m[1][0]));
    const f32 c02 = fma(m[1][0], m[2][1], -(m[1][1] * m[2][0]));
    const f32 determinant = fma(m[0][2], c02, fma(m[0][0], c00, m[0][1] * c01));
    if (determinant == 0.0f) return m[1][2];
    const f32 inverse = 1.0f / determinant;
    const f32 x = fma(m[1][0], m[2][2], m[2][0] * -m[1][2]) * inverse;
    const f32 y = fma(m[0][0], m[2][2], -(m[0][2] * m[2][0])) * inverse;
    const f32 z = fma(m[0][0], m[1][2], -(m[0][2] * m[1][0])) * inverse;
    return fma(z, m[2][3], fma(x, m[0][3], -(m[1][3] * y)));
}

}  // namespace

void UpdateSkyAtmosphere(RmSkyGround& sky, u32 viewIndex, const nn::util::MatrixRowMajor4x3f& viewMatrix, f32 nearZ,
                         f32 farZ) {
    const f32 cameraHeight = CalcCameraHeight(viewMatrix);
    if (NN_UTIL_HAS_ANY(sky.flags, RmSkyGroundFlag::WriteDims)) {
        WriteSkyDimsBlock(sky);
        sky.flags = sky.flags & ~RmSkyGroundFlag::WriteDims;
    }
    WriteSkyAtmosphereBlock(sky, viewIndex, cameraHeight, nearZ, farZ);
}

}  // namespace gsys
