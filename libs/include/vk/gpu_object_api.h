// The objects that the renderer's commands name: descriptors, by a number, and programs. nn::gfx makes them
// (libs/include/nn/gfx/gfx_Texture.h, gfx_Program.h)
#pragma once

#include "nn/gfx/gfx_Program.h"
#include "nn/gfx/gfx_SamplerState.h"
#include "nvn_api.h"
#include "vk_Texture.h"
#include "vk_TextureView.h"

struct gpu_queue;   // (vk_list_api.h)

// (games/oot/patches/patch_log.c, frame_spine_draw.c) textures registered, and made, since the start
extern "C" int64_t gpu_texture_registrations(void);
extern "C" int64_t gpu_textures_made(void);

namespace vk {

/// The descriptors: from now on a handle with the id is this texture (with its view, or whole: null) or this sampler, which
/// is copied. Any thread; two registrations of one id are ordered by the caller
void RegisterTexture(s32 id, const Texture* pTexture, const TextureView* pView);
/// The region's texels, tightly packed, into the image or out of it. The view gives the level and the first layer (null: the
/// first ones); its format is the texture's. A read is fatal: agl reads a texture with
/// a copy into a buffer, which it waits for (agl::ReadTexels), and nothing else reads one
void WriteTexels(const Texture* pTexture, const TextureView* pView, const NVNcopyRegion& region, const u8* pTexels);
void ReadTexels(const Texture* pTexture, const TextureView* pView, const NVNcopyRegion& region, u8* pTexels);
/// What vk::Texture tells of a texture: it is made (for its maker, a string that stays), its storage has moved with its image
/// the same, or it ends. The record is read before the call returns.
/// A texture that is made gets its image with one count, which its end gives back (null: it has none)
hsd::Image* TextureMade(const Texture& texture, const char* pMaker);
void TextureMoved(const Texture& from, const Texture& to);
void TextureEnded(const Texture& texture);
/// agl let go of the texture into its cache (registered still, its texels kept), or took it back: counted, nothing goes
void TextureCached(const Texture& texture, bool isCached);

/// Texels from the CPU that the game stores with no command: a region of the texture's level and first layer (rows and
/// layers of so many bytes; 0: packed), from a GPU_TEXELS_* source (vk_list_api.h). Null: there are none to give, and the
/// texture is drawn as the placeholder
void UploadTexels(u32 source, const Texture& texture, u32 level, u32 firstLayer, const NVNcopyRegion& region, const u8* pTexels, u64 rowSize,
                  u64 layerSize);

/// The transient targets (vk_list_api.h's gpu_transient_pool): the bytes and the alignment that an image of the shape needs
/// in the pool, by which the host sizes the game's blocks and its slots (0: there is no image of it)
u64 MeasureImage(const TextureShape& shape, u64* pAlignment);
/// The game's allocator gave the target out: its image claims its range if another has owned memory of it since
void TargetGiven(const Texture& texture);
/// The texture to the screen, in the queue's order (the crop: x, y, width, height; a width of 0: whole)
void Present(gpu_queue* pQueue, const Texture& texture, const s32 (&crop)[4]);
void RegisterSampler(s32 id, const nn::gfx::SamplerState& sampler);

/// A program: its stages' code. The renderer copies pStages and reads the code itself later, on its workers: the code and
/// the control sections stay where they are until the program is released
struct Program;
/// Of 0 to 6 stages, else null (a program of no stage can be bound, and draws nothing). One release ends the caller's use of
/// it; what recorded it keeps it as long as it needs. Null may be released
Program* CreateProgram(s32 count, const nn::gfx::ShaderStageCode* pStages);
void ReleaseProgram(Program* pProgram);

}  // namespace vk
