// The instance LOD choice (cull_instance_lod_choose 0x836b82e0); the overview is in lod/instance_lod.h. The B<n>
// names in the section comments are the function's basic blocks as `tools/re/re --game games/oot fn 0x836b82e0`
// prints them. Exactness: every float operation, its order and each std::fma are the engine's; the compares keep the
// A64 NaN behaviour noted where it matters.
#include "port/lod/instance_lod.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"

namespace hr::port::lod {

namespace {

float lod_table_float(const uint8_t* table, uint32_t offset) {
    float v;
    std::memcpy(&v, table + offset, 4);
    return v;
}

const float kDeviationEpsilon = f32_from_bits(0x33d6bf95u);   // g_83e61094: 1e-7
const float kDistanceRampScale = f32_from_bits(0x3ca3d70au);  // g_83e610ec: 0.02

/// Whether a resource (or one dependency) has finished loading, from its flags and load state.
///
/// The test first rejects a state that is still in flight, with a stricter rule on threads outside the loader's TLS
/// range (they must not see a half-loaded resource); then it requires the "has a state" flag and a final state of
/// 0xe, or 8 with data and no pending bit. The callers test bit 1 and the (unk == 1) gate first. The flags and the
/// state are re-read where the code re-reads them. (0x836b84b8..0x836b8510, 0x836b88ac..0x836b89b4,
/// 0x836b8af0..0x836b8bb8; dependencies 0x836b89f0..0x836b8ad8, 0x836b8bbc..0x836b8bf4)
bool resource_ready(const uint8_t& flags, const ResourceLoadState* const& state, const LodGlobals& g) {
    // (dmb ishld)
    const uint64_t tls = os_get_tls_value(g.tls_slot);
    const ResourceLoadState* s = state;
    if (g.loader_tls_low > tls || g.loader_tls_high < tls) {   // B27: not a loader thread
        if (s) {
            uint8_t b = s->unk_db;
            if (b >= 2) {
                if (b != 6) return false;
                // (dmb ishld)
                b = s->unk_db;
            }
            if (b != 1) {
                if ((int8_t)s->unk_04 < 0) {        // B138
                    const uint8_t c = s->unk_163;
                    if (c >= 2) {
                        if (c != 6) return false;
                        // (dmb ishld)
                    }
                } else if (s->state == 7) {          // B82
                    return false;
                }
            }
        }
    } else if (s) {                                  // B123: a loader thread
        const uint8_t b = s->unk_db;
        if (b >= 2) {
            if (b != 6) return false;
            // (dmb ishld)
        }
    }
    // B83
    if (!(flags >> 3 & 1)) return false;
    const ResourceLoadState* s2 = state;
    if (!s2) return false;
    if (s2->state == 0xe) return true;                    // B86
    if (s2->state != 8 || s2->unk_30 == 0) return false;  // B93
    if (!(s2->unk_0e & 0x80)) return true;                // B94
    return (s2->unk_04 & 0x10) == 0;                      // B95
}

/// The scene owner's rule (B12..B153): the LOD before the minimum clamp.
///
/// Phases: a non-scene owner answers through its virtual function; one LOD, the keep flag or an instance outside
/// the view or its cascades ends early; the model unit's LOD parameters are reached only through a loaded resource;
/// the model kind may force LOD n; the start LOD may be raised or replaced by a forced LOD; then the screen-size
/// rule or the distance rule picks the LOD.
int32_t scene_lod_rule(InstanceViewRecord& rec, const LodQuery& query, const LodGlobals& g) {
    int32_t lod = query.min_lod;                                          // 0x836b83e0
    const SceneLodSettings* S = query.owner;
    const uint64_t vf1 = S->vtable->vfunc1;
    if (vf1 != g.scene_vfunc1) return call_owner_lod_function(vf1, S, &rec, &query);   // B12 -> B122
    const uint64_t vf0 = S->vtable->vfunc0;
    if (vf0 != g.scene_vfunc0) return call_owner_lod_function(vf0, S, &rec, &query);   // B13 -> B122

    // B14..B17: early outs
    const int32_t last = query.lod_count - 1;
    if (last == 0) return lod;
    if (S->lod_flags & SceneLodFlag::kKeepStartLod) return lod;
    const uint32_t mask = rec.visibility_mask;
    const uint32_t in_cascade = (query.occluder_bits & 0xff & 6) != 0 ? (mask >> 5 & 1) : 1u;   // b[query+0x24]
    if ((mask & 0x21) == 0) return last;                                  // B153: neither the view nor cascade 0
    if (!(in_cascade & 1)) return last;

    // B18..B37: the model unit and its LOD parameters, through the resource when the subject is an instance
    const ModelUnit* unit;
    if (query.subject_is_instance == 0) {
        unit = static_cast<const ModelUnit*>(query.subject);
    } else {
        const Instance* inst = static_cast<const Instance*>(query.subject);
        const ResourceSlot* slot = inst->resource->slot;                  // B19
        if (!slot) return lod;
        const ResourceOwner* owner = slot->owner;                         // B20
        if (!owner) return lod;
        if (*owner->loaded == 0) return lod;                              // B21
        const ResourceHandle* handle = slot->handle;                      // B22
        if (!handle) return lod;
        bool ready;                                                       // w21
        if (!(handle->flags >> 1 & 1) || (handle->unk_20 != 0 && handle->unk_18 == 1)) ready = false;   // B23, B24
        else ready = resource_ready(handle->flags, handle->state, g);
        // B31, B96..B106: every dependency with bit 1 set must be ready too
        const int32_t count = handle->dependency_count;
        if (count != 0) {
            const ResourceDependency* dep = handle->dependencies;
            int64_t bytes = (int64_t)count * 0x28;
            do {
                if (dep->flags >> 1 & 1) {                                // B97
                    bool ok;                                              // w8
                    if (dep->unk_18 != 0 && dep->unk_10 == 1) ok = false; // B98
                    else ok = resource_ready(dep->flags, dep->state, g);
                    ready = ready & ok;                                   // B104
                }
                dep++;
                bytes -= 0x28;
            } while (bytes != 0);
        }
        if (!ready) return lod;                                           // B32
        if (!(slot->status >> 16 & 1)) return lod;                        // B33 (ldapr)
        unit = slot->handle->unit;                                        // B34
    }
    if (!unit) return lod;                                                // B35
    const ModelUnitParams* unit_params = unit->params;
    if (!unit_params) return lod;                                         // B36
    const ModelLodParams* Q = unit_params->lod;
    if (!Q) return lod;                                                   // B37

    // B38..B40, B65..B67, B87..B89, B107..B108: the scene may force LOD n for the model's kind
    const uint8_t kind = Q->kind;
    bool force_last = false;
    if ((int32_t)kind > 0) {
        if (kind == 3) force_last = S->forced_max_kinds >> 4 & 1;
        else if (kind == 1) force_last = S->forced_max_kinds >> 6 & 1;
        else if (kind == 2) force_last = S->forced_max_kinds >> 7 & 1;
    } else if (kind == 0) {
        force_last = S->forced_max_kinds >> 5 & 1;
    }
    if (force_last) return query.lod_count;                               // B109

    // B41, B92: the raised start
    if (Q->raise_start == 1) lod = lod > Q->raised_start_lod ? lod : Q->raised_start_lod;
    // B42, B127: the model's forced LOD
    const int32_t forced = (int8_t)Q->forced_lod;
    if (forced != -1) {
        const int32_t m = query.lod_count - 1;
        return forced < m ? forced : m;
    }

    // B43..B52: the screen-size rule. The first LOD whose allowed deviation, seen at the projected size, is small
    // enough; a negative deviation stops at that LOD.
    const int32_t kind_signed = (int8_t)kind;
    if (kind_signed != 3 && (S->render_flags & SceneLodFlag::kScreenSizeRule) != 0) {
        const float first_deviation = Q->max_deviation[0];
        if (!(first_deviation < 0.0f || std::isnan(first_deviation))) {  // B44 (b.lt: taken on NaN)
            const float ps = rec.screen_size;
            if (ps > 1.0f) return lod;                                    // B45
            const float* K = (uint32_t)kind_signed < 4 ? &S->kind_size_factor[kind_signed] : &S->kind_size_factor[0];
            const float H = (Q->flags & ModelLodFlag::kHandheld1080) ? 1080.0f : S->screen_height;
            const int32_t m = query.lod_count - 1;
            if (lod >= m) return m;                                       // B46 -> B52
            const float s = (H * ps) / (*K * S->screen_scale);            // B47
            const float d = query.sphere[3] + query.sphere[3];
            do {                                                          // B48
                const uint32_t k = (uint32_t)lod;
                const float T = Q->max_deviation[k < 15 ? k : 0];
                if (T < 0.0f) return lod;
                if (!(T < kDeviationEpsilon)) {                           // B49
                    if (d / T < s) return lod;                            // B50
                }
                lod = lod + 1;                                            // B51
            } while (m != lod);
            return m;                                                     // B52
        }
    }

    // B68..B78, B90..B91, B134..B152: the distance rule. v, the depth moved by the start ramp, against the limit L;
    // inside it, the LOD grows with (L - v) in steps of MaxLevelDistScale.
    if (S->forced_max_kinds & SceneLodFlag::kForceKind3) return query.lod_count;   // B68 -> B109
    const float D = lod_table_float(query.lod_table, kLodTableDistance);
    const float g1 = std::fma(D, kDistanceRampScale, -1.0f);              // 0x836b876c
    const float s2 = std::fma(Q->start_coefficient, S->start_scale, -1.0f);   // 0x836b8774
    float c = g1 > 1.0f ? 1.0f : g1;
    c = 1.0f - c;
    c = g1 < 0.0f ? 1.0f : c;                                             // 0x836b8784
    const float v = std::fma(std::fma(c, s2, 1.0f), D, rec.view_depth);   // 0x836b878c, 0x836b8790
    float L = S->distance_limit;
    if ((Q->flags & ModelLodFlag::kFovyRule) && S->fovy != 0.0f) {        // B90, B91: the fovy timeline
        L = S->distance_offset + L;
        L = L + *param::inherited_static_offset(S->params->model_lod_param, g.param_type);
        const float fovy = S->fovy;
        float off = S->distance_offset;
        off = *param::inherited_static_offset(S->params->model_lod_param, g.param_type) + off;
        const float F = *param::inherited_fovy_scale(S->params->model_lod_param, g.param_type);
        L = (F * L) / fovy - off;
    }
    if (v > L) return lod;                                                // B70
    const int32_t n = query.lod_count;                                    // B71
    const int32_t cube = (int32_t)(Q->flags << 9) >> 31;                  // -1 with ModelLodFlag::kCubeMapLod
    const int32_t n5 = (n < 5 ? n : 5) + cube;
    // B73..B76, B128..B133: MaxLevelDistScale from the first ModelLodParam node up the chain that sets it
    // (param_node_parent 0x831c3360, inlined)
    const ParamNode* node = S->params->model_lod_param;
    if (!(node->own_max_level_dist_scale & 1)) {
        for (;;) {
            if (node->has_parent == 0) break;
            const param::ParamNodeLink* link = node->parent_link;
            if (!link) break;
            if (link->generation != node->link_generation) break;
            const void* object = link->object;
            if (!object) break;
            const ParamNode* parent = param::cast_param_object(object, g.param_type);
            if (!parent) break;
            node = parent;
            if (node->own_max_level_dist_scale & 1) break;
        }
    }
    const float W0 = Q->max_level_scale * node->max_level_dist_scale;                      // B77
    const float W = n5 > 3 ? W0 * 3.0f : W0;
    const float x = lod_table_float(query.lod_table, kLodTableStepScale) * (L - v);
    const float xs = x * (float)(n5 - 2);
    const int32_t t = fcvtzs_w((double)xs / (double)W + 1.0);
    const int32_t r = W < x ? n5 - 1 : t;                                 // 0x836b8878 (csel pl)
    lod = r > lod ? r : lod;
    if (query.lod_count < 6) return lod;
    // B134..B152: models with 6 LODs or more spread the first levels over the whole range
    const int32_t nn = n + cube;
    if (lod > 2) {
        if (lod == 3) return nn - 2;                                      // B152
        if (lod == 4) return nn - 1;                                      // B150
        return lod;
    }
    if (lod == 1) return nn - 5;                                          // B151
    if (lod == 2) return nn - 3;                                          // B137
    return lod;
}

}  // namespace

void choose_instance_lod(InstanceViewRecord& rec, const LodQuery& query, const LodGlobals& g) {
    rec.occluder_bits = (uint8_t)query.occluder_bits;                     // 0x836b8310
    uint32_t lod8;
    if (rec.flags & 1) {
        lod8 = rec.lod;                                                   // B9: keep the stored LOD
    } else {
        int32_t floor = query.min_lod;                                    // B1 (w9)
        int32_t lod;                                                      // w10
        if (rec.lod_source != &rec.lod) {                                 // B11: a forced LOD
            const int32_t forced = *rec.lod_source;
            const int32_t m = query.lod_count - 1;
            lod = forced < m ? forced : m;
        } else if (query.owner == nullptr) {                              // B3: no owner
            if (g.ownerless_distance_rule == 1) {                         // B4: the depth ramp
                const float a = rec.view_depth + lod_table_float(query.lod_table, kLodTableDistance);
                const float V = query.view_depth_limit;
                if (a < V) {                                              // B57
                    const int32_t n = query.lod_count;
                    if ((int64_t)n - 2 < 0) {
                        lod = floor;                                      // B62
                    } else {
                        const float f = (V - a) * lod_table_float(query.lod_table, kLodTableStepScale);   // B58
                        if (f <= 1.0f) lod = fcvtzs_w(std::fma(f, (float)(uint32_t)(n - 2), 1.0f));      // B64
                        else lod = n - 1;                                 // B59
                    }
                } else {
                    lod = floor;                                          // B5
                }
            } else {                                                      // B53: the size table (dead: the global is 1)
                int32_t k = query.lod_count;
                const float ps = rec.screen_size;
                for (;;) {
                    if ((int64_t)k - 1 < 0) {                             // B54 -> B60
                        lod = floor;
                        break;
                    }
                    const float T = lod_table_float(query.lod_table, 8 + 4 * (uint32_t)k);   // B55 (k before the decrement)
                    k = k - 1;
                    if (ps < T) {                                         // b.pl loops on >= or unordered
                        lod = k + 1;                                      // B56
                        break;
                    }
                }
            }
        } else {
            lod = scene_lod_rule(rec, query, g);                          // B12.. -> B78
            floor = query.min_lod;
        }
        lod = lod > floor ? lod : floor;                                  // B6
        rec.lod = (uint8_t)lod;
        lod8 = (uint32_t)lod & 0xff;
    }
    // B7, B10: at or past the cascade cut, the instance drops its cascade bits (5..8)
    if (lod8 >= query.lod_table[kLodTableCascadeCut]) rec.visibility_mask &= 0xfffffe1fu;
}

}  // namespace hr::port::lod
