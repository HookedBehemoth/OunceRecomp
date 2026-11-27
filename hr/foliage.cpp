// Foliage (foliage.h).
#include "foliage.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "byml.h"
#include "port/foliage/task_block_fill.h"
#include "port/foliage/unit_placement_file.h"
#include "layouts.h"
#include "select.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"

namespace hr {

namespace {
constexpr uint32_t kTurfParams = 0x1400;   // (cTurfParam[64]: 0x50 bytes a record)
constexpr uint32_t kStoneParams = 0x1000;   // (cStoneParam: 0x40 bytes a record, the stone draws' gsys_user2 (Kokiri drawlog u5 0x126520000))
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
/// the layout is the capture's, checked byte for byte against the Kokiri block. The slots past a record's
/// textures and the records past the list: zeros (the game's are unused memory / a default record not derived)
bool turf_params_build(const Romfs& romfs, std::vector<uint8_t>& out, std::string& why) {
    out.assign(kTurfParams, 0);
    BymlNode list, texa;
    if (!read_byml(romfs, "Foliage/ResTurfList/Default.game__foliage__ResTurfList.bgyml", list, why) ||
        !read_byml(romfs, "Foliage/ResTexArray/Turf.game__foliage__ResTexArray.bgyml", texa, why))
        return false;
    const BymlNode *tl = list.get("TurfList"), *ta = texa.get("TexList");
    if (!tl || !ta) return why = "ResTurfList / ResTexArray Turf: no list", false;
    if (tl->items.size() > kTurfParams / 0x50) return why = "ResTurfList: more records than cTurfParam holds", false;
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
/// cStoneParam (0x1000, the stone draws' gsys_user2; the drawer's name 0xb, [[g_84e42540]+0x120]+0x360 at 0x82c02ca8):
/// one 0x40-byte record per ResStoneList/Default entry, in list order: +0 u32 the StoneTexName's index in
/// ResTexArray/Stone, +4 f32 VtxTransRange, +8 two zero words, +0x10 HeightRate, HeightRateRange, WidthRate,
/// WidthRateRange, +0x20 ColorScale (absent: 1), ColorDiffPlus, ColorDiffMinus, RghScale (absent: 1), +0x30 ColorAdjust
/// R, G, B (absent: 1; A not stored), +0x3c Metalness (absent: 0). The packing code is not traced: the layout and the
/// absent values are the capture's, checked byte for byte against the whole Kokiri block (39 records; identical in the
/// Deku and Hyrule Field captures). Records past the list: zeros (as captured). A field the defaults above
/// do not cover is required (every file has them)
bool stone_params_build(const Romfs& romfs, std::vector<uint8_t>& out, std::string& why) {
    out.assign(kStoneParams, 0);
    BymlNode list, texa;
    if (!read_byml(romfs, "Foliage/ResStoneList/Default.game__foliage__ResStoneList.bgyml", list, why) ||
        !read_byml(romfs, "Foliage/ResTexArray/Stone.game__foliage__ResTexArray.bgyml", texa, why))
        return false;
    const BymlNode *sl = list.get("StoneList"), *ta = texa.get("TexList");
    if (!sl || !ta) return why = "ResStoneList / ResTexArray Stone: no list", false;
    if (sl->items.size() > kStoneParams / 0x40) return why = "ResStoneList: more records than cStoneParam holds", false;
    for (size_t r = 0; r < sl->items.size(); r++) {
        BymlNode s;
        if (!read_byml(romfs, work_rel(sl->items[r].str), s, why)) return false;
        const BymlNode* tex = s.get("StoneTexName");
        int id = -1;
        for (size_t j = 0; tex && j < ta->items.size(); j++)
            if (ta->items[j].str == tex->str) id = (int)j;
        if (id < 0) return why = "ResStone " + sl->items[r].str + ": its StoneTexName is not in ResTexArray/Stone", false;
        for (const char* f : {"VtxTransRange", "HeightRate", "HeightRateRange", "WidthRate", "WidthRateRange", "ColorDiffPlus", "ColorDiffMinus"})
            if (!s.get(f)) return why = "ResStone " + sl->items[r].str + ": no " + f + " (its absent value is not known)", false;
        const BymlNode* ca = s.get("ColorAdjust");
        const float v[15] = {num_of(s.get("VtxTransRange"), 0), 0, 0,
                             num_of(s.get("HeightRate"), 0), num_of(s.get("HeightRateRange"), 0), num_of(s.get("WidthRate"), 0),
                             num_of(s.get("WidthRateRange"), 0), num_of(s.get("ColorScale"), 1.0f), num_of(s.get("ColorDiffPlus"), 0),
                             num_of(s.get("ColorDiffMinus"), 0), num_of(s.get("RghScale"), 1.0f), num_of(ca ? ca->get("R") : nullptr, 1.0f),
                             num_of(ca ? ca->get("G") : nullptr, 1.0f), num_of(ca ? ca->get("B") : nullptr, 1.0f), num_of(s.get("Metalness"), 0)};
        uint8_t* rec = out.data() + 0x40 * r;
        const uint32_t u = (uint32_t)id;
        std::memcpy(rec, &u, 4), std::memcpy(rec + 4, v, sizeof v);
    }
    return true;
}
/// A foliage resource set's members in id order (C). The manager (constructor 0x80ecc2f0; mgr =
/// [[g_84c9f2c8]]+0x120) holds one set of 0x60 bytes per Res type: a hash map {hash, index} (+0), the entries (+0x10 u32
/// array, +0x20 count / +0x28 handles), the type's gyml / bgyml suffixes and directory (+0x40.. e.g. ShootBranch at mgr+0x820:
/// "game__foliage__ResShootBranch.bgyml" +0x48, "Foliage/ResShootBranch" +0x50; ShootLeaf at mgr+0x880). vegetation_res_lists_load
/// (0x82c24db0) fills each set from the archive of the foliage system's handle [[g_84c9f2c8]]+0x178: it walks the archive's
/// entries by index (count [x23+0x38], name by vtable +0x40), keeps those whose name starts with the set's directory and
/// ends with its bgyml suffix (0x82c268c4..0x82c26984), allocates the arrays for that many, then inserts them in the same
/// order (the ShootBranch set at 0x82c2804c.., ShootLeaf 0x82c28afc..). A member's index is its id: the map value that
/// vegetation_shootbranch_id_lookup / vegetation_shootleaf_id_lookup return, the record index of its param block, and for
/// the node-tree sets the SsboNodeTree pool slot (leaf trees from 0, branch trees from 256). The archive is Pack/Foliage.pack
/// (a SARC, entries in its own order). Checked: the 203 ResShootLeaf and 76 ResShootBranch members in this order give the
/// node-tree ids of every record of the captured UboShootLeafParam / UboShootBranchParam (Kokiri, Deku, Hyrule Field)
bool res_set(const Romfs& romfs, const std::string& dir, const std::string& suffix, std::vector<std::string>& out, std::string& why) {
    std::vector<uint8_t> pack;
    std::vector<SarcEntry> es;
    if (!romfs.read("Pack/Foliage.pack.zs", pack, &why)) return why = "Pack/Foliage.pack.zs: " + why, false;
    if (!sarc_entries(pack, es)) return why = "Pack/Foliage.pack.zs: not a SARC", false;
    out.clear();
    for (const SarcEntry& e : es)
        if (e.name.rfind(dir, 0) == 0 && e.name.size() >= suffix.size() && e.name.compare(e.name.size() - suffix.size(), suffix.size(), suffix) == 0)
            out.push_back(e.name);
    return true;
}
/// A unit kind's GPU block from its placement file: the ported foliage_unit_placement_file_load 0x80c63b80 (the path)
/// and cull_task_block_fill 0x80cb2a40 (the fill: m0 n, m1 the version flag, m5 the kinds' parameter ids, m6 the
/// records, m7 / m8 / m9 for version >= 2). The hooks give it:
///   - the file (the romfs read of the path, ".zs");
///   - the block (cull_task_block_create 0x80c5da90, not ported): ten members of 1-word elements (the object's flag
///     [obj+0x4b] bit 3: the stride table's column 3), m0 +0, m1 +4, m5 +0x20 (0x200 words), m6 +0x820 (n 0x40-byte
///     records), then m7 / m8 / m9 at 4-word multiples (n words, max(s, 1) words, the b bytes as words), the end
///     aligned to 0x40 (C on 216 of 218 grid files, hr's reading; STOPGAP(foliage-unit-layout) until the port);
///   - the parameter ids (vegetation_shootbranch_id_lookup on mgr+0x820 / vegetation_shootleaf_id_lookup on mgr+0x880,
///     not ported): the name's index in `set` (Pack/Foliage.pack order, res_set), -1 when absent.
/// rec.enabled (+0x10) is taken as 1 (the record's writer is not traced)
struct UnitBlockHooks final : port::foliage::TaskBlockHooks {
    const std::vector<uint8_t>* file = nullptr;
    const std::vector<std::string>* set = nullptr;
    std::vector<uint8_t>* out = nullptr;
    port::foliage::GpuBlockVtable vt{port::foliage::kBlockFlushForReadDefault, port::foliage::kSsbAlignmentGet, port::foliage::kBlockBarrierDefault};
    port::foliage::TaskBlockSet blocks;
    const uint8_t* placement_file(port::foliage::GuestAddr) override { return file ? file->data() : nullptr; }
    void placement_file_release(port::foliage::GuestAddr) override {}
    port::foliage::TaskBlockSet& task_block_create(port::foliage::GuestAddr, port::foliage::GuestAddr, uint32_t n, uint32_t s_words,
                                                   uint32_t b_bytes) override {
        auto a4 = [](uint64_t w) { return (w + 3) / 4 * 4; };
        const uint64_t m6 = 0x20 + 4 * 0x200, m7 = m6 + 0x40ull * n, m8 = m7 + 4 * a4(n), m9 = m8 + 4 * a4(std::max<uint32_t>(s_words, 1)),
                       end = (m9 + 4 * a4((b_bytes + 3) / 4) + 0x3f) / 0x40 * 0x40;
        out->assign(end, 0);
        port::foliage::TaskBlock b;
        b.block.vtable = &vt;
        b.block.size = (uint32_t)end, b.block.element_count = 1;
        const uint32_t at[10] = {0, 4, 8, 0xc, 0x10, 0x20, (uint32_t)m6, (uint32_t)m7, (uint32_t)m8, (uint32_t)m9};
        for (uint32_t m : at) b.members.push_back({m, 0});
        b.data = out->data();
        b.flags_4b = 8;
        blocks = {};
        blocks.count = 1;
        blocks.lists.push_back({0, 1, {std::move(b)}});
        return blocks;
    }
    /// The engine's id maps as the lists' load builds them (param_id_lookup.h): the set's stems in order, ids 0..
    port::foliage::ParamIdMap map;
    bool map_built = false;
    const port::foliage::ParamIdMap& id_map() {
        if (!map_built) {
            port::foliage::param_id_map_init(map, (uint32_t)set->size());
            std::vector<uint32_t> keys;
            for (const std::string& p : *set) keys.push_back(port::foliage::murmur3_32(port::foliage::param_path_stem(p.c_str()).c_str(), 0));
            for (uint32_t k : keys) port::foliage::param_id_map_insert(map, k);
            for (size_t j = 0; j < keys.size(); j++) port::foliage::param_id_map_set(map, keys[j], (uint32_t)j);
            map_built = true;
        }
        return map;
    }
    const port::foliage::ParamIdMap& shoot_branch_map() override { return id_map(); }
    const port::foliage::ParamIdMap& shoot_leaf_map() override { return id_map(); }
    uint32_t block_alignment(const port::foliage::GpuBlock&) override { return 0x40; }
    uint32_t memory_pool_flags(port::foliage::GuestAddr) override { return 0; }
    void memory_pool_flush(port::foliage::GuestAddr, uint64_t, uint64_t) override {}
    void block_flush(const port::foliage::TaskBlock&, uint32_t) override {}
};
/// kind 0 LowTree, 1 Ornament; folder "Scene/<folder>" as foliage_unit_placement_file_load formats it. false: no block
/// (no file: why says; the engine's empty block draws nothing)
bool unit_block_port(const Romfs& romfs, const std::string& folder, const std::string& banc, uint32_t kind, const std::vector<std::string>& set,
                     std::vector<uint8_t>& out, uint32_t& n_out, std::vector<std::string>& notes, std::string& rel, std::string& why) {
    port::foliage::UnitRecord rec;
    rec.kind = kind, rec.enabled = 1;
    port::foliage::PlacementLoadHandle handle;
    port::foliage::PlacementLoadRequest req;
    if (!port::foliage::foliage_unit_placement_file_load(rec, handle, folder, banc, req)) return why = "no load request", false;
    rel = req.path + ".zs";
    std::vector<uint8_t> f;
    if (!romfs.read(rel, f, &why)) return false;
    UnitBlockHooks h;
    h.file = &f, h.set = &set, h.out = &out;
    port::foliage::cull_task_block_fill(rec, 0, 0, 0, 0, h);
    if (!(rec.flags & 1u)) return why = "not filled", false;
    n_out = rec.count;
    uint32_t k = 0, ver = 0;
    if (f.size() >= 12) std::memcpy(&k, f.data(), 4), std::memcpy(&ver, f.data() + 8, 4);
    char line[200];
    std::snprintf(line, sizeof line, "%s: %u kinds, %u instances, version %u, block 0x%zx bytes (the ported cull_task_block_fill)",
                  std::string(port::foliage::placement_kind_name(kind)).c_str(), k, rec.count, ver, out.size());
    notes.push_back(line);
    return true;
}
/// The check of the set order against a captured param block: each member's ResNodeTree index (in the node-tree set)
/// against the record's node_tree_id byte (record word 0, low byte; ShootLeaf records 0x40 bytes from +0x80, ShootBranch
/// 0x30 bytes from +0)
void res_set_check(const Romfs& romfs, const std::vector<std::string>& set, const std::vector<std::string>& trees, const std::vector<uint8_t>& block,
                   uint32_t first, uint32_t stride, const char* what, std::vector<std::string>& notes) {
    if (block.empty()) return;
    uint32_t same = 0, other = 0, none = 0;
    for (size_t i = 0; i < set.size() && first + stride * (i + 1) <= block.size(); i++) {
        BymlNode r;
        std::string why;
        if (!read_byml(romfs, set[i], r, why)) { none++; continue; }
        const BymlNode* nt = r.get("ResNodeTree");
        int id = -1;
        for (size_t j = 0; nt && j < trees.size(); j++)
            if (trees[j] == work_rel(nt->str)) id = (int)j;
        if (id < 0) none++;
        else if (block[first + stride * i] == (uint8_t)id) same++;
        else other++;
    }
    char line[200];
    std::snprintf(line, sizeof line, "%s set order vs the capture's node-tree ids: %u agree, %u differ, %u without a node tree in the set", what, same, other, none);
    notes.push_back(line);
}
using Src = Foliage::Src;
using Bind = Foliage::Bind;
/// A FoliageShader.sharcb compute program by name and option values (the variation: mixed radix, the last option varying
/// fastest, as the sharcb's variation table counts), its code key checked
bool load_foliage_compute(Device& dev, Pool& pool, Assets& assets, const char* program, const std::vector<std::pair<std::string, std::string>>& opts,
                          uint64_t key, ComputeProgram& out, std::string& error, uint32_t* variation_out = nullptr) {
    const Sharcb* a = assets.sharcb("Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "FoliageShader.sharcb", error);
    if (!a) return false;
    const Sharcb::ProgramEntry* pe = a->program(program);
    char b[200];
    if (!pe) return error = std::string("FoliageShader.sharcb: no ") + program, false;
    uint32_t variation = 0;
    for (const auto& [name, values] : pe->options) {
        const auto o = std::find_if(opts.begin(), opts.end(), [&](const auto& x) { return x.first == name; });
        const std::string want = o != opts.end() ? o->second : values.empty() ? "" : values[0];
        const auto v = std::find(values.begin(), values.end(), want);
        if (v == values.end()) return error = std::string(program) + ": option " + name + " has no value " + want, false;
        variation = variation * (uint32_t)std::max<size_t>(1, values.size()) + (uint32_t)(v - values.begin());
    }
    if (variation_out) *variation_out = variation;
    StageBinary sb;
    if (!a->stage(*pe, variation, 3, sb)) return std::snprintf(b, sizeof b, "FoliageShader.sharcb: no %s variation %u", program, variation), error = b, false;
    sb.nvn_stage = 5;
    if (stage_key(sb) != key) {
        std::snprintf(b, sizeof b, "%s %u: code key %016llx, not %016llx", program, variation, (unsigned long long)stage_key(sb), (unsigned long long)key);
        return error = b, false;
    }
    if (!translate_compute(dev, pool, sb, out, error)) return std::snprintf(b, sizeof b, "%s %u: ", program, variation), error = b + error, false;
    return true;
}
const char* const kTypeName[Foliage::kTypes] = {"banc LowTree", "banc Ornament", "LowTree", "Ornament", "Undergrowth4", "Undergrowth8",
                                                "Moss", "Turf", "Stone", "Forest"};

// ---- The game's tables (C, sample_kokiri_day's drawlog and blockdump) ----

/// The chain's buffers: vegetation_mesh_placement's list objects ([sp+0x58]+off, the gather [x21+0x338]+0x1b0); sizes the
/// Kokiri drawlog's (the programs clamp to them: turf IR UMin 0x23000 temp entries, UMin 0x21c00 0x30-byte instances)
enum class Init { Zero, TransState };
struct BufSpec {
    const char* name;
    uint32_t bytes;
    bool head;
    uint32_t set_word = 0, set_value = 0;
    uint32_t records = 3;
    Init init = Init::Zero;
};
const BufSpec kBufs[] = {
    {"TurfTemp", 0x118040, true},                  // ([sp+0x58]+0x610, SsboMeshTemp of the turf group)
    {"SsboMeshPlacement1", 0x654040, true},        // (+0x188: turf1 instances)
    {"SsboMeshPlacement4", 0x654040, true},        // (+0x1c0: turf4 instances)
    {"LeafTemp", 0xa0040, true},                   // (+0xe8: SsboMeshTemp of the GridLeafMesh group)
    // (the leaf and stalk lists' set member (cull_gpu_lists_reset's ops table, games/oot/patches/cull_lists.c: member 10 /
    // 6, after 5 / 3 records each with its count) is reset each frame to the list's value, [list+0x30] as the list's
    // constructor stores it: 0x37000 (f_80c57cd0 0x80c57d14), 0xa000 (f_80c571b0 0x80c571e0); the capture's CPU-written
    // heads hold the same words (word 20 = 225280, word 12 = 40960). The programs clamp their counts to it (IR: UMin with
    // the word 9 words past the count))
    {"SsboMeshPlacement_Leaf", 0xf33080, true, 20, 0x37000},    // (+0x38: leaf / leaf_near instances)
    {"SsboMeshPlacement_Stalk", 0x230040, true, 12, 0xa000},    // (+0x148)
    {"FoliageSsboFlower", 0xf0040, true},          // (+0x8)
    {"FoliageSsboGather", 0x1840, false},          // ([x21+0x338]+0x1b0)
    {"SsboNodeTree", 0x8bfc0, false},              // ([mgr+0x18]: the node-tree shapes, loaded once)
    // (the unit types. The impostor instance lists: culling object a's six result lists (cull_gpu_object_a_create
    // 0x80c58a80 -> cull_gpu_results_create 0x80c612a0: a+0x1f0 / +0x2a0 / +0x350 colour, +0x400 / +0x4b0 / +0x560 the
    // cascades' copies (a + 0x210)), each a head of four {0, 1, 1, 0} records (1 + the three cascades; the capture's heads
    // agree, no set member) and its instances; sizes the Kokiri drawlog's (s4 / s5 of the impostor dispatches))
    {"MP_ShootLeaf_LowTree", 0x44b040, true, 0, 0, 4},          // (a+0x2a8: LowTree impostor leaves)
    {"MP_ShootLeaf_LowTree_Shadow", 0x44b040, true, 0, 0, 4},   // (a+0x4b8)
    {"MP_ShootBranch_LowTree", 0x8b040, true, 0, 0, 4},         // (a+0x358: LowTree impostor branches)
    {"MP_ShootBranch_LowTree_Shadow", 0x8b040, true, 0, 0, 4},  // (a+0x568)
    {"MP_ShootLeaf_Ornament", 0x9b040, true, 0, 0, 4},          // (a+0x1f8: Ornament impostors)
    {"MP_ShootLeaf_Ornament_Shadow", 0x9b040, true, 0, 0, 4},   // (a+0x408)
    // (the impostors' transition states, scn+0x788 + n x 0x28: 16 bytes an entry, filled once by cull_scene_blocks_init
    // 0x80c62260 with {0, -1, -1, 1.0} (x23 / x24 at 0x80c62bec..0x80c62bf8, stp at 0x80c6301c); the GPU keeps them
    // across frames)
    {"TS_ShootLeaf_LowTree", 0x232c00, false, 0, 0, 3, Init::TransState},          // (scn+0x7b0)
    {"TS_ShootLeaf_LowTree_Shadow", 0x232c00, false, 0, 0, 3, Init::TransState},   // (scn+0x828)
    {"TS_ShootBranch_LowTree", 0x11980, false, 0, 0, 3, Init::TransState},         // (scn+0x7d8)
    {"TS_ShootBranch_LowTree_Shadow", 0x11980, false, 0, 0, 3, Init::TransState},  // (scn+0x850)
    {"TS_ShootLeaf_Ornament", 0x120c0, false, 0, 0, 3, Init::TransState},          // (scn+0x788)
    {"TS_ShootLeaf_Ornament_Shadow", 0x120c0, false, 0, 0, 3, Init::TransState},   // (scn+0x800)
    // (the lie states scn+0x738 (Ornament) / +0x760 (LowTree): zeroed by the same function (stp xzr at 0x80c62af0))
    {"LieState_Ornament", 0x160c0, false},
    {"LieState_LowTree", 0x232c00, false},
    // (STEP 0 type 3's SsboMeshTemp (the drawlog's s7, head {0, 1, 1, 0}); the Blade list a+0x110 (f_80c56f50: three
    // records, set word 12 = 0x5000, 0x80c56f68 / 0x80c56f80))
    {"LowTreeLeafTemp", 0x100040, true},
    {"SsboMeshPlacement_Blade", 0x168040, true, 12, 0x5000},
};
/// A binding of a table: slot, the program's name, the source (a placement type for Header / List, a kBufs name for Buf)
struct BindSpec {
    uint32_t slot;
    const char* name;
    Src src;
    int type = -1;
    const char* buf = nullptr;
    uint32_t off = 0;   // (an indirect binding: its record's byte offset)
};
/// vegetation_mesh_placement's dispatch groups that the zoo runs, in the game's order (one compute list, kind 5, lr 0x80665580: turf STEP 0, leaf
/// STEP 0 type 0, turf STEP 1, leaf STEP 1 type 0). The variations: ENABLE_VFOC 0 (no occlusion), the rest the game's.
/// Slots: the variation's reflection (sharcb.py --program; the game's own binaries' drawlog slots agree)
struct DispatchSpec {
    int type;
    const char* what;
    const char* program;
    std::vector<std::pair<std::string, std::string>> options;
    uint64_t key;
    BindSpec indirect;
    std::vector<BindSpec> ubo, ssbo, tex;
};
const std::vector<DispatchSpec>& dispatch_specs() {
    static const std::vector<DispatchSpec> s = {
        // (cull_dispatch_lists 0x80583e70, IS_DEPTH_SHADOW = its argument 3 bit 0: colour from cull_pass_calls_a
        // (0x80290ffc), the cascades' from cull_pass_calls_c (0x80583e0c). Per type LowTree (w28 0) then Ornament (w28 1),
        // each when its file's flag / count is set ([scn+0x630] / +0x648, +0x678 / +0x690); indirect on the type's draw
        // list, record 0 (colour) or +0x20 (0x8058460c..0x805846a8). Bindings 0x805841a8..0x80584408 (LowTree) and
        // 0x80584444..0x805845f8 (Ornament); the Kokiri drawlog dispatches 44511d69 / 4247f1b4 after the draw list and
        // cb2e06dd / f0fed2bb after leaf STEP 1, and binds the same buffers. Variations VFC 0: LowTree 16 (3e6fe279; the
        // game's VFC 1 binary 44511d69 adds the occlusion depth), Ornament 0 (the game's own))
        {2, "foliage_mesh_impostor LowTree", "foliage_mesh_impostor", {{"FOLIAGE_TYPE", "1"}, {"IS_DEPTH_SHADOW", "0"}}, 0x3e6fe279463b020eull,
         {0, "", Src::List, 2, nullptr, 0x00},
         {{0, "UboCtx", Src::Ctx}, {1, "UboShootLeafParam", Src::ShootLeaf}, {2, "UboShootBranchParam", Src::ShootBranch}},
         {{0, "SsboNodeTree", Src::Buf, -1, "SsboNodeTree"}, {1, "SsboUnitPlacement_DrawList", Src::List, 2},
          {2, "SsboUnitPlacement", Src::Header, 2}, {3, "SsboUnitPlacementDynamic", Src::Header, 0},
          {4, "SsboMeshPlacement_ShootLeaf", Src::Buf, -1, "MP_ShootLeaf_LowTree"}, {5, "SsboMeshPlacement_ShootBranch", Src::Buf, -1, "MP_ShootBranch_LowTree"},
          {6, "SsboImpostorTransState_ShootLeaf", Src::Buf, -1, "TS_ShootLeaf_LowTree"}, {7, "SsboImpostorTransState_ShootBranch", Src::Buf, -1, "TS_ShootBranch_LowTree"},
          {8, "SsboMeshPlacement_Stalk", Src::Buf, -1, "SsboMeshPlacement_Stalk"}, {9, "SsboVegeBehaviour", Src::Behaviour, 2}},
         {}},
        {3, "foliage_mesh_impostor Ornament", "foliage_mesh_impostor", {{"FOLIAGE_TYPE", "0"}, {"IS_DEPTH_SHADOW", "0"}}, 0x4247f1b4c3ce6cf3ull,
         {0, "", Src::List, 3, nullptr, 0x00},
         {{0, "UboCtx", Src::Ctx}, {1, "UboShootLeafParam", Src::ShootLeaf}, {3, "Env", Src::Env}},
         {{0, "SsboNodeTree", Src::Buf, -1, "SsboNodeTree"}, {1, "SsboUnitPlacement_DrawList", Src::List, 3},
          {2, "SsboUnitPlacement", Src::Header, 3}, {3, "SsboUnitPlacementDynamic", Src::Header, 1},
          {4, "SsboMeshPlacement_ShootLeaf", Src::Buf, -1, "MP_ShootLeaf_Ornament"}, {5, "SsboImpostorTransState_ShootLeaf", Src::Buf, -1, "TS_ShootLeaf_Ornament"}},
         {{0, "cFluidSimulationVelocity", Src::FluidVelocity}, {1, "cHeightMap", Src::HeightMap}}},
        // (the first group, 0x808835d0..0x808838d0: UboCtx, SsboUnitPlacement, SsboMeshTemp, the Turf draw list)
        {7, "foliage_mesh_turf STEP 0", "foliage_mesh_turf", {{"STEP", "0"}}, 0xbdcc9ddf7ca7cabdull, {0, "", Src::List, 7},
         {{0, "UboCtx", Src::Ctx}},
         {{0, "SsboUnitPlacement", Src::Header, 7}, {1, "SsboMeshTemp", Src::Buf, -1, "TurfTemp"}, {2, "SsboUnitPlacement_DrawList", Src::List, 7}},
         {}},
        // (GridLeafMesh, 0x80883c44..: UboCtx, UboShootLeafParam [mgr+0x130], SsboUnitPlacement, SsboMeshTemp, the
        // Undergrowth4 draw list; the projection-shadow textures. Var 0: STEP 0, FOLIAGE_TYPE 0 (6b176c683d045857; the
        // game's VFOC variation 4 is 521f8ef53a7fec7f))
        {4, "foliage_mesh_leaf STEP 0 type 0", "foliage_mesh_leaf", {{"STEP", "0"}, {"FOLIAGE_TYPE", "0"}}, 0x6b176c683d045857ull, {0, "", Src::List, 4},
         {{0, "UboCtx", Src::Ctx}, {1, "UboShootLeafParam", Src::ShootLeaf}},
         {{0, "SsboUnitPlacement_DrawList", Src::List, 4}, {1, "SsboUnitPlacement", Src::Header, 4}, {2, "SsboMeshTemp", Src::Buf, -1, "LeafTemp"}},
         {{0, "cSamplerProjectionShadow0", Src::Projection0}, {1, "cSamplerProjectionShadow1", Src::Projection1}}},
        // (vegetation_mesh_placement's unit-type leaf groups, block B101 0x80883fa4..0x80884420 with [x29-0xc] bit 0 =
        // STEP. STEP 0 (B117): LowTree only, FOLIAGE_TYPE 3, indirect on the LowTree list's record 1 (+0x10; the drawlog's
        // 0x147890010), DrawList scn+0x6d0, VegeBehaviour mgr+0x610, Stalk a+0x148, its own SsboMeshTemp (s6). Var 24 =
        // VFOC 0 (the game's VFOC variation 28 is 6344c53d07706e30))
        {2, "foliage_mesh_leaf STEP 0 type 3", "foliage_mesh_leaf", {{"STEP", "0"}, {"FOLIAGE_TYPE", "3"}}, 0x5b9ba94d1c822e80ull,
         {0, "", Src::List, 2, nullptr, 0x10},
         {{0, "UboCtx", Src::Ctx}, {1, "UboShootLeafParam", Src::ShootLeaf}, {2, "UboShootBranchParam", Src::ShootBranch}},
         {{0, "SsboNodeTree", Src::Buf, -1, "SsboNodeTree"}, {1, "SsboUnitPlacement_DrawList", Src::List, 2},
          {2, "SsboUnitPlacement", Src::Header, 2}, {3, "SsboUnitPlacementDynamic", Src::Header, 0}, {4, "SsboVegeBehaviour", Src::Behaviour, 2},
          {5, "SsboMeshPlacement_Stalk", Src::Buf, -1, "SsboMeshPlacement_Stalk"}, {6, "SsboMeshTemp", Src::Buf, -1, "LowTreeLeafTemp"}},
         {}},
        // (turf STEP 1, variation 8 = the game's 3de6d86ec7e6720e: UboCtx, Env, cTurfParam ([sp+0x48]+0x470 bound as
        // UboShootLeafParam), the turf1 / turf4 instance buffers, t0 the fluid velocity, t1 the height map)
        {7, "foliage_mesh_turf STEP 1", "foliage_mesh_turf", {{"STEP", "1"}}, 0x3de6d86ec7e6720eull, {0, "", Src::Buf, -1, "TurfTemp"},
         {{0, "UboCtx", Src::Ctx}, {1, "Env", Src::Env}, {2, "UboShootLeafParam", Src::TurfParam}},
         {{0, "SsboUnitPlacement", Src::Header, 7}, {1, "SsboMeshTemp", Src::Buf, -1, "TurfTemp"},
          {2, "SsboMeshPlacement1", Src::Buf, -1, "SsboMeshPlacement1"}, {3, "SsboMeshPlacement4", Src::Buf, -1, "SsboMeshPlacement4"}},
         {{0, "cFluidSimulationVelocity", Src::FluidVelocity}, {1, "cHeightMap", Src::HeightMap}}},
        // (leaf STEP 1 type 0, variation 32 = the game's 102f5b0abb0f1e63 (the Kokiri drawlog: s0 node pool, s1 header,
        // s2 leaf, s3 stalk, s4 flower, s5 gather, s6 temp; u0 UboCtx, u1 UboShootLeafParam, u2 Env; textures
        // fluid, height map, ShadowClouds, <banc>_shadow_leaves))
        {4, "foliage_mesh_leaf STEP 1 type 0", "foliage_mesh_leaf", {{"STEP", "1"}, {"FOLIAGE_TYPE", "0"}}, 0x102f5b0abb0f1e63ull,
         {0, "", Src::Buf, -1, "LeafTemp"},
         {{0, "UboCtx", Src::Ctx}, {1, "UboShootLeafParam", Src::ShootLeaf}, {2, "Env", Src::Env}},
         {{0, "SsboNodeTree", Src::Buf, -1, "SsboNodeTree"}, {1, "SsboUnitPlacement", Src::Header, 4},
          {2, "SsboMeshPlacement_Leaf", Src::Buf, -1, "SsboMeshPlacement_Leaf"}, {3, "SsboMeshPlacement_Stalk", Src::Buf, -1, "SsboMeshPlacement_Stalk"},
          {4, "FoliageSsboFlower", Src::Buf, -1, "FoliageSsboFlower"}, {5, "FoliageSsboGather", Src::Buf, -1, "FoliageSsboGather"},
          {6, "SsboMeshTemp", Src::Buf, -1, "LeafTemp"}},
         {{0, "cFluidSimulationVelocity", Src::FluidVelocity}, {1, "cHeightMap", Src::HeightMap},
          {2, "cSamplerProjectionShadow0", Src::Projection0}, {3, "cSamplerProjectionShadow1", Src::Projection1}}},
        // (STEP 1 (B106): Env, Leaf a+0x38, Blade a+0x110, Stalk a+0x148, LieState scn+0x738 (Ornament) / +0x760 (LowTree)
        // (0x80884638), Flower a+0x8, Gather scn+0x88 (the draw list's s2). Type 2 = Ornament: indirect on the Ornament list's
        // record 1 (drawlog 0x1478f0010), DrawList scn+0x710, VegeBehaviour mgr+0x580; var 48 (the game's VFOC 52 is
        // abccf81b45c5eb50). Type 3 = LowTree: indirect on STEP 0's temp (drawlog 0x14b830000); var 56 (the game's own))
        {3, "foliage_mesh_leaf STEP 1 type 2", "foliage_mesh_leaf", {{"STEP", "1"}, {"FOLIAGE_TYPE", "2"}}, 0x78ccf14779ec3efbull,
         {0, "", Src::List, 3, nullptr, 0x10},
         {{0, "UboCtx", Src::Ctx}, {1, "UboShootLeafParam", Src::ShootLeaf}, {2, "Env", Src::Env}},
         {{0, "SsboNodeTree", Src::Buf, -1, "SsboNodeTree"}, {1, "SsboUnitPlacement_DrawList", Src::List, 3},
          {2, "SsboUnitPlacement", Src::Header, 3}, {3, "SsboUnitPlacementDynamic", Src::Header, 1}, {4, "SsboVegeBehaviour", Src::Behaviour, 3},
          {5, "SsboLieState", Src::Buf, -1, "LieState_Ornament"}, {6, "SsboMeshPlacement_Leaf", Src::Buf, -1, "SsboMeshPlacement_Leaf"},
          {7, "SsboMeshPlacement_Blade", Src::Buf, -1, "SsboMeshPlacement_Blade"}, {8, "SsboMeshPlacement_Stalk", Src::Buf, -1, "SsboMeshPlacement_Stalk"},
          {9, "FoliageSsboFlower", Src::Buf, -1, "FoliageSsboFlower"}, {10, "FoliageSsboGather", Src::Gather}},
         {{0, "cFluidSimulationVelocity", Src::FluidVelocity}, {1, "cHeightMap", Src::HeightMap}}},
        {2, "foliage_mesh_leaf STEP 1 type 3", "foliage_mesh_leaf", {{"STEP", "1"}, {"FOLIAGE_TYPE", "3"}}, 0x7650519f88e59b19ull,
         {0, "", Src::Buf, -1, "LowTreeLeafTemp"},
         {{0, "UboCtx", Src::Ctx}, {1, "UboShootLeafParam", Src::ShootLeaf}, {2, "Env", Src::Env}},
         {{0, "SsboNodeTree", Src::Buf, -1, "SsboNodeTree"}, {1, "SsboUnitPlacement", Src::Header, 2}, {2, "SsboUnitPlacementDynamic", Src::Header, 0},
          {3, "SsboLieState", Src::Buf, -1, "LieState_LowTree"}, {4, "SsboMeshPlacement_Leaf", Src::Buf, -1, "SsboMeshPlacement_Leaf"},
          {5, "SsboMeshPlacement_Blade", Src::Buf, -1, "SsboMeshPlacement_Blade"}, {6, "SsboMeshPlacement_Stalk", Src::Buf, -1, "SsboMeshPlacement_Stalk"},
          {7, "FoliageSsboFlower", Src::Buf, -1, "FoliageSsboFlower"}, {8, "FoliageSsboGather", Src::Gather}, {9, "SsboMeshTemp", Src::Buf, -1, "LowTreeLeafTemp"}},
         {{0, "cFluidSimulationVelocity", Src::FluidVelocity}, {1, "cHeightMap", Src::HeightMap}}},
        // (the impostors' cascade dispatches (cull_pass_calls_c): IS_DEPTH_SHADOW 1, the lists' record 2 (+0x20), the
        // culling object's shadow lists (a + 0x210) and the shadow transition states; LowTree without Stalk / VegeBehaviour
        // (bound only when not shadow). Var 20 / 4: the game's own binaries)
        {2, "foliage_mesh_impostor LowTree shadow", "foliage_mesh_impostor", {{"FOLIAGE_TYPE", "1"}, {"IS_DEPTH_SHADOW", "1"}}, 0xcb2e06ddfb9d7d27ull,
         {0, "", Src::List, 2, nullptr, 0x20},
         {{0, "UboCtx", Src::Ctx}, {1, "UboShootLeafParam", Src::ShootLeaf}, {2, "UboShootBranchParam", Src::ShootBranch}},
         {{0, "SsboNodeTree", Src::Buf, -1, "SsboNodeTree"}, {1, "SsboUnitPlacement_DrawList", Src::List, 2},
          {2, "SsboUnitPlacement", Src::Header, 2}, {3, "SsboUnitPlacementDynamic", Src::Header, 0},
          {4, "SsboMeshPlacement_ShootLeaf", Src::Buf, -1, "MP_ShootLeaf_LowTree_Shadow"}, {5, "SsboMeshPlacement_ShootBranch", Src::Buf, -1, "MP_ShootBranch_LowTree_Shadow"},
          {6, "SsboImpostorTransState_ShootLeaf", Src::Buf, -1, "TS_ShootLeaf_LowTree_Shadow"}, {7, "SsboImpostorTransState_ShootBranch", Src::Buf, -1, "TS_ShootBranch_LowTree_Shadow"}},
         {}},
        {3, "foliage_mesh_impostor Ornament shadow", "foliage_mesh_impostor", {{"FOLIAGE_TYPE", "0"}, {"IS_DEPTH_SHADOW", "1"}}, 0xf0fed2bbccae7bdcull,
         {0, "", Src::List, 3, nullptr, 0x20},
         {{0, "UboCtx", Src::Ctx}, {1, "UboShootLeafParam", Src::ShootLeaf}, {3, "Env", Src::Env}},
         {{0, "SsboNodeTree", Src::Buf, -1, "SsboNodeTree"}, {1, "SsboUnitPlacement_DrawList", Src::List, 3},
          {2, "SsboUnitPlacement", Src::Header, 3}, {3, "SsboUnitPlacementDynamic", Src::Header, 1},
          {4, "SsboMeshPlacement_ShootLeaf", Src::Buf, -1, "MP_ShootLeaf_Ornament_Shadow"}, {5, "SsboImpostorTransState_ShootLeaf", Src::Buf, -1, "TS_ShootLeaf_Ornament_Shadow"}},
         {{0, "cFluidSimulationVelocity", Src::FluidVelocity}, {1, "cHeightMap", Src::HeightMap}}},
    };
    return s;
}
/// The draws: a carrier (Model/Foliage.Foliage<carrier>.bfres) and what its programs read by name. Every kind's mesh
/// stage gets user3 (zeros, STOPGAP(moss-user3)) and user5 (the probe table) as before
struct DrawSpec {
    const char* name;
    int type;
    const char* carrier;
    bool task;               // (task + mesh on the type's draw list (Moss); else mesh-only, indirect on `indirect`'s head)
    const char* indirect;    // (a kBufs name)
    uint32_t indirect_off;   // (the prepass's and the colour pass's record: its byte offset in `indirect`)
    int cascade_off[3];      // (per sun cascade the record its cascade draw reads; -1: not drawn in that cascade)
    std::vector<BindSpec> blocks, storage;
    const char* cascade = nullptr;   // (the cascades' own list (kBufs name): their records and their instance storage)
};
constexpr int kNo = -1;
/// The drawers' records (C, the drawer classes' draw methods; each class's vtable holds its name methods ("Leaf" /
/// "FoliageLeaf" f_82c021b0 / f_82c021c0 at 0x84b41f98) and, after them, its draw method). A draw method
/// takes the pass from the render context: in the zonly / depthshadow layer passes ([ctx+0x39] 1 or 8) the cascade
/// [ctx+0x64] picks the record, in every other pass the record is the main one. Its DrawMeshTasksIndirect address is the
/// list block's GPU address ([block+0x80], the current copy) plus 16 x the record:
///   Leaf      0x801a46a0: record = cascade + 1 for cascades 0..2 (csinc at 0x801a4718), else 0;
///   LeafNear  0x801a4090: cascades 0..2 return before drawing (0x801a40fc); else record 4 (+0x40, 0x801a42f0);
///   Stalk     0x801a4a30: cascade 0 -> record 1, 1 -> record 2, 2 returns (0x801a4abc); else record 0;
///   Flower    0x801a43e0: cascade 2 returns (0x801a4464); else the list's one record (+0, 0x801a4594).
/// Moss (0x82c024f0) and Turf (0x82c03470) have no cascade program in their carriers (Moss has no program 1;
/// Turf has DisableTurfShdw). The UboCtx each binds (name 9) is copy [record-or-cascade index] of the ubo object's copies,
/// see Foliage::kCtxCopyWord
const std::vector<DrawSpec>& draw_specs() {
    static const std::vector<DrawSpec> s = {
        // (Stone, 0x82c02bc0: task + mesh on the Stone list like Moss; in the zonly / depthshadow passes it binds UboCtx
        // copy cascade + 1 for cascades 0..2 (csinc at 0x82c02c20), so it draws in all three; name 0xb = the 0x1000 block
        // [[g_84e42540]+0x120]+0x360. Kokiri drawlog: prepass 116a3b54 (seq 361, before Moss 373), cascades 0af26971 x3
        // (copies 0x147820000 / 0x147820e00 / 0x147830000), colour 494b9757 (1247, before Moss 1252). The record offsets
        // are unused (a task kind draws on its pass's task header))
        {"Stone", 8, "Stone", true, nullptr, 0, {0, 0, 0},
         {{0, "gsys_user0", Src::Ctx}, {0, "gsys_user2", Src::StoneParam}},
         {{0, "gsys_user4", Src::Header, 8}, {0, "gsys_user6", Src::List, 8}}},
        {"Moss", 6, "Moss", true, nullptr, 0, {kNo, kNo, kNo},
         {{0, "gsys_user0", Src::Ctx}, {0, "gsys_user2", Src::MossParam}},
         {{0, "gsys_user4", Src::Header, 6}, {0, "gsys_user6", Src::List, 6}}},
        // (Forest, foliage_forest_draw 0x82c01af0: task + mesh on the Forest list (DrawMeshTasksIndirect on record 0,
        // 0x82c01cac..0x82c01d14); gate [[g_84e42540]+0x31] bit 3 set, +0x142 bit 0 clear, +0x2b1 bit 3 clear, the type-9
        // file flag [obj338+0xe70] == 1; it returns in the zonly (1) and depthshadow (8) passes (0x82c01b6c..): no cascade.
        // Binds name 9 = UboCtx copy 0, 0xb = the 0x5400 block (mgr+0x4f8), 4 = obj338+0x1b0, 5 = obj338+0xea0 (the
        // header), 7 = obj338+0xf70 (the list). HyruleField_Child blockdump: prepass 8150e8e2866d4df9, colour 30dcbaf546843b46)
        {"Forest", 9, "Forest", true, nullptr, 0, {kNo, kNo, kNo},
         {{0, "gsys_user0", Src::Ctx}, {0, "gsys_user2", Src::ForestParam}},
         {{0, "gsys_user4", Src::Header, 9}, {0, "gsys_user6", Src::List, 9}}},
        // (turf4 / turf1: their instance buffer as storage gsys_user6 (C: the Kokiri drawlog's s7.0); no cascade draw
        // (DisableTurfShdw))
        {"Turf4", 7, "Turf", false, "SsboMeshPlacement4", 0, {kNo, kNo, kNo},
         {{0, "gsys_user0", Src::Ctx}, {0, "gsys_user2", Src::TurfParam}, {0, "gsys_environment", Src::Env}},
         {{0, "gsys_user6", Src::Buf, -1, "SsboMeshPlacement4"}}},
        {"Turf1", 7, "Turf1", false, "SsboMeshPlacement1", 0, {kNo, kNo, kNo},
         {{0, "gsys_user0", Src::Ctx}, {0, "gsys_user2", Src::TurfParam}, {0, "gsys_environment", Src::Env}},
         {{0, "gsys_user6", Src::Buf, -1, "SsboMeshPlacement1"}}},
        // (Undergrowth4's draws. The blocks by the carriers' names = the drawlog's banks: leaf / leaf_near mesh c5
        // gsys_user2 = the 0xa280 block, c6 gsys_user1 = the 0x4000 block; stalk c5 gsys_user0 = UboCtx, c6 gsys_user2 =
        // 0xa280, c7 gsys_user3 = the ShootBranch 0x1800; flower c5 gsys_user0 = UboCtx, c6 gsys_user2 = the 0x6000 block.
        // Storage gsys_user6 = the instance buffer (s7.2). The leaf list's five records and the stalk list's three
        // (f_80c57cd0 / f_80c571b0): see above. The Kokiri drawlog agrees: leaf x3 cascades, leaf_near none, stalk x2,
        // flower x2)
        {"Leaf", 4, "Leaf", false, "SsboMeshPlacement_Leaf", 0x00, {0x10, 0x20, 0x30},
         {{0, "gsys_user0", Src::Ctx}, {0, "gsys_user2", Src::LeafA280}, {0, "gsys_user1", Src::Leaf4000}},
         {{0, "gsys_user6", Src::Buf, -1, "SsboMeshPlacement_Leaf"}}},
        {"LeafNear", 4, "LeafNear", false, "SsboMeshPlacement_Leaf", 0x40, {kNo, kNo, kNo},
         {{0, "gsys_user0", Src::Ctx}, {0, "gsys_user2", Src::LeafA280}, {0, "gsys_user1", Src::Leaf4000}},
         {{0, "gsys_user6", Src::Buf, -1, "SsboMeshPlacement_Leaf"}}},
        {"Stalk", 4, "Stalk", false, "SsboMeshPlacement_Stalk", 0x00, {0x10, 0x20, kNo},
         {{0, "gsys_user0", Src::Ctx}, {0, "gsys_user2", Src::LeafA280}, {0, "gsys_user3", Src::ShootBranch}},
         {{0, "gsys_user6", Src::Buf, -1, "SsboMeshPlacement_Stalk"}}},
        {"Flower", 4, "Flower", false, "FoliageSsboFlower", 0x00, {0x00, 0x00, kNo},
         {{0, "gsys_user0", Src::Ctx}, {0, "gsys_user2", Src::Flower6000}},
         {{0, "gsys_user6", Src::Buf, -1, "FoliageSsboFlower"}}},
        // (the impostors. low_tree_impostor 0x801a60f0 (guard: mgr [[g_84e42540]+0x120] flags +4 bit 2), its
        // shoot leaves 0x801a6720 (bit 1), ornament_impostor 0x801a6410 (bit 0); each needs its type's file flag / count
        // (LowTree +0x630 / +0x648, Ornament +0x678 / +0x690). Each binds name 9 = UboCtx copy w23 (cascade + 1 in passes
        // 1 / 8 for cascades 0..2 (csinc 0x801a6178), else 0), name 3 = the node pool mgr+0x18, name 7 = its instance list
        // (a + shadow x 0x210 + 0x358 / +0x2a8 / +0x1f8) and outside the depth passes names 0xa (+0x250, the 0x4000 block)
        // and 0xb (+0x1b8, the 0xa280 block); DrawMeshTasksIndirect at the list's [+0x80] + 16 x w23, so record 0 in the
        // prepass and colour pass, records 1..3 of the shadow list in cascades 0..2. Kokiri drawlog: prepass shootleaf (seq
        // 703), ornament (706), low_tree (719); each cascade low_tree, ornament, shootleaf)
        {"LowTreeImpostor", 2, "LowTree_Impostor", false, "MP_ShootBranch_LowTree", 0x00, {0x10, 0x20, 0x30},
         {{0, "gsys_user0", Src::Ctx}, {0, "gsys_user2", Src::LeafA280}, {0, "gsys_user1", Src::Leaf4000}},
         {{0, "gsys_user6", Src::Buf, -1, "MP_ShootBranch_LowTree"}, {0, "gsys_user2", Src::Buf, -1, "SsboNodeTree"}},
         "MP_ShootBranch_LowTree_Shadow"},
        {"OrnamentImpostor", 3, "Ornament_Impostor", false, "MP_ShootLeaf_Ornament", 0x00, {0x10, 0x20, 0x30},
         {{0, "gsys_user0", Src::Ctx}, {0, "gsys_user2", Src::LeafA280}, {0, "gsys_user1", Src::Leaf4000}},
         {{0, "gsys_user6", Src::Buf, -1, "MP_ShootLeaf_Ornament"}, {0, "gsys_user2", Src::Buf, -1, "SsboNodeTree"}},
         "MP_ShootLeaf_Ornament_Shadow"},
        {"LowTreeShootLeafImpostor", 2, "LowTree_ImpostorShootLeaf", false, "MP_ShootLeaf_LowTree", 0x00, {0x10, 0x20, 0x30},
         {{0, "gsys_user0", Src::Ctx}, {0, "gsys_user2", Src::LeafA280}, {0, "gsys_user1", Src::Leaf4000}},
         {{0, "gsys_user6", Src::Buf, -1, "MP_ShootLeaf_LowTree"}, {0, "gsys_user2", Src::Buf, -1, "SsboNodeTree"}},
         "MP_ShootLeaf_LowTree_Shadow"},
    };
    return s;
}
/// ZOO-ONLY (foliage.h Foliage::Sort): the lists the draws read in the order the appends left, with the layouts
/// the drawing mesh stages read (the IR of the Kokiri carriers' stages, meshtool on ZOO_DUMP_STAGES; code keys below; the
/// producers' clamps give the capacities). Records sorts first, each before the Index sorts into it (`of`)
struct SortSpec {
    const char* buf;
    Foliage::Sort::Key key;
    uint32_t count_word;
    int32_t limit_word;
    uint32_t arr, cap, recs, stride, rcap;
    int32_t self_word = -1;
    const char* of = nullptr;   // (an Index array into a Records sort of the same buffer: remapped through it)
};
const std::vector<SortSpec>& sort_specs() {
    using K = Foliage::Sort::Key;
    static const std::vector<SortSpec> s = {
        // (turf4 / turf1 colour 354dde838352c262 / b509ae330829ce02, prepass a8370ece30f3eb42 / ac8b839aadfe397f: record 0's
        // count (word 3), instance wg x 16 + lane / 2 at +0x10 + 0x30 x i (fields +0x14..+0x3c), clamped to 0x21c00)
        {"SsboMeshPlacement4", K::Records, 3, -1, 0, 0, 0x10, 12, 0x21c00},
        {"SsboMeshPlacement1", K::Records, 3, -1, 0, 0, 0x10, 12, 0x21c00},
        // (flower e3fc8fcf540f7a48 / 04de48c28fb15a55 / cascade b1ae3a82b168426b: the one record's count, +0x10 + 0x30 x i;
        // 0x5000 instances (cull_list_flower_create))
        {"FoliageSsboFlower", K::Records, 3, -1, 0, 0, 0x10, 12, 0x5000},
        // (stalk d38b0d52a94ab5a8 / 41f04d67fd5aa4d5: record 0 = instance i < count (word 3) and < the set member (word
        // 12, 0xa000) at +0x50040 + 0x30 x i; record word 1 is the parent stalk's index into the same records (read when
        // below the count, IR v101 >= v75); cascade c74d8a29d9aaa03a: copy 1 (cascade 0) count word 7, indices at +0x40;
        // copy 2 word 11, indices at +0x28040 (0xa000 each))
        {"SsboMeshPlacement_Stalk", K::Records, 3, 12, 0, 0, 0x50040, 12, 0xa000, 1},
        {"SsboMeshPlacement_Stalk", K::Index, 7, -1, 0x40, 0xa000, 0x50040, 12, 0xa000, -1, "SsboMeshPlacement_Stalk"},
        {"SsboMeshPlacement_Stalk", K::Index, 11, -1, 0x28040, 0xa000, 0x50040, 12, 0xa000, -1, "SsboMeshPlacement_Stalk"},
        // (leaf c9ef41badee35012 / 2c90c8cbedf50657: record 0's count (word 3, UMin 0x37000), index i at +0x97060, the
        // instance (index < word 20) at +0x173060 + 0x40 x index; leaf_near 73f4d0a5847272ca / 32423793502c71e7: record 4
        // (word 19), indices at +0x96060 (0x400); cascade 5c93e3f11d52471d: words 7 / 11 / 15, indices at +0x60 /
        // +0x32060 / +0x64060 (0xc800 each))
        {"SsboMeshPlacement_Leaf", K::Index, 3, -1, 0x97060, 0x37000, 0x173060, 16, 0x37000},
        {"SsboMeshPlacement_Leaf", K::Index, 19, -1, 0x96060, 0x400, 0x173060, 16, 0x37000},
        {"SsboMeshPlacement_Leaf", K::Index, 7, -1, 0x60, 0xc800, 0x173060, 16, 0x37000},
        {"SsboMeshPlacement_Leaf", K::Index, 11, -1, 0x32060, 0xc800, 0x173060, 16, 0x37000},
        {"SsboMeshPlacement_Leaf", K::Index, 15, -1, 0x64060, 0xc800, 0x173060, 16, 0x37000},
        // (the impostors' colour lists, low_tree_impostor 66c494fe4cfa930b / c97976573bc0588d, ornament 463f42630fce83a0 /
        // 124d0223201dd752, shoot leaves 3d33bb73d3deee34 / fa2e135eda00d7c1: record 0's count, +0x4b040 + 0x40 x i (the
        // lists' sizes give 0x10000 / 0x1000 / 0x1400 instances))
        {"MP_ShootLeaf_LowTree", K::Records, 3, -1, 0, 0, 0x4b040, 16, 0x10000},
        {"MP_ShootBranch_LowTree", K::Records, 3, -1, 0, 0, 0x4b040, 16, 0x1000},
        {"MP_ShootLeaf_Ornament", K::Records, 3, -1, 0, 0, 0x4b040, 16, 0x1400},
        // (their cascade lists, d697c8d47344648d / 64cd30b2d42e4d36 / 214df803d2345913: copy 1..3 (cascade 0..2) count
        // words 7 / 11 / 15, indices at +0x40 / +0x19040 / +0x32040 (0x6400 each) into +0x4b040 + 0x40 x index)
        {"MP_ShootLeaf_LowTree_Shadow", K::Index, 7, -1, 0x40, 0x6400, 0x4b040, 16, 0x10000},
        {"MP_ShootLeaf_LowTree_Shadow", K::Index, 11, -1, 0x19040, 0x6400, 0x4b040, 16, 0x10000},
        {"MP_ShootLeaf_LowTree_Shadow", K::Index, 15, -1, 0x32040, 0x6400, 0x4b040, 16, 0x10000},
        {"MP_ShootBranch_LowTree_Shadow", K::Index, 7, -1, 0x40, 0x6400, 0x4b040, 16, 0x1000},
        {"MP_ShootBranch_LowTree_Shadow", K::Index, 11, -1, 0x19040, 0x6400, 0x4b040, 16, 0x1000},
        {"MP_ShootBranch_LowTree_Shadow", K::Index, 15, -1, 0x32040, 0x6400, 0x4b040, 16, 0x1000},
        {"MP_ShootLeaf_Ornament_Shadow", K::Index, 7, -1, 0x40, 0x6400, 0x4b040, 16, 0x1400},
        {"MP_ShootLeaf_Ornament_Shadow", K::Index, 11, -1, 0x19040, 0x6400, 0x4b040, 16, 0x1400},
        {"MP_ShootLeaf_Ornament_Shadow", K::Index, 15, -1, 0x32040, 0x6400, 0x4b040, 16, 0x1400},
    };
    return s;
}
int buf_index(const std::vector<Foliage::Buf>& bufs, const char* name) {
    for (size_t i = 0; i < bufs.size(); i++)
        if (bufs[i].name == name) return (int)i;
    return -1;
}
}  // namespace

bool volume_fog_height_map(const Romfs& romfs, const std::string& banc, int layer, float out[8], std::string& why) {
    // (scene_env_height_map_params_b 0x8048f4e0: no FtxbName: zeros. p0 = (min.X, min.Z, Ymin, SizePerTexel), p1 = (1 / (max.X
    // - min.X), 1 / (max.Z - min.Z), Ymax - Ymin, float(i << 2)); with MultiLayeredMapHeight the entry i (the first whose Z
    // is below the player's height (the run's layer here)) gives (Ymin, Ymax) = (entry.X, entry.Y), else the box's Y)
    std::fill(out, out + 8, 0.0f);
    BymlNode root;
    if (!read_byml(romfs, "Banc/GameBancParam/" + banc + ".game__banc__GameBancParam.bgyml", root, why)) return false;
    const BymlNode* h = root.get("HeightMapParam");
    if (!h) return why = "GameBancParam " + banc + ": no HeightMapParam", true;
    const BymlNode *mn = h->get("BoundingBoxMin"), *mx = h->get("BoundingBoxMax"), *sz = h->get("SizePerTexel"), *nm = h->get("FtxbName");
    if (!nm || nm->str.empty()) return why = "GameBancParam " + banc + ": no FtxbName", true;
    if (!mn || !mx || !sz) return why = "GameBancParam " + banc + ": HeightMapParam incomplete", false;
    const float x0 = num_of(mn->get("X"), 0), z0 = num_of(mn->get("Z"), 0), x1 = num_of(mx->get("X"), 0), z1 = num_of(mx->get("Z"), 0);
    float y0 = num_of(mn->get("Y"), 0), y1 = num_of(mx->get("Y"), 0);
    int i = 0;
    if (const BymlNode* ml = h->get("MultiLayeredMapHeight"); ml && !ml->items.empty()) {
        if (layer < 0 || layer >= (int)ml->items.size()) return why = "GameBancParam " + banc + ": no MultiLayeredMapHeight entry " + std::to_string(layer), false;
        i = layer;
        y0 = num_of(ml->items[i].get("X"), 0), y1 = num_of(ml->items[i].get("Y"), 0);
    }
    const float v[8] = {x0, z0, y0, (float)sz->num, 1.0f / (x1 - x0), 1.0f / (z1 - z0), y1 - y0, (float)(i << 2)};
    std::memcpy(out, v, sizeof v);
    return true;
}

bool height_map_name(const Romfs& romfs, const std::string& banc, std::string& ftxb, std::string& why) {
    ftxb.clear();
    BymlNode root;
    if (!read_byml(romfs, "Banc/GameBancParam/" + banc + ".game__banc__GameBancParam.bgyml", root, why)) return false;
    const BymlNode* h = root.get("HeightMapParam");
    const BymlNode* nm = h ? h->get("FtxbName") : nullptr;
    if (!nm || nm->str.empty()) return why = "GameBancParam " + banc + (h ? ": no FtxbName" : ": no HeightMapParam"), true;
    ftxb = nm->str;
    return true;
}

const std::vector<uint8_t>* Foliage::block(Src s) const {
    switch (s) {
    case Src::TurfParam: return &turf_params;
    case Src::MossParam: return &moss_params;
    case Src::StoneParam: return &stone_params;
    case Src::ForestParam: return &forest_params;
    case Src::ShootLeaf: return &shoot_leaf;
    case Src::ShootBranch: return &shoot_branch;
    case Src::LeafA280: return &leaf_a280;
    case Src::Leaf4000: return &leaf_4000;
    case Src::Flower6000: return &flower_6000;
    default: return nullptr;
    }
}

bool Foliage::load(Device& dev, Pool& pool, ProgramCache& programs, Assets& assets, const std::string& banc_main, const FoliageOptions& o,
                   std::vector<std::string>& notes, std::string& error) {
    unload();
    dev_ = &dev, pool_ = &pool;
    if (!(sharcb_ = assets.sharcb("Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "FoliageShader.sharcb", error))) return false;
    const size_t slash = banc_main.find('/');
    if (slash == std::string::npos) return error = "foliage: the banc " + banc_main + " has no folder", false;
    const std::string folder = banc_main.substr(0, slash), banc = banc_main.substr(slash + 1);
    // (the draw list: foliage_draw_list_unified variation 0 = VFC_TYPE 0, no grass cut, no projection-shadow update, no
    // gather query)
    if (!load_foliage_compute(dev, pool, assets, "foliage_draw_list_unified", {}, 0x53caac5f38279735ull, draw_list, error)) return false;
    if (draw_list.ubo < 4 || draw_list.ssbo < 4 || draw_list.local[0] != 128)
        return error = "foliage_draw_list_unified 0: not the captured layout (4 ubo, 4 ssbo, 128 threads)", false;

    // (1. the placement kinds: the grid files of the banc's own scene (foliage_placement_file_load's path), types 4..9
    // (UboBindless gUnitGridPlacements order); which are wanted. The game counts every placement file the scene has
    // (C: the HyruleField_Child capture's cSubgroupsPerType counts Undergrowth8 (612 cells, 20 subgroups), which nothing
    // draws), so Undergrowth8 is loaded and culled into its list without a draw)
    const bool want[kTypes] = {false, false, o.units, o.units, o.undergrowth4, true, o.moss, o.turf, o.stone, o.forest};
    auto read_grid = [&](int t, std::vector<uint8_t>& file) {
        const std::string rel = "Foliage/Placement/Scene/" + folder + "/" + banc + "." + banc + "." + kTypeName[t] + ".flnt.zs";
        std::string why;
        if (!assets.romfs->read(rel, file, &why)) return notes.push_back(std::string(kTypeName[t]) + ": no placement file (" + rel + ")"), false;
        // (the grid layout: 4, n cells, 6 floats, keys, firsts, total, 12-byte records)
        uint32_t four = 0, n = 0, total = 0;
        if (file.size() >= 8) std::memcpy(&four, file.data(), 4), std::memcpy(&n, file.data() + 4, 4);
        const uint64_t at_total = 0x20 + 8ull * n;
        if (four != 4 || at_total + 4 > file.size()) return notes.push_back(std::string(kTypeName[t]) + ": not a grid placement file (" + rel + ")"), false;
        std::memcpy(&total, file.data() + at_total, 4);
        if (at_total + 4 + 12ull * total > file.size()) return notes.push_back(std::string(kTypeName[t]) + ": records past the file (" + rel + ")"), false;
        files[t].cells = n, files[t].records = total, files[t].bytes = (uint32_t)file.size();
        char line[300];
        std::snprintf(line, sizeof line, "%s: %s, %u cells, %u records (%u bytes)", kTypeName[t], rel.c_str(), n, total, (uint32_t)file.size());
        notes.push_back(line);
        return true;
    };
    // (2. per kind, the CPU work the game does per kind: its parameter blocks; false: the kind is left out (a note says why))
    std::string ftxb, desc;
    auto height_map = [&](const char* kind) {   // (Turf and Undergrowth4 sample cHeightMap with env 0x390 / 0x3a0)
        if (height_map_on) return true;
        std::string why;
        if (!height_map_params(*assets.romfs, banc, this->height_map, ftxb, why)) return notes.push_back(std::string(kind) + ": not drawn: " + why), false;
        if ((height_id = upload_store_texture(dev, pool, assets, ftxb, height_image, desc, why)) < 0)
            return notes.push_back(std::string(kind) + ": not drawn: the height map " + ftxb + ": " + why), height_id = -1, false;
        height_map_on = true;
        char line[200];
        std::snprintf(line, sizeof line, "height map %s %s, env 0x390 (%g, %g, %g, %g) 0x3a0 (%g, %g, %g, %g)", ftxb.c_str(), desc.c_str(),
                      this->height_map[0], this->height_map[1], this->height_map[2], this->height_map[3], this->height_map[4], this->height_map[5],
                      this->height_map[6], this->height_map[7]);
        notes.push_back(line);
        return true;
    };
    bool on[kTypes] = {};
    std::vector<uint8_t> file_bytes[kTypes];
    // (the unit kinds LowTree / Ornament (types 2 / 3): foliage_unit_placement_file_load (0x80c63b80) formats
    // "Foliage/Placement/%s/%s.%s.flnt" (0x83e21963) with the scene folder, the banc and the kind (the table at 0x83f0ffe0);
    // cull_task_block_fill builds their blocks with the param ids of the ShootBranch (LowTree) / ShootLeaf (Ornament) sets)
    if (o.units) {
        std::string why;
        std::vector<std::string> branch, leaf, branch_trees, leaf_trees;
        if (!res_set(*assets.romfs, "Foliage/ResShootBranch", "game__foliage__ResShootBranch.bgyml", branch, why) ||
            !res_set(*assets.romfs, "Foliage/ResShootLeaf", "game__foliage__ResShootLeaf.bgyml", leaf, why) ||
            !res_set(*assets.romfs, "Foliage/ResNodeTreeShootBranch", "game__foliage__ResNodeTreeShootBranch.bgyml", branch_trees, why) ||
            !res_set(*assets.romfs, "Foliage/ResNodeTreeShootLeaf", "game__foliage__ResNodeTreeShootLeaf.bgyml", leaf_trees, why))
            notes.push_back("LowTree / Ornament: not loaded: " + why);
        else {
            char line[160];
            std::snprintf(line, sizeof line, "foliage sets (Pack/Foliage.pack order): ResShootBranch %zu, ResShootLeaf %zu, ResNodeTreeShootBranch %zu, ResNodeTreeShootLeaf %zu",
                          branch.size(), leaf.size(), branch_trees.size(), leaf_trees.size());
            notes.push_back(line);
            res_set_check(*assets.romfs, leaf, leaf_trees, o.shoot_leaf, 0x80, 0x40, "ResShootLeaf", notes);
            res_set_check(*assets.romfs, branch, branch_trees, o.shoot_branch, 0, 0x30, "ResShootBranch", notes);
            for (int t = 2; t <= 3; t++) {
                std::string rel;
                uint32_t n = 0;
                if (!unit_block_port(*assets.romfs, "Scene/" + folder, banc, (uint32_t)(t - 2), t == 2 ? branch : leaf, file_bytes[t], n, notes, rel, why)) {
                    notes.push_back(std::string(kTypeName[t]) + ": no unit block (" + rel + "): " + why);
                    continue;
                }
                files[t].cells = n, files[t].records = n, files[t].bytes = (uint32_t)file_bytes[t].size();
                on[t] = true;
            }
        }
    }
    for (int t = 4; t < kTypes; t++) {
        if (!want[t] || !read_grid(t, file_bytes[t])) continue;
        std::string why;
        if (t == 6) {   // (Moss: gsys_user2 STOPGAP(foliage-blocks), captured; zeros without a capture)
            moss_params = o.moss_params;
            if (moss_params.empty()) notes.push_back("Moss: gsys_user2 (moss parameters) zeros: no capture given (not derived from files)");
            moss_params.resize(0x4800, 0);
        } else if (t == 8) {   // (Stone: cStoneParam from ResStoneList (stone_params_build))
            if (!stone_params_build(*assets.romfs, stone_params, why)) {
                notes.push_back("Stone: not drawn: " + why);
                continue;
            }
        } else if (t == 7) {   // (Turf: cTurfParam from ResTurfList (turf_params_build); the height map)
            if (!height_map("Turf")) continue;
            if (!turf_params_build(*assets.romfs, turf_params, why)) {
                notes.push_back("Turf: not drawn: " + why);
                continue;
            }
        } else if (t == 9) {   // (Forest: the 0x5400 block STOPGAP(forest-params), captured; not drawn without it)
            if (o.forest_params.empty()) {
                notes.push_back("Forest: not drawn: its 0x5400 block (vegetation_tex_param_block_pack 0x80cb3c40) is not derived and no capture gives it");
                continue;
            }
            forest_params = o.forest_params;
            forest_params.resize(0x5400, 0);
        } else if (t == 4) {   // (Undergrowth4: the height map; STOPGAP(foliage-blocks): the captured UboShootLeafParam, node pool, draw blocks)
            if (!height_map("Undergrowth4")) continue;
            if (o.shoot_leaf.empty() || o.node_pool.empty() || o.leaf_a280.empty() || o.leaf_4000.empty() || o.flower_6000.empty()) {
                notes.push_back("Undergrowth4: not drawn: UboShootLeafParam / the node pool / the leaf and flower blocks are not derived and no capture gives them");
                continue;
            }
        }
        on[t] = true;
    }
    // (the unit types' chain (impostor and leaf dispatches, impostor draws) needs what Undergrowth4's does
    // (STOPGAP(foliage-blocks), captured: UboShootLeafParam, the node pool with its ImpostorInfo slots (the impostor IR returns when the
    // pool's word at +0x6d808 is 0), the draw blocks) and, for the Ornament groups' t1, the height map. Without them the
    // unit blocks still go into the draw list as before)
    bool chain[kTypes];
    for (int t = 0; t < kTypes; t++) chain[t] = on[t];
    for (int t = 2; t <= 3; t++) {
        if (!on[t]) continue;
        if (o.shoot_leaf.empty() || o.node_pool.empty() || o.leaf_a280.empty() || o.leaf_4000.empty())
            chain[t] = false, notes.push_back(std::string(kTypeName[t]) + ": impostors not drawn: UboShootLeafParam / the node pool / the draw blocks are not derived and no capture gives them");
        else if (!height_map(kTypeName[t]))
            chain[t] = false;
    }
    shoot_leaf = o.shoot_leaf, shoot_branch = o.shoot_branch;
    shoot_leaf.resize(0x4880, 0), shoot_branch.resize(0x1800, 0);
    leaf_a280 = o.leaf_a280, leaf_4000 = o.leaf_4000, flower_6000 = o.flower_6000;
    leaf_a280.resize(0xa280, 0), leaf_4000.resize(0x4000, 0), flower_6000.resize(0x6000, 0);

    // (3. the draws: per kind its carrier's programs; a type whose carriers do not all load is left out)
    for (const DrawSpec& ds : draw_specs()) {
        if (!chain[ds.type]) continue;
        auto k = std::make_unique<Kind>();
        k->name = ds.name, k->type = ds.type, k->task = ds.task;
        k->carrier.mesh_programs = true;
        k->carrier.depth_slots = {SLOT_ZPREPASS, SLOT_DEPTHSHADOW};
        LoadStats ls;
        const std::string model = std::string("Model/Foliage.Foliage") + ds.carrier + ".bfres.zs";
        if (!k->carrier.load(dev, pool, programs, assets, model, SLOT_MATERIAL, ls, error)) return error = "foliage: " + model + ": " + error, false;
        std::string why;
        if (k->carrier.draws.empty()) {
            for (const auto& [r, c] : ls.skipped_detail) why += (why.empty() ? "" : "; ") + r;
            why = model + " gives no draw (" + why + ")";
        } else if (ds.task == !k->carrier.draws[0].prog->task) why = std::string(ds.task ? "its program has no task stage" : "its program has a task stage");
        if (!why.empty()) {
            notes.push_back(std::string(kTypeName[ds.type]) + ": not drawn: " + ds.name + ": " + why);
            k->carrier.unload();
            chain[ds.type] = false;
            if (ds.type >= 4) on[ds.type] = false;   // (a unit type keeps its unit block in the draw list)
            continue;
        }
        const Draw& d = k->carrier.draws[0];
        k->material = &d;
        k->prepass = d.depth[0] >= 0 ? &k->carrier.depth_draws[d.depth[0]] : nullptr;
        const bool casts = ds.cascade_off[0] >= 0 || ds.cascade_off[1] >= 0 || ds.cascade_off[2] >= 0;
        k->shadow = casts && d.depth[1] >= 0 ? &k->carrier.depth_draws[d.depth[1]] : nullptr;
        for (const BindSpec& b : ds.blocks) k->blocks.push_back({0, b.name, b.src, b.type, -1});
        for (const BindSpec& b : ds.storage) k->storage.push_back({0, b.name, b.src, b.type, -1});
        k->storage.push_back({0, "gsys_user3", Src::User3}), k->storage.push_back({0, "gsys_user5", Src::User5});
        char line[400];
        std::snprintf(line, sizeof line, "%s: %s program 0 mesh %016llx fragment %016llx%s%s", ds.name, d.model->name.c_str(), (unsigned long long)d.prog->ms.key,
                      (unsigned long long)d.prog->fs.key, d.prog->task ? " task " : "",
                      d.prog->task ? [&] { char b[64]; std::snprintf(b, sizeof b, "%016llx (%u threads, payload %u words)", (unsigned long long)d.prog->ts.key, d.prog->task_threads, d.prog->task_payload_words); return std::string(b); }().c_str() : "");
        std::string l2 = line;
        if (k->prepass) { char b[40]; std::snprintf(b, sizeof b, "; prepass mesh %016llx", (unsigned long long)k->prepass->prog->ms.key); l2 += b; }
        else l2 += "; no prepass program";
        if (k->shadow) { char b[40]; std::snprintf(b, sizeof b, "; cascade mesh %016llx", (unsigned long long)k->shadow->prog->ms.key); l2 += b; }
        notes.push_back(l2);
        // (what the carrier's stages read by name, for the tables: storage and blocks name@nvn stage:location)
        std::string st, bl;
        for (size_t j = 0; j < d.info.storage.size(); j++)
            for (size_t c = 0; c < d.model->columns.size() && c < 3; c++)
                if (d.info.storage[j][c] >= 0) st += " " + d.model->storage_buffers.at(j) + "@" + std::to_string(d.model->columns[c]) + ":" + std::to_string(d.info.storage[j][c]);
        for (size_t j = 0; j < d.info.blocks.size(); j++)
            for (size_t c = 0; c < d.model->columns.size() && c < 3; c++)
                if (d.info.blocks[j][c] >= 0) bl += " " + d.model->blocks.at(j).name + "@" + std::to_string(d.model->columns[c]) + ":" + std::to_string(d.info.blocks[j][c]);
        notes.push_back(std::string(ds.name) + ": storage" + st + "; blocks" + bl);
        kinds.push_back(std::move(k));
    }
    // (a type left out by one of its carriers: its other kinds too)
    for (size_t i = kinds.size(); i-- > 0;)
        if (!chain[kinds[i]->type]) kinds[i]->carrier.unload(), kinds.erase(kinds.begin() + (long)i);
    if (kinds.empty() && !on[2] && !on[3]) return true;

    // (4. the files: uploaded as is (the unit kinds: their blocks))
    for (int t = 2; t < kTypes; t++) {
        if (!on[t]) continue;
        File& f = files[t];
        if (!dev.make_buffer(granules(file_bytes[t].size()), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true, f.buf)) return error = "foliage: no file buffer", false;
        std::memset(f.buf.map, 0, f.buf.size);
        std::memcpy(f.buf.map, file_bytes[t].data(), file_bytes[t].size());
        f.guest = pool.map_storage(f.buf);
    }
    // (5. the dispatch groups of the types drawn; their buffers)
    std::vector<const DispatchSpec*> ds_on;
    for (const DispatchSpec& s : dispatch_specs())
        if (chain[s.type]) ds_on.push_back(&s);
    auto use_buf = [&](const char* name) {
        int i = buf_index(bufs, name);
        if (i >= 0) return i;
        for (const BufSpec& b : kBufs)
            if (std::strcmp(b.name, name) == 0) {
                Buf nb;
                nb.name = b.name, nb.bytes = b.bytes, nb.head = b.head, nb.set_word = b.set_word, nb.set_value = b.set_value, nb.records = b.records;
                if (b.init == Init::TransState) {   // (cull_scene_blocks_init's fill, see kBufs)
                    nb.init.resize(b.bytes);
                    const uint32_t e[4] = {0, 0xffffffffu, 0xffffffffu, 0x3f800000u};
                    for (uint32_t at = 0; at + 16 <= b.bytes; at += 16) std::memcpy(nb.init.data() + at, e, 16);
                }
                bufs.push_back(nb);
                return (int)bufs.size() - 1;
            }
        return -1;
    };
    auto resolve = [&](const BindSpec& s, Bind& b) {
        b.slot = s.slot, b.name = s.name, b.src = s.src, b.type = s.type, b.off = s.off;
        if (s.src == Src::Buf && (b.buf = use_buf(s.buf)) < 0) return error = std::string("foliage: no buffer ") + s.buf, false;
        return true;
    };
    for (const DispatchSpec* s : ds_on) {
        auto d = std::make_unique<Dispatch>();
        d->what = s->what;
        d->program = s->program, d->type = s->type;
        for (const auto& [name, value] : s->options) {
            if (name == "STEP") d->step = (uint32_t)std::atoi(value.c_str());
            if (name == "IS_DEPTH_SHADOW") d->shadow = (uint32_t)std::atoi(value.c_str());
        }
        if (!load_foliage_compute(dev, pool, assets, s->program, s->options, s->key, d->prog, error, &d->variation)) return false;
        if (!resolve(s->indirect, d->indirect)) return false;
        for (auto [from, to] : {std::pair{&s->ubo, &d->ubo}, {&s->ssbo, &d->ssbo}, {&s->tex, &d->tex}})
            for (const BindSpec& b : *from) {
                to->emplace_back();
                if (!resolve(b, to->back())) return false;
            }
        dispatches.push_back(std::move(d));
    }
    for (size_t ki = 0; ki < kinds.size(); ki++) {
        Kind& k = *kinds[ki];
        const DrawSpec* ds = nullptr;
        for (const DrawSpec& x : draw_specs())
            if (k.name == x.name) ds = &x;
        for (size_t i = 0; i < k.storage.size() && i < ds->storage.size(); i++)
            if (ds->storage[i].src == Src::Buf && !resolve(ds->storage[i], k.storage[i])) return false;
        if (ds->indirect && (k.indirect_buf = use_buf(ds->indirect)) < 0) return error = std::string("foliage: no buffer ") + ds->indirect, false;
        k.indirect_off = ds->indirect_off;
        if (ds->cascade && (k.cascade_buf = use_buf(ds->cascade)) < 0) return error = std::string("foliage: no buffer ") + ds->cascade, false;
        for (int c = 0; c < 3; c++) k.cascade_off[c] = ds->cascade_off[c];
    }
    if (const int i = buf_index(bufs, "SsboNodeTree"); i >= 0) {   // (STOPGAP(foliage-blocks): the captured pool (its slot order not traced))
        bufs[i].init = o.node_pool;
        bufs[i].init.resize(bufs[i].bytes, 0);
    }

    // (6. the fixed buffer: headers and lists of every type (a list the program might touch is a real one), the
    // interaction buffers, the draws' zero storage, the task headers and pools, the chain's buffers)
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
    for (Buf& b : bufs) b.off = take(b.bytes);
    for (auto& k : kinds) {
        if (!k->task) continue;
        const Program& p = *k->material->prog;
        // (the prep step hands each frame's task workgroups their map entries and payloads from here: at most kMaxTasks
        // task workgroups (the list's entries: the program clamps its count to 2048, IR UMin32(.., 2048)))
        // (one header and pool per pass whose UboCtx copy differs: [0] copy 0, [1 + c] cascade c's copy c + 1)
        k->task_pool_bytes = 64 + 4 * kMaxTasks * (p.task_threads + p.task_payload_words);
        for (int i = 0; i < 4; i++) {
            if (i > 0 && (!k->shadow || k->cascade_off[i - 1] < 0)) continue;
            k->task_header[i] = take(64);
            k->task_pool[i] = take(k->task_pool_bytes);
        }
    }
    if (!dev.make_buffer(granules(at), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT, true,
                         fixed, true))
        return error = "foliage: no fixed buffer", false;
    std::memset(fixed.map, 0, fixed.size);
    fixed_guest = pool.map_storage(fixed);
    for (const Buf& b : bufs)
        if (!b.init.empty()) std::memcpy(fixed.map + b.off, b.init.data(), std::min<size_t>(b.init.size(), b.bytes));
    // (7. ZOO-ONLY: the sorts (Foliage::Sort). The lists of the drawn kinds whose buffers the chain has (sort_specs);
    // the task kinds' draw lists (Moss, Stone: the task stage reads entry `workgroup` of the type's list, +0x40;
    // the task workgroups are the head's word 0, the entries its word 3; 0x2800 fit the list); after the task steps
    // each task header's map ([header+0x10], words 0 placed, at most word 8: emit_spirv.h TASK_HEADER_*))
    sorts.clear();
    {
        uint64_t tmp_bytes = 0;
        uint32_t perm_n = 0;
        for (const SortSpec& sp : sort_specs()) {
            const int bi = buf_index(bufs, sp.buf);
            bool drawn = false;
            for (const auto& k : kinds) drawn |= (k->indirect_buf == bi || k->cascade_buf == bi);
            if (bi < 0 || !drawn) continue;
            Sort so;
            so.what = std::string(sp.buf) + " word " + std::to_string(sp.count_word);
            so.key = sp.key, so.list = bufs[bi].off, so.count_word = sp.count_word, so.limit_word = sp.limit_word;
            so.arr = sp.arr, so.cap = sp.key == Sort::Key::Records ? sp.rcap : sp.cap, so.recs = sp.recs, so.stride = sp.stride, so.rcap = sp.rcap;
            so.self_word = sp.self_word;
            if (sp.key == Sort::Key::Records) tmp_bytes = std::max<uint64_t>(tmp_bytes, 4ull * sp.rcap * sp.stride), perm_n = std::max(perm_n, sp.rcap);
            if (sp.of)
                for (size_t r = sorts.size(); r-- > 0;)
                    if (sorts[r].key == Sort::Key::Records && sorts[r].list == bufs[(size_t)buf_index(bufs, sp.of)].off) {
                        sorts[r].remap.push_back((int)sorts.size());
                        break;
                    }
            sorts.push_back(so);
        }
        for (const auto& k : kinds)
            if (k->task) {
                Sort so;
                so.what = k->name + " draw list";
                so.list = list_at[k->type], so.count_word = 0, so.limit_word = 3, so.arr = 0x40, so.cap = (kListBytes - 0x40) / 4;
                sorts.push_back(so);
            }
        for (const auto& k : kinds)
            if (k->task)
                for (int i = 0; i < 4; i++)
                    if (i == 0 || k->task_header[i]) {
                        Sort so;
                        so.what = k->name + " task map " + std::to_string(i);
                        so.task_map = true, so.list = k->task_header[i], so.count_word = 0, so.limit_word = 8;
                        so.cap = kMaxTasks * k->material->prog->task_threads;
                        sorts.push_back(so);
                    }
        if (tmp_bytes) {
            scratch_perm = (uint32_t)((tmp_bytes + 255) / 256 * 256);
            scratch_inv = scratch_perm + (perm_n * 4 + 255) / 256 * 256;
            if (!dev.make_buffer(scratch_inv + perm_n * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false, sort_scratch))
                return error = "foliage: no sort scratch buffer", false;
        }
        char line[160];
        std::snprintf(line, sizeof line, "ZOO-ONLY list sort: %zu lists sorted before the draws; scratch %.1f MB", sorts.size(),
                      sort_scratch.size / 1048576.0);
        notes.push_back(line);
    }
    for (int t = 2; t < kTypes; t++)   // (a header: the file's (the unit block's) address)
        if (on[t]) std::memcpy(fixed.map + header_at[t], &files[t].guest, 8);
    // (UboBindless (0x180 bytes, u1 of the draw list): gUnitBancPlacements[0..3] headers, ForWrite[0..3], gUnitGridPlacements[0..5] (types 4..9;
    // [5] +0xd0 the Forest header), gDrawLists[0..9] ([9] +0x170 the Forest list) (C, the HyruleField_Child capture))
    bindless.assign(0x180, 0);
    for (int t = 0; t < 4; t++) put64(bindless, 0x00 + 16 * t, fixed_guest + header_at[t]);
    for (int t = 2; t < 4; t++)
        if (on[t]) put64(bindless, 0x40 + 16 * t, files[t].guest);
    for (int t = 4; t < kTypes; t++) put64(bindless, 0x80 + 16 * (t - 4), fixed_guest + header_at[t]);
    for (int t = 0; t < kTypes; t++) put64(bindless, 0xe0 + 16 * t, fixed_guest + list_at[t]);
    // (cSubgroupsPerType: cumulative ends, ceil(cells / 32) a type, ceil(instances / 32) a unit type (C: the Kokiri
    // capture's 0, 0, 141, 286, 360, 360, 614, 652, 675, 675 are its files' cells / instances / 32; HyruleField_Child's
    // 0, 0, 0x86, 0x124, 0x1e5, 0x1f9, 0x30e, 0x3b0, 0x432, 0x48f count Undergrowth8 (20) and Forest (93)))
    uint32_t sub[kTypes] = {};
    for (int t = 2; t < kTypes; t++)
        if (on[t]) sub[t] = (files[t].cells + 31) / 32;
    uint32_t sum = 0;
    for (int t = 0; t < kTypes; t++) subgroups_end[t] = sum += sub[t];
    subgroups_end[kTypes] = sum;
    groups = (sum + 3) / 4;
    ctx_base = o.ctx;
    ctx_captured = !o.ctx.empty();
    ctx_base.resize(0x700, 0);
    if (!ctx_captured) notes.push_back("UboCtx: no capture; the traced words and the main frustum only (wind, LOD, interaction zero)");
    {
        // (P, the scene's ResFoliageScene: the getters read P's field unless its override flag is clear and P has a parent
        // (0x80588bb8); the samples' files have no $parent. Fields and offsets from foliage_scene_param_fields_visit
        // 0x82c091f0; defaults from the constructor f_80e53c90: +0x50 0x3eaa7efa, +0x54 4, +0x58 0.5, +0x5c 0.1, +0x60 / +0x64 0,
        // +0x68 50, +0x6c 1, +0x70 1 (int), +0x74 0.8)
        SceneParam& P = scene_param;
        float frost;
        const uint32_t frost_bits = 0x3eaa7efa;
        std::memcpy(&frost, &frost_bits, 4);
        P = SceneParam{};
        P.frost = frost;
        BymlNode root;
        std::string why;
        const std::string rel = "Foliage/ResFoliageScene/" + banc + ".game__foliage__ResFoliageScene.bgyml";
        if (read_byml(*assets.romfs, rel, root, why)) {
            P.file = rel;
            const auto f = [&](const char* k, float& v) {
                if (const BymlNode* n = root.get(k)) v = (float)n->num;
            };
            f("FrostEmissionRate", P.frost), f("GridSize", P.grid), f("ImpostorTransRate", P.imp), f("ImpostorTransRateNoShdw", P.imp_noshdw);
            f("LeafShadowMargin", P.margin), f("LeafShadowMarginEx", P.margin_ex), f("TurfDensity", P.turf_density), f("TurfFarPow", P.turf_far_pow);
            f("TurfRoughness", P.turf_roughness);
            if (const BymlNode* n = root.get("TurfMinBlades")) P.turf_min_blades = (int32_t)n->num;
            if (root.get("$parent")) notes.push_back("ResFoliageScene " + rel + ": a $parent (not followed)");
        } else
            notes.push_back("ResFoliageScene: " + why + " (the constructor's defaults)");
        char line[300];
        std::snprintf(line, sizeof line, "ResFoliageScene %s: GridSize %g, FrostEmissionRate %g, TurfDensity %g, TurfMinBlades %d, LeafShadowMargin %g / Ex %g, "
                      "TurfFarPow %g, TurfRoughness %g, ImpostorTransRate %g / NoShdw %g", P.file.empty() ? "(none)" : banc.c_str(), P.grid, P.frost,
                      P.turf_density, P.turf_min_blades, P.margin, P.margin_ex, P.turf_far_pow, P.turf_roughness, P.imp, P.imp_noshdw);
        notes.push_back(line);
    }
    for (const auto& d : dispatches) {
        char line[160];
        std::snprintf(line, sizeof line, "dispatch %s: %u ubo, %u ssbo, %u tex, %u threads", d->what.c_str(), d->prog.ubo, d->prog.ssbo, d->prog.tex, d->prog.local[0]);
        notes.push_back(line);
    }
    char line[200];
    std::snprintf(line, sizeof line, "draw list: %u subgroups, %u workgroups; fixed buffer %.1f MB", sum, groups, fixed.size / 1048576.0);
    notes.push_back(line);
    return true;
}

const ComputeProgram* Foliage::variation(const std::string& program, uint32_t v, std::string& error) {
    for (const auto& [k, p] : variations_)
        if (k.first == program && k.second == v) return p.get();
    const Sharcb::ProgramEntry* pe = sharcb_ ? sharcb_->program(program) : nullptr;
    if (!pe) return error = "FoliageShader.sharcb: no " + program, nullptr;
    StageBinary sb;
    char b[160];
    if (!sharcb_->stage(*pe, v, 3, sb)) return std::snprintf(b, sizeof b, "FoliageShader.sharcb: no %s variation %u", program.c_str(), v), error = b, nullptr;
    sb.nvn_stage = 5;
    auto p = std::make_unique<ComputeProgram>();
    if (!translate_compute(*dev_, *pool_, sb, *p, error)) return std::snprintf(b, sizeof b, "%s %u: ", program.c_str(), v), error = b + error, nullptr;
    variations_.emplace_back(std::make_pair(program, v), std::move(p));
    return variations_.back().second.get();
}

bool Foliage::block_slot(const std::string& program, uint32_t v, const std::string& name, uint32_t& slot) const {
    const Sharcb::ProgramEntry* pe = sharcb_ ? sharcb_->program(program) : nullptr;
    uint32_t bytes = 0;
    return pe && sharcb_->block_slot(*pe, v, 3, name, slot, bytes);
}

void Foliage::uboctx(const std::vector<uint8_t>& c3, const float eye[3], std::vector<uint8_t>& out) const {
    if (given.ctx.size() >= ctx_base.size()) {   // (handed over: the game's own words)
        out.assign(given.ctx.begin(), given.ctx.begin() + ctx_base.size());
        return;
    }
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
        // margin not derived (STOPGAP(foliage-ctx)))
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
    }
    // (STOPGAP(foliage-ctx), captured, labelled by their untraced source; everything else below is built:
    //  +0x60 cDebugFlag ([sp+0xe8] = w26 | w24 << 18, bits not split); +0x64 / +0x68 frame count / step rate ([arg0+0x2a40] /
    //  [arg0+0x2a3c]: runtime counters of the culling context); +0x70..+0x8c the wind object's 8 words; +0x90 ([x29-0xb8]),
    //  +0x94 / +0xb8 / +0xbc / +0x15c / +0x1c0 / +0x1c4 (m = max([arg1+0x38], 0.2454): the view's +0x34 / +0x38 writer),
    //  +0xa0 (f_803a8c20), +0xa4 (the [g_84c9e180] entry), +0xb0 ([arg1+0x34]); +0xc0..+0x12c and +0x1a0..+0x1bc (arg0
    //  +0x348..+0x3a0, the near-player boxes); +0x138..+0x14c, +0x1d0, +0x1d4, +0x228, +0x22c (the Turf file's words at
    //  [arg0+0x338]+0xc20.., not read by the zoo); +0x158 [sp+0xfc], +0x1c8 [sp+0x104], +0x1ec [sp+0x100]; +0x160..+0x168
    //  (the view's +0x28, writer not traced); +0x178..+0x19c, +0x1d8, +0x1f0..+0x1fc (f_82c24d30 / f_82c24cc0 / f_82c1f8c0);
    //  +0x1e0..+0x1e8 (the view's +0x3dc, writer not traced); +0x200..+0x214 (the LOD object); +0x230..+0x2af (the view's
    //  +0x3ec..); +0x2b0..+0x4bf (the interaction records); +0x4c0..+0x63f (the view's planes +0x230.. / +0x2bc..))
    const SceneParam& P = scene_param;
    const auto putf = [&](uint32_t off, float v) { std::memcpy(out.data() + off, &v, 4); };
    if (given.have) {   // (the game's wind and step rate (Given); before +0xa8 / +0xac, which derive from the step)
        std::memcpy(out.data() + 0x70, given.wind, sizeof given.wind);
        putf(0x68, given.step);
    }
    // (cFoliageGlobalParam from P (vegetation_ctx_update 0x80587c80): +0x98 GridSize, +0x9c FrostEmissionRate, +0x134 TurfDensity, +0x150 200 /
    // TurfDensity (0x80588f8c), +0x154 (TurfMinBlades + 0x38d1b717) / TurfDensity (0x80588f40..0x80588f58), +0x16c
    // LeafShadowMargin, +0x170 TurfFarPow, +0x174 TurfRoughness, +0x1cc LeafShadowMarginEx, +0x218 / +0x21c
    // ImpostorTransRate / NoShdw; +0xb4 and +0x130 zero)
    float eps4;
    const uint32_t eps4_bits = 0x38d1b717;
    std::memcpy(&eps4, &eps4_bits, 4);
    putf(0x98, P.grid), putf(0x9c, P.frost), putf(0x134, P.turf_density), putf(0x150, 200.0f / P.turf_density);
    putf(0x154, ((float)P.turf_min_blades + eps4) / P.turf_density);
    putf(0x16c, P.margin), putf(0x170, P.turf_far_pow), putf(0x174, P.turf_roughness), putf(0x1cc, P.margin_ex);
    putf(0x218, P.imp), putf(0x21c, P.imp_noshdw), putf(0xb4, 0), putf(0x130, 0);
    // (+0xa8 / +0xac: 1 - powf(0x3f5db22d, step), powf(0x3f7d70a4, step), step = +0x68 ([arg0+0x2a3c]; math_powf
    // 0x80588c74 / 0x80588c8c))
    {
        float step, a, b;
        std::memcpy(&step, out.data() + 0x68, 4);
        const uint32_t ab[2] = {0x3f5db22du, 0x3f7d70a4u};
        std::memcpy(&a, &ab[0], 4), std::memcpy(&b, &ab[1], 4);
        putf(0xa8, 1.0f - std::pow(a, step)), putf(0xac, std::pow(b, step));
    }
    // (+0x640 cViewFrustumShadowMarginScale: max(0, dot(plane.xyz, sun)) for the planes at +0x4c0, +0x4d0, +0x500, +0x510
    // (the view's +0x230, +0x240, +0x270, +0x280) and the sun direction at +0x1e0 (the view's +0x3dc), 0x80588950;
    // +0x650 (1, 1, 1, 1), 0x805889ec)
    {
        float sun[3];
        std::memcpy(sun, out.data() + 0x1e0, 12);
        const uint32_t planes[4] = {0x4c0, 0x4d0, 0x500, 0x510};
        for (int k = 0; k < 4; k++) {
            float p[3];
            std::memcpy(p, out.data() + planes[k], 12);
            const float d = std::fma(p[2], sun[2], std::fma(p[1], sun[1], p[0] * sun[0]));   // (fmul, fmadd, fmadd: 0x805888f0..0x805888fc)
            putf(0x640 + 4 * k, d > 0 ? d : 0);
        }
        for (int k = 0; k < 4; k++) putf(0x650 + 4 * k, 1);
    }
    for (int t = 0; t < kTypes; t++) std::memcpy(out.data() + 0x660 + 16 * t, &subgroups_end[t], 4);   // (+0x660..+0x6f0: ten ends)
    if (const char* path = std::getenv("ZOO_UBOCTX_DUMP"))   // (a check aid: the frame's copy 0 as built, 0x700 bytes)
        if (FILE* f = std::fopen(path, "wb")) std::fwrite(out.data(), 1, out.size(), f), std::fclose(f);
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
    for (const Buf& b : bufs) {
        if (!b.head) continue;
        std::vector<uint32_t> w(32);
        std::memcpy(w.data(), fixed.map + b.off, 128);
        out.emplace_back(b.name, std::move(w));
    }
    for (const auto& k : kinds) {
        if (!k->task) continue;
        for (int i = 0; i < 4; i++) {
            if (i > 0 && !k->task_header[i]) continue;
            const std::string pass = i == 0 ? "" : " cascade " + std::to_string(i - 1);
            std::vector<uint32_t> w(16);
            std::memcpy(w.data(), fixed.map + k->task_header[i], 64);
            out.emplace_back(k->name + pass + " task header", std::move(w));
            std::vector<uint32_t> p(2);
            std::memcpy(p.data(), fixed.map + k->task_pool[i], 8);
            out.emplace_back(k->name + pass + " task pool", std::move(p));
        }
    }
}

void Foliage::unload() {
    if (!dev_) return;
    vkDeviceWaitIdle(dev_->device);
    for (auto& k : kinds) k->carrier.unload();
    kinds.clear();
    for (File& f : files) {
        if (f.buf.buffer) pool_->unmap_storage(f.guest, f.buf.size), dev_->free_buffer(f.buf);
        f = File{};
    }
    for (auto& d : dispatches) destroy_compute(*dev_, d->prog);
    dispatches.clear();
    bufs.clear();
    if (height_id >= 0) pool_->remove_image(height_id), height_id = -1;
    if (height_image.image) dev_->free_image(height_image);
    height_map_on = false;
    if (fixed.buffer) pool_->unmap_storage(fixed_guest, fixed.size), dev_->free_buffer(fixed);
    if (sort_scratch.buffer) dev_->free_buffer(sort_scratch);
    sorts.clear();
    destroy_compute(*dev_, draw_list);
    for (auto& [k, p] : variations_) destroy_compute(*dev_, *p);
    variations_.clear();
    plan_said.clear();
    dev_ = nullptr;
}

}  // namespace hr
