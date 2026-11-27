// hr.compare (vk_fence.h): the comparison frame's targets, found in step order, copied in their own format, hashed and
// handed to hr's comparator.

#define XXH_INLINE_ALL
#include "../third_party/zstd/lib/common/xxhash.h"   // (XXH64: the tree's only xxHash is zstd's copy, built without XXH3)

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>

#include "../hrhost/hr_host.h"   // (hr_cmp_target: the record hr's host takes; plain C)
#include "vk_fence.h"
#include "vk_dump.h"
#include "vk_check.h"
#include "vk_image.h"
#include "vk_pool.h"
#include "vk_internal.h"

namespace hsd {
namespace {

// ---- the rows: tools/verify/targets.json's targets, in its order ----
// A program row names the pass by its last program (the key's top 32 bits), attachment and width, as verify.py select
// does. A slot row names the image the consumer's fragment stage samples at driver bank c2 + slot (any program when progs
// is empty; then the image must be a layered depth image, and the row takes one layer). The slots and consumers were
// read from the 20 verify captures' drawlogs (work/dataflow_slots.txt): each target sat at the same slot in every one.
struct Rule {
    const char* name;
    uint32_t progs[2];
    int att;          // (0..7 colour, -1 depth)
    uint32_t w;       // (0: any)
    int nth;          // (-1: the last)
    int slot;         // (-1: a program row)
    int layer;        // (a slot row of a layered image: its layer)
    bool all = false; // (the draws of every pass that wrote the image in the frame, in order; else its last writer's)
};
constexpr Rule kRules[] = {
    {"sky_lut", {0x37178ba0}, 0, 0, 0, -1, 0},
    {"occlusion_depth", {0x950563ab, 0xd31709d4}, -1, 256, 0, -1, 0},   // (W3's 256x144 D32F: the occluder (d31709d4), then the queries (950563ab))
    {"camera_alpha", {0x0777e778}, 0, 0, 0, -1, 0},         // (W4's colour target: the colour items' pass (f_8043f6a0))
    {"camera_alpha_depth", {0x0777e778}, -1, 0, 0, -1, 0},  // (W4's depth: written by the depth items (02887b95), tested by the colour items)
    // (W6's env cube face (the raw cube's layer the capture drew, 128x128): its last pass, the listener's phase 2
    // (bake_light_cube_draw, 1db60f10) or phase 1's vfx (9664d94c), with the draws of every pass on that layer's mip 0 before
    // it in the frame (the clear, the key draws, the sky). pass_env_cubemap samples the other raw cube of the pair)
    {"cube_face", {0x1db60f10, 0x9664d94c}, 0, 128, -1, -1, 0, true},
    {"depth", {0xcd9a8335}, -1, 0, 0, 0x20, 0, true},   // (the scene depth (D32F) nld reads; hr's one rendering is the prepass and Link's pass)
    {"nld", {0xcd9a8335}, 0, 0, 0, -1, 0},
    {"water_surface_depth", {0xd7203064}, 0, 0, 0, -1, 0},
    {"water_front_info", {0xae130d43}, 0, 0, 0, -1, 0},
    {"water_front_depth", {0xae130d43}, 1, 0, 0, -1, 0},
    {"water_addition", {0xce21e1ec}, 0, 0, 0, -1, 0},
    {"water_merge", {0x3c40ed9a}, 0, 0, 0, -1, 0},
    {"cascade0", {}, -1, 0, 0, 0x30, 0},   // (the cascade array: its first reader varies (7501e066, f398b3f8, 74f235c7))
    {"cascade1", {}, -1, 0, 0, 0x30, 1},
    {"cascade2", {}, -1, 0, 0, 0x30, 2},
    {"shadow_mask", {0x1a291c2d, 0xf29cc868}, 0, 0, 0, 0xc8, 0},
    {"fog_pre_before", {0x1c3387c4}, 0, 0, 0, 0x68, 0},
    {"fog_pre_after", {0x1c3387c4}, 1, 0, 0, 0x60, 0},
    {"scene", {0x3d60e929}, 0, 0, 0, 0x20, 0},
    {"bloom_mask", {0x3d60e929}, 0, 0, 0, -1, 0},
    {"bloom_level4", {0x3fd7fda7}, 0, 30, 0, -1, 0},
    {"bloom_level3", {0x327d63b5}, 0, 60, 0, -1, 0},
    {"bloom_level2", {0x327d63b5}, 0, 120, 0, -1, 0},
    {"bloom_level1", {0x327d63b5}, 0, 240, 0, -1, 0},
};
constexpr int kNRules = (int)(sizeof kRules / sizeof kRules[0]);

bool prog_in(const Rule& r, uint64_t key) {
    const uint32_t top = (uint32_t)(key >> 32);
    return (r.progs[0] && top == r.progs[0]) || (r.progs[1] && top == r.progs[1]);
}
bool any_prog(const Rule& r) { return !r.progs[0]; }
/// A slot row's group: the first row with its slot and consumers (the cascades' three layers share one copy)
int group_of(int i) {
    for (int j = 0; j < i; j++)
        if (kRules[j].slot == kRules[i].slot && kRules[j].progs[0] == kRules[i].progs[0] && kRules[j].progs[1] == kRules[i].progs[1]) return j;
    return i;
}

// ---- the frames ----
int64_t first_frame() {
    static const int64_t f = [] {
        const char* v = dbg_value(SET_HR_COMPARE);
        return v && *v ? atoll(v) : -1;
    }();
    return f;
}
int64_t every() {   // (a frame's window is three presents and its delivery one more: at least 4 apart)
    static const int64_t n = [] {
        const int64_t v = host->setting_int(SET_HR_COMPARE_EVERY);
        if (v > 0 && v < 4) logf("direct: compare: hr.compare_every=%lld taken as 4", (long long)v);
        return v <= 0 ? 0 : std::max<int64_t>(v, 4);
    }();
    return n;
}
bool is_frame(int64_t f) {
    const int64_t t = first_frame();
    if (t < 0 || f < t) return false;
    return every() ? (f - t) % every() == 0 : f == t;
}

void full_barrier(VkCommandBuffer cb) {   // (as vk_dump.cpp's)
    VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.memoryBarrierCount = 1;
    d.pMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cb, &d);
}

bool d24(VkFormat f) { return f == VK_FORMAT_D24_UNORM_S8_UINT || f == VK_FORMAT_X8_D24_UNORM_PACK32; }
/// Bytes per texel as a copy to a buffer gives them (depth: the depth aspect; 0: not copied)
uint32_t texel_of(const Image* im) {
    if (!(im->aspect & VK_IMAGE_ASPECT_COLOR_BIT)) {
        if (!(im->aspect & VK_IMAGE_ASPECT_DEPTH_BIT)) return 0;
        return im->format == VK_FORMAT_D16_UNORM ? 2u : 4u;
    }
    return im->bw == 1 && im->bh == 1 && im->bpb > 0 ? (uint32_t)im->bpb : 0u;
}
/// it's level (its layers, or a 3D image's slices, from layer on) copied in the image's own format into a new buffer
bool copy_native(VkCommandBuffer cb, DumpItem* it, const Image* im, uint32_t level, uint32_t layer, uint32_t layers) {
    const DebugObjects debug_aid;
    it->texel = texel_of(im);
    if (!it->texel) return false;
    const bool d3 = im->type == VK_IMAGE_TYPE_3D;
    const uint32_t w = std::max(1u, im->width >> level), h = std::max(1u, im->height >> level);
    const uint64_t n = (uint64_t)w * h * layers * it->texel;
    if (!mem_buffer(n, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, it->buffer, it->buffer_mem, &it->map)) return false;
    it->bytes = n, it->layers = layers;
    VkBufferImageCopy c{};
    const VkImageAspectFlags aspect = (im->aspect & VK_IMAGE_ASPECT_COLOR_BIT) ? VK_IMAGE_ASPECT_COLOR_BIT : VK_IMAGE_ASPECT_DEPTH_BIT;
    c.imageSubresource = {aspect, level, d3 ? 0u : layer, d3 ? 1u : layers};
    c.imageOffset = {0, 0, d3 ? (int32_t)layer : 0};
    c.imageExtent = {w, h, d3 ? layers : 1u};
    full_barrier(cb);
    vkCmdCopyImageToBuffer(cb, im->image, VK_IMAGE_LAYOUT_GENERAL, it->buffer, 1, &c);
    full_barrier(cb);
    return true;
}

// ---- the claimed frames ----
struct Frame {
    int64_t frame = 0;
    uint64_t value = 0;
    std::vector<DumpItem*> items;   // (in submission order)
};
std::mutex mu;
std::deque<Frame> frames;
int64_t last_claim = -1;

std::mutex want_mu;
std::vector<uint32_t> want_progs;   // (gpu_compare_inputs: the passes' last programs, top 32 bits)
std::atomic<bool> want_any{false};
bool input_wanted(uint64_t key) {
    if (!want_any.load(std::memory_order_relaxed)) return false;
    std::lock_guard lk(want_mu);
    return std::find(want_progs.begin(), want_progs.end(), (uint32_t)(key >> 32)) != want_progs.end();
}

std::atomic<void (*)(const hr_cmp_target*)> sink_target{nullptr};
std::atomic<void (*)(int64_t)> sink_done{nullptr};

void deliver(Frame& fr) {
    // (the steps: the attachments in submission order, numbered as debug.dump numbers them)
    std::vector<int> step(fr.items.size(), -1);
    int n_steps = 0;
    for (size_t i = 0; i < fr.items.size(); i++)
        if (fr.items[i]->fence == 1) step[i] = n_steps++;
    for (DumpItem* it : fr.items)
        if (it->bytes) {
            mem_invalidate(it->buffer_mem);
            if (it->texel == 4 && d24(it->format))   // (D24: the depth in the low 24 bits; the copy leaves the top 8 undefined)
                for (uint64_t k = 0; k < it->bytes / 4; k++) ((uint32_t*)it->map)[k] &= 0xFFFFFFu;
        }
    int handed = 0, absent = 0;
    for (int r = 0; r < kNRules; r++) {
        const Rule& rule = kRules[r];
        int at = -1, writer = -1;   // (the item holding the texels; the step item of the target's pass)
        uint32_t layer = 0;
        if (rule.slot < 0) {
            std::vector<int> hits;
            for (size_t i = 0; i < fr.items.size(); i++) {
                const DumpItem* it = fr.items[i];
                if (it->fence == 1 && prog_in(rule, it->prog) && it->att == rule.att && (!rule.w || it->src_w == rule.w)) hits.push_back((int)i);
            }
            if (!hits.empty() && (rule.nth < 0 || rule.nth < (int)hits.size())) at = writer = hits[rule.nth < 0 ? hits.size() - 1 : rule.nth];
            if (at >= 0) layer = fr.items[at]->layer;
        } else {
            const int g = group_of(r);
            for (size_t i = 0; i < fr.items.size() && at < 0; i++)
                if (fr.items[i]->fence == 2 && fr.items[i]->rule == g) at = (int)i;
            if (at >= 0) {
                layer = (uint32_t)rule.layer;
                if (layer >= fr.items[at]->layers) at = -1;
            }
            for (int i = at - 1; at >= 0 && i >= 0 && writer < 0; i--) {   // (the last step on that image before the copy)
                const DumpItem* s = fr.items[i];
                if (s->fence == 1 && s->id == fr.items[at]->id && s->level == 0 && s->layer == layer) writer = i;
            }
            if (at >= 0 && writer < 0) {   // (no write of that layer: the steps of the frame on the image, any level or layer, logged)
                std::string s;
                for (size_t i = 0; i < fr.items.size(); i++) {
                    const DumpItem* d = fr.items[i];
                    if (d->fence != 1 || d->id != fr.items[at]->id) continue;
                    char b[96];
                    std::snprintf(b, sizeof b, " [%zu%s level %u layer %u prog %08x]", i, (int)i > at ? " after the copy" : "", d->level, d->layer,
                                  (uint32_t)(d->prog >> 32));
                    s += b;
                }
                std::string e;   // (and the steps of the image's extent on other images)
                for (size_t i = 0; i < fr.items.size() && e.size() < 2000; i++) {
                    const DumpItem* d = fr.items[i];
                    if (d->fence != 1 || d->id == fr.items[at]->id || d->src_w != fr.items[at]->src_w || d->src_h != fr.items[at]->src_h) continue;
                    char b[112];
                    std::snprintf(b, sizeof b, " [%zu image #%u att %d level %u layer %u prog %08x]", i, d->id, d->att, d->level, d->layer, (uint32_t)(d->prog >> 32));
                    e += b;
                }
                logf("direct: compare: p%lld %s: the image's steps:%s; the extent's on other images:%s", (long long)fr.frame, rule.name,
                     s.empty() ? " none" : s.c_str(), e.empty() ? " none" : e.c_str());
            }
        }
        if (at < 0) {
            logf("direct: compare: p%lld %s: no such pass in the frame", (long long)fr.frame, rule.name);
            absent++;
            continue;
        }
        const DumpItem* it = fr.items[at];
        const DumpItem* ws = writer >= 0 ? fr.items[writer] : nullptr;
        if (!it->bytes) {
            logf("direct: compare: p%lld %s: step %d not copied (format %d)", (long long)fr.frame, rule.name, step[at], (int)it->format);
            continue;
        }
        const uint64_t plane = (uint64_t)it->src_w * it->src_h * it->texel;
        const uint8_t* texels = (const uint8_t*)it->map + (rule.slot >= 0 ? plane * layer : 0);
        std::vector<hr_cmp_binding> binds;
        std::vector<hr_cmp_draw> draws;
        uint64_t bind_bytes = 0;
        std::vector<const std::vector<FenceDraw>*> sources;   // (the writers' draws, in order)
        if (rule.all) {   // (a slot row: the steps before the copy; a program row: up to its own step)
            for (int i = 0, upto = rule.slot >= 0 ? at : at + 1; i < upto; i++) {
                const DumpItem* s = fr.items[i];
                if (s->fence == 1 && s->id == it->id && s->level == 0 && s->layer == layer && s->draws &&
                    (sources.empty() || sources.back() != s->draws.get()))
                    sources.push_back(s->draws.get());
            }
        } else if (ws && ws->draws) {
            sources.push_back(ws->draws.get());
        }
        {
            for (const auto* src : sources)
                for (const FenceDraw& d : *src)
                    for (const FenceBinding& b : d.bindings)
                        // (size: the bytes handed over when there are some, the range the program reads, which can be shorter than the
                        // bound size; else the bound size)
                        binds.push_back({b.stage, b.kind, b.slot, b.bytes.empty() ? b.size : (uint32_t)b.bytes.size(), b.address,
                                         b.bytes.empty() ? nullptr : b.bytes.data()}),
                            bind_bytes += b.bytes.size();
            size_t k = 0;
            for (const auto* src : sources)
                for (const FenceDraw& d : *src) {
                    hr_cmp_draw x{};
                    x.ls = d.ls, x.dn = d.dn, x.keys[0] = d.keys[0], x.keys[1] = d.keys[1], x.count = d.count, x.instances = d.instances;
                    x.nbindings = (uint32_t)d.bindings.size(), x.bindings = binds.data() + k;
                    k += d.bindings.size();
                    draws.push_back(x);
                }
        }
        uint32_t with_view = 0, with_world = 0;   // (the draws whose c3 of stage 0 holds view_proj (+0x30..+0x70), whose c4 has bytes)
        for (const auto* src : sources)
            for (const FenceDraw& d : *src) {
                bool v = false, w = false;
                for (const FenceBinding& b : d.bindings)
                    if (b.kind == 0 && !b.bytes.empty()) v |= b.slot == 3 && b.stage == 0 && b.bytes.size() >= 0x70, w |= b.slot == 4;
                with_view += v, with_world += w;
            }
        hr_cmp_target t{};
        t.size = sizeof t;
        t.present = fr.frame;
        t.name = rule.name;
        t.step = ws ? (uint32_t)step[writer] : UINT32_MAX;
        t.program = ws ? ws->prog : 0;
        const int att = ws ? ws->att : rule.att;
        std::snprintf(t.att, sizeof t.att, "%c%d", att < 0 ? 'd' : 'c', att < 0 ? 0 : att);
        t.format = (uint32_t)it->format;
        t.width = it->src_w, t.height = it->src_h, t.level = it->level, t.layer = layer;
        t.texels = texels, t.texel_bytes = plane;
        t.hash = XXH64(texels, plane, 0);
        t.ndraws = (uint32_t)draws.size(), t.draws = draws.data();
        logf("direct: compare: p%lld %s: step %d prog %016llx %s image #%u format %d %ux%u level %u layer %u: xxh64 %016llx; %u draws, "
             "%zu bindings (%llu bytes), %zu passes; c3 view %u, c4 %u%s",
             (long long)fr.frame, rule.name, ws ? step[writer] : -1, (unsigned long long)t.program, t.att, it->id, (int)it->format, t.width,
             t.height, t.level, t.layer, (unsigned long long)t.hash, t.ndraws, binds.size(), (unsigned long long)bind_bytes, sources.size(), with_view, with_world,
             rule.slot >= 0 && !ws ? " (no write of it in the frame)" : "");
        if (auto f = sink_target.load()) f(&t);
        handed++;
    }
    // (the requested passes' inputs: each after its pass's steps, its step the pass's last one)
    int inputs = 0;
    for (size_t i = 0, last = SIZE_MAX; i < fr.items.size(); i++) {
        const DumpItem* it = fr.items[i];
        if (it->fence == 1) last = i;
        if (it->fence != 3 || !it->bytes) continue;
        const uint64_t plane = (uint64_t)it->src_w * it->src_h * it->texel;
        for (uint32_t ly = 0; ly < it->layers; ly++) {
            char name[96];
            int k = std::snprintf(name, sizeof name, "in %016llx %s", (unsigned long long)it->prog, it->what.c_str());
            if (it->layers > 1) std::snprintf(name + k, sizeof name - k, " layer %u", ly);
            hr_cmp_target t{};
            t.size = sizeof t;
            t.present = fr.frame;
            t.name = name;
            t.step = last != SIZE_MAX ? (uint32_t)step[last] : UINT32_MAX;
            t.program = it->prog;
            std::memcpy(t.att, "in", 3);
            t.format = (uint32_t)it->format;
            t.width = it->src_w, t.height = it->src_h, t.level = 0, t.layer = ly;
            t.texels = (const uint8_t*)it->map + plane * ly, t.texel_bytes = plane;
            t.hash = XXH64(t.texels, plane, 0);
            logf("direct: compare: p%lld %s: step %d image #%u format %d %ux%u: xxh64 %016llx", (long long)fr.frame, name,
                 last != SIZE_MAX ? step[last] : -1, it->id, (int)it->format, t.width, t.height, (unsigned long long)t.hash);
            if (auto f = sink_target.load()) f(&t);
            inputs++;
        }
    }
    if (auto f = sink_done.load()) f(fr.frame);
    logf("direct: compare: the frame after present %lld: %d of %d targets handed over (%d with no pass in the frame), %d inputs, %d steps%s",
         (long long)fr.frame, handed, kNRules, absent, inputs, n_steps, sink_target.load() ? "" : " (no sink: logged only)");
}

}  // namespace

bool fence_recording() {
    if (first_frame() < 0) return false;
    static const bool wants = [] {   // (hr.compare_inputs: the requests a run starts with)
        const char* v = dbg_value(SET_HR_COMPARE_INPUTS);
        std::vector<uint32_t> progs;
        for (const char* p = v; p && *p;) {
            char* e = nullptr;
            const unsigned long long k = std::strtoull(p, &e, 16);
            if (e == p) break;
            progs.push_back((uint32_t)k);
            p = *e == ',' ? e + 1 : e;
        }
        std::lock_guard lk(want_mu);
        want_progs = progs;
        want_any.store(!progs.empty());
        return true;
    }();
    (void)wants;
    const int64_t p = (int64_t)present_count();
    return is_frame(p) || is_frame(p + 1) || is_frame(p + 2);
}

int fence_slot_group(uint64_t key, uint8_t stage, uint8_t bank, uint16_t offset) {
    if (stage != 1 || bank != 2) return -1;
    for (int r = 0; r < kNRules; r++)
        if (kRules[r].slot == offset && (any_prog(kRules[r]) || prog_in(kRules[r], key))) return group_of(r);
    return -1;
}

void fence_executed(List* l, const List* callee) {
    if (callee->fence_draws.empty() && callee->fence_uses.empty() && callee->fence_inputs.empty()) return;
    l->fence_draws.insert(l->fence_draws.end(), callee->fence_draws.begin(), callee->fence_draws.end());
    l->fence_uses.insert(l->fence_uses.end(), callee->fence_uses.begin(), callee->fence_uses.end());
    l->fence_inputs.insert(l->fence_inputs.end(), callee->fence_inputs.begin(), callee->fence_inputs.end());
}

void fence_pass(List* l, VkCommandBuffer cb) {
    if (!fence_recording()) {
        l->fence_draws.clear(), l->fence_uses.clear(), l->fence_inputs.clear();
        return;
    }
    std::vector<FenceInput> inputs;
    inputs.swap(l->fence_inputs);
    auto draws = std::make_shared<std::vector<FenceDraw>>(std::move(l->fence_draws));
    l->fence_draws.clear();
    std::vector<FenceUse> uses;
    uses.swap(l->fence_uses);
    // (each attachment debug.dump would copy is a step; the ones a program row can select copied)
    auto step = [&](const Target& t, int att) {
        const Image* im = t.im;
        if (!t.view || !im || im->placeholder || im->samples != VK_SAMPLE_COUNT_1_BIT) return;
        if (!(im->aspect & VK_IMAGE_ASPECT_COLOR_BIT) && !(im->aspect & VK_IMAGE_ASPECT_DEPTH_BIT)) return;
        auto* it = new DumpItem;
        it->fence = 1, it->cb = cb, it->format = im->format, it->gpu = im->gpu, it->id = im->id;
        it->src_w = std::max(1u, im->width >> t.level), it->src_h = std::max(1u, im->height >> t.level);
        it->ls = l->serial, it->list_kind = l->info.kind, it->lr = l->info.lr, it->rt = l->pass.set_rt_at, it->prog = l->pass.last_prog;
        it->att = att, it->level = t.level, it->layer = t.layer;
        it->draws = draws;
        for (const Rule& r : kRules)
            if (r.slot < 0 && prog_in(r, it->prog) && r.att == att && (!r.w || r.w == it->src_w)) {
                copy_native(cb, it, im, t.level, t.layer, 1);
                break;
            }
        l->dumps.push_back(it);
    };
    for (int i = 0; i < l->pass.n; i++) step(l->pass.color[i], i);
    step(l->pass.depth, -1);
    // (the images the slot rows' consumers sampled in this rendering: each group's once, all its layers)
    bool done[kNRules]{};
    for (const FenceUse& u : uses) {
        if (u.rule < 0 || u.rule >= kNRules || done[u.rule]) continue;
        const Image* im = pool_image(u.texture);
        if (!im || im->placeholder || im->samples != VK_SAMPLE_COUNT_1_BIT || !im->image) continue;
        const bool depth = !(im->aspect & VK_IMAGE_ASPECT_COLOR_BIT);
        if (any_prog(kRules[u.rule]) && (!depth || im->layers < 2)) continue;   // (the any-program row: a layered depth image only)
        done[u.rule] = true;
        auto* it = new DumpItem;
        it->fence = 2, it->rule = u.rule, it->cb = cb, it->format = im->format, it->gpu = im->gpu, it->id = im->id;
        it->src_w = im->width, it->src_h = im->height;
        it->ls = l->serial, it->list_kind = l->info.kind, it->lr = l->info.lr, it->rt = l->pass.set_rt_at, it->prog = l->pass.last_prog;
        const uint32_t layers = im->type == VK_IMAGE_TYPE_3D ? im->depth : im->layers;
        if (!copy_native(cb, it, im, 0, 0, layers)) logf("direct: compare: %s's image #%u not copied (format %d)", kRules[u.rule].name, im->id, (int)im->format);
        l->dumps.push_back(it);
    }
    // (a requested pass: the images its draws sampled, prepared assets left out (hr has them from the RomFS))
    if (!inputs.empty() && input_wanted(l->pass.last_prog))
        for (const FenceInput& u : inputs) {
            const Image* im = pool_image(u.texture);
            if (!im || im->placeholder || im->asset || im->samples != VK_SAMPLE_COUNT_1_BIT || !im->image) continue;
            auto* it = new DumpItem;
            it->fence = 3, it->cb = cb, it->format = im->format, it->gpu = im->gpu, it->id = im->id;
            it->src_w = im->width, it->src_h = im->height;
            it->ls = l->serial, it->list_kind = l->info.kind, it->lr = l->info.lr, it->rt = l->pass.set_rt_at, it->prog = l->pass.last_prog;
            char w[48];
            std::snprintf(w, sizeof w, "s%u c%u+%#x", u.stage, u.bank, u.offset);
            it->what = w;
            const uint32_t layers = im->type == VK_IMAGE_TYPE_3D ? im->depth : im->layers;
            if (!copy_native(cb, it, im, 0, 0, layers)) logf("direct: compare: input %s of %016llx: image #%u not copied (format %d)", w,
                                                             (unsigned long long)l->pass.last_prog, im->id, (int)im->format);
            l->dumps.push_back(it);
        }
}

bool fence_inputs_wanted() { return want_any.load(std::memory_order_relaxed) && fence_recording(); }

bool fence_claim(const std::vector<DumpItem*>& items, uint64_t frame) {
    if (!is_frame((int64_t)frame)) return false;
    std::lock_guard lk(mu);
    if (frames.empty() || frames.back().frame != (int64_t)frame) frames.push_back(Frame{(int64_t)frame, 0, {}});
    Frame& f = frames.back();
    for (DumpItem* it : items)
        if (it->fence && !it->claimed) {
            it->claimed = true, f.items.push_back(it);
            // (the draws' uniform blocks in guest memory, read now: the list's submission, after which the GPU reads them)
            if (it->draws)
                for (FenceDraw& d : *it->draws)
                    for (FenceBinding& b : d.bindings)
                        if (b.deferred) {
                            b.deferred = false;
                            if (!host->nvn_read(b.address, b.bytes.data(), b.bytes.size())) b.bytes.clear();
                        }
        }
    last_claim = (int64_t)frame;
    return true;
}

void fence_sent(uint64_t value) {
    std::lock_guard lk(mu);
    for (Frame& f : frames)
        if (f.frame == last_claim) f.value = std::max(f.value, value);
}

void fence_present(uint64_t present) {
    for (;;) {
        Frame fr;
        {
            std::lock_guard lk(mu);
            if (frames.empty() || (int64_t)present < frames.front().frame + 3) return;   // (its submissions sent by then)
            fr = std::move(frames.front());
            frames.pop_front();
        }
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = sync_wait_value(fr.value, UINT64_MAX);   // (as the dump's: its copies are freed after it)
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        uint64_t bytes = 0;
        for (const DumpItem* it : fr.items) bytes += it->bytes;
        logf("direct: compare: the frame after present %lld: %zu items, %llu bytes copied; the GPU %s after %.1f ms", (long long)fr.frame,
             fr.items.size(), (unsigned long long)bytes, ok ? "done" : "not done", ms);
        if (ok) deliver(fr);
        for (DumpItem* it : fr.items) {   // (the struct stays: its list may still name it, as the dump's)
            if (it->buffer) mem_buffer_free(it->buffer, it->buffer_mem), it->buffer = VK_NULL_HANDLE, it->map = nullptr, it->bytes = 0;
            it->draws.reset();
        }
    }
}

}  // namespace hsd

/// hr's host gives its comparator's entries (hrhost/hr_host.h hr_host_cmp_game_target / hr_host_cmp_game_done); null: none
extern "C" MKWVK_EXPORT void gpu_compare_sink(void (*target)(const hr_cmp_target*), void (*done)(int64_t)) {
    hsd::sink_target.store(target), hsd::sink_done.store(done);
}

/// hr asks for the inputs of the passes whose last program's top 32 bits are progs[0..n) (vk_fence.h "Inputs"), from the
/// next comparison frame on; n 0: none. Any thread
extern "C" MKWVK_EXPORT void gpu_compare_inputs(const uint32_t* progs, uint32_t n) {
    std::lock_guard lk(hsd::want_mu);
    hsd::want_progs.assign(progs, progs + n);
    hsd::want_any.store(n != 0);
}
