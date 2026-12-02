// Verified against 0x8043cf20..0x8043d28c, 0x8043d290..0x8043d700, 0x80435de0..0x80436000, 0x80436878..0x80436950,
//   0x80436ae0..0x80436b80, 0x80437344..0x80437a28, 0x80437244..0x804372ac, 0x804380cc..0x804383bc, 0x80438a28..0x80438dd0,
//   0x8043944c..0x8043960c, 0x8043acec..0x8043ad84, 0x8043b208..0x8043b2c8, 0x8043b36c..0x8043bae8, 0x8043bd58..0x8043bdb0,
//   0x8043c348..0x8043c358 by line on 2026-11-27: 1 deviation fixed (the child corner table has 8 entries)
// The Ground stage's patch draws (see ground_draw.h). Sections:
//   tera_shape_parse / tera_shape_gate   0x80435de0..0x80435ff8, 0x80436950..0x804369f4, 0x80437344..0x80437a20
//   tera_record_texture_entry            f_8043cf20 (0x8043cf20..0x8043d28c)
//   tera_record_block_write              f_8043d290 (0x8043d290..0x8043d700); inline copy 0x80438a28..
//   tera_seam_block_write                0x8043b36c..0x8043b960 (+ 0x8043b964..0x8043bae8, 0x8043c348..0x8043c358)
//   tera_patch_draw_call                 0x804382f8..0x804383b8, 0x80439480..0x8043960c
//   tera_ground_draws                    0x804368b0..0x804380e8 (records), 0x80436af0..0x8043ad28 (seams)
// Elsewhere: the global gates and the shape lookup (0x80435bc0..0x80435de0) in terrain/shape_lookup.cpp,
// tera_view_mask_build 0x8043d720 and the record mask cache that calls it (0x80435ffc..0x80436140) in libs
// (tera::ViewMaskBuild, tera::MaskCacheLookup; their ports retired), the sampler and view / record block binds (0x80436140..0x80436844 and per
// draw 0x80438144..0x804382f8) in terrain/ground_binds.cpp. Not ported: the seam block binds, the blend state
// (draw_state_blend, f_80078b10) and the end vfunc +0x40 of mesh 0.
#include "port/terrain/ground_draw.h"

#include <bit>
#include <cmath>
#include <cstring>

#include "port/a64.h"

namespace hr::port::terrain {
namespace {

/// g_84cd9038 (a GOT word to 0x83f8c8d8): a child's corner in its parent's uv, indexed (bits >> 4) & 7 (ubfx #4, #3 at
/// 0x8043d1c4). Entries 4..7 follow in image.bin. C: a parented node's bits 4..6 are its children slot (f_80a36ff0 /
/// f_83a6a4e0 write (slot & 7) << 4); a new root's bits are 0xc0 (index 4) but has no parent, and the walk then uses
/// index 0 (0x8043d284). I: index 4 with a parent needs f_80a36ff0's slot-4 link (0x80a36bec), which only links when
/// the parent's +0x40 word (its name) is 0, so 4..7 are not reached in practice.
constexpr float kChildUv[8][2] = {{0.0f, 0.0f},   {1.0f, 0.0f},  {0.0f, 1.0f},  {1.0f, 1.0f},
                                  {-0.5f, -0.5f}, {0.5f, -0.5f}, {-0.5f, 0.5f}, {0.5f, 0.5f}};

TeraGroundStagePost* post(TeraGroundStage* s) { return reinterpret_cast<TeraGroundStagePost*>(s); }
TeraGroundStageDraw* pools(TeraGroundStage* s) { return reinterpret_cast<TeraGroundStageDraw*>(s); }

/// The record's +0x78 (ground_select.h: unk_78): its texture entry once made
TeraTextureEntry* record_entry(const TeraRecord* r) {
    TeraTextureEntry* e;
    std::memcpy(&e, &r->unk_78, sizeof e);
    return e;
}
void set_record_entry(TeraRecord* r, TeraTextureEntry* e) { std::memcpy(&r->unk_78, &e, sizeof e); }
/// The seam's +0x18 (ground_select_post.h: unk_18): its entry pair once made
TeraSeamPair* seam_pair(const TeraSeam* s) {
    TeraSeamPair* p;
    std::memcpy(&p, &s->unk_18, sizeof p);
    return p;
}

void put_f32(uint8_t* b, uint32_t off, float v) { std::memcpy(b + off, &v, 4); }
void put_u64(uint8_t* b, uint32_t off, uint64_t v) { std::memcpy(b + off, &v, 8); }
uint64_t get_u64(const void* p) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    return v;
}

/// The node's resource for slot `slot` ready (f_8043cf20 0x8043d040..0x8043d200: no residency test here)
bool slot_ready(const TeraNode* n, uint8_t slot) {
    const uint32_t s = slot & 31u;                                                    // lsl / lsr w (mod 32)
    const uint32_t mask = n->resource_mask;
    if (!((mask >> s) & 1u)) return false;
    const uint32_t below = mask & ~(0xffffffffu << s);
    const TeraResource* r = n->resources[(uint32_t)std::popcount(below)];
    if (r == nullptr) return false;
    if (r->flags & (uint32_t)ResourceFlag::kReady) return true;
    if (r->data == nullptr) return false;
    if (r->state == 0) return false;
    return (r->state >> 30) == 0;
}

/// The CPU address of block `index` in a buffer this frame (f_8043d290 0x8043d308..0x8043d398): base + (index +
/// frame slot * copies) * aligned size + the memory block's address. `has_address`: that address is nonzero (the
/// engine writes some words through a pointer that is null otherwise).
uint8_t* block_cpu(TeraUniformBuffer* b, uint32_t index, bool* has_address) {
    const uint32_t round = tera_uniform_buffer_alignment(b);                          // first call: w21
    const uint32_t align = tera_uniform_buffer_alignment(b);                          // second call: w0
    const uint32_t aligned = (b->size + round - 1u) & (0u - align);
    uint64_t address = 0;
    if (b->memory != nullptr && b->memory->block != nullptr) address = b->memory->block->address;
    const uint64_t slot = (uint64_t)(b->slot_bits >> 4) * b->copies + index;          // umaddl x10
    const uint64_t at = b->base + (uint64_t)(uint32_t)slot * aligned + address;       // umaddl x8 (w10)
    *has_address = address != 0;
    return reinterpret_cast<uint8_t*>(at);
}

/// One texture placement's four words at `main` (u, v offsets: fma(inner, uv, border); scales: inner * scale, the
/// second then replaced by world size / 2^level) (f_8043d290 0x8043d43c..0x8043d4f4 and the extras loop)
void placement_words(uint8_t* main, uint8_t* aux, uint32_t off, const TeraTileFractions& tf,
                     const TeraTexturePlacement& p, float world_size) {
    const float u = tera_half_to_float(p.u_half);
    const float s = p.uv_scale;
    const float v = tera_half_to_float(p.v_half);
    put_f32(main, off + 0x8, std::fma(tf.inner[0], u, tf.border[0]));
    put_f32(main, off + 0xc, std::fma(tf.inner[1], v, tf.border[1]));
    put_f32(main, off + 0x0, tf.inner[0] * s);
    put_f32(aux, off + 0x4, tf.inner[1] * s);
    const uint32_t levels = 1u << (p.node->bits & 0xfu);
    put_f32(aux, off + 0x4, world_size / (float)levels);                              // ucvtf, fdiv
}

/// The texture words of one entry: the main placement at `off`, extra k at `extra_off` + 16k (in the aux pointer)
void entry_words(TeraGroundStagePost* S, uint8_t* blk, uint8_t* aux, uint32_t off, uint32_t extra_off,
                 const TeraTextureEntry* e) {
    const float world_size = S->world_size;                                           // s0, loaded once
    if (e->main.node != nullptr) placement_words(blk, aux, off, S->tile_fractions[0], e->main, world_size);
    for (uint64_t k = 0; k < (uint64_t)S->extra_count; k++) {                         // b.lo, re-read
        const TeraTexturePlacement& p = e->extras[k];
        if (p.node == nullptr) continue;
        placement_words(aux, aux, extra_off + 0x10u * (uint32_t)k, S->tile_fractions[1 + k], p, world_size);
    }
}

/// The 1 / size row of a record: +0 / +4 = 1 / size, +8 / +0xc = 0.5 - centre * (1 / size) (fmsub)
void inverse_words(uint8_t* blk, uint32_t off, const TeraRecord* r) {
    const float inv = 1.0f / r->size;
    put_f32(blk, off + 0x0, inv);
    put_f32(blk, off + 0x4, inv);
    put_f32(blk, off + 0x8, std::fma(-r->centre[0], inv, 0.5f));
    put_f32(blk, off + 0xc, std::fma(-r->centre[1], inv, 0.5f));
}

/// The words +0x10..+0x2f and +0x40..+0x4f shared by the record and seam blocks (record R)
void level_words(TeraGroundStagePost* S, uint8_t* blk, uint8_t* aux, const TeraRecord* r) {
    const uint32_t cls = r->flags & (uint8_t)RecordFlag::kClassMask;
    const uint8_t* range = reinterpret_cast<const uint8_t*>(&S->unk_330) + 0x10u * cls;
    put_u64(aux, 0x40, get_u64(range));                                               // +0x330 + 16c (0, scale)
    put_u64(aux, 0x48, get_u64(range + 8));                                           // (scale, bias): see below
    put_f32(aux, 0x40, S->inv_tile_size);
    put_f32(blk, 0x10, (float)r->level);                                              // ucvtf of the byte
    put_f32(blk, 0x14, (float)S->stage_index);
    put_f32(blk, 0x18, S->lod_rows[r->level].inv_span);
    put_f32(blk, 0x1c, S->lod_rows[r->level].start_over_span);
}

/// +0x20..+0x2f: the resolution block, the half one for a kHalf record
void resolution_words(TeraGroundStagePost* S, uint8_t* blk, const TeraRecord* r) {
    const float* src = (r->flags & (uint8_t)RecordFlag::kHalf) ? &S->half_resolution : &S->resolution;
    std::memcpy(blk + 0x20, src, 16);
}

}  // namespace

// ---- half floats (f_8043cf20 0x8043cf90..0x8043d130, f_8043d290 0x8043d43c..0x8043d4a4) ----

/// The engine's half to float: integer ops only. No inf / NaN case, and a subnormal's exponent field is
/// 0x38000009 - clz (the engine's own result, kept).
float tera_half_to_float(uint16_t h) {
    const uint32_t w = (uint32_t)h << 13;
    uint32_t exponent = w & 0x0f800000u;
    uint32_t mantissa = w & 0x007fe000u;
    if (exponent == 0) {
        if (mantissa == 0) {
            exponent = 0;
        } else {
            const uint32_t lz = (uint32_t)std::countl_zero(mantissa);
            exponent = 0x38000009u - lz;
            mantissa = (w << ((23u - (lz ^ 31u)) & 31u)) & 0x7fc000u;
        }
    } else {
        exponent = exponent + 0x38000000u;
    }
    const uint32_t sign = (uint32_t)(int32_t)(int16_t)h & 0x80000000u;                // sxth, and
    return f32_from_bits(mantissa | sign | exponent);
}

/// The engine's float to half: round to nearest even, overflow and NaN to sign | 0x7fff
uint16_t tera_float_to_half(float f) {
    const uint32_t u = f32_bits(f);
    const uint32_t a = u & 0x7fffffffu;
    const uint32_t top = u >> 16;
    if (!(a < 0x47fff000u)) return (uint16_t)(top | 0x7fffu);
    uint32_t m;
    if ((a >> 23) < 0x71u) {
        uint32_t sh = 0x71u - (a >> 23);
        sh = sh > 0x16u ? 0x17u : sh;
        m = ((u & 0x7fffffu) | 0x800000u) >> (sh & 31u);
    } else {
        m = a + 0x48000000u;
    }
    m = m + ((m >> 13) & 1u) + 0xfffu;
    return (uint16_t)(((m >> 13) & 0x7fffu) | (top & 0x8000u));
}

// ---- the texture entry (f_8043cf20) ----

/// Copies the record's own placement (+0x20..+0x2f), then per extra descriptor: its raw placement (+0x30..+0x37, no
/// node) for slot 0xff, else the walk from the record's node up to the first node whose resource for the slot is
/// ready. Each step up halves the uv and scale and adds the child's corner; the node is null when none is ready.
void tera_record_texture_entry(TeraGroundStage* stage, TeraTextureEntry* entry, const TeraRecord* record) {
    std::memcpy(&entry->main, record->unk_20, 8);                                     // +0x20 .. +0x27
    std::memcpy(reinterpret_cast<uint8_t*>(&entry->main) + 8, &record->unk_28, 8);    // +0x28 (the node)
    if (!(stage->extra_descriptor_count > 0)) return;
    const float u0 = tera_half_to_float(record->u_half);
    const float v0 = tera_half_to_float(record->v_half);
    for (int64_t k = 0; k < (int64_t)stage->extra_descriptor_count; k++) {            // re-read each time
        const uint8_t slot = stage->extra_descriptors[k]->slot;
        float s = record->uv_scale;
        TeraTexturePlacement& out = entry->extras[k];
        if (slot == 0xff) {
            out.u_half = record->u_half;
            out.v_half = record->v_half;
            out.uv_scale = s;
            out.node = nullptr;
            continue;
        }
        float u = u0, v = v0;
        TeraNode* n = record->node;
        while (n != nullptr && !slot_ready(n, slot)) {
            TeraNode* p = n->parent;
            const uint32_t ci = p == nullptr ? 0u : (n->bits >> 4) & 7u;
            u = u * 0.5f;
            v = v * 0.5f;
            s = s * 0.5f;
            u = std::fma(kChildUv[ci][0], 0.5f, u);                                   // 0x8043d1e8
            v = std::fma(kChildUv[ci][1], 0.5f, v);
            n = p;
        }
        out.u_half = tera_float_to_half(u);
        out.v_half = tera_float_to_half(v);
        out.uv_scale = s;
        out.node = n;
    }
}

// ---- the record block (f_8043d290) ----

/// Makes the record's texture entry (the next entry of the stage's pool, null past its capacity) and writes the
/// record's block (index R.index of buffer 0). Words: +0 size, size; +8 the min corner; +0x10 level, stage index;
/// +0x18 the level's LOD row; +0x20 the resolution block; +0x30 the corner heights; +0x40 inv tile size, the class
/// range; +0x50 the 1 / size row; +0x60 the main texture words; +0x70 + 16k the extras'.
void tera_record_block_write(TeraGroundStage* stage, TeraRecord* record) {
    if (record_entry(record) != nullptr) return;                                      // cbnz [x1, #0x78]
    TeraGroundStagePost* S = post(stage);
    TeraGroundStageDraw* D = pools(stage);
    const uint32_t idx = D->entry_count++;                                            // ldadd (old value)
    TeraTextureEntry* e_any = D->entries + (int64_t)(int32_t)idx;                     // smaddl: unclamped
    TeraTextureEntry* e = idx < D->entry_capacity ? e_any : nullptr;                  // csel lo
    tera_record_texture_entry(stage, e, record);
    if (record_entry(record) != nullptr) return;                                      // cas (single-threaded)
    set_record_entry(record, e);

    bool has_address;
    uint8_t* blk = block_cpu(&S->buffers[0], record->index, &has_address);
    uint8_t* aux = blk;   // x9: null when the memory address is 0 (the engine then faults); the port writes blk
    const float size = record->size;
    const float half = size * 0.5f;
    put_f32(blk, 0x00, size);
    put_f32(blk, 0x04, size);
    put_f32(blk, 0x08, record->centre[0] - half);
    put_f32(blk, 0x0c, record->centre[1] - half);
    std::memcpy(blk + 0x30, &record->corner_heights[0], 8);
    put_f32(blk, 0x38, record->corner_heights[2]);
    put_f32(blk, 0x3c, record->corner_heights[3]);
    resolution_words(S, blk, record);
    level_words(S, blk, aux, record);
    entry_words(S, blk, aux, 0x60, 0x70, e_any);                                      // x24 / x12: unclamped
    inverse_words(blk, 0x50, record);
}

// ---- the seam block (0x8043b36c..0x8043b960) ----

/// Makes the seam's entry pair (the next pair of the stage's pool) with the two records' entries, then writes the
/// seam's block (index seam.index of buffer 1). The header (+0..+0xf, +0x30..+0x3f) is the seam's edge of the
/// record: a unit-wide strip along it and the two corner heights at its ends. The first entry's texture words are at
/// +0x60 / +0x70 + 16k with its record's 1 / size row at +0x50, the second's at +0xd0 / +0xe0 + 16k and +0xc0.
void tera_seam_block_write(TeraGroundStage* stage, TeraSeam* seam) {
    TeraGroundStagePost* S = post(stage);
    TeraGroundStageDraw* D = pools(stage);
    const uint32_t idx = D->pair_count++;                                             // ldadd
    const bool record_first = (((uint32_t)seam->side) & ~1u) == 2u;                  // sides kPlusX / kPlusZ
    TeraRecord* first = record_first ? seam->record : seam->neighbour;
    TeraRecord* second = record_first ? seam->neighbour : seam->record;
    if (record_entry(first) == nullptr) tera_record_block_write(stage, first);       // 0x8043c348
    if (record_entry(second) == nullptr) tera_record_block_write(stage, second);     // 0x8043ba68
    TeraSeamPair* p_any = D->pairs + (int64_t)(int32_t)idx;                           // sxtw #4: unclamped
    p_any->first = record_entry(first);
    p_any->second = record_entry(second);
    TeraSeamPair* p = idx < D->pair_capacity ? p_any : nullptr;
    if (seam_pair(seam) != nullptr) return;                                           // cas (single-threaded)
    std::memcpy(&seam->unk_18, &p, sizeof p);

    bool has_address;
    uint8_t* blk = block_cpu(&S->buffers[1], seam->index, &has_address);
    uint8_t* aux = blk;   // x9: as in the record block
    const TeraRecord* R = seam->record;
    const float size = R->size;
    const float h = size * 0.5f;                                                      // fmul s6, s1, s8
    const float cx = R->centre[0], cz = R->centre[1];
    const float* ch = R->corner_heights;
    float edge[4] = {0.0f, 0.0f, 0.0f, 0.0f};                                         // +0x30: s7, s3, s2, s0
    switch ((uint32_t)seam->side) {
    case 0:   // kMinusZ: (size, 1) at the min corner, heights (0, 1, 0, 1)
        put_f32(blk, 0x0, size); put_f32(blk, 0x4, 1.0f);
        put_f32(blk, 0x8, cx - h); put_f32(blk, 0xc, cz - h);
        edge[0] = ch[0]; edge[1] = ch[1]; edge[2] = ch[0]; edge[3] = ch[1];
        break;
    case 1:   // kMinusX: (1, size) at the min corner, heights (0, 0, 2, 2)
        put_f32(blk, 0x0, 1.0f); put_f32(blk, 0x4, size);
        put_f32(blk, 0x8, cx - h); put_f32(blk, 0xc, cz - h);
        edge[0] = ch[0]; edge[1] = ch[0]; edge[2] = ch[2]; edge[3] = ch[2];
        break;
    case 2:   // kPlusX: (1, size) at (cx + h, cz - h), heights (1, 1, 3, 3)
        put_f32(blk, 0x0, 1.0f); put_f32(blk, 0x4, size);
        put_f32(blk, 0x8, h + cx); put_f32(blk, 0xc, cz - h);
        edge[0] = ch[1]; edge[1] = ch[1]; edge[2] = ch[3]; edge[3] = ch[3];
        break;
    case 3:   // kPlusZ: (size, 1) at (cx - h, cz + h), heights (2, 3, 2, 3)
        put_f32(blk, 0x0, size); put_f32(blk, 0x4, 1.0f);
        put_f32(blk, 0x8, cx - h); put_f32(blk, 0xc, h + cz);
        edge[0] = ch[2]; edge[1] = ch[3]; edge[2] = ch[2]; edge[3] = ch[3];
        break;
    default:  // +0..+0xf not written, +0x30..+0x3f zero (0x8043b9fc / 0x8043ba1c)
        break;
    }
    std::memcpy(blk + 0x30, edge, 16);
    level_words(S, blk, aux, R);
    resolution_words(S, blk, R);
    entry_words(S, blk, aux, 0x60, 0x70, p_any->first);                               // x14 = [x19]: unclamped
    inverse_words(blk, 0x50, first);
    entry_words(S, blk, aux, 0xd0, 0xe0, p_any->second);
    inverse_words(blk, 0xc0, second);
}

// ---- the shapes ----

/// The kind word from name[2]: "Normal" + "Near" / "Middle" / "Far", "ZOnly" (pass 2 only), "Degeneracy" + exactly
/// "Y" / "X". Any other name draws nothing. Only the listed characters are compared (a longer word still matches).
bool tera_shape_parse(const char* name, uint8_t pass, TeraShapeInfo* out) {
    auto at = [&](int i, const char* s) { return std::strncmp(name + i, s, std::strlen(s)) == 0; };
    switch (name[2]) {
    case 'N':
        if (!at(3, "ormal")) return false;
        if (name[8] == 'N') {
            if (!at(9, "ear")) return false;
            *out = {ShapeKind::kNormalNear, 1, true, name + 8};
        } else if (name[8] == 'M') {
            if (!at(9, "iddle")) return false;
            *out = {ShapeKind::kNormalMiddle, 2, true, name + 8};
        } else if (name[8] == 'F') {
            if (!at(9, "ar")) return false;
            *out = {ShapeKind::kNormalFar, 4, true, name + 8};
        } else {
            return false;
        }
        return true;
    case 'Z':
        if (!at(3, "Only") || pass != (uint8_t)TerrainPass::kDepth) return false;
        *out = {ShapeKind::kZOnly, 1, false, name + 7};
        return true;
    case 'D':
        if (!at(3, "egeneracy")) return false;
        if (std::strcmp(name + 12, "Y") == 0) {
            *out = {ShapeKind::kSeamZ, 4, false, name + 12};
        } else if (std::strcmp(name + 12, "X") == 0) {
            *out = {ShapeKind::kSeamX, 4, false, name + 12};
        } else {
            return false;
        }
        return true;
    default:
        return false;
    }
}

/// A shape whose rest contains "Deformable" draws only while TerrainSceneFlag::kPlain is clear, any other only
/// while it is set (the search needs at least 10 characters). The cascade pass also needs kCascades and the
/// cascades not disabled ([[g_84ca7c50]] + 0x1e8 bit 0, ldrb at 0x80436d60). U: a rest of 0x400001 characters or more skips the search.
bool tera_shape_gate(const TeraShapeInfo& shape, uint8_t pass, uint8_t scene_flags_21, bool cascades_disabled) {
    const bool plain = (scene_flags_21 & (uint8_t)TerrainSceneFlag::kPlain) != 0;
    const bool deformable = std::strstr(shape.rest, "Deformable") != nullptr;
    if (deformable ? plain : !plain) return false;
    if (pass == (uint8_t)TerrainPass::kCascade) {                                    // 0x80435fec
        if (!(scene_flags_21 & (uint8_t)TerrainSceneFlag::kCascades)) return false;
        if (cascades_disabled) return false;
    }
    return true;
}

// ---- the draws ----

uint64_t tera_uniform_gpu_address(TeraUniformBuffer* b, uint32_t index) {
    const uint32_t round = tera_uniform_buffer_alignment(b);
    const uint32_t align = tera_uniform_buffer_alignment(b);
    const uint32_t aligned = (b->size + round - 1u) & (0u - align);
    const uint64_t slot = (uint64_t)b->copies * (b->slot_bits >> 4) + index;          // umaddl
    return b->gpu_base + (uint64_t)(uint32_t)slot * aligned;
}

/// The mesh's draw: its own vfuncs when they are not the defaults; else nothing for a zero index count, else
/// DrawElements (base vertex 0) / DrawElementsBaseVertex for base instance 0, DrawElementsInstanced otherwise.
TeraDrawCallArgs tera_patch_draw_call(TeraGridMesh* mesh, int32_t base_instance) {
    TeraDrawCallArgs a{};
    a.base_instance = base_instance;
    if (!tera_mesh_vfunc_is_default(mesh, 0x28)) {
        a.call = PatchDrawCall::kMeshVfunc28;
        return a;
    }
    a.count = mesh->index_count;
    if (!tera_mesh_vfunc_is_default(mesh, 0x30)) {
        a.call = PatchDrawCall::kMeshVfunc30;
        return a;
    }
    if (a.count == 0) {
        a.call = PatchDrawCall::kNone;
        return a;
    }
    TeraIndexBuffer* ib = mesh->indices;
    a.base_vertex = mesh->base_vertex;
    a.mode = ib->mode;
    a.index_type = ib->index_type;
    a.index_address = nvn_buffer_get_address(ib->buffer) + (uint64_t)(ib->index_size * mesh->first_index);
    if (base_instance == 0)
        a.call = a.base_vertex == 0 ? PatchDrawCall::kElements : PatchDrawCall::kElementsBaseVertex;
    else
        a.call = PatchDrawCall::kElementsInstanced;
    return a;
}

/// Records: the stage's record list in order, each a leaf of the shape's classes with its mask bits (1, 0).
/// Seams: the shape's seam list in order, each with both records leaves and both mask bits 2i set. The vertex total
/// adds the default draw's index count - 2 per draw (the mesh vfunc draws' counts are the integration's).
TeraGroundDraws tera_ground_draws(TeraGroundStage* stage, const TeraShapeInfo& shape, uint8_t pass,
                                  const uint64_t* mask, uint32_t resolution, TeraGridMesh* const meshes[6]) {
    TeraGroundStagePost* S = post(stage);
    TeraGroundDraws out{};
    out.blend = shape.blend_kind &&
                (pass == (uint8_t)TerrainPass::kMain2 || pass == (uint8_t)TerrainPass::kMain) &&
                (shape.class_mask & 1u);
    const int32_t log2_res = 31 - std::countl_zero(resolution);                       // 0x1f - clz
    auto drawn = [&](const TeraRecord* r) { return (mask[r->index >> 5] >> ((r->index & 31u) * 2u)) & 1u; };
    auto hidden = [&](const TeraRecord* r) { return (mask[r->index >> 5] >> ((r->index & 31u) * 2u + 1u)) & 1u; };
    auto add_count = [&](uint8_t mesh, int32_t base_instance) {
        const TeraDrawCallArgs a = tera_patch_draw_call(meshes[mesh], base_instance);
        if (a.call != PatchDrawCall::kMeshVfunc28 && a.call != PatchDrawCall::kMeshVfunc30)
            out.vertex_total = (int32_t)((uint32_t)out.vertex_total + (uint32_t)a.count - 2u);
    };

    if (shape.kind == ShapeKind::kSeamZ || shape.kind == ShapeKind::kSeamX) {
        const bool x = shape.kind == ShapeKind::kSeamX;
        TeraSeamList* list = x ? &S->seams_x : &S->seams_z;                           // +0xc0 / +0xb0
        for (int32_t i = 0; i < list->count; i++) {
            TeraSeam* seam = list->items[i];
            TeraRecord* R = seam->record;
            if (!(R->flags & (uint8_t)RecordFlag::kLeaf) || !drawn(R)) continue;
            TeraRecord* N = seam->neighbour;
            if (!(N->flags & (uint8_t)RecordFlag::kLeaf) || !drawn(N)) continue;
            if (seam_pair(seam) == nullptr) tera_seam_block_write(stage, seam);
            const TeraSeamPair* pair = seam_pair(seam);
            const uint32_t half = ((R->flags | N->flags) & (uint8_t)RecordFlag::kHalf) >> 2;
            TeraPatchDraw d{};
            d.kind = PatchKind::kSeam;
            d.mesh = (uint8_t)((x ? 4 : 2) + half);
            d.base_instance = log2_res - (int32_t)half;
            d.record = R;
            d.neighbour = N;
            d.textures[0] = pair ? pair->first : nullptr;
            d.textures[1] = pair ? pair->second : nullptr;
            d.block_address = tera_uniform_gpu_address(&S->buffers[1], seam->index);
            d.block_size = S->buffers[1].size;
            out.draws.push_back(d);
            add_count(d.mesh, d.base_instance);
        }
        return out;
    }

    for (int32_t i = 0; i < stage->record_count; i++) {
        TeraRecord* r = stage->records[i];
        if (!(r->flags & (uint8_t)RecordFlag::kLeaf)) continue;
        if (!((shape.class_mask >> (r->flags & (uint8_t)RecordFlag::kClassMask)) & 1u)) continue;
        if (!drawn(r) || hidden(r)) continue;
        if (record_entry(r) == nullptr) tera_record_block_write(stage, r);           // the inline copy
        const uint32_t half = (r->flags & (uint8_t)RecordFlag::kHalf) >> 2;
        TeraPatchDraw d{};
        d.kind = PatchKind::kRecord;
        d.mesh = (uint8_t)half;
        d.base_instance = log2_res - (int32_t)half;
        d.record = r;
        d.textures[0] = record_entry(r);
        d.block_address = tera_uniform_gpu_address(&S->buffers[0], r->index);
        d.block_size = S->buffers[0].size;
        out.draws.push_back(d);
        add_count(d.mesh, d.base_instance);
    }
    return out;
}

}  // namespace hr::port::terrain
