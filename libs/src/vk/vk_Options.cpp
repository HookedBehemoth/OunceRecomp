#include "vk_Options.h"

#include <atomic>
#include <utility>

namespace vk {
namespace {

RendererOptions s_Options;

// (one by one: a present between two of them takes the rest at the next)
std::atomic<bool> s_IsVsync{PictureOptions{}.isVsync};
std::atomic<float> s_MinAnisotropy{PictureOptions{}.minAnisotropy};
std::atomic<float> s_MipBias{PictureOptions{}.mipBias};

}  // namespace

void SetOptions(RendererOptions options) {
    SetPictureOptions(options.picture);
    s_Options = std::move(options);
}

const RendererOptions& GetOptions() { return s_Options; }

void SetPictureOptions(const PictureOptions& options) {
    s_IsVsync.store(options.isVsync, std::memory_order_relaxed);
    s_MinAnisotropy.store(options.minAnisotropy, std::memory_order_relaxed);
    s_MipBias.store(options.mipBias, std::memory_order_relaxed);
}

PictureOptions GetPictureOptions() {
    return {.isVsync = s_IsVsync.load(std::memory_order_relaxed),
            .minAnisotropy = s_MinAnisotropy.load(std::memory_order_relaxed),
            .mipBias = s_MipBias.load(std::memory_order_relaxed)};
}

}  // namespace vk
