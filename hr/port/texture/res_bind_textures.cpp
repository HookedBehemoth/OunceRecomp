// UNVERIFIED: ported from g3d_res_bind_textures 0x80380230 (399 instructions, whole) by static RE on 2026-11-27; see
// res_bind_textures.h. Differential test: tests/res_bind_textures.
#include "port/texture/res_bind_textures.h"

#include <cstring>

namespace hr::port::texture {

namespace {

constexpr char kEmpty[] = "";                     // g_83cfdd43
constexpr int32_t kNameCap = 0x7e;
constexpr int kMaxUnique = 0x44;                  // see the dedupe below

/// The inlined strcmp == 0: equal pointers match; else at most 0x400001 equal bytes (0x80380578..0x803805a8,
/// 0x80380634..0x8038066c)
bool names_equal(const char* a, const char* b) {
    if (a == b) return true;
    uint64_t left = 0x400001;
    for (;;) {
        uint8_t ca = static_cast<uint8_t>(*a++), cb = static_cast<uint8_t>(*b++);
        if (ca != cb) return false;
        if (ca == 0) return true;
        if (--left == 0) return false;
    }
}

/// 0x80380350..0x80380398: the length (0 for null, an empty string, or none within 0x400000 bytes), cut at cap - 1,
/// copied with its terminator
void copy_name(NameBuffer& buf, const char* src) {
    char* dst = buf.ptr;
    int32_t len = 0;
    if (src != nullptr && src[0] != 0) {
        uint64_t i = 0;
        for (;;) {
            if (i == 0x400000) { len = 0; break; }
            uint8_t c = static_cast<uint8_t>(src[1 + i]);
            i++;
            if (c == 0) { len = static_cast<int32_t>(i); break; }
        }
    }
    int32_t cut = buf.cap - 1;
    int32_t n = len < cut ? len : cut;
    std::memcpy(dst, src, static_cast<size_t>(static_cast<int64_t>(n)));
    dst[static_cast<int64_t>(n)] = 0;
}

}  // namespace

uint32_t g3d_res_bind_textures(TexResMgr& mgr, const BindTexturesArg& arg) {
    const ResFileTex* file = arg.file;
    const uint8_t second_request = arg.second_request;
    const uint64_t arg_40 = arg.arg_40;
    int32_t bound = 0;                            // w21
    uint32_t ok = 1;                              // w0 (bit 0)

    NameBuffer buf;                               // sp+0x58
    TexHandle handle;                             // x29-0x68
    RequestArea area;                             // x29-0x58
    TexNameKey key;                               // x29-0x28

    // ---- step 1: the materials' textures (0x8038026c..0x80380514)
    if (arg.bind_materials == 1) {
        const uint64_t model_count = file->model_count;
        for (uint64_t mi = 0; mi != model_count; mi++) {
            ResModelTex* model = &file->models[mi];
            const uint64_t material_count = model->material_count;
            for (uint64_t ma = 0; ma != material_count; ma++) {
                ResMaterialTex* mat = &model->materials[ma];
                const uint64_t texture_count = mat->texture_count;
                for (uint64_t k = 0; k != texture_count; k++) {
                    const uint64_t dummy_owner = arg.dummy_owner;
                    buf.text[0x7d] = 0;
                    buf.text[0] = 0;
                    const uint64_t arg_28 = arg.arg_28;
                    buf.ptr = buf.text;
                    buf.cap = kNameCap;
                    area.request.prefix = file->name->text;
                    handle.texture_name = mat->texture_names[k]->text;
                    if (tex_name_resolver_enabled(mgr) & 1) {
                        tex_name_resolve(mgr, buf, &area.request.prefix, &handle.texture_name, file);
                    } else if (buf.ptr != handle.texture_name) {
                        copy_name(buf, handle.texture_name);
                    }
                    buf.ptr[static_cast<int64_t>(buf.cap) - 1] = 0;
                    const char* name = buf.ptr;
                    key.hash = name_hash(name);
                    key.name = name;
                    mgr.path[static_cast<int64_t>(mgr.path_cap) - 1] = 0;
                    area.request.arg_28 = arg_28;
                    area.request.second = 0;
                    area.request.prefix = mgr.path;
                    area.request.name = name;
                    area.request.arg_40 = 0;
                    area.request.dummy_owner = dummy_owner;
                    TexData* td = texres_request(mgr, area.request, 1);
                    if (td == nullptr) {
                        ok = 0;
                        goto step2;
                    }
                    texres_handle_find(handle, mgr, key);
                    if (second_request != 0) {
                        area.request.arg_28 = arg_28;
                        area.request.prefix = kEmpty;
                        area.request.name = name;
                        area.request.second = 1;
                        area.request.arg_40 = arg_40;
                        area.request.dummy_owner = dummy_owner;
                        texres_request(mgr, area.request, 1);
                    }
                    const uint64_t view = td->view, slot = td->slot;
                    mat->views[k] = view;
                    mat->slots[k] = slot;
                    texres_handle_release(handle);
                    bound++;
                }
            }
        }
    }

step2:
    // ---- step 2: the material animations' textures (0x80380518..0x80380814)
    if (arg.bind_anims == 1) {
        const uint16_t anim_count = file->material_anim_count;
        if ((anim_count == 0 ? 0u : ok) == 1) {
            for (uint64_t i = 0; i < anim_count; i++) {
                const ResMaterialAnim* anim = &file->material_anims[i];
                const uint8_t listed_only = arg.listed_only;
                const int32_t listed = arg.anim_count;
                bool found = false;
                uint64_t k = 0;
                if (listed >= 1) {
                    const char* name = anim->name->text;
                    const char* const* names = arg.anim_names;
                    for (k = 0;; ) {
                        if (names_equal(name, names[k])) { found = true; break; }
                        k++;
                        if (k == static_cast<uint32_t>(listed)) break;
                    }
                }
                if (!found) {
                    if (listed_only != 0) { ok = 1; continue; }
                    const uint16_t textures = anim->texture_count;
                    if (textures == 0) { ok = 1; continue; }
                    for (uint32_t j = 0; j != textures; j++) {
                        uint32_t r = mat_anim_bind_texture(mgr, anim, static_cast<int32_t>(j), file, arg.arg_28,
                                                           second_request, arg_40, arg.dummy_owner);
                        if ((r & 1) == 0) goto fail;
                        bound++;
                    }
                    ok = 1;
                    continue;
                }
                if (listed_only == 0) { ok = 1; continue; }
                ok = 1;
                if (listed > static_cast<int32_t>(k)) {
                    for (uint64_t kk = static_cast<uint32_t>(k);; ) {
                        const char* other = arg.anim_names[kk];
                        if (names_equal(anim->name->text, other)) {
                            uint16_t per_material = anim->per_material_count;
                            if (per_material != 0) {
                                const float frame = arg.anim_frames[kk];
                                int32_t unique[kMaxUnique];
                                int32_t n_unique = 0;
                                for (uint64_t p = 0; p < per_material; p++) {
                                    const ResPerMaterialAnim* pm = &anim->per_material[p];
                                    if (pm->pattern_count == 0) continue;
                                    const ResPatternInfo* info = pm->pattern_infos;
                                    for (uint32_t q = 0;; ) {
                                        int32_t v;
                                        if (info->curve_index == 0xffff) {
                                            v = pm->constants[info->constant_index].value;
                                        } else {
                                            area.cache.valid = 0;
                                            area.cache.frame_bits = 0x7f800000u;
                                            v = anim_curve_eval_int(&pm->curves[info->curve_index], area.cache, frame);
                                        }
                                        if (v != -1) {
                                            bool dup = false;
                                            for (int32_t u = 0; u < n_unique; u++)
                                                if (unique[u] == v) { dup = true; break; }
                                            // The engine has no bound: id 0x44 on lands on its own frame
                                            // (x29-0x58: the curve cache, rewritten before each evaluation). The
                                            // port keeps the first 0x44 (a deviation; not reached by the test)
                                            if (!dup && n_unique < kMaxUnique) unique[n_unique++] = v;
                                        }
                                        q++;
                                        info++;
                                        if (q >= pm->pattern_count) break;
                                    }
                                    per_material = anim->per_material_count;
                                }
                                if (n_unique >= 1 && (ok & 1)) {
                                    for (int32_t u = 0; u < n_unique; u++) {
                                        uint32_t r = mat_anim_bind_texture(mgr, anim, unique[u], file, arg.arg_28,
                                                                           second_request, arg_40, arg.dummy_owner);
                                        bound += static_cast<int32_t>(r & 1);
                                        ok = r;
                                        if ((r & 1) == 0) break;
                                    }
                                }
                            }
                        }
                        kk++;
                        if (arg.anim_count <= static_cast<int32_t>(kk)) break;
                    }
                }
                if ((ok & 1) == 0) break;
            }
        }
    }
    if (ok & 1) return 1;

fail: {
    BindTexturesArgHead head;
    std::memcpy(&head, &arg, sizeof head);
    g3d_res_bind_rollback(mgr, head, bound);
    return 0;
}
}

}  // namespace hr::port::texture
