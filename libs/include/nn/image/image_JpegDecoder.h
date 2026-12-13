#pragma once
// The SDK's JPEG decoder (nn::image): the game's import stubs, whose bodies are the SDK's code

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace nn::image {

/// nn::image::JpegDecoder: the SDK's members
struct JpegDecoder {
    alignas(8) u8 storage[0x50];
};
static_assert(sizeof(JpegDecoder) == 0x50);

/// nn::image::JpegStatus: 0 on success
using JpegStatus = s32;

/// The decoder, its memory from the resource (an nn::MemoryResource)
GUEST_CALL(sys_image_jpeg_decoder_ctor) void ConstructJpegDecoder(JpegDecoder* pDecoder, void* pMemoryResource);
GUEST_CALL(sys_image_jpeg_set_image_data) void SetJpegImageData(JpegDecoder* pDecoder, const void* pData, u64 size);
/// The picture decoded at 1/denominator of its size
GUEST_CALL(sys_image_jpeg_set_resolution_denominator) void SetJpegResolutionDenominator(JpegDecoder* pDecoder, s32 denominator);
// (Analyze and Decode are declared with their status in all of x0, the low word taken: the lift sees an import stub
// write x0 only as the operand it also is)
GUEST_CALL(sys_image_jpeg_analyze) u64 AnalyzeJpegOfGame(JpegDecoder* pDecoder);
inline JpegStatus AnalyzeJpeg(JpegDecoder* pDecoder) { return static_cast<JpegStatus>(AnalyzeJpegOfGame(pDecoder)); }
/// The analysed picture's size: nn::image::Dimension, its width the low word and its height the high one
GUEST_CALL(sys_image_jpeg_get_analyzed_dimension) u64 GetJpegAnalyzedDimension(const JpegDecoder* pDecoder);
/// RGBA8 texels into the memory, each row's texels a multiple of the alignment
GUEST_CALL(sys_image_jpeg_decode) u64 DecodeJpegOfGame(JpegDecoder* pDecoder, void* pOut, u64 size, s32 alignment);
inline JpegStatus DecodeJpeg(JpegDecoder* pDecoder, void* pOut, u64 size, s32 alignment) {
    return static_cast<JpegStatus>(DecodeJpegOfGame(pDecoder, pOut, size, alignment));
}
GUEST_CALL(sys_image_jpeg_decoder_dtor) void DestructJpegDecoder(JpegDecoder* pDecoder);

}  // namespace nn::image
