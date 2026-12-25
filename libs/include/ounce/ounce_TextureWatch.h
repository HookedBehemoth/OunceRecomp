#pragma once

#include <cstdint>

namespace vk {
class Texture;
}  // namespace vk

/// debug.texwatch: which code writes texels into a texture's storage with the CPU. The renderer does not read that storage, so
/// each such writer has to hand its bytes over (docs/direct/terrain-texels.md)
namespace ounce {

/// From the texture's making to its end, by the renderer. The maker's name: a string that stays
void WatchTexture(const vk::Texture& texture, const char* pMaker);
void UnwatchTexture(const vk::Texture& texture);
/// A file is read into [address, address + size): its pages are opened, and a texture there is logged
void OpenTexturesForRead(uint64_t address, uint64_t size, const char* pPath);
/// At each present: a summary every 600
void ReportTextureWatch();

}  // namespace ounce
