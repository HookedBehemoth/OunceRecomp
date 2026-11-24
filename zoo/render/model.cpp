// A model on the GPU (model.h).
#include "model.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "select.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"

namespace hr {

namespace {
namespace sp = Shader::Backend::SPIRV;
using clk = std::chrono::steady_clock;
double ms_since(clk::time_point t) { return std::chrono::duration<double, std::milli>(clk::now() - t).count(); }

/// A BFRES vertex attribute format as the vertex stage fetches it: the UINT format of its layout and the conversion code
/// (renderer/vk_draw.cpp vertex_fetch, from the BFRES's (type, variant) instead of NVN's format)
bool fetch_of(uint8_t type, uint8_t variant, VkFormat& f, uint8_t& code) {
    static const VkFormat uints[3][4] = {
        {VK_FORMAT_R8_UINT, VK_FORMAT_R8G8_UINT, VK_FORMAT_R8G8B8_UINT, VK_FORMAT_R8G8B8A8_UINT},
        {VK_FORMAT_R16_UINT, VK_FORMAT_R16G16_UINT, VK_FORMAT_R16G16B16_UINT, VK_FORMAT_R16G16B16A16_UINT},
        {VK_FORMAT_R32_UINT, VK_FORMAT_R32G32_UINT, VK_FORMAT_R32G32B32_UINT, VK_FORMAT_R32G32B32A32_UINT}};
    uint32_t width, n;
    switch (type) {   // (the channel layouts, bfres.py ATTR_TYPE)
    case 0x02: width = 0, n = 1; break;
    case 0x09: width = 0, n = 2; break;
    case 0x0b: width = 0, n = 4; break;
    case 0x0a: width = 1, n = 1; break;
    case 0x12: width = 1, n = 2; break;
    case 0x15: width = 1, n = 4; break;
    case 0x14: case 0x16: width = 2, n = 1; break;
    case 0x17: width = 2, n = 2; break;
    case 0x18: width = 2, n = 3; break;
    case 0x19: width = 2, n = 4; break;
    case 0x0e: width = 3, n = 4; break;
    default: return false;
    }
    uint32_t kind;
    switch (variant) {   // (bfres.py ATTR_VAR)
    case 0: case 1: kind = sp::VERTEX_CONVERT_UNORM; break;
    case 2: kind = sp::VERTEX_CONVERT_SNORM; break;
    case 3: kind = sp::VERTEX_CONVERT_UINT; break;
    case 4: kind = sp::VERTEX_CONVERT_SINT; break;
    case 5:
        if (width == 1) kind = sp::VERTEX_CONVERT_HALF;
        else if (width == 2) kind = sp::VERTEX_CONVERT_RAW;
        else return false;
        break;
    case 8: kind = sp::VERTEX_CONVERT_USCALED; break;
    case 0xa: kind = sp::VERTEX_CONVERT_SSCALED; break;
    default: return false;
    }
    f = width == 3 ? VK_FORMAT_A2B10G10R10_UINT_PACK32 : uints[width][n - 1];
    code = (uint8_t)(kind | width << 4 | (n - 1) << 6);
    return true;
}

/// The bytes a shader param's data has (bfres.py PARAM_TYPE)
uint32_t param_bytes(uint16_t type) {
    static const uint8_t kBytes[32] = {4, 8, 12, 16, 4, 8, 12, 16, 4, 8, 12, 16, 4, 8, 12, 16,
                                       0, 16, 24, 32, 0, 24, 36, 48, 0, 32, 48, 64, 20, 36, 24, 28};
    return type < 32 ? kBytes[type] : 0;
}

/// A 2D texture SRT as the two rows of a 2x4 matrix (G3d's Maya convention; mode 0. ASSUMED: the formula is
/// NintendoWare's as other tools have it, not read in the game; the other modes are taken as Maya too)
void srt_rows(float sx, float sy, float rot, float tx, float ty, float out[8]) {
    const float s = std::sin(rot), c = std::cos(rot);
    const float sin_part = 0.5f * s - 0.5f, cos_part = -0.5f * c;
    out[0] = sx * c, out[1] = sx * s, out[2] = sx * (cos_part - sin_part - tx), out[3] = 0;
    out[4] = -sy * s, out[5] = sy * c, out[6] = sy * (sin_part + cos_part + ty) + 1.0f, out[7] = 0;
}

/// The material block: the archive's default data with the material's params over it, by member name
std::vector<uint8_t> material_block(const UniformBlock& blk, const Material& mat) {
    std::vector<uint8_t> out(blk.size, 0);
    if (blk.defaults) std::memcpy(out.data(), blk.defaults, blk.size);
    if (!mat.param_data || !mat.assign) return out;
    for (const ShaderParam& p : mat.assign->params) {
        const BlockMember* m = nullptr;
        for (const BlockMember& bm : blk.members)
            if (bm.name == p.name && bm.offset >= 0) m = &bm;
        if (!m) continue;
        // (the member's room: up to the next member or the block's end)
        uint32_t room = blk.size - m->offset;
        for (const BlockMember& bm : blk.members)
            if (bm.offset > m->offset) room = std::min<uint32_t>(room, bm.offset - m->offset);
        const uint8_t* src = mat.param_data + p.offset;
        if (p.offset + param_bytes(p.type) > mat.assign->param_size) continue;
        if (p.type == 28 || p.type == 30 || p.type == 31) {   // (srt2d: sx sy rot tx ty; texsrt(ex): mode, then the same)
            float v[5];
            std::memcpy(v, src + (p.type == 28 ? 0 : 4), sizeof v);
            float rows[8];
            srt_rows(v[0], v[1], v[2], v[3], v[4], rows);
            std::memcpy(out.data() + m->offset, rows, std::min<uint32_t>(room, sizeof rows));
        } else if (p.type == 29) {
            continue;   // (srt3d: PLACEHOLDER, the default data stays)
        } else {
            std::memcpy(out.data() + m->offset, src, std::min(room, param_bytes(p.type)));
        }
    }
    return out;
}

VkCompareOp compare_of(const std::string& s) {
    static const char* const n[] = {"never", "less", "equal", "lequal", "greater", "nequal", "gequal", "always"};
    for (int i = 0; i < 8; i++)
        if (s == n[i]) return (VkCompareOp)i;   // (the same order as VkCompareOp)
    return VK_COMPARE_OP_LESS_OR_EQUAL;
}
}  // namespace

int GpuModel::texture(Assets& assets, const std::string& tname, LoadStats& st) {
    for (const Tex& t : textures_)
        if (t.name == tname) return t.id;
    Tex t;
    t.name = tname;
    uint32_t rec;
    TexDesc d;
    std::vector<uint8_t> raw;
    if (!assets.store.find(tname, rec) || !assets.store.desc(rec, d) || !assets.store.read(rec, raw)) {
        st.textures_missing++;
        st.notes.push_back("texture " + tname + ": not in the prepared store");
        textures_.push_back(t);
        return -1;
    }
    const bool cube = d.view == VK_IMAGE_VIEW_TYPE_CUBE || d.view == VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.flags = cube && d.layers % 6 == 0 ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
    ci.imageType = VK_IMAGE_TYPE_2D, ci.format = d.format;
    ci.extent = {d.width, d.height, 1}, ci.mipLevels = d.mips, ci.arrayLayers = d.layers;
    ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    Buffer staging;
    if (!dev_->make_image(ci, t.image) || !dev_->make_buffer(raw.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, staging)) {
        st.notes.push_back("texture " + tname + ": no image");
        dev_->free_image(t.image);
        textures_.push_back(t);
        return -1;
    }
    std::memcpy(staging.map, raw.data(), raw.size());
    dev_->run([&](VkCommandBuffer cb) {
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, b.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = t.image.image, b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.imageMemoryBarrierCount = 1, di.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cb, &di);
        std::vector<VkBufferImageCopy> c;
        for (uint32_t m = 0; m < d.mips; m++) {
            VkBufferImageCopy x{};
            x.bufferOffset = d.mips_at[m].offset;
            x.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, m, 0, d.layers};
            x.imageExtent = {std::max(1u, d.width >> m), std::max(1u, d.height >> m), 1};
            c.push_back(x);
        }
        vkCmdCopyBufferToImage(cb, staging.buffer, t.image.image, VK_IMAGE_LAYOUT_GENERAL, (uint32_t)c.size(), c.data());
        b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        b.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
        b.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        b.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
        vkCmdPipelineBarrier2(cb, &di);
    });
    dev_->free_buffer(staging);
    t.id = pool_->add_image(t.image.image, d.format, d.layers, d.mips, d.swizzle, ci.flags != 0);
    st.textures++;
    textures_.push_back(t);
    return t.id;
}

bool GpuModel::load(Device& dev, Pool& pool, Assets& assets, const std::string& rel, int slot, LoadStats& st, std::string& error) {
    dev_ = &dev, pool_ = &pool;
    auto t0 = clk::now();
    if (!assets.bfres(rel, res_, error)) return false;
    if (res_.models.size() != 1) return error = rel + ": " + std::to_string(res_.models.size()) + " models, not one", false;
    const ModelRes& m = res_.models[0];
    name = m.name;
    st.parse_ms += ms_since(t0);

    t0 = clk::now();
    if (!dev.make_buffer(res_.bytes().size(), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT, true, data))
        return error = "no model buffer", false;
    std::memcpy(data.map, res_.bytes().data(), res_.bytes().size());
    st.upload_ms += ms_since(t0);

    const uint8_t color_types[8] = {};   // (every target float)
    for (uint32_t si = 0; si < m.shapes.size(); si++) {
        const Shape& sh = m.shapes[si];
        st.shapes++;
        const Material& mat = m.materials.at(sh.material);
        const auto skip = [&](const std::string& why) { st.notes.push_back("shape " + sh.name + ": " + why); };
        if (sh.encoded || sh.meshes.empty()) { skip("meshlet geometry (not decoded)"); continue; }
        if (sh.skin_count) { skip("skinned"); continue; }
        if (!mat.assign) { skip("no shader assign"); continue; }
        const Mesh& mesh = sh.meshes[0];
        if (mesh.primitive != 3 || mesh.index_format > 2 || mesh.index_format == 0) { skip("not u16/u32 triangles"); continue; }
        t0 = clk::now();
        const Bfsha* arc = assets.archive(mat.assign->archive, error);
        st.archive_ms += ms_since(t0);
        if (!arc) return false;
        Selection sel;
        if (!select_program(*arc, mat, sh.skin_count, slot, sel)) { skip("no program for the slot"); continue; }
        Draw d;
        d.shape = si, d.model = sel.model, d.program = sel.programs[0];
        d.info = sel.model->program(d.program);
        if (sel.model->columns != std::vector<int>{0, 1}) { skip("not a vertex + fragment shading model"); continue; }

        // (the program, translated once a model)
        for (auto& [k, p] : program_keys_)
            if (k.first == d.model && k.second == d.program) d.prog = p;
        if (!d.prog) {
            t0 = clk::now();
            const std::vector<StageBinary> stages = d.model->stages(d.program);
            auto p = std::make_unique<Program>();
            std::string why;
            if (stages.size() != 2 || !translate_program(dev, pool, stages[0], stages[1], color_types, *p, why)) {
                st.translate_ms += ms_since(t0);
                skip("program " + std::to_string(d.program) + " not translated: " + (why.empty() ? "not two stages" : why));
                continue;
            }
            st.translate_ms += ms_since(t0);
            if (!p->skip.empty()) {
                skip("program " + std::to_string(d.program) + ": " + p->skip);
                destroy_program(dev, *p);
                continue;
            }
            d.prog = p.get();
            program_keys_.push_back({{d.model, d.program}, p.get()});
            programs_.push_back(std::move(p));
            st.programs++;
        }

        // (vertex fetch: per shader attribute, its location, the vertex attribute the material assigns to it)
        const VertexBuffer& vb = m.vertex_buffers.at(sh.vertex_buffer);
        for (const auto& [aname, loc] : d.model->attributes) {
            if (loc >= 16) continue;
            auto it = mat.attrib_assign.find(aname);
            if (it == mat.attrib_assign.end()) continue;
            for (const VertexAttr& va : vb.attrs) {
                if (va.name != it->second || va.buffer >= vb.bufs.size()) continue;
                VertexFetch& f = d.fetch[loc];
                if (!fetch_of(va.type, va.variant, f.format, f.code)) {
                    skip("attribute " + va.name + ": format not taken");
                    break;
                }
                f.present = true, f.binding = va.buffer, f.offset = va.offset;
                f.stride = vb.bufs[va.buffer].stride, f.data_off = vb.bufs[va.buffer].data_off;
            }
        }
        d.index_off = mesh.index_off, d.index_count = mesh.index_count, d.first_vertex = mesh.first_vertex;
        d.index_type = mesh.index_format == 1 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32;

        // (the material block, by the shading model's reflection)
        if (const int bi = d.model->block_index("gsys_material"); bi >= 0) d.material = material_block(d.model->blocks[bi], mat);

        // (textures: a material sampler's through the material's assign; a system one's from the scene)
        t0 = clk::now();
        d.sampler_image.assign(d.model->samplers.size(), -1);
        d.sampler_neutral.assign(d.model->samplers.size(), -1);
        for (size_t s = 0; s < d.model->samplers.size(); s++) {
            bool used = false;
            for (int32_t l : d.info.samplers[s]) used |= l >= 0;
            if (!used) continue;
            const std::string& sname = d.model->samplers[s];
            auto it = mat.sampler_assign.find(sname);
            if (it == mat.sampler_assign.end()) {
                d.sampler_neutral[s] = 0;   // (a system sampler: SceneInputs::system_texture at the draw)
                continue;
            }
            int idx = -1;
            for (size_t k = 0; k < mat.samplers.size(); k++)
                if (mat.samplers[k] == it->second) idx = (int)k;
            if (idx < 0 || (size_t)idx >= mat.textures.size()) {
                skip("sampler " + sname + ": no texture");
                continue;
            }
            d.sampler_image[s] = texture(assets, mat.textures[idx], st);
        }
        st.textures_ms += ms_since(t0);

        // (fixed-function state from the render infos, as model_render_state_from_render_info parses them)
        const std::string face = mat.info_string("gsys_render_state_display_face");
        d.cull = face == "both" ? VK_CULL_MODE_NONE : face == "back" ? VK_CULL_MODE_FRONT_BIT : face == "none" ? VK_CULL_MODE_FRONT_AND_BACK
                                                                                                          : VK_CULL_MODE_BACK_BIT;
        d.depth_test = mat.info_string("gsys_depth_test_enable") != "false";
        d.depth_write = mat.info_string("gsys_depth_test_write") != "false";
        d.depth_op = compare_of(mat.info_string("gsys_depth_test_func"));
        char line[160];
        std::snprintf(line, sizeof line, "shape %s: %s program %u, stages %016llx / %016llx", sh.name.c_str(), d.model->name.c_str(), d.program,
                      (unsigned long long)d.prog->vs.key, (unsigned long long)d.prog->fs.key);
        st.notes.push_back(line);
        draws.push_back(std::move(d));
        st.draws++;
    }
    return true;
}

void GpuModel::unload() {
    if (!dev_) return;
    vkDeviceWaitIdle(dev_->device);
    for (Tex& t : textures_) {
        pool_->remove_image(t.id);
        dev_->free_image(t.image);
    }
    textures_.clear();
    for (auto& p : programs_) destroy_program(*dev_, *p);
    programs_.clear(), program_keys_.clear(), draws.clear();
    dev_->free_buffer(data);
    res_ = Bfres();
    dev_ = nullptr;
}

}  // namespace hr
