// The objects that the renderer's commands name: descriptors, by a number, and programs. nn::gfx makes them
// (libs/include/nn/gfx/gfx_Texture.h, gfx_Program.h)
#pragma once

#include "nn/gfx/gfx_Program.h"
#include "nn/gfx/gfx_SamplerState.h"
#include "rx_nvn.h"

extern "C" int64_t gpu_texture_registrations(void);   // (games/oot/patches/patch_log.c) textures registered since the start

namespace vk {

/// The descriptors: from now on a handle with the id is this texture (with its view, or whole: null) or this sampler, which
/// is copied. Any thread; two registrations of one id are ordered by the caller
void RegisterTexture(s32 id, const nvn_tex* pTexture, const nvn_view* pView);
void RegisterSampler(s32 id, const nn::gfx::SamplerState& sampler);

/// A program: its stages' code. The renderer copies pStages and reads the code itself later, on its workers: the code and
/// the control sections stay where they are until the program is released
struct Program;
/// Of 0 to 6 stages, else null (a program of no stage can be bound, and draws nothing). One release ends the caller's use of
/// it; what recorded it keeps it as long as it needs. Null may be released
Program* CreateProgram(s32 count, const nn::gfx::ShaderStageCode* pStages);
void ReleaseProgram(Program* pProgram);

}  // namespace vk
