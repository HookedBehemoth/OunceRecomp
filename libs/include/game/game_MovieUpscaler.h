#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nn/types.h"

// The kernels of the movies' enhancement network (NDVE; game_MovieRenderer.h's NDVE renderer runs them): the image's
// classes of roulibr (its RTTI's namespaces: roulibr, nvn, internal), each a RouleauComputeComponent whose vtable's
// first slot records its compute passes and whose other slots return its sizes. hrhost::PlayMovie passes no NDVE
// resource, so none runs.
namespace roulibr {

/// A kernel of the network (no field of it is read: its passes are its code's constants)
struct RouleauComputeComponent;

// A Rouleau kernel's passes, from firstStage on, at most stageCount of them: each binds a program of ppPrograms and
// ranges of its buffer at bufferAddress (the first one a texture of pTextureHandles, the last an image of
// pImageHandles), dispatches and waits. (The fourth handle parameter, x6, is read by none of them.)
/// Rouleau540PX1_33
GUEST_REPLACE(roulibr_rouleau540_px1_33_dispatch) void DispatchRouleau540Px1_33(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount);
/// Rouleau540PX1_5
GUEST_REPLACE(roulibr_rouleau540_px1_5_dispatch) void DispatchRouleau540Px1_5(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount);
/// RouleauYUVX2Component<540, 960, 2, 29, 47, 42, 91, 34, 37, 46>
GUEST_REPLACE(roulibr_rouleau_yuvx2_540_960_dispatch) void DispatchRouleauYuvX2_540x960(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount);
/// Rouleau720PX1
GUEST_REPLACE(roulibr_rouleau720_px1_dispatch) void DispatchRouleau720Px1(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount);
/// Rouleau720PX1_5
GUEST_REPLACE(roulibr_rouleau720_px1_5_dispatch) void DispatchRouleau720Px1_5(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount);
/// RouleauYUVX1Component<1080, 1920, 5, 47, 42, 35, 34, 37, 25, 29>
GUEST_REPLACE(roulibr_rouleau_yuvx1_1080_1920_dispatch) void DispatchRouleauYuvX1_1080x1920(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount);
/// RouleauRGBX1Component<1080, 1920, 6, 36, 46, 84, 88, 29, 38, 24, 1, 6>
GUEST_REPLACE(roulibr_rouleau_rgbx1_1080_1920_dispatch) void DispatchRouleauRgbX1_1080x1920(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount);
/// Rouleau720PX1_5_Residual
GUEST_REPLACE(roulibr_rouleau720_px1_5_residual_dispatch) void DispatchRouleau720Px1_5_Residual(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount);
/// RouleauYUVX2Component<432, 768, 26, 16, 56, 26, 54, 17, 42, 34>
GUEST_REPLACE(roulibr_rouleau_yuvx2_432_768_dispatch) void DispatchRouleauYuvX2_432x768(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount);
/// RouleauYUVX2Component<360, 640, 32, 11, 15, 26, 20, 17, 34, 22>
GUEST_REPLACE(roulibr_rouleau_yuvx2_360_640_dispatch) void DispatchRouleauYuvX2_360x640(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount);
/// RouleauRGBX1Component<720, 1280, 36, 29, 39, 11, 20, 13, 36, 11, 1, 4>
GUEST_REPLACE(roulibr_rouleau_rgbx1_720_1280_dispatch) void DispatchRouleauRgbX1_720x1280(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount);
/// RouleauRGBX1Component<608, 512, 37, 25, 27, 12, 15, 8, 13, 4, 1, 4>
GUEST_REPLACE(roulibr_rouleau_rgbx1_608_512_dispatch) void DispatchRouleauRgbX1_608x512(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount);
/// RouleauRGBX1Component<1440, 2560, 44, 60, 62, 93, 55, 60, 54, 42, 1, 60>
GUEST_REPLACE(roulibr_rouleau_rgbx1_1440_2560_dispatch) void DispatchRouleauRgbX1_1440x2560(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles, u64, u32 firstStage, u32 stageCount);

// A linear regression blur's one pass: the image of pImageHandles from the three textures of pTextureHandles
// (bufferAddress is not read)
/// LinearRegressionBlurComponent<540, 960, 8, 4, 3, 16, 12>
GUEST_REPLACE(roulibr_lrblur_540_960_8_dispatch) void DispatchLinearRegressionBlur540x960_8(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles);
/// LinearRegressionBlurComponent<540, 960, 7, 3, 2, 16, 24>
GUEST_REPLACE(roulibr_lrblur_540_960_7_dispatch) void DispatchLinearRegressionBlur540x960_7(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles);
/// LinearRegressionBlurComponent<540, 960, 9, 2, 1, 16, 12>
GUEST_REPLACE(roulibr_lrblur_540_960_9_dispatch) void DispatchLinearRegressionBlur540x960_9(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles);
/// LinearRegressionBlurComponent<720, 1280, 10, 1, 1, 16, 12>
GUEST_REPLACE(roulibr_lrblur_720_1280_10_dispatch) void DispatchLinearRegressionBlur720x1280_10(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles);
/// LinearRegressionBlurComponent<720, 1280, 11, 3, 2, 16, 12>
GUEST_REPLACE(roulibr_lrblur_720_1280_11_dispatch) void DispatchLinearRegressionBlur720x1280_11(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles);
/// LinearRegressionBlurComponent<1080, 1920, 12, 1, 1, 16, 12>
GUEST_REPLACE(roulibr_lrblur_1080_1920_12_dispatch) void DispatchLinearRegressionBlur1080x1920_12(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles);
/// LinearRegressionBlurComponent<432, 768, 31, 2, 1, 16, 12>
GUEST_REPLACE(roulibr_lrblur_432_768_31_dispatch) void DispatchLinearRegressionBlur432x768_31(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles);
/// LinearRegressionBlurComponent<360, 640, 35, 2, 1, 32, 12>
GUEST_REPLACE(roulibr_lrblur_360_640_35_dispatch) void DispatchLinearRegressionBlur360x640_35(const RouleauComputeComponent* pThis, NvnCommandBufferObject* pCmd, const NvnProgramObject* const* ppPrograms,
        u64 bufferAddress, const u64* pTextureHandles, const u64* pImageHandles);

}  // namespace roulibr
