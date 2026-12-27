// The filling of the prepared textures' images, on the workers. A texture is made without its texels; every submission waits for
// the fills begun before it was handed over, and takes their uploads along in front of its own work. The game's threads do not
// wait: the thread that sends does (vk_sync.cpp), and it runs what no worker has begun
#pragma once

#include <cstdint>
#include <vector>

#include <vulkan/vulkan.h>

namespace vk {

struct Image;

/// The record's texels are to go into the image, of which the caller gives a reference. Any thread
void fill_begin(Image& im, uint32_t rec);
/// The number of fills begun: a submission handed over now needs those
uint64_t fills_begun();
/// Fills that no submission has taken yet
bool fills_due();
/// Waits for the first `count` fills, and adds the uploads that are ready to cbs: they are sent with the timeline value (the thread
/// that sends: it takes no lock of the images', whose holder may wait for the GPU)
void fills_take(uint64_t count, uint64_t value, std::vector<VkCommandBuffer>& cbs);
/// A present: the images whose fills the GPU is done with are given back. With no lock held
void fills_present();

}  // namespace vk
