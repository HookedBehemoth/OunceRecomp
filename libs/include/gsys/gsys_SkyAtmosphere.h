#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawContext.h"
#include "gsys/gsys_Env.h"

namespace gsys {

// ---- The sky's uniform blocks (docs/graphics/sky.md) ------------------------------------------------------------------

/// A table's size and its inverse
struct SkyTableSize {
    f32 width = 0.0f;
    f32 height = 0.0f;
    f32 inverseWidth = 0.0f;
    f32 inverseHeight = 0.0f;
};

/// A sample count n and 1 / n, 1 / (n - 1), 1 / (n / 2 - 1)
struct SkySampleCount {
    f32 count = 0.0f;
    f32 inverse = 0.0f;
    f32 inverseLast = 0.0f;
    f32 inverseHalfLast = 0.0f;
};

/// SizeInfo: the sky programs' table sizes (the members' c names: tools/dump/sharcb.py --blocks --block SizeInfo)
struct SkyDimsBlock {
    SkyTableSize transmittance;      // +0x00
    SkyTableSize irradiance;         // +0x10
    SkyTableSize bakedInscatter;     // +0x20
    SkyTableSize bakedRangeTransmittance;   // +0x30
    SkySampleCount viewZenithAngle;  // +0x40
    SkySampleCount sunZenithAngle;   // +0x50
    SkySampleCount sunViewAngle;     // +0x60
    SkySampleCount altitude;         // +0x70
    f32 planetRadius = 0.0f;         // +0x80
    f32 atmosphereRadius = 0.0f;     // +0x84
};
static_assert(sizeof(SkyDimsBlock) == 0x88);

/// The part of the atmosphere block the engine writes: up to +0x1c and +0x7c its words are left as they are
/// (RenderInfo of the sky_bake / sky_copy programs; the names of its reflection)
struct SkyAtmosphereBlock {
    nn::util::Float3 rayleigh{};         // +0x00
    f32 mie = 0.0f;                      // +0x0c
    f32 symmetricalPropertyMie = 0.0f;   // +0x10: the sky's unk698
    f32 amplifierRayleigh = 0.0f;        // +0x14: unk678 (cAmplifierReyleigh)
    f32 amplifierMie = 0.0f;             // +0x18: unk6b8
    f32 pad1c = 0.0f;
    nn::util::Float3 toSun{};            // +0x20
    f32 sunColorScale = 0.0f;            // +0x2c
    nn::util::Float3 sunColor{};         // +0x30
    f32 height = 0.0f;                   // +0x3c: the camera's height over the atmosphere's
    f32 toTop = 0.0f;                    // +0x40: the distances from the camera's radius to the atmosphere's and ..
    f32 toHorizonMax = 0.0f;             // +0x44: .. the longest path through it
    f32 toGround = 0.0f;                 // +0x48: .. the ground's
    f32 toHorizon = 0.0f;                // +0x4c: .. the horizon
    f32 nearZ = 0.0f;                    // +0x50
    f32 farZ = 0.0f;                     // +0x54
    f32 depthRange = 0.0f;               // +0x58
    f32 inverseDepthRangeKm = 0.0f;      // +0x5c
    nn::util::Float3 groundColor{};      // +0x60
    f32 groundTransparency = 0.0f;       // +0x6c
    f32 fade = 0.0f;                     // +0x70: colorKeys[6].unk10
    u32 effectiveBelowHorizon = 0;       // +0x74: the view record's unk03
    u32 modifySunColor = 0;              // +0x78
    u32 pad7c = 0;
    nn::util::Float4 colorKeys[7] = {};  // +0x80
};
static_assert(sizeof(SkyAtmosphereBlock) == 0xf0);

/// sky_dims_block_write
GUEST_REPLACE(sky_dims_block_write) void WriteSkyDimsBlock(RmSkyGround& sky);
/// sky_atmosphere_block_write: cameraHeight the camera's y
GUEST_REPLACE(sky_atmosphere_block_write) void WriteSkyAtmosphereBlock(RmSkyGround& sky, u32 viewIndex, f32 cameraHeight, f32 nearZ, f32 farZ);
/// sky_atmosphere_update
void UpdateSkyAtmosphere(RmSkyGround& sky, u32 viewIndex, const nn::util::MatrixRowMajor4x3f& viewMatrix, f32 nearZ,
                         f32 farZ);

}  // namespace gsys
