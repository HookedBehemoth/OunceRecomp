// debug.dump=<present>[+<frames>]: every pass's targets of the frame after that present
// (the submissions handed in between it and the next present), each as its rendering ends, scaled to at most 320 wide and
// written as dump_<present>/NNN_<what>_<gpu>.png in the run's folder (debug.dumpdir=<dir>: there), with one log line
// each and a row of dump_<present>/index.tsv (the step, the pass: list serial (drawlog / blockdump "ls"), kind, return
// address, SET_RT number, last program, attachment; the image, its format and size, the files). debug.dumpraw: each
// item's texels beside its PNG, lossless at debug.dumpw:4096 (.f32 for float and depth, .u32 / .s32 for integer formats).
// Lists are recorded before their frame's submit, so passes are copied from two presents before it on; only the copies
// of the submissions of that frame are numbered (in submission order) and written.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "vk_lists.h"

namespace hsd {

struct DumpItem {
    VkCommandBuffer cb = VK_NULL_HANDLE;   // (the list's buffer it is recorded in)
    VkImage image = VK_NULL_HANDLE;        // (colour: the scaled RGBA32 copy)
    Mem* image_mem = nullptr;
    VkBuffer buffer = VK_NULL_HANDLE;
    Mem* buffer_mem = nullptr;
    void* map = nullptr;
    uint32_t w = 0, h = 0, src_w = 0, src_h = 0;
    int kind = 0;   // (0 float, 1 uint, 2 sint)
    int depth_bytes = 0;
    bool depth_float = false;
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint64_t gpu = 0;
    uint32_t id = 0;
    std::string what;
    // (the pass it was copied at, for dump_<present>/index.tsv: the list's serial, kind and return address, the pass's
    // SET_RT number and last program, the attachment (0..7 colour, -1 depth))
    uint32_t ls = 0, list_kind = 0;
    uint64_t lr = 0, rt = 0, prog = 0;
    int att = 0;
    uint32_t level = 0, layer = 0;   // (the attachment's mip level and layer (a 3D image's slice))
    bool claimed = false;   // (numbered for its frame: the writer frees it, not its list)
    // (hr.compare, vk_fence.cpp: 1 a pass's attachment: its place among the frame's steps, its texels in their own format
    // only when a program row can select it; 2 an image a consumer draw sampled at a rule's slot, all its layers; 3 an
    // image a requested pass's draws sampled (gpu_compare_inputs), its level 0 and all its layers, what: where. 0: the dump's)
    int fence = 0;
    int rule = -1;   // (2: the slot rule)
    uint32_t layers = 1, texel = 0;   // (the layers copied; bytes per texel as copied)
    uint64_t bytes = 0;               // (the copy's size: 0 none)
    std::shared_ptr<std::vector<FenceDraw>> draws;   // (1: its pass's draws; their deferred uniform bytes read at the claim)
};

/// Passes are being copied now (the frame to dump is near)
bool dump_recording();
/// The pass's targets copied (its rendering just ended, outside it), the items kept in the list
void dump_pass(List* l, VkCommandBuffer cb);
/// A submission's items as it is sent, in order: kept for writing when frame (the presents before its hand-in) is the
/// frame dumped (true: it is; its value goes to dump_sent)
bool dump_claim(const std::vector<DumpItem*>& items, uint64_t frame);
/// That submission's timeline value
void dump_sent(uint64_t value);
/// A present: the frame dumped is written once the GPU is done with it (the Presentation Thread)
void dump_present(uint64_t present);
/// A list's items it still owns, freed
void dump_free(std::vector<DumpItem*>& items);
/// debug.texdump=<present> (vk_draw.cpp texdump_draw notes the textures): the images of the list's noted textures copied
/// (its rendering just ended, outside it), each image once and only one without an asset name; the noted list emptied
void texdump_pass(List* l, VkCommandBuffer cb);
/// A job's noted texture (a rendering secondary cannot copy): copied as the next primary rendering whose first colour
/// target has the same format and size ends (the job's caller, I: a texture is copied there, after the draw sampled it)
void texdump_job(const TexdumpUse& u);
/// debug.texdumpprog=<hex key>[@<present>],...: whether this dispatch is its program's first at or after that present
/// (default debug.texdump's, else 0): its textures and images are then copied before it (texdump_dispatch)
bool texdump_prog_first(const uint64_t* keys, int n);
/// A dispatch's sampled texture handles copied now, before it (its key's first use, texdump_prog_first)
void texdump_dispatch(VkCommandBuffer cb, uint64_t key, const uint32_t* handles, int n);
/// A present: the copies written once the GPU is done with them, as texdump/img<image id>.bin (the Presentation Thread)
void texdump_present(uint64_t present);
/// debug.ubopeek (vk_draw.cpp ubopeek): a draw's uniform buffer range (its region buffer and offset; VK_NULL_HANDLE: none)
/// noted with the CPU's bytes at the draw: copied on the GPU as the list's rendering ends (a job's: the next primary
/// rendering with the same first colour format and size), written as ubopeek/<name>.gpu and .cpu at a later present
void ubopeek_note(const List* l, VkBuffer buffer, VkDeviceSize offset, VkDeviceSize size, const std::vector<uint8_t>& cpu, const char* name);
/// The noted ranges of that list (or of jobs drawn into a rendering like it) copied: its rendering just ended, outside it
void ubopeek_pass(const List* l, VkCommandBuffer cb);
/// A present: the copies written once the GPU is done with them, three presents after the last noted (the Presentation Thread)
void ubopeek_present(uint64_t present);
/// An RGBA8 picture as a PNG (its alpha left out)
bool dump_write_png(const char* path, const uint8_t* rgba, uint32_t w, uint32_t h);

}  // namespace hsd
