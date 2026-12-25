// The objects that the renderer's commands name: descriptors, by a number, and programs. nn::gfx makes them
// (libs/include/nn/gfx/gfx_Texture.h, gfx_Program.h)
#pragma once

#include "nn/gfx/gfx_Program.h"
#include "nn/gfx/gfx_SamplerState.h"
#include "rx_nvn.h"
#include "vk_TextureView.h"

// (games/oot/patches/patch_log.c, frame_spine_draw.c) textures registered, and made, since the start
extern "C" int64_t gpu_texture_registrations(void);
extern "C" int64_t gpu_textures_made(void);

namespace vk {

/// The descriptors: from now on a handle with the id is this texture (with its view, or whole: null) or this sampler, which
/// is copied. Any thread; two registrations of one id are ordered by the caller
void RegisterTexture(s32 id, const nvn_tex* pTexture, const TextureView* pView);
/// The region's texels, tightly packed, into the image or out of it. The view gives the level and the first layer (null: the
/// first ones); its format is the texture's. A read is fatal: agl reads a texture with
/// a copy into a buffer, which it waits for (agl::ReadTexels), and nothing else reads one
void WriteTexels(const nvn_tex* pTexture, const TextureView* pView, const NVNcopyRegion& region, const u8* pTexels);
void ReadTexels(const nvn_tex* pTexture, const TextureView* pView, const NVNcopyRegion& region, u8* pTexels);
/// What vk::Texture tells of a texture: it is made (for its maker, a string that stays), its storage has moved with its image
/// the same, or it ends. The record is read before the call returns
void TextureMade(const nvn_tex& texture, const char* pMaker);
void TextureMoved(const nvn_tex& from, const nvn_tex& to);
void TextureEnded(const nvn_tex& texture);
void RegisterSampler(s32 id, const nn::gfx::SamplerState& sampler);

/// A program: its stages' code. The renderer copies pStages and reads the code itself later, on its workers: the code and
/// the control sections stay where they are until the program is released
struct Program;
/// Of 0 to 6 stages, else null (a program of no stage can be bound, and draws nothing). One release ends the caller's use of
/// it; what recorded it keeps it as long as it needs. Null may be released
Program* CreateProgram(s32 count, const nn::gfx::ShaderStageCode* pStages);
void ReleaseProgram(Program* pProgram);

}  // namespace vk
