// env_cube_frame_setup 0x8035d6a0: see cube_frame_setup.h.
#include "port/env/cube_frame_setup.h"

#include <bit>
#include <cstring>

#include "port/math/a64_arith.h"
#include "port/math/a64_fused.h"
#include "port/math/mtx34_inverse.h"

namespace hr::port::env {

namespace {

using a64::fadd;
using a64::fdiv;
using a64::fmadd;
using a64::fmul;
using a64::fnmadd;
using a64::fsub;

float bits(uint32_t u) { return std::bit_cast<float>(u); }

/// fcmp s, #0.0; fcsel gt: ordered and > 0
bool gt0(float v) { return v > 0.0f; }

/// The perspective projection on the stack (0x8035d938..0x8035da44): P2 at sp+0x3e8, P1 at sp+0x328. The engine's
/// class is 0xc0 bytes: params[9..] are not written.
void projection_init(SeadProjection& p, const EnvCubeFrameConstants& k, uint8_t depth_swap, float near_z, float far_z) {
    p.vtable = reinterpret_cast<const view::SeadProjectionVtable*>(k.projection_vtable);
    std::memset(p.matrix, 0, 0x80);                    // +0xc..+0x8b
    p.matrix_dirty = 1, p.device_dirty = 1;            // h +8 = 0x101
    p.depth_mode = 2;                                  // +0xb
    p.depth_swap = depth_swap;                         // +0xa
    p.rotation = static_cast<int32_t>(k.rotation);     // +0x8c
    p.device_z_scale = k.z_scale;                      // +0x90
    p.device_z_offset = k.z_offset;                    // +0x94
    p.params[0] = near_z, p.params[1] = far_z;         // +0x98, +0x9c
    p.params[2] = bits(0x3fc90fdbu);                   // +0xa0: fovy pi / 2
    p.params[3] = bits(0x3f3504f3u);                   // +0xa4
    p.params[4] = bits(0x3f3504f3u);                   // +0xa8
    p.params[5] = bits(0x3f800000u);                   // +0xac
    p.params[6] = bits(0x3f800000u);                   // +0xb0: aspect 1
    p.params[7] = 0.0f, p.params[8] = 0.0f;            // +0xb4 (stur xzr)
}

/// The frustum F at sp+0xb8 at its defaults (0x8035da48..0x8035dbd8)
void frustum_init(Frustum& f, const EnvCubeFrameConstants& k) {
    f.vtable = k.frustum_vtable;
    for (int i = 0; i < 4; i++) {
        std::memcpy(f.side_planes[i], k.plane_init, 12);
        f.side_planes[i][3] = 0.0f;                     // +0x14 / +0x24 / +0x34 stores; +0x44 by the memset
    }
    std::memset(f.near_corners, 0, sizeof f.near_corners);   // the memset +0x44..+0xa7
    std::memset(f.far_corners, 0, sizeof f.far_corners);
    std::memcpy(f.view, k.identity34, 0x30);
    std::memcpy(f.inverse_view, k.identity34, 0x30);
    std::memcpy(f.view44, k.identity44, 0x40);
    std::memcpy(f.projection, k.identity44, 0x40);
    std::memcpy(f.inverse_projection, k.identity44, 0x40);
    f.offset[0] = 0.0f, f.offset[1] = 0.0f;            // sp+0x2a0 (xzr)
    f.near_z = bits(0x3f800000u), f.far_z = bits(0x447a0000u);   // 1, 1000
    f.fovy = bits(0x3f490fdbu), f.aspect = bits(0x3fe38e39u);    // pi / 4, 16 / 9
    f.unk_1d8 = bits(0x3f800000u), f.tan_half_fovy = bits(0x3f800000u);
    f.inv_tan_half_fovy = bits(0x3f800000u), f.inv_depth_range = bits(0x3a833405u);   // 1 / 999
    for (int i = 0; i < 6; i++) {
        std::memcpy(f.world_planes[i], k.plane_init, 12);
        f.world_planes[i][3] = 0.0f;
    }
    for (int i = 0; i < 3; i++) f.aabb_min[i] = bits(0x7f7fffffu), f.aabb_max[i] = bits(0xff7fffffu);
    f.unk_268 = static_cast<uint16_t>((k.depth_mode & 0xff) << 8);   // +0x268 = 0, +0x269 = the depth mode's byte
}

/// One face record (0x8035de34..0x8035dee8 and 0x8035deec..0x8035dfa8)
void face_record_write(EnvCubeFaceRecord& r, const EnvCubeEntry& e, const float rect[4], const EnvCubeFrameConstants& k) {
    std::memcpy(r.rect, rect, 16);
    std::memcpy(r.rect_copy, r.rect, 16);              // ldp x / stp x: a word copy
    r.rotation = k.rotation;
    r.unk_a4 = 0;
    r.unk_a8 = bits(0x3f800000u);
    const EnvCubeTarget* t = e.target->target;         // re-read for each record
    for (int i = 0; i < 8; i++) r.surface_bytes[i] = t->surfaces[i] ? t->surfaces[i]->unk_c0 : 0;
    r.unk_b8 = 0x5c;
}

}  // namespace

void env_cube_unit_request(EnvCubeUnitPool& pool, EnvCubeEntry& e, int32_t face, uint32_t index) {
    env_cube_pool_lock(pool);
    EnvCubeListNode* node = nullptr;
    if (pool.request_count >= 1) {                     // 0x8035e62c (b.lt)
        node = pool.requests.next;
        EnvCubeListNode* const prev = node->prev;
        EnvCubeListNode* const next = node->next;
        if (prev) prev->next = next;
        if (next) next->prev = node->prev;             // re-read (ldr x10, [x8])
        node->prev = nullptr, node->next = nullptr;
        pool.request_count -= 1;
    }
    EnvCubeUnit* u = nullptr;
    if (node) u = reinterpret_cast<EnvCubeUnit*>(reinterpret_cast<uint8_t*>(node) -
                                                 static_cast<int64_t>(pool.request_node_offset));
    if (u) {
        const uint32_t c8 = u->unk_29c8, c0 = u->unk_29c0;
        bool same = false;
        if (c8 == 0) {
            u->unk_29c8 = c0;
            same = true;
        } else {
            same = c0 == c8;
        }
        if (same && (reinterpret_cast<const uint8_t*>(u)[0x2d78] & 4u)) {   // ldrb: the low byte
            uint64_t xy;
            uint32_t z;
            std::memcpy(&xy, pool.default_eye, 8), std::memcpy(&z, &pool.default_eye[2], 4);
            std::memcpy(&u->eye[2], &z, 4), std::memcpy(u->eye, &xy, 8);
        }
        u->unk_29d0 = pool.unk_444;
        u->unk_29d4 = pool.unk_448;
        u->unk_29d8 = pool.unk_44c;
        uint8_t* const t1 = pool.targets + static_cast<int64_t>(static_cast<int32_t>(index)) * 0x420;
        const uint32_t n1 = pool.target_count;
        uint8_t* const t2 = pool.targets2 + static_cast<int64_t>(static_cast<int32_t>(index)) * 0x420;
        uint8_t* const sel1 = index < n1 ? t1 : nullptr;
        uint8_t* const sel2 = index < pool.target2_count ? t2 : nullptr;
        if (face == -1) face = e.face;
        e.target = reinterpret_cast<const EnvCubeTargetRef*>(sel1);
        e.target2 = sel2;
        e.pool = &pool;
        e.unit = u;
        e.face = face;
        e.unk_190 = -1;
        const uint32_t w440 = pool.unk_440;
        e.unk_1a0 = 0;
        e.sh_pending = 0;
        e.unk_168 = w440;
        uint16_t mips;
        std::memcpy(&mips, u->texture + 0x40, 2);
        e.unk_130 = 0;
        const uint32_t mc = mips > 1 ? mips : 1u;      // csinc hi
        e.mip_count[0] = static_cast<float>(mc), e.mip_count[1] = static_cast<float>(mc);
        u->entry = reinterpret_cast<uint64_t>(&e);
        EnvCubeUnit* const u2 = e.unit;
        if (u2->unk_29c0 == u2->unk_29c8) {
            uint64_t xy;
            uint32_t z;
            std::memcpy(&xy, u->eye, 8), std::memcpy(&z, &u->eye[2], 4);
            std::memcpy(&e.eye[2], &z, 4), std::memcpy(e.eye, &xy, 8);
            e.near_z = u->near_z;
            e.far_z = u->far_z;
            u2->flags &= 0xfffffffeu;
        }
    }
    env_cube_pool_unlock(pool);
}

void env_cube_frame_setup(EnvCubeManager& m, const EnvCubeFrameConstants& k) {
    // 0x8035d6d4..0x8035d6fc
    m.key_job.unk_2c = 0;
    m.key_job.unk_40 = 0;
    m.key_job.unk_10 = 0xffffffffu, m.key_job.unk_18 = 0;
    m.key_job2.unk_2c = 0;
    m.key_job2.unk_10 = 0xffffffffu, m.key_job2.unk_18 = 0;
    m.key_job2.unk_40 = 0;
    m.flags = static_cast<uint16_t>(m.flags & 0xfffbu);

    // 1. The face budget (0x8035d700..0x8035d7e0)
    const int64_t count = m.entry_count;
    if (count == 0) {
        m.face_count = 0;                              // 0x8035e0cc
    } else {
        EnvCubeEntry* e = m.entries;
        uint64_t left = static_cast<uint64_t>(count) * 0x1c0u;
        uint32_t given = 0, index = 0;
        do {
            bool have = e->unit != nullptr;
            int32_t begin = 0;
            if (have) {
                begin = e->face_begin;
            } else if (m.pool.request_count != 0) {
                env_cube_unit_request(m.pool, *e, -1, index);
                const uint64_t ef8 = m.unk_ef8;
                e->unk_198 = 0;
                e->face_begin = 0, e->face_end = 0;    // strh wzr
                e->unk_1b0 = ef8;
                begin = 0;
                have = e->unit != nullptr;
            }
            if (have) {
                const int32_t room = static_cast<int32_t>(m.views.view_count - given);
                const int32_t per = m.faces_per_frame;
                const int32_t take = per < room ? per : room;     // csel lt
                const int32_t end = take + begin;
                const int32_t end7 = end < 7 ? end : 7;
                const int32_t end6 = end < 6 ? end : 6;
                e->face_end = static_cast<int8_t>(end7);
                given += (end7 == begin) ? 0u : static_cast<uint32_t>(end6 - begin);
                m.flags = static_cast<uint16_t>(m.flags | EnvCubeManagerFlag::kActive);
            }
            if (e->sh_pending >= 1) env_cube_entry_sh_update(*e);
            index++, e++;
            left -= 0x1c0u;
        } while (left != 0);
        m.face_count = static_cast<int8_t>(given);

        if ((given & 0xffu) != 0) {
            // 2. The views' system textures (0x8035d7ec..0x8035d8ac)
            env_cube_scene_view_write(m.views);
            if (!(m.views.flags & 2u))
                for (int s = 0; s < 44; s++)
                    if (const uint64_t src = m.system_texture_sources[s]) {
                        m.views.system_textures[s] = src;
                        m.views.slots[s].flags = static_cast<uint8_t>(m.views.slots[s].flags & 0xfeu);
                    }
            env_cube_system_texture_table_write(m.views, 0);

            // 3. The face cameras (0x8035d8b0..0x8035dfc0)
            const int64_t n = m.entry_count;
            if (n != 0) {
                EnvCubeEntry* const entries = m.entries;
                EnvCubeEntry* const last = reinterpret_cast<EnvCubeEntry*>(reinterpret_cast<uint8_t*>(entries) + n * 0x1c0);
                uint32_t c = 0;
                EnvCubeFaceCamera cam;
                SeadProjection p1, p2;
                Frustum f;
                for (EnvCubeEntry* e = entries;; ) {
                    EnvCubeUnit* const u = e->unit;
                    if (u) {
                        const uint8_t swap = static_cast<uint8_t>((m.pool.mode >> EnvCubeMode::kDepthSwapBit) & 1u);
                        const float n2 = gt0(m.cull_near) ? m.cull_near : u->near_z;
                        const float f2 = gt0(m.cull_far) ? m.cull_far : u->far_z;
                        projection_init(p2, k, swap, n2, f2);
                        projection_init(p1, k, swap, u->near_z, u->far_z);
                        frustum_init(f, k);
                        const float ex = u->eye[0], ey = u->eye[1], ez = u->eye[2];
                        env_cube_frustum_projection(f, p1);

                        const int32_t end_raw = e->face_end, begin = e->face_begin;
                        const int32_t end = end_raw < 6 ? end_raw : 6;
                        if (begin < end) {
                            uint32_t c2 = c << 1;
                            for (int32_t face = begin;;) {
                                cam.vtable = k.camera_vtable;
                                const float* t = reinterpret_cast<const float*>(
                                    reinterpret_cast<const uint8_t*>(k.face_table) +
                                    static_cast<uint64_t>(static_cast<uint32_t>(face)) * 0x24u);
                                float rows[3][4];
                                for (int i = 0; i < 3; i++) {
                                    float w = fmul(ey, t[3 * i + 1]);
                                    w = fmadd(t[3 * i], ex, w);
                                    w = fnmadd(t[3 * i + 2], ez, w);
                                    rows[i][0] = t[3 * i], rows[i][1] = t[3 * i + 1], rows[i][2] = t[3 * i + 2];
                                    rows[i][3] = w;
                                }
                                std::memcpy(cam.source, rows, 0x30);
                                std::memcpy(cam.view, rows, 0x30);
                                std::memcpy(f.view, rows, 0x30);
                                math::mtx34_inverse(&f.inverse_view[0][0], &cam.view[0][0]);
                                for (int j = 0; j < 4; j++) {
                                    for (int i = 0; i < 3; i++) f.view44[j][i] = cam.view[i][j];
                                    f.view44[j][3] = j == 3 ? bits(0x3f800000u) : 0.0f;
                                }
                                env_cube_frustum_world(f);

                                const EnvCubeTarget* tg = e->target->target;
                                float rect[4] = {tg->rect[0], tg->rect[1], tg->rect[2], tg->rect[3]};
                                if (m.pool.mode & EnvCubeMode::kDoubleSize)
                                    rect[2] = fadd(rect[2], rect[2]), rect[3] = fadd(rect[3], rect[3]);
                                const uint64_t gi = c < m.gpu_record_count ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(c))) : 0;
                                env_cube_gpu_record_set(m.gpu_records + gi * 0x600u, f);
                                env_cube_view_camera_set(m.views, c, cam.view, p2, cam.view, k.unk_470_source);

                                // m2 of the view's c3 block (0x8035dd88..0x8035de04)
                                EnvCubeView* v = m.views.views + (c < m.views.view_count ? c : 0u);
                                const uint64_t cpu = v->block.current_cpu;
                                const uint64_t fn = v->block.vtable[5];
                                if (fn != k.alignment_default) {
                                    env_cube_block_alignment(fn, v->block);
                                    const uint64_t fn2 = v->block.vtable[5];
                                    if (fn2 != k.alignment_default) env_cube_block_alignment(fn2, v->block);
                                }
                                const float w = fsub(rect[2], rect[0]);
                                const float iw = fdiv(1.0f, w);
                                const float h = fsub(rect[3], rect[1]);
                                const float ih = fdiv(1.0f, h);
                                const float iw_ = gt0(w) ? iw : 0.0f;
                                const float ih_ = gt0(h) ? ih : 0.0f;
                                float* m2 = reinterpret_cast<float*>(cpu + (*v->block.layout)[2].offset);
                                m2[0] = w, m2[1] = h;
                                m2[4] = w, m2[5] = h;
                                m2[2] = iw_, m2[3] = ih_;
                                m2[6] = iw_, m2[7] = ih_;

                                EnvCubeView* v2 = reinterpret_cast<EnvCubeView*>(
                                    reinterpret_cast<uint8_t*>(m.views.views) +
                                    static_cast<int64_t>(static_cast<int32_t>(c)) * 0x480);
                                const void* mat = env_cube_projection_matrix(p1);
                                env_cube_view_pool_write(m.views, c, v2, mat, f, 1, 0);

                                const int64_t r = static_cast<int32_t>(c2);
                                face_record_write(m.records[c2 < m.record_count ? r : 0], *e, rect, k);
                                face_record_write(m.records[m.record_count <= (c2 | 1u) ? 0 : r + 1], *e, rect, k);

                                c++, c2 += 2, face++;
                                if (face == end) break;
                            }
                        }
                    }
                    e++;
                    if (e == last) break;
                }
            }
        }
    }

    // 4. The camera list (0x8035dfc4..0x8035e018)
    m.unk_018 = 0;
    const int32_t cams = m.face_count;
    m.camera_count = cams;
    uint8_t* const base = reinterpret_cast<uint8_t*>(&m);
    if (cams >= 1) {
        uint64_t fr = reinterpret_cast<uint64_t>(m.views.views) + 0x60;
        for (int32_t i = 0; i < cams; i++, fr += 0x480) std::memcpy(base + 0xf20 + 8 * i, &fr, 8);
    }
    const uint8_t lod = m.lod;
    m.unk_1120 = reinterpret_cast<uint64_t>(base + 0x18);
    m.unk_1130 = reinterpret_cast<uint64_t>(base + 0x48);
    m.camera_lod = lod;
    m.unk_1138 = reinterpret_cast<uint64_t>(base + 0x148);
    m.unk_1128 = reinterpret_cast<uint64_t>(base + 0x30);
}

}  // namespace hr::port::env
