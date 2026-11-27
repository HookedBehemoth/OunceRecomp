// sead_persp_proj_inline_b on its port for the cascade views (shadow_frustum.h).
#include "shadow_frustum.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

#include "port/view/frustum.h"

namespace hr {
namespace {
namespace pv = port::view;
/// P's virtuals that are not one of the defaults frustum_set reads inline: not handed over
struct NoVirtuals final : pv::FrustumSetHooks {
    const ShadowFrustumConstants* c = nullptr;
    [[noreturn]] static void left(const char* what, uint64_t fn) {
        char b[32];
        std::snprintf(b, sizeof b, "%#llx", (unsigned long long)fn);
        throw std::runtime_error(std::string("not handed over: the cascade projection's virtual ") + what + " " + b);
    }
    uint64_t runtime_type(uint64_t fn, pv::SeadProjection&) override { left("+0x00 (runtime type)", fn); }
    void derived_update(uint64_t o, pv::SeadProjection& p) override {
        if (p.vtable->derived_update == 0x80353bc0 && o == reinterpret_cast<uint64_t>(&p) && c->direct_update)
            return c->direct_update(&p, c->depth_mode);   // (f_80353bc0 on its port)
        left("+0x48 (derived update)", p.vtable->derived_update);
    }
    void get_offset(uint64_t fn, pv::SeadProjection&, float[2]) override { left("+0x40 (offset)", fn); }
    void update_matrix(uint64_t fn, pv::SeadProjection&) override { left("+0x58 (matrix)", fn); }
    void rotate_matrix(uint64_t fn, pv::SeadProjection&, int32_t) override { left("+0x60 (rotation)", fn); }
    float get_near(uint64_t fn, pv::SeadProjection&) override { left("+0x20 (near)", fn); }
    float get_far(uint64_t fn, pv::SeadProjection&) override { left("+0x28 (far)", fn); }
    float get_fovy(uint64_t fn, pv::SeadProjection&) override { left("+0x30 (fovy)", fn); }
    float get_aspect(uint64_t fn, pv::SeadProjection&) override { left("+0x38 (aspect)", fn); }
};
}  // namespace

void shadow_frustum_set(uint8_t* frustum, const float camera[12], void* projection, const ShadowFrustumConstants& c) {
    static_assert(sizeof(pv::Frustum) == 0x270);
    pv::FrustumSetConstants k;
    uint64_t* kk[22] = {&k.type_no_update_a, &k.type_no_update_b, &k.type_update, &k.offset_fields, &k.offset_ortho,
                        &k.offset_matrix, &k.matrix_ortho, &k.matrix_perspective, &k.matrix_explicit, &k.rotate_default,
                        &k.near_a, &k.near_b, &k.near_matrix, &k.far_a, &k.far_b, &k.far_matrix, &k.fovy_a,
                        &k.fovy_zero, &k.fovy_matrix, &k.aspect_a, &k.aspect_ortho, &k.aspect_matrix};
    for (int i = 0; i < 22; i++) *kk[i] = c.got[i];
    k.depth_mode = c.depth_mode;
    pv::Frustum f;
    std::memcpy(&f, frustum, sizeof f);
    float cam[3][4];
    std::memcpy(cam, camera, sizeof cam);
    NoVirtuals h;
    h.c = &c;
    pv::frustum_set(f, cam, *static_cast<pv::SeadProjection*>(projection), k, h);
    std::memcpy(frustum, &f, sizeof f);
}

}  // namespace hr
