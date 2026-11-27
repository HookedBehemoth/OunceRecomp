// Verified against 0x836b82e0 .. 0x836b8c2c by line on 2026-11-27: 0 deviations fixed
// The instance LOD choice f_836b82e0 (header: hr/port/instance_lod.h). Block names (B<n>) and addresses are the
// function's basic blocks as `tools/re/re --game games/oot fn 0x836b82e0` prints them.
#include "port/instance_lod.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"

namespace hr::port {

namespace {

float t_f32(const uint8_t* t, uint32_t off) {
    float v;
    std::memcpy(&v, t + off, 4);
    return v;
}

// g_83e61094 (rodata): 1e-7f
const float kDeviationEps = f32_from_bits(0x33d6bf95u);
// g_83e610ec (rodata): 0.02f
const float kDistanceScale = f32_from_bits(0x3ca3d70au);

// The load-state test of the model resource handle (0x836b84b8..0x836b8510, 0x836b88ac..0x836b89b4, 0x836b8af0..
// 0x836b8bb8) and of each of its dependencies (0x836b89f0..0x836b8ad8, 0x836b8bbc..0x836b8bf4): the part after the
// bit 1 and the (q, w == 1) gates, which the callers do. flags and state are re-read where the code re-reads them.
bool res_ready(const uint8_t& flags, const ResLoadState* const& state, const LodGlobals& g) {
    // (dmb ishld)
    const uint64_t tls = hook_os_get_tls_value(g.tls_slot);
    const ResLoadState* s = state;
    if (g.range_q98 > tls || g.range_qa0 < tls) {   // B27: not a loader thread
        if (s) {
            uint8_t b = s->bdb;
            if (b >= 2) {
                if (b != 6) return false;
                // (dmb ishld)
                b = s->bdb;
            }
            if (b != 1) {
                if ((int8_t)s->b04 < 0) {        // B138
                    const uint8_t c = s->b163;
                    if (c >= 2) {
                        if (c != 6) return false;
                        // (dmb ishld)
                    }
                } else if (s->w10 == 7) {        // B82
                    return false;
                }
            }
        }
    } else if (s) {                                  // B123: a loader thread
        const uint8_t b = s->bdb;
        if (b >= 2) {
            if (b != 6) return false;
            // (dmb ishld)
        }
    }
    // B83
    if (!(flags >> 3 & 1)) return false;
    const ResLoadState* s2 = state;
    if (!s2) return false;
    if (s2->w10 == 0xe) return true;                 // B86
    if (s2->w10 != 8 || s2->q30 == 0) return false;  // B93
    if (!(s2->b0e & 0x80)) return true;              // B94
    return (s2->b04 & 0x10) == 0;                    // B95
}

// The owner path, B12..B153: the value [sp+0x1c] holds when the code reaches B78
int32_t owner_rule(InstanceViewRecord& rec, const LodParams& p, const LodGlobals& g) {
    int32_t lod = p.w28;                                                  // 0x836b83e0
    const LodOwner* S = p.q18;
    const uint64_t vf1 = S->q00->vf08;
    if (vf1 != g.g_84caa3e8) return hook_lod_owner_call(vf1, S, &rec, &p);   // B12 -> B122
    const uint64_t vf0 = S->q00->vf00;
    if (vf0 != g.g_84caa3e0) return hook_lod_owner_call(vf0, S, &rec, &p);   // B13 -> B122

    // B14..B17
    const int32_t n1 = p.w2c - 1;
    if (n1 == 0) return lod;
    if (S->we30 >> 3 & 1) return lod;
    const uint32_t mask = rec.w08;
    const uint32_t cascade = (p.w24 & 0xff & 6) != 0 ? (mask >> 5 & 1) : 1u;   // b[P+0x24]
    if ((mask & 0x21) == 0) return n1;                                    // B153
    if (!(cascade & 1)) return n1;

    // B18..B37: the model unit U, and its LOD parameters Q
    const ModelUnit* U;
    if (p.w40 == 0) {
        U = static_cast<const ModelUnit*>(p.q38);
    } else {
        const Instance* I = static_cast<const Instance*>(p.q38);
        const ResSlot* R = I->q18->q68;                                   // B19
        if (!R) return lod;
        const ResA0* A = R->q00;                                          // B20
        if (!A) return lod;
        if (*A->qa0 == 0) return lod;                                     // B21
        const ResHandle* H = R->q08;                                      // B22
        if (!H) return lod;
        bool ready;                                                       // w21
        if (!(H->b08 >> 1 & 1) || (H->q20 != 0 && H->w18 == 1)) ready = false;   // B23, B24 -> B30
        else ready = res_ready(H->b08, H->q10, g);
        // B31, B96..B106: each dependency with bit 1 set
        const int32_t count = H->w30;
        if (count != 0) {
            const ResEntry* E = H->q38;
            int64_t bytes = (int64_t)count * 0x28;
            do {
                if (E->b00 >> 1 & 1) {                                    // B97
                    bool ok;                                              // w8
                    if (E->q18 != 0 && E->w10 == 1) ok = false;           // B98
                    else ok = res_ready(E->b00, E->q08, g);
                    ready = ready & ok;                                   // B104
                }
                E++;
                bytes -= 0x28;
            } while (bytes != 0);
        }
        if (!ready) return lod;                                           // B32
        if (!(R->w3c >> 16 & 1)) return lod;                              // B33 (ldapr)
        U = R->q08->q00;                                                  // B34
    }
    if (!U) return lod;                                                   // B35
    const ModelUnit78* X = U->q78;
    if (!X) return lod;                                                   // B36
    const LodQ* Q = X->q18;
    if (!Q) return lod;                                                   // B37

    // B38..B40, B65..B67, B87..B89, B107..B108: the kind's forced LOD n
    const uint8_t kind = Q->b87;
    bool forced_n = false;
    if ((int32_t)kind > 0) {
        if (kind == 3) forced_n = S->be36 >> 4 & 1;
        else if (kind == 1) forced_n = S->be36 >> 6 & 1;
        else if (kind == 2) forced_n = S->be36 >> 7 & 1;
    } else if (kind == 0) {
        forced_n = S->be36 >> 5 & 1;
    }
    if (forced_n) return p.w2c;                                           // B109

    // B41, B92: the raised start
    if (Q->b3c == 1) lod = lod > Q->w38 ? lod : Q->w38;
    // B42, B127: the forced LOD
    const int32_t forced = (int8_t)Q->b84;
    if (forced != -1) {
        const int32_t m = p.w2c - 1;
        return forced < m ? forced : m;
    }

    // B43..B52: the screen-size rule
    const int32_t ks = (int8_t)kind;
    if (ks != 3 && (S->qe20 & 0x400000u) != 0) {
        const float q48 = Q->f48[0];
        if (!(q48 < 0.0f || std::isnan(q48))) {                           // B44 (b.lt: less or unordered)
            const float ps = rec.f0c;
            if (ps > 1.0f) return lod;                                    // B45
            const float* K = (uint32_t)ks < 4 ? &S->f1518[ks] : &S->f1518[0];
            const float H = (Q->w88 >> 23 & 1) ? 1080.0f : S->f1510;       // b[Q+0x8a] bit 7
            const int32_t m = p.w2c - 1;
            if (lod >= m) return m;                                       // B46 -> B52
            const float s = (H * ps) / (*K * S->f1514);                   // B47
            const float d = p.q10[3] + p.q10[3];
            do {                                                          // B48
                const uint32_t k = (uint32_t)lod;
                const float T = Q->f48[k < 15 ? k : 0];
                if (T < 0.0f) return lod;
                if (!(T < kDeviationEps)) {                               // B49
                    if (d / T < s) return lod;                            // B50
                }
                lod = lod + 1;                                            // B51
            } while (m != lod);
            return m;                                                     // B52
        }
    }

    // B68..B78, B90..B91, B134..B152: the distance rule
    if (S->be36 >> 4 & 1) return p.w2c;                                   // B68 -> B109
    const float D = t_f32(p.q00, 0);
    const float g1 = std::fma(D, kDistanceScale, -1.0f);                  // 0x836b876c
    const float s2 = std::fma(Q->f40, S->fd90, -1.0f);                    // 0x836b8774
    float c = g1 > 1.0f ? 1.0f : g1;
    c = 1.0f - c;
    c = g1 < 0.0f ? 1.0f : c;                                             // 0x836b8784
    const float v = std::fma(std::fma(c, s2, 1.0f), D, rec.f10);          // 0x836b878c, 0x836b8790
    float L = S->fd8c;
    if ((Q->w88 >> 24 & 1) && S->fd88 != 0.0f) {                          // B90, B91
        L = S->fd84 + L;
        L = L + *param_node_static_offset(S->qd50->q150, g.param_type);
        const float fovy = S->fd88;
        float off = S->fd84;
        off = *param_node_static_offset(S->qd50->q150, g.param_type) + off;
        const float F = *param_node_fovy_scale(S->qd50->q150, g.param_type);
        L = (F * L) / fovy - off;
    }
    if (v > L) return lod;                                                // B70
    const int32_t n = p.w2c;                                              // B71
    const int32_t cube = (int32_t)(Q->w88 << 9) >> 31;                    // -1 with Q+0x88 bit 22
    const int32_t n5 = (n < 5 ? n : 5) + cube;
    const ParamNode* node = S->qd50->q150;
    if (!(node->b5d & 1)) {
        for (;;) {                                                        // B73..B76, B128..B133 (f_831c3360 inlined)
            if (node->q10 == 0) break;
            const ParamNodeLink* link = node->q18;
            if (!link) break;
            if (link->w0c_generation != node->w20) break;
            const void* object = link->q00_object;
            if (!object) break;
            const ParamNode* parent = hook_param_object_cast(object, g.param_type);
            if (!parent) break;
            node = parent;
            if (node->b5d & 1) break;
        }
    }
    const float W0 = Q->f44 * node->f50;                                  // B77
    const float W = n5 > 3 ? W0 * 3.0f : W0;
    const float x = t_f32(p.q00, 8) * (L - v);
    const float xs = x * (float)(n5 - 2);
    const int32_t t = fcvtzs_w((double)xs / (double)W + 1.0);
    const int32_t r = W < x ? n5 - 1 : t;                                 // 0x836b8878 (csel pl)
    lod = r > lod ? r : lod;
    if (p.w2c < 6) return lod;
    const int32_t nn = n + cube;                                          // B134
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

void instance_lod_choose(InstanceViewRecord& rec, const LodParams& p, const LodGlobals& g) {
    rec.b15 = (uint8_t)p.w24;                                             // 0x836b8310
    uint32_t lod8;
    if (rec.b16 & 1) {
        lod8 = rec.b14;                                                   // B9
    } else {
        int32_t floor = p.w28;                                            // B1 (w9)
        int32_t lod;                                                      // w10
        if (rec.q00 != &rec.b14) {                                        // B11: a forced LOD
            const int32_t forced = *rec.q00;
            const int32_t m = p.w2c - 1;
            lod = forced < m ? forced : m;
        } else if (p.q18 == nullptr) {                                    // B3: no owner
            if (g.g_84ea2cd0 == 1) {                                      // B4
                const float a = rec.f10 + t_f32(p.q00, 0);
                const float V = p.f30;
                if (a < V) {                                              // B57
                    const int32_t n = p.w2c;
                    if ((int64_t)n - 2 < 0) {
                        lod = floor;                                      // B62
                    } else {
                        const float f = (V - a) * t_f32(p.q00, 8);        // B58
                        if (f <= 1.0f) lod = fcvtzs_w(std::fma(f, (float)(uint32_t)(n - 2), 1.0f));   // B64
                        else lod = n - 1;                                 // B59
                    }
                } else {
                    lod = floor;                                          // B5
                }
            } else {                                                      // B53: the size table (dead, see header)
                int32_t k = p.w2c;
                const float ps = rec.f0c;
                for (;;) {
                    if ((int64_t)k - 1 < 0) {                             // B54 -> B60
                        lod = floor;
                        break;
                    }
                    const float T = t_f32(p.q00, 8 + 4 * (uint32_t)k);    // B55 (k before the decrement)
                    k = k - 1;
                    if (ps < T) {                                         // b.pl loops on >= or unordered
                        lod = k + 1;                                      // B56
                        break;
                    }
                }
            }
        } else {
            lod = owner_rule(rec, p, g);                                  // B12.. -> B78
            floor = p.w28;
        }
        lod = lod > floor ? lod : floor;                                  // B6
        rec.b14 = (uint8_t)lod;
        lod8 = (uint32_t)lod & 0xff;
    }
    if (lod8 >= p.q00[0x4c]) rec.w08 &= 0xfffffe1fu;                      // B7, B10
}

}  // namespace hr::port
