// Substitution inputs from a capture (captured.h).
#include "captured.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

#include <vulkan/utility/vk_format_utils.h>

namespace zoo {
namespace {

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) out.push_back(cur), cur.clear();
        else cur += c;
    }
    out.push_back(cur);
    return out;
}

bool read_file(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}

/// The renderer's sampler description (pool_sampler_describe: NVN enums) as a Vulkan sampler
VkSamplerCreateInfo sampler_of(const std::string& s, const hr::Device& dev) {
    unsigned id = 0, minf = 5, magf = 1, ws = 1, wt = 1, wr = 1, cm = 0, cf = 0, red = 0;
    float lo = 0, hi = 15, bias = 0, aniso = 1, b[4] = {};
    std::sscanf(s.c_str(), "sampler %u: min %u mag %u wrap %u/%u/%u cmp %u/%u red %u lod %f..%f bias %f aniso %f border %f,%f,%f,%f", &id, &minf,
                &magf, &ws, &wt, &wr, &cm, &cf, &red, &lo, &hi, &bias, &aniso, &b[0], &b[1], &b[2], &b[3]);
    auto wrap = [](unsigned w) {
        switch (w) {
        case 1: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
        case 5: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        case 6: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
        default: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;   // (0 CLAMP, 7 CLAMP_TO_EDGE; the mirror-clamp modes are not seen)
        }
    };
    VkSamplerCreateInfo ci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    ci.magFilter = magf == 0 ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    ci.minFilter = minf == 0 || minf == 2 || minf == 4 ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    ci.mipmapMode = minf >= 4 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    ci.addressModeU = wrap(ws), ci.addressModeV = wrap(wt), ci.addressModeW = wrap(wr);
    ci.minLod = lo, ci.maxLod = minf <= 1 ? std::min(hi, lo + 0.25f) : hi;   // (NVN's non-mipmapped filters: the base level)
    ci.mipLodBias = bias;
    ci.anisotropyEnable = aniso > 1 && dev.features.samplerAnisotropy;
    ci.maxAnisotropy = ci.anisotropyEnable ? std::min(aniso, dev.props.limits.maxSamplerAnisotropy) : 1.0f;
    ci.borderColor = b[3] == 0 ? VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK
                     : b[0] == 1 ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE : VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
    return ci;
}

}  // namespace

bool CapturedTextures::load(hr::Device& dev, hr::Pool& pool, hr::Assets& assets, const std::string& dir,
                            std::map<std::string, uint32_t>& handles, std::vector<std::string>& notes, std::string& error) {
    dev_ = &dev, pool_ = &pool;
    std::ifstream f(dir + "/systex.tsv");
    if (!f) return error = dir + "/systex.tsv: not readable (work/handover/tools/systex_map.py writes it)", false;
    std::string line;
    std::getline(f, line);
    while (std::getline(f, line)) {
        const std::vector<std::string> c = split(line, '\t');
        if (c.size() < 6 || handles.count(c[0])) continue;   // (a sampler's first row: the most common)
        const std::string& name = c[0];
        const std::string& file = c[3];
        int id = -1;
        if (auto it = by_file_.find(file); it != by_file_.end()) id = it->second;
        else {
            Tex t;
            VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
            ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            std::vector<uint8_t> raw;
            std::vector<VkBufferImageCopy> regions;
            VkComponentMapping swizzle{};
            bool cube = false, depth = false;
            if (file.rfind("asset:", 0) == 0) {   // (a prepared texture: as GpuModel::load_texture reads it)
                uint32_t rec;
                hr::TexDesc d;
                if (!assets.store.find(file.substr(6), rec) || !assets.store.desc(rec, d) || !assets.store.read(rec, raw)) {
                    notes.push_back(name + ": " + file + " not in the prepared store: neutral");
                    continue;
                }
                cube = (d.view == VK_IMAGE_VIEW_TYPE_CUBE || d.view == VK_IMAGE_VIEW_TYPE_CUBE_ARRAY) && d.layers % 6 == 0;
                ci.imageType = VK_IMAGE_TYPE_2D, ci.format = d.format, ci.extent = {d.width, d.height, 1};
                ci.mipLevels = d.mips, ci.arrayLayers = d.layers, swizzle = d.swizzle;
                const VkExtent3D blk = vkuFormatTexelBlockExtent(d.format);
                for (uint32_t m = 0; m < d.mips && m < d.mips_at.size(); m++) {
                    const uint64_t w = std::max(1u, d.width >> m), h = std::max(1u, d.height >> m);
                    const uint64_t bytes = (w + blk.width - 1) / blk.width * ((h + blk.height - 1) / blk.height) * vkuFormatTexelBlockSize(d.format) * d.layers;
                    if (d.mips_at[m].offset > raw.size() || bytes > raw.size() - d.mips_at[m].offset) {
                        error = name + ": " + file + ": mips larger than the data";
                        return false;
                    }
                    VkBufferImageCopy x{};
                    x.bufferOffset = d.mips_at[m].offset;
                    x.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, m, 0, d.layers};
                    x.imageExtent = {(uint32_t)w, (uint32_t)h, 1};
                    regions.push_back(x);
                }
            } else {   // (a texdump file: vk_dump.cpp's header, then the levels)
                if (!read_file(dir + "/" + file, raw) || raw.size() < 80 || std::memcmp(raw.data(), "HSTEX1", 6) != 0)
                    return error = dir + "/" + file + ": not a texdump file", false;
                uint32_t w[14];
                std::memcpy(w, raw.data() + 8, sizeof w);
                const VkFormat format = (VkFormat)w[0];
                const uint32_t type = w[2], width = w[3], height = w[4], dep = w[5], levels = w[6], layers = w[7], aspect = w[11];
                if (raw.size() < 80 + 16ull * levels) return error = file + ": short", false;
                depth = aspect == 2;
                const bool d3 = type == VK_IMAGE_TYPE_3D;
                cube = !d3 && layers % 6 == 0 && c[4].find(" target 8") != std::string::npos;
                ci.imageType = d3 ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D, ci.format = format;
                ci.extent = {width, height, d3 ? dep : 1u}, ci.mipLevels = levels, ci.arrayLayers = d3 ? 1 : layers;
                const VkExtent3D blk = depth ? VkExtent3D{1, 1, 1} : vkuFormatTexelBlockExtent(format);
                const uint32_t bpb = depth ? (format == VK_FORMAT_D16_UNORM ? 2 : 4) : vkuFormatTexelBlockSize(format);
                for (uint32_t m = 0; m < levels; m++) {
                    uint64_t off, size;
                    std::memcpy(&off, raw.data() + 80 + 16 * m, 8), std::memcpy(&size, raw.data() + 88 + 16 * m, 8);
                    const uint64_t lw = std::max(1u, width >> m), lh = std::max(1u, height >> m), ld = d3 ? std::max(1u, dep >> m) : 1u;
                    const uint64_t want = (lw + blk.width - 1) / blk.width * ((lh + blk.height - 1) / blk.height) * ld * (d3 ? 1 : layers) * bpb;
                    if (want != size || off > raw.size() || size > raw.size() - off)   // (a copy past the data is an unchecked device read)
                        return error = file + ": level " + std::to_string(m) + " does not match its format", false;
                    VkBufferImageCopy x{};
                    x.bufferOffset = off;
                    x.imageSubresource = {depth ? (VkImageAspectFlags)VK_IMAGE_ASPECT_DEPTH_BIT : (VkImageAspectFlags)VK_IMAGE_ASPECT_COLOR_BIT, m, 0,
                                          d3 ? 1u : layers};
                    x.imageExtent = {(uint32_t)lw, (uint32_t)lh, (uint32_t)ld};
                    regions.push_back(x);
                }
            }
            if (cube) ci.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
            hr::Buffer staging;
            if (!dev.make_image(ci, t.image) || !dev.make_buffer(raw.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, staging)) {
                dev.free_image(t.image);
                return error = name + ": no image", false;
            }
            const bool d3 = ci.imageType == VK_IMAGE_TYPE_3D;
            if (d3) {   // (the id's 2D views need a 2D image: a 1x1 one of the same format, cleared)
                VkImageCreateInfo fi = ci;
                fi.imageType = VK_IMAGE_TYPE_2D, fi.extent = {1, 1, 1}, fi.mipLevels = 1, fi.arrayLayers = 1, fi.flags = 0;
                if (!dev.make_image(fi, t.flat)) return dev.free_image(t.image), dev.free_buffer(staging), error = name + ": no image", false;
            }
            std::memcpy(staging.map, raw.data(), raw.size());
            const VkImageAspectFlags aspect = depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
            dev.run([&](VkCommandBuffer cb) {
                VkImageMemoryBarrier2 b[2]{};
                for (int i = 0; i < 2; i++) {
                    b[i] = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
                    b[i].dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, b[i].dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
                    b[i].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, b[i].newLayout = VK_IMAGE_LAYOUT_GENERAL;
                    b[i].srcQueueFamilyIndex = b[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                    b[i].subresourceRange = {aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
                }
                b[0].image = t.image.image, b[1].image = t.flat.image;
                VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
                di.imageMemoryBarrierCount = d3 ? 2 : 1, di.pImageMemoryBarriers = b;
                vkCmdPipelineBarrier2(cb, &di);
                vkCmdCopyBufferToImage(cb, staging.buffer, t.image.image, VK_IMAGE_LAYOUT_GENERAL, (uint32_t)regions.size(), regions.data());
                if (d3) {
                    const VkClearColorValue zero{};
                    const VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                    vkCmdClearColorImage(cb, t.flat.image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &r);
                }
                for (int i = 0; i < 2; i++) {
                    b[i].srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, b[i].srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
                    b[i].dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
                    b[i].dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
                    b[i].oldLayout = VK_IMAGE_LAYOUT_GENERAL;
                }
                vkCmdPipelineBarrier2(cb, &di);
            });
            dev.free_buffer(staging);
            t.id = d3 ? pool.add_image(t.flat.image, ci.format, 1, 1, swizzle, false, t.image.image, ci.format)
                      : pool.add_image(t.image.image, ci.format, ci.arrayLayers, ci.mipLevels, swizzle, cube);
            if (t.id < 0) return dev.free_image(t.image), dev.free_image(t.flat), error = name + ": the pool is full", false;
            id = t.id;
            tex_.push_back(t);
            by_file_[file] = id;
            notes.push_back(name + ": " + file + " " + std::to_string(ci.extent.width) + "x" + std::to_string(ci.extent.height) + "x" +
                            std::to_string(d3 ? ci.extent.depth : ci.arrayLayers) + " L" + std::to_string(ci.mipLevels) + " vk" +
                            std::to_string((int)ci.format) + (cube ? " cube" : "") + "; " + c[5]);
        }
        const int s = pool.add_sampler(sampler_of(c[5], dev));
        handles[name] = hr::Pool::handle(id, (uint32_t)std::max(0, s));
    }
    return true;
}

void CapturedTextures::unload() {
    if (!dev_) return;
    vkDeviceWaitIdle(dev_->device);
    for (Tex& t : tex_) pool_->remove_image(t.id), dev_->free_image(t.image), dev_->free_image(t.flat);
    tex_.clear(), by_file_.clear();
    dev_ = nullptr;
}

bool load_capture_sky_lut(const std::string& run_dir, std::vector<float>& rgba, int& width, int& height, int& image, std::string& error) {
    std::ifstream log(run_dir + "/log.txt");
    if (!log) return error = run_dir + "/log.txt: not readable", false;
    image = -1;
    std::string line;
    while (image < 0 && std::getline(log, line)) {
        if (line.find("drawlog dispatch") == std::string::npos || line.find("prog 499dbfd0721d2858") == std::string::npos) continue;
        const size_t at = line.find("image #");
        if (at != std::string::npos) image = std::atoi(line.c_str() + at + 7);
    }
    if (image < 0) return error = run_dir + "/log.txt: no sky_analyze dispatch (499dbfd0721d2858) with an image", false;
    const std::string path = run_dir + "/texdump/img" + std::to_string(image) + ".bin";
    std::vector<uint8_t> raw;
    if (!read_file(path, raw) || raw.size() < 96 || std::memcmp(raw.data(), "HSTEX1", 6) != 0) return error = path + ": not a texdump file", false;
    uint32_t w[14];
    std::memcpy(w, raw.data() + 8, sizeof w);
    uint64_t off, size;
    std::memcpy(&off, raw.data() + 80, 8), std::memcpy(&size, raw.data() + 88, 8);
    if (w[0] != VK_FORMAT_R16G16B16A16_SFLOAT) return error = path + ": not RGBA16F", false;
    width = (int)w[3], height = (int)w[4];
    const uint64_t n = (uint64_t)width * height * 4;
    if (size < n * 2 || off > raw.size() || n * 2 > raw.size() - off) return error = path + ": level 0 short", false;
    rgba.resize(n);
    for (uint64_t i = 0; i < n; i++) {   // (binary16 -> float)
        uint16_t h;
        std::memcpy(&h, raw.data() + off + 2 * i, 2);
        const int e = (h >> 10) & 31, m = h & 1023;
        const float v = e == 0 ? std::ldexp((float)m, -24) : e == 31 ? (m ? NAN : INFINITY) : std::ldexp((float)(m | 1024), e - 25);
        rgba[i] = h & 0x8000 ? -v : v;
    }
    return true;
}

bool load_captured_draws(const std::string& path, std::map<std::pair<uint32_t, std::string>, hr::BlankScene::CapturedDraw>& out,
                         std::string& error) {
    std::ifstream f(path);
    if (!f) return error = path + ": not readable (work/handover/tools/captured_blocks.py writes it)", false;
    auto hex = [](const std::string& s) {
        std::vector<uint8_t> v(s.size() / 2);
        for (size_t i = 0; i < v.size(); i++) v[i] = (uint8_t)std::stoi(s.substr(2 * i, 2), nullptr, 16);
        return v;
    };
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream ss(line);
        uint32_t inst;
        std::string label, c4, c5;
        if (!(ss >> inst >> label >> c4 >> c5)) continue;
        out[{inst, label}] = {c4 == "-" ? std::vector<uint8_t>() : hex(c4), c5 == "-" ? std::vector<uint8_t>() : hex(c5)};
    }
    return true;
}

bool load_captured_foliage(const std::string& run_dir, std::vector<uint8_t>& ctx, std::vector<uint8_t>& u2, std::vector<uint8_t>& u3,
                           std::vector<uint8_t>& moss_params, std::vector<std::string>& notes, std::string& error) {
    std::ifstream tsv(run_dir + "/blockdump.tsv");
    std::ifstream bin(run_dir + "/blockdump.bin", std::ios::binary);
    if (!tsv || !bin) return error = run_dir + ": no blockdump.tsv / .bin", false;
    // (columns: present, list_kind, lr, pass, what, prog, stage, type, slot, addr, size, bin_off, bin_len)
    std::vector<std::vector<std::string>> rows;
    std::string line;
    std::getline(tsv, line);
    while (std::getline(tsv, line)) {
        std::vector<std::string> c;
        std::stringstream ss(line);
        std::string f;
        while (std::getline(ss, f, '\t')) c.push_back(f);
        if (c.size() >= 13) rows.push_back(std::move(c));
    }
    auto bytes = [&](const std::vector<std::string>& r, std::vector<uint8_t>& out) {
        const uint64_t off = std::strtoull(r[11].c_str(), nullptr, 10), n = std::strtoull(r[12].c_str(), nullptr, 10);
        out.assign(n, 0);
        bin.clear();
        bin.seekg((std::streamoff)off);
        bin.read((char*)out.data(), (std::streamsize)n);
        if (!bin) out.clear();
        notes.push_back("STOPGAP captured: prog " + r[5] + " stage " + r[6] + " " + r[7] + r[8] + " at " + r[9] + " (" + r[10] + " bytes)" +
                        (out.empty() ? ": not read" : ""));
    };
    std::string prog, lr, list;
    for (const auto& r : rows)
        if (r[4] == "dispatch" && r[7] == "u" && r[8] == "1" && r[10] == "0x180") {
            prog = r[5], lr = r[2], list = r[3];
            break;
        }
    if (prog.empty()) notes.push_back("capture: no foliage draw-list dispatch (a 0x180-byte u1)");
    else
        for (const auto& r : rows) {
            if (r[4] != "dispatch" || r[5] != prog || r[2] != lr || r[3] != list || r[7] != "u") continue;
            if (r[8] == "0" && ctx.empty()) bytes(r, ctx);
            else if (r[8] == "2" && u2.empty()) bytes(r, u2);
            else if (r[8] == "3" && u3.empty()) bytes(r, u3);
        }
    for (const auto& r : rows)
        if (r[4].find("task+mesh") != std::string::npos && r[6] == "7" && r[7] == "u" && r[8] == "6" && r[10] == "0x4800") {
            bytes(r, moss_params);
            break;
        }
    return true;
}

}  // namespace zoo
