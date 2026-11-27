// Verified by line on 2026-11-27 (see surface_sim_update.h)
#include "port/water/surface_sim_update.h"

#include <bit>
#include <climits>
#include <cmath>
#include <cstring>

#include "port/math/a64_arith.h"
#include "port/water/water_volume_list.h"

namespace hr::port::water {

namespace {

inline float fbits(uint32_t u) { return std::bit_cast<float>(u); }

/// A node's own byte at `own` (bit 0: the field is set in this node)
inline bool owns(const void* n, uint32_t own) { return reinterpret_cast<const uint8_t*>(n)[own] & 1u; }

/// The walk inlined at each WaterSimParam / EnvNode field read (e.g. 0x8048db10..0x8048db38 + 0x8048e2b0..0x8048e314):
/// from n up the parents while n's own byte has bit 0 clear; the cast's type is the one the inlined copy loads
template <class T>
const T* walk(const T* n, uint32_t own, SimParamType type) {
    while (!owns(n, own)) {
        const void* p = sim_param_parent(reinterpret_cast<const ParamHeader*>(n), type);
        if (!p) break;
        n = static_cast<const T*>(p);
    }
    return n;
}

/// An image string literal (read at its guest address, as the engine compares the pointers first)
inline const char* lit(uint64_t addr) { return reinterpret_cast<const char*>(addr); }

/// The bounded compare of the stage name against a literal (0x8048dcc0..0x8048dcf0: pointers equal, else bytes up to
/// the terminator, at most 0x400001)
bool name_equals(const char* a, const char* b) {
    if (a == b) return true;
    for (uint64_t i = 0; i < kNameCompareLimit; ++i) {
        const uint8_t x = (uint8_t)a[i], y = (uint8_t)b[i];
        if (x != y) return false;
        if (x == 0) return true;
    }
    return false;
}

/// The handle's release (0x8048dd90..0x8048ddb0 + 0x8048e3e4..0x8048e49c; the same at 0x8048e0f4 + 0x8048e76c..
/// 0x8048e81c): refcount - 1; at 1 the release queue takes it: the name buffer terminated, its hash pushed into the
/// ring, then the count set 0 when it is still 1, else (a callee changed it) the decrement again (b B53 -> B51)
void handle_release(StageHandle* h, const WaterSimGlobals& g) {
    for (;;) {
        const int32_t r = h->refcount;                         // ldr w8, [x20, #0x164]
        if (r - 1 != 0) {                                      // subs w9, w8, #1; b.eq
            h->refcount = r - 1;                               // cas w8 -> w9 (single-threaded: succeeds)
            return;
        }
        ReleaseQueue* q = *g.release_queue;
        if (sim_release_accepts(q->filter, h)) {
            h->name_buffer[(int64_t)h->name_length - 1] = 0;   // ldrsw; sturb wzr, [x8, #-1]
            const char* name = h->name_buffer;                 // reloaded (ldr x24, [x20, #0x38])
            const uint64_t seed = sim_handle_hash_seed(h->node);
            const uint64_t hash = sim_hash_murmur64a_cstr(name, seed);
            if (hash != 0) {
                const uint32_t head = q->head;
                const int32_t cap = q->capacity;
                if ((int32_t)(head - q->tail) < cap) {         // sub w9, w10, w9; cmp; b.ge (signed)
                    q->head = head + 1;                        // cas head -> head + 1 (succeeds)
                    q->ring[(uint32_t)(q->capacity - 1) & head] = hash;   // cap reloaded; and; str [x8, w9, uxtw #3]
                }
            }
        }
        if (h->refcount == 1) {                                // cas 1 -> 0; cmp w9, #1; B53 cset eq
            h->refcount = 0;
            return;
        }
    }
}

}  // namespace

const void* sim_param_parent(const ParamHeader* n, SimParamType type) {
    if (n->has_parent == 0) return nullptr;
    const ParamLinkBlock* link = n->link;
    if (!link) return nullptr;
    if (link->generation != n->generation) return nullptr;
    if (!link->object) return nullptr;
    return sim_param_cast(link->object, type);
}

const float* water_sim_param_normal_height(const WaterSimParam* p) {
    if (owns(p, WaterSimParamOwn::kNormalHeight)) return &p->normal_height;
    const auto* q = static_cast<const WaterSimParam*>(sim_param_parent(&p->h, SimParamType::kWaterSimParam));
    return q ? water_sim_param_normal_height(q) : &p->normal_height;
}

const uint32_t* scene_stage_param_word_2c4(const StageNode* n) {
    if (n->own_3b9 & 1u) return &n->word_2c4;
    const auto* q = static_cast<const StageNode*>(sim_param_parent(&n->h, SimParamType::kStageParam));
    return q ? scene_stage_param_word_2c4(q) : &n->word_2c4;
}

const char* const* scene_stage_param_name(const StageNode* n) {
    if (n->own_371 & 1u) return &n->name;
    const auto* q = static_cast<const StageNode*>(sim_param_parent(&n->h, SimParamType::kStageParam));
    return q ? scene_stage_param_name(q) : &n->name;
}

const char* const* scene_env_param_string_38(const EnvNode* n) {
    if (n->own_88 & 1u) return &n->string_38;
    const auto* q = static_cast<const EnvNode*>(sim_param_parent(&n->h, SimParamType::kEnvParam));
    return q ? scene_env_param_string_38(q) : &n->string_38;
}

int32_t scene_param_int_sum(const IntParam* p) {
    const uint64_t fn = p->vtable[0x80 / 8];
    int32_t v;
    if (fn == kIntParamDefaultGetters[0] || fn == kIntParamDefaultGetters[1] || fn == kIntParamDefaultGetters[2])
        v = p->value;
    else
        v = int_param_value_call(fn, p);
    const IntParam* parent = p->parent;
    return (int32_t)((uint32_t)(parent ? scene_param_int_sum(parent) : 0) + (uint32_t)v);
}

void water_surface_sim_update(WaterSurfaceSim* sim, const SimFrame* frame, const SimView* view,
                              const WaterSimGlobals& g, SimCubo& cubo) {
    if (sim->state != 1) return;                               // B0

    // B1..B4, B94, B98: flags bit 6
    uint32_t flags = sim->flags;
    WaterHeightSource* a = *g.height_source;
    if (!(flags & WaterSimFlag::kBit5)) {
        flags |= WaterSimFlag::kBit6;
    } else if (((*g.object_878)->flags_120 | a->flags_2fc) & (1u << 9)) {
        flags |= WaterSimFlag::kBit6;
    } else if (!((*g.object_740)->value_2b0 <= 16.0f)) {        // fcmp; b.hi (taken on NaN)
        flags &= ~WaterSimFlag::kBit6;
    } else {
        flags |= WaterSimFlag::kBit6;
    }
    sim->flags = flags;

    // B5, B6, B95, B96, B201: the record and the water height
    const uint32_t v = sim->view_count > view->index ? view->index : 0u;
    WaterSimRecord* rec = reinterpret_cast<WaterSimRecord*>(reinterpret_cast<uint8_t*>(sim->records) +
                                                            (uint64_t)v * sizeof(WaterSimRecord));
    float height;                                              // s8
    if (a->height == kNoHeight) {
        rec->has_height = 0;
        height = a->height_default;
    } else {
        rec->has_height = 1;
        const uint32_t w = a->height;                          // reloaded
        if (w == kNoHeight) {
            a->height = 0;
            height = 0.0f;
        } else {
            height = fbits(w);
        }
    }

    // B7: the Main camera
    const NamedCamera* cam = camera_find_by_name(*g.camera_manager, lit(kNameMain));
    if (!cam) return;

    // B8..B12, B99, B100: the look direction (x, z)
    const CameraRecord* c = cam->record;
    const float ex = c->eye[0], ey = c->eye[1], ez = c->eye[2];
    float dx = a64::fsub(c->look[0], ex);                      // s2
    float dy = a64::fsub(c->look[1], ey);                      // s4
    float dz = a64::fsub(c->look[2], ez);                      // s3
    float nx, nz;                                              // s4, s2 at B12
    float len = a64::fsqrt(a64::fmadd(dz, dz, a64::fmadd(dy, dy, a64::fmul(dx, dx))));
    if (len <= fbits(kDirEpsilonBits)) {                       // b.ls (not taken on NaN)
        nx = 0.0f;
        nz = 0.0f;
    } else {
        float r;
        if (len == fbits(0x7f800000u)) {                       // B100
            const float k = fbits(kDirRescaleBits);
            dx = a64::fmul(dx, k);
            dy = a64::fmul(dy, k);
            dz = a64::fmul(dz, k);
            const float l2 = a64::fsqrt(a64::fmadd(dz, dz, a64::fmadd(dy, dy, a64::fmul(dx, dx))));
            r = a64::fdiv(1.0f, l2);
        } else {
            r = a64::fdiv(1.0f, len);
        }
        nx = a64::fmul(r, dx);
        nz = a64::fmul(r, dz);
    }
    const float dt = frame->time_step;                         // s9
    rec->height = height;
    const float cx = a64::fmadd(nx, kLookAhead, ex);           // s11
    const float cz = a64::fmadd(nz, kLookAhead, ez);           // s10
    rec->centre_x = cx;
    rec->centre_z = cz;

    // B12..B18: SimulationSpeed / SubStep
    const WaterSimParam* p = walk(sim->param_holder->param, WaterSimParamOwn::kSimulationSpeed, SimParamType::kWaterSimParam);
    const float speed = p->simulation_speed;                   // s12
    p = walk(sim->param_holder->param, WaterSimParamOwn::kSubStep, SimParamType::kWaterSimParam);
    const float sub = (float)p->sub_step;                      // scvtf
    const int32_t old_x = rec->origin_x, old_z = rec->origin_z;   // w26, w25
    // the floor: fcvtzs, minus 1 when the value is not whole and below 0 (fccmp with 0 after fcmp: lt, NaN too)
    auto cvt = [](float x) -> int32_t {                        // fcvtzs w (saturating, NaN 0)
        if (std::isnan(x)) return 0;
        if (x >= 2147483648.0f) return INT32_MAX;
        if (x < -2147483648.0f) return INT32_MIN;
        return (int32_t)x;
    };
    const float txs = (float)cvt(cx), tzs = (float)cvt(cz);
    const bool fx = cx != txs && !(cx >= 0.0f);                // fcmp ne; fccmp s11, 0: lt (NaN: ne then lt taken)
    const bool fz = cz != tzs && !(cz >= 0.0f);
    const int32_t floor_x = (int32_t)((uint32_t)cvt(cx) - (fx ? 1u : 0u));
    const int32_t floor_z = (int32_t)((uint32_t)cvt(cz) - (fz ? 1u : 0u));
    const int32_t origin_x = (int32_t)((uint32_t)floor_x - (uint32_t)kOriginOffset);   // w28
    const int32_t origin_z = (int32_t)((uint32_t)floor_z - (uint32_t)kOriginOffset);   // w22
    rec->floor_x = floor_x;
    rec->floor_z = floor_z;
    rec->origin_x = origin_x;
    rec->origin_z = origin_z;
    const float ratio = a64::fdiv(speed, sub);
    const float step = std::fabs(dt) <= fbits(kPauseEpsilonBits) ? 0.0f : ratio;   // fcsel ls
    if (step == 0.0f) {                                        // B97
        sim->flags = sim->flags | WaterSimFlag::kPaused;
        return;
    }

    // B19..B55: the scene scale
    float scale = 4.0f;                                        // s12
    {
        const StageHolder* d = *g.stage_holder;
        if (d->stage) {
            const StageNode* node = d->stage->node;
            if (node && sim_param_cast(node, SimParamType::kStageParam)) {
                StageHandle* h = d->stage;                     // reloaded
                if (h) {
                    h->refcount = h->refcount + 1;             // ldadd
                    const StageNode* n0 = h->node;
                    if (n0) {
                        const StageNode* n = n0;               // B25, B121: the walk by own 0x3c5
                        for (;;) {
                            if (n->own_3c5 & 1u) break;
                            const auto* q = static_cast<const StageNode*>(sim_param_parent(&n->h, SimParamType::kStageParam));
                            if (!q) break;
                            n = q;
                        }
                        const EnvNode* env = n->env;
                        float s13;
                        if (**scene_env_param_string_38(env) == 0) {
                            s13 = 4.0f;                        // B123
                        } else {
                            const EnvNode* e = walk(env, 0x86, SimParamType::kEnvParam);
                            s13 = (float)scene_param_int_sum(&e->int_40);
                        }
                        const char* name = *scene_stage_param_name(h->node);
                        if (name_equals(name, lit(kNameHyruleFieldAdult)) || name_equals(name, lit(kNameHyruleFieldChild)))
                            scale = 1.0f;
                        else if (name_equals(name, lit(kNameKakarikoVillage)) || name_equals(name, lit(kNameDungeon)))
                            scale = 2.0f;
                        else
                            scale = s13;
                    }
                    handle_release(h, g);
                }
            }
        }
        const SimObject090* o = *g.object_090;
        if (o && o->word_68 != 0) scale = 10.0f;               // fcsel eq
    }

    // B56..B59: the cUBO block's copy flip and CPU address
    SimUniformBlock* blk = &rec->cubo;
    const uint8_t st = blk->copy_state;
    const uint32_t copy = 1u - ((uint32_t)st >> 4);            // w25
    const uint16_t stride = blk->copy_stride;                  // w27
    const uint32_t size = blk->copy_size;                      // w28
    blk->copy_state = (uint8_t)((st & 0xfu) | (copy << 4));    // bfi w8, w25, #4, #0x1c; strb
    const uint32_t a1 = sim_block_alignment(blk->vtable[0x28 / 8], blk);
    const uint32_t a2 = sim_block_alignment(blk->vtable[0x28 / 8], blk);
    {
        const uint64_t off = blk->offset;
        uint64_t base = 0;
        if (blk->memory && blk->memory->inner) base = blk->memory->inner->cpu_base;
        const uint32_t aligned = (size + a1 - 1u) & (0u - a2);
        const uint32_t m = (copy & 0xfu) * (uint32_t)stride;
        const uint64_t cpu = (uint64_t)aligned * m + off + base;
        rec->cubo.current_cpu = base == 0 ? 0 : cpu;   // str x8, [x23, #0x828]
    }
    cubo.delta[0] = (float)(int32_t)((uint32_t)origin_x - (uint32_t)old_x) * 16.0f;   // ints: no NaN
    cubo.delta[1] = (float)(int32_t)((uint32_t)origin_z - (uint32_t)old_z) * 16.0f;
    cubo.origin[0] = (float)rec->origin_x * 16.0f;
    cubo.origin[1] = (float)rec->origin_z * 16.0f;

    // B59..B77: the parameter words
    const float one = 1.0f;
    p = walk(sim->param_holder->param, WaterSimParamOwn::kVelocityDamping, SimParamType::kWaterSimParam);
    cubo.velocity_damping = a64::fmadd(a64::fsub(p->velocity_damping, one), step, one);
    p = walk(sim->param_holder->param, WaterSimParamOwn::kHeightDamping, SimParamType::kWaterSimParam);
    cubo.height_damping = a64::fmadd(a64::fsub(p->height_damping, one), step, one);
    cubo.step = step;
    p = walk(sim->param_holder->param, WaterSimParamOwn::kNormalOffset, SimParamType::kWaterSimParam);
    cubo.normal_offset = p->normal_offset;
    cubo.time = sim->time;
    p = walk(sim->param_holder->param, WaterSimParamOwn::kVelocityDiff, SimParamType::kWaterSimParam);
    cubo.velocity_diff = p->velocity_diff;
    p = walk(sim->param_holder->param, WaterSimParamOwn::kHeightDiff, SimParamType::kWaterSimParam);
    cubo.one = 1.0f;
    cubo.height_diff = p->height_diff;
    cubo.normal_height8 = a64::fmul(*water_sim_param_normal_height(sim->param_holder->param), 8.0f);
    cubo.zero_34 = 0;
    p = walk(sim->param_holder->param, WaterSimParamOwn::kWaterDepth, SimParamType::kWaterSimParam);
    cubo.zero_40[0] = cubo.zero_40[1] = cubo.zero_40[2] = cubo.zero_40[3] = 0;
    cubo.centre_x = cx;
    cubo.height = height;
    cubo.centre_z = cz;
    cubo.water_depth = p->water_depth;
    cubo.scale = scale;

    // B77..B88: the height map words and flags bit 2 (with the stage)
    {
        const StageHolder* d = *g.stage_holder;
        if (d->stage) {
            const StageNode* node = d->stage->node;
            if (node && sim_param_cast(node, SimParamType::kStageParam)) {
                StageHandle* h = d->stage;
                if (h) {
                    h->refcount = h->refcount + 1;
                    const StageNode* n0 = h->node;
                    if (n0) {
                        const StageNode* n = n0;
                        for (;;) {
                            if (n->own_3c5 & 1u) break;
                            const auto* q = static_cast<const StageNode*>(sim_param_parent(&n->h, SimParamType::kStageParam));
                            if (!q) break;
                            n = q;
                        }
                        sim_height_map_params(cubo.height_map[0], cubo.height_map[1], n->env, 0, height);
                        const uint32_t w = *scene_stage_param_word_2c4(h->node);
                        sim->flags = (sim->flags & ~WaterSimFlag::kVariation3) | (w == 0xf ? WaterSimFlag::kVariation3 : 0u);
                    }
                    handle_release(h, g);
                }
            }
        }
    }

    // B88: the copy
    {
        const uint64_t cpu = blk->current_cpu;                // ldr x20, [x23, #0x828]
        sim_block_alignment(blk->vtable[0x28 / 8], blk);
        sim_block_alignment(blk->vtable[0x28 / 8], blk);
        const uint32_t member = blk->layout->entries->offset;
        libc_memcpy_to_guest(cpu + member, &cubo, sizeof(SimCubo));
    }
    // B88, B89, B196: the flush
    {
        const uint8_t st2 = blk->copy_state;
        const uint16_t stride2 = blk->copy_stride;
        const uint32_t size2 = blk->copy_size;
        const uint32_t b1 = sim_block_alignment(blk->vtable[0x28 / 8], blk);
        const uint32_t b2 = sim_block_alignment(blk->vtable[0x28 / 8], blk);
        const uint64_t pool = blk->pool;
        if (pool) {
            const uint32_t size3 = blk->copy_size;
            const uint64_t off = blk->offset;
            if (nvn_memory_pool_get_flags(pool) & 4u) {
                const uint32_t aligned = (size2 + b1 - 1u) & (0u - b2);
                const uint32_t m = (uint32_t)((uint64_t)(st2 >> 4) * stride2);   // umull, then its low word
                const uint64_t start = (uint64_t)m * aligned + off;
                const uint64_t lo = start & ~uint64_t{0x3f};
                const uint64_t hi = ((uint64_t)size3 + start + 0x3f) & ~uint64_t{0x3f};
                nvn_memory_pool_flush_mapped_range(pool, lo, hi - lo);
            }
        }
    }

    // B90, B91
    sim->time = a64::fadd(sim->time, step);
    sim->words[2] = 0.0625f;
    sim->words[3] = 0.0625f;
    sim->words[0] = (float)rec->origin_x * 0.0625f;
    sim->words[1] = (float)rec->origin_z * 0.0625f;
    sim->flags = sim->flags | WaterSimFlag::kRun;
}

}  // namespace hr::port::water
