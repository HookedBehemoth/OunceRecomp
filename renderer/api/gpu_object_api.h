/* What the renderer's commands name by a number or an object: the descriptors, which libs' nn::gfx and agl register
   (libs/include/nn/gfx/gfx_Texture.h). C++ */
#ifndef OUNCE_GPU_OBJECT_API_H
#define OUNCE_GPU_OBJECT_API_H

#include "nn/gfx/gfx_SamplerState.h"
#include "rx_nvn.h"

extern "C" {

/* The descriptors: from now on a handle with the id is this texture (with its view, or whole: NULL) or this sampler. What is
   given is copied; the texture's image goes on by itself. Any thread; two registrations of one id are ordered by the caller */
void gpu_register_texture(int id, const nvn_tex *tex, const nvn_view *view);
void gpu_register_sampler(int id, const nn::gfx::SamplerState *sampler);
/* (logs) how many textures were registered since the start */
int64_t gpu_texture_registrations(void);

}

#endif /* OUNCE_GPU_OBJECT_API_H */
