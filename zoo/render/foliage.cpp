// Foliage (foliage.h).
#include "foliage.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "byml.h"
#include "layouts.h"
#include "select.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"

namespace hr {

namespace {
constexpr uint64_t kGranule = 64 * 1024;   // (the window table's: a mapped buffer is padded to it, nothing past its end is read)
uint64_t granules(uint64_t n) { return (n + kGranule - 1) / kGranule * kGranule; }
void put64(std::vector<uint8_t>& b, uint32_t off, uint64_t v) { std::memcpy(b.data() + off, &v, 8); }
/// "Work/<path>.gyml" (a reference in a BYML) -> the romfs file "<path>.bgyml"
std::string work_rel(const std::string& w) {
    std::string r = w.rfind("Work/", 0) == 0 ? w.substr(5) : w;
    if (r.size() > 5 && r.compare(r.size() - 5, 5, ".gyml") == 0) r = r.substr(0, r.size() - 5) + ".bgyml";
    return r;
}
bool read_byml(const Romfs& romfs, const std::string& rel, BymlNode& n, std::string& why) {
    std::vector<uint8_t> b;
    if (!romfs.read(rel, b, &why)) return why = rel + ": " + why, false;
    if (!byml_read(b, n)) return why = rel + ": not BYML", false;
    return true;
}
float num_of(const BymlNode* n, float def) { return n ? (float)n->num : def; }
/// The height map's words, env 0x390 / 0x3a0 (cHeightMapParam0 / 1), as f_8048ea60 writes them (from
/// scene_env_procedural_update 0x80495d44) from GameBancParam HeightMapParam (field visitor f_831dc210; getters
/// f_8048f330 BoundingBoxMin, f_8048f390 Max, f_8048ea00 SizePerTexel, f_8048f3f0 FtxbName): p0 = (min.X, min.Z, min.Y,
/// SizePerTexel), p1 = (1 / (max.X - min.X), 1 / (max.Z - min.Z), max.Y - min.Y, 4 x layer). The base path only: no
/// MultiLayeredMapHeight list (whose layer pick compares a runtime height, [obj+0x2a0], and a player state,
/// f_8048e9a0, not traced), the game flag of the 0x100 test (gamedata 0xaae0bd8b, false in a new save) clear: layer 0
bool height_map_params(const Romfs& romfs, const std::string& banc, float out[8], std::string& ftxb, std::string& why) {
    BymlNode root;
    if (!read_byml(romfs, "Banc/GameBancParam/" + banc + ".game__banc__GameBancParam.bgyml", root, why)) return false;
    const BymlNode* h = root.get("HeightMapParam");
    if (!h) return why = "GameBancParam " + banc + ": no HeightMapParam", false;
    if (h->get("MultiLayeredMapHeight")) return why = "GameBancParam " + banc + ": a MultiLayeredMapHeight height map (its layer pick reads runtime state not traced)", false;
    const BymlNode *mn = h->get("BoundingBoxMin"), *mx = h->get("BoundingBoxMax"), *sz = h->get("SizePerTexel"), *nm = h->get("FtxbName");
    if (!mn || !mx || !sz || !nm || nm->str.empty()) return why = "GameBancParam " + banc + ": HeightMapParam incomplete", false;
    const float x0 = num_of(mn->get("X"), 0), y0 = num_of(mn->get("Y"), 0), z0 = num_of(mn->get("Z"), 0);
    const float x1 = num_of(mx->get("X"), 0), y1 = num_of(mx->get("Y"), 0), z1 = num_of(mx->get("Z"), 0);
    if (x1 == x0 || z1 == z0) return why = "GameBancParam " + banc + ": an empty height map box", false;
    const float v[8] = {x0, z0, y0, (float)sz->num, 1.0f / (x1 - x0), 1.0f / (z1 - z0), y1 - y0, 0.0f};
    std::memcpy(out, v, sizeof v);
    ftxb = nm->str;
    return true;
}
/// cTurfParam[64] (0x1400): one 0x50-byte record per ResTurfList/Default entry (the list f_82c24db0 names, +0x754), in
/// list order: +0 u32 tex_num, +4 u8[4] tex_id_list (the Tex's index in ResTexArray/Turf), +8 unorm8[4] tex_weight_list
/// (Weight / the record's largest Weight, x 255 truncated; Weight absent: 1), +0xc f32 tex_weight_sum (the sum of the
/// unrounded Weight / max x 255), +0x10 4 x vec4 colour (R, G, B) x A of ColorScale, w 0. The packing code is not traced:
/// the layout is the capture's, checked byte for byte against the Kokiri block (foliage.md 5). The slots past a record's
/// textures and the records past the list: zeros (the game's are unused memory / a default record not derived)
bool turf_params_build(const Romfs& romfs, std::vector<uint8_t>& out, std::string& why) {
    out.assign(Foliage::kTurfParams, 0);
    BymlNode list, texa;
    if (!read_byml(romfs, "Foliage/ResTurfList/Default.game__foliage__ResTurfList.bgyml", list, why) ||
        !read_byml(romfs, "Foliage/ResTexArray/Turf.game__foliage__ResTexArray.bgyml", texa, why))
        return false;
    const BymlNode *tl = list.get("TurfList"), *ta = texa.get("TexList");
    if (!tl || !ta) return why = "ResTurfList / ResTexArray Turf: no list", false;
    if (tl->items.size() > Foliage::kTurfParams / 0x50) return why = "ResTurfList: more records than cTurfParam holds", false;
    for (size_t r = 0; r < tl->items.size(); r++) {
        BymlNode t;
        if (!read_byml(romfs, work_rel(tl->items[r].str), t, why)) return false;
        const BymlNode* texs = t.get("TexList");
        const size_t n = texs ? std::min<size_t>(texs->items.size(), 4) : 0;
        uint8_t* rec = out.data() + 0x50 * r;
        const uint32_t num = (uint32_t)n;
        std::memcpy(rec, &num, 4);
        float w[4] = {}, wmax = 0;
        for (size_t i = 0; i < n; i++) w[i] = num_of(texs->items[i].get("Weight"), 1.0f), wmax = std::max(wmax, w[i]);
        float sum = 0;
        for (size_t i = 0; i < n; i++) {
            const BymlNode& e = texs->items[i];
            const BymlNode* tex = e.get("Tex");
            int id = -1;
            for (size_t j = 0; tex && j < ta->items.size(); j++)
                if (ta->items[j].str == tex->str) id = (int)j;
            if (id < 0) return why = "ResTurf " + tl->items[r].str + ": a Tex not in ResTexArray/Turf", false;
            rec[4 + i] = (uint8_t)id;
            const float q = wmax > 0 ? w[i] / wmax * 255.0f : 0.0f;
            rec[8 + i] = (uint8_t)q;
            sum += q;
            const BymlNode* c = e.get("ColorScale");
            const float a = num_of(c ? c->get("A") : nullptr, 1.0f);
            const float col[4] = {num_of(c ? c->get("R") : nullptr, 1.0f) * a, num_of(c ? c->get("G") : nullptr, 1.0f) * a,
                                  num_of(c ? c->get("B") : nullptr, 1.0f) * a, 0.0f};
            std::memcpy(rec + 0x10 + 0x10 * i, col, 16);
        }
        std::memcpy(rec + 0xc, &sum, 4);
    }
    return true;
}
/// A FoliageShader.sharcb compute program by name and variation, its code key checked
bool load_foliage_compute(Device& dev, Pool& pool, Assets& assets, const char* program, uint32_t variation, uint64_t key, ComputeProgram& out,
                          std::string& error) {
    const Sharcb* a = assets.sharcb("Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "FoliageShader.sharcb", error);
    if (!a) return false;
    const Sharcb::ProgramEntry* pe = a->program(program);
    StageBinary sb;
    char b[160];
    if (!pe || !a->stage(*pe, variation, 3, sb)) return std::snprintf(b, sizeof b, "FoliageShader.sharcb: no %s variation %u", program, variation), error = b, false;
    sb.nvn_stage = 5;
    if (stage_key(sb) != key) {
        std::snprintf(b, sizeof b, "%s %u: code key %016llx, not %016llx", program, variation, (unsigned long long)stage_key(sb), (unsigned long long)key);
        return error = b, false;
    }
    if (!translate_compute(dev, pool, sb, out, error)) return std::snprintf(b, sizeof b, "%s %u: ", program, variation), error = b + error, false;
    return true;
}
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
    // (the kinds: the grid placement files of the banc's own scene; a kind's draws: its carrier's (Turf: two carriers,
    // turf4 and turf1, on one file))
    auto read_grid = [&](const char* name, std::vector<uint8_t>& file, uint32_t& n, uint32_t& total, std::string& rel) {
        rel = "Foliage/Placement/Scene/" + folder + "/" + banc + "." + banc + "." + name + ".flnt.zs";
        std::string why;
        if (!assets.romfs->read(rel, file, &why)) return notes.push_back(std::string(name) + ": no placement file (" + rel + ")"), false;
        // (the grid layout, foliage.md 3: 4, n cells, 6 floats, keys, firsts, total, 12-byte records)
        uint32_t four = 0;
        n = total = 0;
        if (file.size() >= 8) std::memcpy(&four, file.data(), 4), std::memcpy(&n, file.data() + 4, 4);
        const uint64_t at_total = 0x20 + 8ull * n;
        if (four != 4 || at_total + 4 > file.size()) return notes.push_back(std::string(name) + ": not a grid placement file (" + rel + ")"), false;
        std::memcpy(&total, file.data() + at_total, 4);
        if (at_total + 4 + 12ull * total > file.size()) return notes.push_back(std::string(name) + ": records past the file (" + rel + ")"), false;
        return true;
    };
    // (a kind on an uploaded file (shared: the kind before owns it); false with error empty: left out, a note says why)
    auto add_kind = [&](const std::string& name, int type, const std::string& carrier_name, const Kind* shared, const std::vector<uint8_t>* file,
                        uint32_t n, uint32_t total, const std::string& rel) -> Kind* {
        auto k = std::make_unique<Kind>();
        k->name = name, k->type = type, k->cells = n, k->records = total;
        if (shared) k->file_guest = shared->file_guest, k->file_bytes = shared->file_bytes, k->owns_file = false;
        else {
            k->file_bytes = (uint32_t)file->size();
            if (!dev.make_buffer(granules(file->size()), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true, k->file)) return error = "foliage: no file buffer", nullptr;
            std::memset(k->file.map, 0, k->file.size);
            std::memcpy(k->file.map, file->data(), file->size());
            k->file_guest = pool.map_storage(k->file);
        }
        auto drop = [&](const std::string& why) -> Kind* {
            notes.push_back(name + ": " + why);
            k->carrier.unload();
            if (k->file.buffer) pool.unmap_storage(k->file_guest, k->file.size), dev.free_buffer(k->file);
            return nullptr;
        };
        // (the material carrier: its shapes' draws for the colour pass, the prepass and the cascades)
        k->carrier.mesh_programs = true;
        k->carrier.depth_slots = {SLOT_ZPREPASS, SLOT_DEPTHSHADOW};
        LoadStats ls;
        const std::string model = "Model/Foliage.Foliage" + carrier_name + ".bfres.zs";
        if (!k->carrier.load(dev, pool, programs, assets, model, SLOT_MATERIAL, ls, error)) return error = "foliage: " + model + ": " + error, nullptr;
        if (k->carrier.draws.empty()) {
            std::string why2;
            for (const auto& [r, c] : ls.skipped_detail) why2 += (why2.empty() ? "" : "; ") + r;
            return drop(model + " gives no draw (" + why2 + ")");
        }
        const Draw& d = k->carrier.draws[0];
        k->material = &d;
        k->prepass = d.depth[0] >= 0 ? &k->carrier.depth_draws[d.depth[0]] : nullptr;
        // (the cascades: the kinds the capture draws there (foliage.md 8): Moss is not one; Turf neither (DisableTurfShdw:
        // the Kokiri frame has no turf cascade draw))
        k->shadow = nullptr;
        k->mesh_only = !d.prog->task;
        char line[320];
        std::snprintf(line, sizeof line, "%s: %s, %u cells, %u records (%u bytes); %s program 0 mesh %016llx fragment %016llx task %016llx (%u threads, payload %u words)%s%s",
                      name.c_str(), rel.c_str(), n, total, k->file_bytes, d.model->name.c_str(), (unsigned long long)d.prog->ms.key,
                      (unsigned long long)d.prog->fs.key, (unsigned long long)d.prog->ts.key, d.prog->task_threads, d.prog->task_payload_words,
                      k->prepass ? "" : "; no prepass program",
                      k->prepass ? (std::string("; prepass mesh ") + [&] { char b[20]; std::snprintf(b, sizeof b, "%016llx", (unsigned long long)k->prepass->prog->ms.key); return std::string(b); }()).c_str() : "");
        notes.push_back(line);
        // (the mesh stage's storage names, for the instance buffer's)
        std::string st;
        for (size_t j = 0; j < d.info.storage.size(); j++)
            for (size_t c = 0; c < d.model->columns.size() && c < 3; c++)
                if (d.info.storage[j][c] >= 0) st += " " + d.model->storage_buffers.at(j) + "@" + std::to_string(d.model->columns[c]) + ":" + std::to_string(d.info.storage[j][c]);
        notes.push_back(name + ": storage" + st);
        kinds.push_back(std::move(k));
        return kinds.back().get();
    };
    if (o.moss) {
        std::vector<uint8_t> file;
        uint32_t n, total;
        std::string rel;
        if (read_grid("Moss", file, n, total, rel)) {
            Kind* k = add_kind("Moss", 6, "Moss", nullptr, &file, n, total, rel);
            if (!k && !error.empty()) return false;
            if (k && k->mesh_only) {   // (the moss draw has a task stage)
                notes.push_back("Moss: its program has no task stage (the moss draw needs one)");
                k->carrier.unload();
                pool.unmap_storage(k->file_guest, k->file.size), dev.free_buffer(k->file);
                kinds.pop_back();
            } else if (k) {
                k->params = o.moss_params;
                k->params_captured = !o.moss_params.empty();
                k->params.resize(0x4800, 0);
                if (!k->params_captured) notes.push_back("Moss: gsys_user2 (moss parameters) zeros: no capture given (foliage.md 5: not derived)");
            }
        }
    }
    if (o.turf) {
        std::vector<uint8_t> file;
        uint32_t n, total;
        std::string rel, why, ftxb, desc;
        if (read_grid("Turf", file, n, total, rel)) {
            // (foliage_mesh_turf: STEP 0 variation 0 (ENABLE_VFOC 0; u0 UboCtx, s0 SsboUnitPlacement, s1 SsboMeshTemp, s2
            // the Turf draw list), STEP 1 variation 8 (u0 UboCtx, u1 Env, u2 cTurfParam; s0 SsboUnitPlacement, s1
            // SsboMeshTemp, s2 SsboMeshPlacement1, s3 SsboMeshPlacement4; t0 cFluidSimulationVelocity, t1 cHeightMap), the
            // reflection's and the Kokiri drawlog's slots)
            if (!height_map_params(*assets.romfs, banc, height_map, ftxb, why)) notes.push_back("Turf: not drawn: " + why);
            else if ((height_id = upload_store_texture(dev, pool, assets, ftxb, height_image, desc, why)) < 0)
                notes.push_back("Turf: not drawn: the height map " + ftxb + ": " + why), height_id = -1;
            else if (!turf_params_build(*assets.romfs, turf_params, why)) notes.push_back("Turf: not drawn: " + why);
            else if (!load_foliage_compute(dev, pool, assets, "foliage_mesh_turf", 0, 0xbdcc9ddf7ca7cabdull, turf_step0, error) ||
                     !load_foliage_compute(dev, pool, assets, "foliage_mesh_turf", 8, 0x3de6d86ec7e6720eull, turf_step1, error))
                return false;
            else {
                height_map_on = true;
                char line[200];
                std::snprintf(line, sizeof line, "Turf: height map %s %s, env 0x390 (%g, %g, %g, %g) 0x3a0 (%g, %g, %g, %g)", ftxb.c_str(), desc.c_str(),
                              height_map[0], height_map[1], height_map[2], height_map[3], height_map[4], height_map[5], height_map[6], height_map[7]);
                notes.push_back(line);
                Kind* a = add_kind("Turf4", 7, "Turf", nullptr, &file, n, total, rel);
                if (!a && !error.empty()) return false;
                Kind* b = a ? add_kind("Turf1", 7, "Turf1", a, nullptr, n, total, rel) : nullptr;
                if (!b && !error.empty()) return false;
                if (a && b && a->mesh_only && b->mesh_only) {
                    turf = true;
                    a->params = turf_params, b->params = turf_params;
                    // (the instance buffer: the carriers' mesh stage reads one storage buffer, gsys_user6 (their location
                    // tables; C: the Kokiri drawlog's turf draws bind one, s7.0, the SsboMeshPlacement4 / 1 buffer))
                    a->out_storage = b->out_storage = "gsys_user6";
                } else {
                    notes.push_back("Turf: not drawn: its carriers do not give two mesh-only draws");
                    while (!kinds.empty() && kinds.back()->type == 7) {
                        Kind& k = *kinds.back();
                        k.carrier.unload();
                        if (k.file.buffer) pool.unmap_storage(k.file_guest, k.file.size), dev.free_buffer(k.file);
                        kinds.pop_back();
                    }
                }
            }
        }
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
    if (turf) turf_temp = take(kTurfTemp), turf_place1 = take(kTurfPlacement), turf_place4 = take(kTurfPlacement);
    for (auto& k : kinds) {
        if (k->mesh_only) {   // (Turf: the draws read the instance buffer STEP 1 fills; turf4 = SsboMeshPlacement4, turf1 = 1)
            k->out = k->name == "Turf4" ? turf_place4 : turf_place1, k->out_bytes = kTurfPlacement;
            continue;
        }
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
    if (turf)
        for (const auto& [n, off] : {std::pair<const char*, uint32_t>{"Turf SsboMeshTemp", turf_temp}, {"Turf SsboMeshPlacement1", turf_place1},
                                     {"Turf SsboMeshPlacement4", turf_place4}}) {
            std::vector<uint32_t> w(16);
            std::memcpy(w.data(), fixed.map + off, 64);
            out.emplace_back(n, std::move(w));
        }
    for (const auto& k : kinds) {
        if (k->mesh_only) continue;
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
    if (height_id >= 0) pool_->remove_image(height_id), height_id = -1;
    if (height_image.image) dev_->free_image(height_image);
    destroy_compute(*dev_, turf_step0), destroy_compute(*dev_, turf_step1);
    turf = height_map_on = false;
    if (fixed.buffer) pool_->unmap_storage(fixed_guest, fixed.size), dev_->free_buffer(fixed);
    destroy_compute(*dev_, draw_list);
    dev_ = nullptr;
}

}  // namespace hr
