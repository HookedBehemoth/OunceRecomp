#pragma once
// The SDK's display queries (nn::vi): those whose result the game takes are libs' (vi_Display.cpp, as the runtime
// answers the game's imports: runtime/nn_vi.c, nn_answers.c), the others the game's imports

#include "engine/engine_Boundary.h"
#include "nn/os/os_Event.h"
#include "nn/types.h"

namespace nn::vi {

struct Display;
struct Layer;
/// A layer's window, as NVN's window builder takes it
using NativeWindowHandle = void*;

// The display's set-up at boot (sead_framework_graphics_init's): the imports' stubs, which the runtime answers
// (runtime/nn_vi.c, nn_answers.c); their results not taken
GUEST_CALL(sys_vi_initialize) void Initialize();
GUEST_CALL(sys_vi_open_default_display) void OpenDefaultDisplay(Display** ppDisplay);
GUEST_CALL(sys_vi_create_layer) void CreateLayer(Layer** ppLayer, Display* pDisplay);
GUEST_CALL(sys_vi_get_display_vsync_event) void GetDisplayVsyncEvent(nn::os::SystemEventType* pEvent, Display* pDisplay);
GUEST_CALL(sys_vi_set_display_120hz_capability) void SetDisplay120HzRefreshRateCapability(Display* pDisplay, bool isOn);
GUEST_CALL(sys_vi_get_native_window) void GetNativeWindow(NativeWindowHandle* pWindow, Layer* pLayer);

/// The display's refresh rate and the flag the query gives beside it; 0 on success
u32 QueryDisplayCurrentRefreshRate(s32* pRate, u8* pFlag, const Display* pDisplay);
/// Whether the display has a variable refresh; 0 on success
u32 QueryDisplayVrrSupported(u8* pSupported, const Display* pDisplay);
/// Whether HDR is on, its output format and its largest brightness in nits (the result, 0 on success, not taken)
GUEST_CALL(sys_vi_query_hdr_status) void QueryDisplayHdrStatus(u8* pIsOn, u32* pFormat, u16* pMaxNits, const Display* pDisplay);
/// HDR's paper white in nits (the result not taken)
GUEST_CALL(sys_vi_query_hdr_paper_white) void QueryDisplayHdrPaperWhite(u16* pNits, const Display* pDisplay);

// The HDR metadata of the layer's next frame (the Presentation Thread's, at each present in HDR): the imports' stubs,
// which the runtime answers (nn_answers.c: the host presents SDR); their results not taken
GUEST_CALL(sys_vi_set_layer_hdr_standard_luminance) void SetLayerNextHdrStandardContentLuminanceRangeMetadata(
    Layer* pLayer, u16 minNits, u16 maxNits);
GUEST_CALL(sys_vi_set_layer_hdr_extended_luminance) void SetLayerNextHdrExtendedContentLuminanceRangeMetadata(
    Layer* pLayer, u16 minNits, u16 maxNits);
/// (gamut: an nn::vi::HdrContentGamut)
GUEST_CALL(sys_vi_set_layer_hdr_gamut) void SetLayerNextHdrContentGamutMetadata(Layer* pLayer, u32 gamut);
/// (toneMapping: an nn::vi::HdrToneMapping)
GUEST_CALL(sys_vi_set_layer_hdr_tone_mapping) void SetLayerNextHdrToSdrToneMappingMetadata(Layer* pLayer,
                                                                                           u32 toneMapping);

}  // namespace nn::vi
