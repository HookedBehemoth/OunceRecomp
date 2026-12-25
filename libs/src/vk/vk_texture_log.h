// The settings that log textures or watch their storage (nvn.log_objects, nvn.log_tex, nvn.watch_tex_size, nvn.watch_tex_at,
// debug.texwatch)
#pragma once

#include "rx_nvn.h"

namespace hsd {

void log_texture_made(const nvn_tex& t, const char* maker);
void log_texture_moved(const nvn_tex& from, const nvn_tex& to);
void log_texture_ended(const nvn_tex& t);

}  // namespace hsd
