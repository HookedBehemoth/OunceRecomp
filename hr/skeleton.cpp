#include "skeleton.h"
#include "stand_in.h"

#include <cmath>

#include "bfres.h"
#include "nn/g3d/g3d_SkeletonObj.h"
#include "nn/util/util_Memory.h"

namespace hr {

namespace {

/// One bone: W = P x L as the pass does it on columns, lane by lane (0x81500788..0x815007d0, 0x815008c8..0x81500914):
/// each column k < 3 is fmul(P0, L.k.x), then fmla(P1, L.k.y), fmla(P2, L.k.z); the translation column the same, then
/// fadd P3. P and W as rows: column j of row i is m[4 i + j]
void mul(const float P[12], const float L[12], float W[12]) {
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 4; k++) {
            float c = P[4 * i + 0] * L[0 * 4 + k];
            c = std::fma(P[4 * i + 1], L[1 * 4 + k], c);
            c = std::fma(P[4 * i + 2], L[2 * 4 + k], c);
            if (k == 3) c = c + P[4 * i + 3];
            W[4 * i + k] = c;
        }
}

}  // namespace

void skeleton_palette(const Skeleton& sk, const std::vector<std::array<float, 12>>& world, std::vector<float>& out) {
    // (skeleton_palette_block_write 0x815001f0 (libs g3d): smooth entry i is
    // W[matrix_to_bone[i]] x InvModel[i], fma(B.r2, W.c2, fma(B.r1, W.c1, B.r0 W.c0)) plus +0.0 on lanes 0..2; a rigid
    // entry W's rows bit for bit. The world as the port's columns; a bone index outside the skeleton reads an identity
    // appended after the bones (the game's tables have none). The engine calls it once per unit when
    // h[unit+0x2fc] & 0x1a00 == 0, before shape_world_write_units; hr computes it for every posed model drawn)
    const size_t n = sk.matrix_to_bone.size();
    out.assign(12 * n, 0);
    if (!n || sk.inverse.size() < 12 * (size_t)sk.smooth || (size_t)sk.smooth + sk.rigid > n) return;
    std::vector<nn::util::MatrixColumnMajor4x3f> W(world.size() + 1);
    for (size_t b = 0; b <= world.size(); b++)
        for (int r = 0; r < 3; r++)
            for (int j = 0; j < 4; j++) {
                const float val = b < world.size() ? world[b][4 * r + j] : (r == j ? 1.0f : 0.0f);
                if (r == 0) W[b].c[j].x = val;
                else if (r == 1) W[b].c[j].y = val;
                else W[b].c[j].z = val;
            }
    std::vector<int16_t> to_bone(sk.matrix_to_bone);
    for (int16_t& b : to_bone)
        if (b < 0 || (size_t)b >= world.size()) b = (int16_t)world.size();
    std::vector<nn::util::MatrixRowMajor4x3f> inv(sk.smooth);
    for (size_t i = 0; i < sk.smooth; i++)
        for (int r = 0; r < 3; r++)
            for (int k = 0; k < 4; k++) inv[i].m[r][k] = sk.inverse[12 * i + 4 * r + k];
    nn::g3d::ResSkeleton res{};
    res.matrixToBone = to_bone.data();
    res.inverseModel = inv.data();
    res.smoothCount = sk.smooth;
    res.rigidCount = sk.rigid;

    alignas(8) uint8_t skelBuf[sizeof(nn::g3d::SkeletonObj)] = {};
    const nn::g3d::ResSkeleton* pRes = &res;
    const nn::util::MatrixColumnMajor4x3f* pW = W.data();
    nn::util::CopyMemory(skelBuf + 0x00, &pRes, sizeof(pRes));
    nn::util::CopyMemory(skelBuf + 0x20, &pW, sizeof(pW));
    const auto* pSkel = reinterpret_cast<const nn::g3d::SkeletonObj*>(skelBuf);
    pSkel->CalculateMtxBlock(out.data());
}

bool skeleton_world(const Skeleton& sk, int mode, const float root[12], const std::vector<BoneLocal>& local,
                    std::vector<std::array<float, 12>>& out) {
    if (mode < 0 || mode > 2) return false;
    const size_t n = sk.bones.size();
    if (local.size() < n) return false;
    out.assign(n, {});
    for (size_t b = 0; b < n; b++) {
        // (bone 0 under the root matrix; bone b under its parent h[bone + 0x22] (0x81500854..0x8150086c, 0x815011dc))
        const float* P = root;
        const BoneLocal* PL = nullptr;
        if (b > 0) {
            const int16_t p = sk.bones[b].parent;
            if (p < 0 || (size_t)p >= b) return false;
            P = out[p].data();
            PL = &local[p];
        }
        const BoneLocal& L = local[b];
        float* W = out[b].data();
        const bool identity = (~L.flags & 0x0c000000u) == 0;   // (bits 26 and 27: rotate and translate zero)
        if (mode == 2 && PL && (L.flags & 0x00800000u) && (~PL->flags & 0x03000000u) != 0) {
            // (mode 2, a bone with bit 23 (segment scale compensate) under a parent whose scale counts
            // (0x815011f4..0x81501204): the parent's axis columns over the parent record's scale, each 1 / s by fdiv
            // (0x815012c4..0x815012ec); the identity local takes that matrix (0x815012f8); else the local's translation
            // times the parent's scale, and W = P' x L with the translation P3 + (P'0 Tx + P'1 Ty + P'2 Tz)
            // (0x81501314..0x815013a0))
            const float inv[3] = {1.0f / PL->scale[0], 1.0f / PL->scale[1], 1.0f / PL->scale[2]};
            float Q[12];
            for (int i = 0; i < 3; i++) {
                for (int j = 0; j < 3; j++) Q[4 * i + j] = P[4 * i + j] * inv[j];
                Q[4 * i + 3] = P[4 * i + 3];
            }
            if (identity) {
                for (int i = 0; i < 12; i++) W[i] = Q[i];
            } else {
                const float T[3] = {L.rows[3] * PL->scale[0], L.rows[7] * PL->scale[1], L.rows[11] * PL->scale[2]};
                for (int i = 0; i < 3; i++) {
                    for (int k = 0; k < 3; k++) {
                        float c = Q[4 * i + 0] * L.rows[0 * 4 + k];
                        c = std::fma(Q[4 * i + 1], L.rows[1 * 4 + k], c);
                        W[4 * i + k] = std::fma(Q[4 * i + 2], L.rows[2 * 4 + k], c);
                    }
                    float c = Q[4 * i + 0] * T[0];
                    c = std::fma(Q[4 * i + 1], T[1], c);
                    c = std::fma(Q[4 * i + 2], T[2], c);
                    W[4 * i + 3] = P[4 * i + 3] + c;
                }
            }
        } else if (identity) {
            // (the parent's matrix is copied (0x81500734..0x81500770, 0x81501210..0x8150124c))
            for (int i = 0; i < 12; i++) W[i] = P[i];
        } else {
            mul(P, L.rows, W);
        }
        // (modes 1 and 2: unless bits 24 and 25 are both set (scale one), the three axis columns times the record's
        // scale x, y, z (0x815007e4..0x81500800, 0x815013c0..0x815013e4); mode 0 has no scale step)
        if (mode != 0 && (~L.flags & 0x03000000u) != 0)
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++) W[4 * i + j] = W[4 * i + j] * L.scale[j];
    }
    return true;
}

}  // namespace hr

namespace hr::port::render {
/// (the ports' buffer map for hr: a GfxBuffer's nvn handle is the host pointer of the block it writes; the CPU-cached
/// flush has nothing to do)
uint8_t* nvn_buffer_map(uint64_t nvn_buffer) { return reinterpret_cast<uint8_t*>(nvn_buffer); }
void nvn_buffer_flush_mapped_range(uint64_t, uint64_t, uint64_t) { HR_STAND_IN(); }
}  // namespace hr::port::render
