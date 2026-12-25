#pragma once
// The SDK's display (nn::vi): one, in SDR, with one layer. The host presents and paces the frames (ounce_Presents.cpp), so
// what the game asks of the display beyond that succeeds and does nothing

#include "engine/engine_Boundary.h"
#include "nn/os/os_Event.h"
#include "nn/types.h"

namespace nn::vi {

struct Display;
struct Layer;
struct RefreshRate;
/// A layer's window, as NVN's window builder takes it
using NativeWindowHandle = void*;
enum HdrOutputFormat : u32 {};

GUEST_ANSWER_SDK(0, "there is nothing to set up") void Initialize();
GUEST_REPLACE_SDK() u32 OpenDefaultDisplay(Display** ppDisplay);
GUEST_REPLACE_SDK() u32 CreateLayer(Layer** ppLayer, Display* pDisplay);
GUEST_REPLACE_SDK() u32 GetNativeWindow(NativeWindowHandle* pWindow, Layer* pLayer);
/// Signalled at the rate that frames are presented at
GUEST_REPLACE_SDK() u32 GetDisplayVsyncEvent(nn::os::SystemEventType* pEvent, Display* pDisplay);

/// Whether HDR is on, its output format and its largest brightness in nits
GUEST_REPLACE_SDK(_ZN2nn2vi21QueryDisplayHdrStatusEPbPNS0_15HdrOutputFormatEPtPKNS0_7DisplayE)
u32 QueryDisplayHdrStatus(u8* pIsOn, u32* pFormat, u16* pMaxNits, const Display* pDisplay);
/// HDR's paper white in nits
GUEST_REPLACE_SDK() u32 QueryDisplayHdrPaperWhite(u16* pNits, const Display* pDisplay);
// HDR's metadata of the layer's next frame. (gamut: an nn::vi::HdrContentGamut, toneMapping: an nn::vi::HdrToneMapping)
GUEST_ANSWER_SDK(0, "success: the host presents SDR", _ZN2nn2vi52SetLayerNextHdrStandardContentLuminanceRangeMetadataEPNS0_5LayerEtt)
u32 SetLayerNextHdrStandardContentLuminanceRangeMetadata(Layer* pLayer, u16 minNits, u16 maxNits);
GUEST_ANSWER_SDK(0, "success: the host presents SDR", _ZN2nn2vi52SetLayerNextHdrExtendedContentLuminanceRangeMetadataEPNS0_5LayerEtt)
u32 SetLayerNextHdrExtendedContentLuminanceRangeMetadata(Layer* pLayer, u16 minNits, u16 maxNits);
GUEST_ANSWER_SDK(0, "success: the host presents SDR", _ZN2nn2vi35SetLayerNextHdrContentGamutMetadataEPNS0_5LayerENS0_15HdrContentGamutE)
u32 SetLayerNextHdrContentGamutMetadata(Layer* pLayer, u32 gamut);
GUEST_ANSWER_SDK(0, "success: the host presents SDR", _ZN2nn2vi39SetLayerNextHdrToSdrToneMappingMetadataEPNS0_5LayerENS0_14HdrToneMappingE)
u32 SetLayerNextHdrToSdrToneMappingMetadata(Layer* pLayer, u32 toneMapping);

/// The display's refresh rate and the flag the query gives beside it: success, both left as they were
GUEST_REPLACE_SDK(_ZN2nn2vi30QueryDisplayCurrentRefreshRateEPNS0_11RefreshRateEPbPKNS0_7DisplayE, sdk(22))
u32 QueryDisplayCurrentRefreshRate(s32* pRate, u8* pFlag, const Display* pDisplay);
GUEST_ANSWER_SDK(0, "success: the host paces the presents") u32 SetDisplay120HzRefreshRateCapability(Display* pDisplay, bool isOn);
/// Whether the refresh is variable: while the frame rate cap is above 60, so that a game with a path for it takes that
GUEST_REPLACE_SDK(_ZN2nn2vi24QueryDisplayVrrSupportedEPbPKNS0_7DisplayE) u32 QueryDisplayVrrSupported(u8* pSupported, const Display* pDisplay);
GUEST_ANSWER_SDK(0, "success: the host paces the presents") u32 SetDisplayVrrCapability(Display* pDisplay, bool isOn);
/// The frame rate the game asks for under a variable refresh: a frame every `interval` of `framesPerSecond`. The host's
/// pacing holds it until it is cleared
GUEST_REPLACE_SDK() u32 SetLayerExtendedSwapInterval(Layer* pLayer, s32 interval, s32 framesPerSecond);
GUEST_REPLACE_SDK() u32 ClearLayerExtendedSwapInterval(Layer* pLayer);
/// (the host's) What is asked for; 0: nothing
s32 GetLayerFrameRate();

}  // namespace nn::vi
