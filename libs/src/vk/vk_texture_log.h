// The settings that log textures or watch their storage (nvn.log_objects, nvn.log_tex, nvn.watch_tex_size, nvn.watch_tex_at,
// nvn.watch_texels, debug.texwatch)
#pragma once

#include "vk_Texture.h"

namespace hsd {

void log_texture_made(const vk::Texture& t, const char* maker);
void log_texture_moved(const vk::Texture& from, const vk::Texture& to);
void log_texture_ended(const vk::Texture& t);
/// Texels were written into the texture from [data, data + size): with nvn.watch_texels the next writes there are logged
void watch_texels_source(const vk::Texture& t, const u8* data, u64 size);

}  // namespace hsd
