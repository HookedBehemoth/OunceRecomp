// The settings that log textures or watch their storage (nvn.log_objects, nvn.log_tex, debug.texwatch)
#pragma once

#include "vk_Texture.h"

namespace hsd {

void log_texture_made(const vk::Texture& t, const char* maker);
void log_texture_moved(const vk::Texture& from, const vk::Texture& to);
void log_texture_ended(const vk::Texture& t);

}  // namespace hsd
