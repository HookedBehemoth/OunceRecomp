// Foliage (foliage.h).
#include "foliage.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "layouts.h"
#include "select.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"

namespace hr {

namespace {
constexpr uint64_t kGranule = 64 * 1024;   // (the window table's: a mapped buffer is padded to it, nothing past its end is read)
uint64_t granules(uint64_t n) { return (n + kGranule - 1) / kGranule * kGranule; }
void put64(std::vector<uint8_t>& b, uint32_t off, uint64_t v) { std::memcpy(b.data() + off, &v, 8); }
const char* const kTypeName[Foliage::kTypes] = {"banc LowTree", "banc Ornament", "LowTree", "Ornament", "Undergrowth4", "Undergrowth8",
                                                "Moss", "Turf", "Stone"};
}  // namespace

bool Foliage::load(Device& dev, Pool& pool, ProgramCache& programs, Assets& assets, const std::string& banc_main, const FoliageOptions& o,
                   std::vector<std::string>& notes, std::string& error) {
    unload();
    dev_ = &dev, pool_ = &pool;
    const size_t slash = banc_main.find('/');
    if (slash == std::string::npos) return error = "foliage: the banc " + banc_main + " has no folder", false;
    const std::string folder = banc_main.substr(0, slash), banc = banc_main.substr(slash + 1);
    // (the draw list: foliage_draw_list_unified variation 0 = VFC_TYPE 0, no grass cut, no projection-shadow update, no
    // gather query; foliage.md 7)
    {
        const Sharcb* a = assets.sharcb("Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "FoliageShader.sharcb", error);
        if (!a) return false;
        const Sharcb::ProgramEntry* pe = a->program("foliage_draw_list_unified");
        StageBinary sb;
        if (!pe || !a->stage(*pe, 0, 3, sb)) return error = "FoliageShader.sharcb: no foliage_draw_list_unified variation 0", false;
        sb.nvn_stage = 5;
        if (stage_key(sb) != 0x53caac5f38279735ull) {
            char b[120];
            std::snprintf(b, sizeof b, "foliage_draw_list_unified 0: code key %016llx, not 53caac5f38279735", (unsigned long long)stage_key(sb));
            return error = b, false;
        }
        if (!translate_compute(dev, pool, sb, draw_list, error)) return error = "foliage_draw_list_unified 0: " + error, false;
        if (draw_list.ubo < 4 || draw_list.ssbo < 4 || draw_list.local[0] != 128)
            return error = "foliage_draw_list_unified 0: not the layout foliage.md gives (4 ubo, 4 ssbo, 128 threads)", false;
    }
    // (the kinds: the grid placement files of the banc's own scene)
    struct Want {
        const char* name;
        int type;
        bool on;
    };
    const Want wants[] = {{"Moss", 6, o.moss}};
    for (const Want& w : wants) {
        if (!w.on) continue;
        const std::string rel = "Foliage/Placement/Scene/" + folder + "/" + banc + "." + banc + "." + w.name + ".flnt.zs";
        std::vector<uint8_t> file;
        std::string why;
        if (!assets.romfs->read(rel, file, &why)) {
            notes.push_back(std::string(w.name) + ": no placement file (" + rel + ")");
            continue;
        }
        // (the grid layout, foliage.md 3: 4, n cells, 6 floats, keys, firsts, total, 12-byte records)
        uint32_t four = 0, n = 0, total = 0;
        if (file.size() >= 8) std::memcpy(&four, file.data(), 4), std::memcpy(&n, file.data() + 4, 4);
        const uint64_t at_total = 0x20 + 8ull * n;
        if (four != 4 || at_total + 4 > file.size()) {
            notes.push_back(std::string(w.name) + ": not a grid placement file (" + rel + ")");
            continue;
        }
        std::memcpy(&total, file.data() + at_total, 4);
        if (at_total + 4 + 12ull * total > file.size()) {
            notes.push_back(std::string(w.name) + ": records past the file (" + rel + ")");
            continue;
        }
        auto k = std::make_unique<Kind>();
        k->name = w.name, k->type = w.type, k->cells = n, k->records = total, k->file_bytes = (uint32_t)file.size();
        if (!dev.make_buffer(granules(file.size()), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true, k->file)) return error = "foliage: no file buffer", false;
        std::memset(k->file.map, 0, k->file.size);
        std::memcpy(k->file.map, file.data(), file.size());
        k->file_guest = pool.map_storage(k->file);
        // (the material carrier: its shapes' draws for the colour pass, the prepass and the cascades)
        k->carrier.mesh_programs = true;
        k->carrier.depth_slots = {SLOT_ZPREPASS, SLOT_DEPTHSHADOW};
        LoadStats ls;
        const std::string model = std::string("Model/Foliage.Foliage") + w.name + ".bfres.zs";
        if (!k->carrier.load(dev, pool, programs, assets, model, SLOT_MATERIAL, ls, error)) return error = "foliage: " + model + ": " + error, false;
        if (k->carrier.draws.empty()) {
            std::string why2;
            for (const auto& [r, c] : ls.skipped_detail) why2 += (why2.empty() ? "" : "; ") + r;
            notes.push_back(std::string(w.name) + ": " + model + " gives no draw (" + why2 + ")");
            k->carrier.unload();
            pool.unmap_storage(k->file_guest, k->file.size);
            dev.free_buffer(k->file);
            continue;
        }
        const Draw& d = k->carrier.draws[0];
        k->material = &d;
        k->prepass = d.depth[0] >= 0 ? &k->carrier.depth_draws[d.depth[0]] : nullptr;
        // (the cascades: the kinds the capture draws there (foliage.md 8); Moss is not one)
        k->shadow = nullptr;
        if (!d.prog->task) {
            notes.push_back(std::string(w.name) + ": its program has no task stage (the moss draw needs one)");
            k->carrier.unload();
            pool.unmap_storage(k->file_guest, k->file.size);
            dev.free_buffer(k->file);
            continue;
        }
        char line[256];
        std::snprintf(line, sizeof line, "%s: %s, %u cells, %u records (%u bytes); %s program 0 mesh %016llx fragment %016llx task %016llx (%u threads, payload %u words)%s",
                      w.name, rel.c_str(), n, total, k->file_bytes, d.model->name.c_str(), (unsigned long long)d.prog->ms.key,
                      (unsigned long long)d.prog->fs.key, (unsigned long long)d.prog->ts.key, d.prog->task_threads, d.prog->task_payload_words,
                      k->prepass ? "" : "; no prepass program");
        notes.push_back(line);
        if (w.type == 6) {
            k->params = o.moss_params;
            k->params_captured = !o.moss_params.empty();
            k->params.resize(0x4800, 0);
            if (!k->params_captured) notes.push_back("Moss: gsys_user2 (moss parameters) zeros: no capture given (foliage.md 5: not derived)");
        }
        kinds.push_back(std::move(k));
    }
    if (kinds.empty()) return true;

    // (the fixed buffer: headers and lists of every type (a list the program might touch is a real one), the
    // interaction buffers, the draws' zero storage, the task headers and pools)
    uint32_t at = 0;
    auto take = [&](uint32_t n, uint32_t align = 256) {
        at = (at + align - 1) / align * align;
        const uint32_t r = at;
        at += n;
        return r;
    };
    for (int t = 0; t < kTypes; t++) header_at[t] = take(kHeaderBytes), list_at[t] = take(kListBytes);
    behaviour_ornament = take(kBehaviourOrnament), behaviour_lowtree = take(kBehaviourLowTree), gather = take(kGather), grass_cut = take(kGrassCut);
    user3 = take(kUser3), user5 = take(kUser5);
    for (auto& k : kinds) {
        const Program& p = *k->material->prog;
        // (the prep step hands each frame's task workgroups their map entries and payloads from here: at most kMaxTasks
        // task workgroups (the list's entries: the program clamps its count to 2048, IR UMin32(.., 2048)))
        const uint32_t max_tasks = kMaxTasks;
        k->task_header = take(64);
        k->task_pool_bytes = 64 + 4 * max_tasks * (p.task_threads + p.task_payload_words);
        k->task_pool = take(k->task_pool_bytes);
    }
    if (!dev.make_buffer(granules(at), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT, true,
                         fixed, true))
        return error = "foliage: no fixed buffer", false;
    std::memset(fixed.map, 0, fixed.size);
    fixed_guest = pool.map_storage(fixed);
    for (auto& k : kinds) {   // (a header: the file's address)
        std::memcpy(fixed.map + header_at[k->type], &k->file_guest, 8);
    }
    // (UboBindless, foliage.md 4: gUnitBancPlacements[0..3] headers, ForWrite[0..3], gUnitGridPlacements[0..5] (types 4..8, then
    // a sixth: 0), gDrawLists[0..8])
    bindless.assign(0x180, 0);
    for (int t = 0; t < 4; t++) put64(bindless, 0x00 + 16 * t, fixed_guest + header_at[t]);
    for (int t = 4; t < kTypes; t++) put64(bindless, 0x80 + 16 * (t - 4), fixed_guest + header_at[t]);
    for (int t = 0; t < kTypes; t++) put64(bindless, 0xe0 + 16 * t, fixed_guest + list_at[t]);
    // (cSubgroupsPerType: cumulative ends, ceil(cells / 32) a type (C: the Kokiri capture's 0, 0, 141, 286, 360, 360, 614,
    // 652, 675, 675 are its files' cells / 32))
    uint32_t sub[kTypes] = {};
    for (auto& k : kinds) sub[k->type] = (k->cells + 31) / 32;
    uint32_t sum = 0;
    for (int t = 0; t < kTypes; t++) subgroups_end[t] = sum += sub[t];
    subgroups_end[kTypes] = sum;
    groups = (sum + 3) / 4;
    ctx_base = o.ctx;
    ctx_captured = !o.ctx.empty();
    ctx_base.resize(0x700, 0);
    if (!ctx_captured) notes.push_back("UboCtx: no capture; camera rows, eye and the main frustum only (wind, LOD, interaction zero)");
    shoot_leaf = o.shoot_leaf, shoot_branch = o.shoot_branch;
    shoot_leaf.resize(0x4880, 0), shoot_branch.resize(0x1800, 0);
    char line[200];
    std::snprintf(line, sizeof line, "draw list: %u subgroups, %u workgroups; fixed buffer %.1f MB", sum, groups, fixed.size / 1048576.0);
    notes.push_back(line);
    return true;
}

void Foliage::uboctx(const std::vector<uint8_t>& c3, const float eye[3], std::vector<uint8_t>& out) const {
    out = ctx_base;
    namespace ctx = layout::context;
    float vp[16] = {};
    if (c3.size() >= ctx::matrices__view_proj + 64) std::memcpy(vp, c3.data() + ctx::matrices__view_proj, 64);
    std::memcpy(out.data(), vp, 64);   // (+0x00: view_proj rows (C: equal to c3's in the Kokiri capture))
    const float e[4] = {eye[0], eye[1], eye[2], 0};
    std::memcpy(out.data() + 0x40, e, 16), std::memcpy(out.data() + 0x50, e, 16);   // (cLodViewPos)
    if (!ctx_captured) {
        // (the main view's planes, outward (inside: n.p + d <= 0), from the clip rows (z in -w..w): left, right, near, far,
        // top, bottom as the capture orders them. The capture's sides are a little wider and its far plane nearer: a
        // margin not derived)
        const float* r = vp;
        float pl[6][4];
        for (int i = 0; i < 4; i++) {
            pl[0][i] = -(r[12 + i] + r[i]), pl[1][i] = -(r[12 + i] - r[i]);
            pl[2][i] = -(r[12 + i] + r[8 + i]), pl[3][i] = -(r[12 + i] - r[8 + i]);
            pl[4][i] = -(r[12 + i] - r[4 + i]), pl[5][i] = -(r[12 + i] + r[4 + i]);
        }
        for (auto& p : pl) {
            const float l = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
            if (l > 0)
                for (float& v : p) v /= l;
        }
        std::memcpy(out.data() + 0x4c0, pl, sizeof pl);
        const float cell = 4.0f;   // (cFoliageGlobalParam.z: the grid cell (C))
        std::memcpy(out.data() + 0x98, &cell, 4);
    }
    for (int t = 0; t <= kTypes; t++) std::memcpy(out.data() + 0x660 + 16 * t, &subgroups_end[t], 4);
}

void Foliage::heads(std::vector<std::pair<std::string, std::vector<uint32_t>>>& out) const {
    out.clear();
    if (!fixed.buffer) return;
    vmaInvalidateAllocation(dev_->vma, fixed.alloc, 0, VK_WHOLE_SIZE);
    for (int t = 0; t < kTypes; t++) {
        std::vector<uint32_t> w(16);
        std::memcpy(w.data(), fixed.map + list_at[t], 64);
        out.emplace_back(kTypeName[t], std::move(w));
    }
    for (const auto& k : kinds) {
        std::vector<uint32_t> w(16);
        std::memcpy(w.data(), fixed.map + k->task_header, 64);
        out.emplace_back(k->name + " task header", std::move(w));
        std::vector<uint32_t> p(2);
        std::memcpy(p.data(), fixed.map + k->task_pool, 8);
        out.emplace_back(k->name + " task pool", std::move(p));
    }
}

void Foliage::unload() {
    if (!dev_) return;
    vkDeviceWaitIdle(dev_->device);
    for (auto& k : kinds) {
        k->carrier.unload();
        if (k->file.buffer) pool_->unmap_storage(k->file_guest, k->file.size), dev_->free_buffer(k->file);
    }
    kinds.clear();
    if (fixed.buffer) pool_->unmap_storage(fixed_guest, fixed.size), dev_->free_buffer(fixed);
    destroy_compute(*dev_, draw_list);
    dev_ = nullptr;
}

}  // namespace hr
