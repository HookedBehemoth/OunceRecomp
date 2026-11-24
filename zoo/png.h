// RGBA8 PNG files for the zoo's goldens: written with zlib, read back only in the form written here (8-bit RGBA, no
// interlace; filters undone), so a golden's pixels compare byte for byte with a frame.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace zoo {

bool png_write(const std::string& path, uint32_t w, uint32_t h, const std::vector<uint8_t>& rgba);
bool png_read(const std::string& path, uint32_t& w, uint32_t& h, std::vector<uint8_t>& rgba);

}  // namespace zoo
