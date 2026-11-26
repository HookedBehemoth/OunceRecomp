#include "skeleton.h"

#include <cmath>

#include "bfres.h"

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
    static const float kId[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    out.assign(12 * sk.matrix_to_bone.size(), 0);
    for (size_t i = 0; i < sk.matrix_to_bone.size(); i++) {
        const int b = sk.matrix_to_bone[i];
        const float* W = b >= 0 && (size_t)b < world.size() ? world[b].data() : kId;
        if (i < sk.smooth && 12 * (i + 1) <= sk.inverse.size()) mul(W, sk.inverse.data() + 12 * i, out.data() + 12 * i);
        else std::copy(W, W + 12, out.begin() + 12 * i);
    }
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
