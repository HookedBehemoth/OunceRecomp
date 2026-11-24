/* Pool roles (renderer/api/nvn_pool_role.h, docs/graphics/memory.md): the role of the code that makes each memory pool,
   declared at DKB's 14 nvnMemoryPoolInitialize sites or at the function around them, as OoT's (games/oot/patches/pools.c).
   A pool's class, and with it what nvnMemoryPoolMap returns, is fixed when it is made, from its NVN flags and this role; a
   pool made outside every role is fatal. The outermost scope names the role, so a caller's role holds over a generic
   wrapper's default (gfx_memory_pool_init, agl_memory_pool_create), except for the gsys GPU heap's pools, which take their
   class from their flags alone. The texture heap's and the fonts' BNTX roles are assets.c's. */
#include "hos.h"
#include "patches.h"
#include "nvn_pool_role.h"

#define ROLE(fn, role)                        \
    nvn_pool_role_begin(role, fn);            \
    const uint64_t r = guest_orig(orig);      \
    nvn_pool_role_end();                      \
    return r

/* ---- the gsys GPU heap (gsys_gpu_heap_pool_create's three sites: 0x12, 0x22, 0x24, 0xa1) ---- */
PATCH_FUNC(0x80198500, word(0xd503237f), body(0xb70196b1d65d6743), aapcs, x0, pools_gpu_heap, orig) {
    ROLE("gsys_gpu_heap_pool_create", NVN_POOL_ROLE_HEAP);
}

/* ---- generic wrappers: their defaults, which their callers' roles override ---- */
/* nn::gfx's MemoryPool for in-place files (0x8052f914): their vertex and index data, agl's general pools (f_805723e8's
   0x22): data the CPU writes and the GPU only reads */
PATCH_FUNC(0x8052f8a8, word(0xd503237f), body(0x716734f6519dbfb9), aapcs, x0, pools_gfx, orig) {
    ROLE("gfx_memory_pool_init", NVN_POOL_ROLE_GPU_INPUT);
}
/* agl's pool wrapper (0x80577bd4; the texture heap's inside its own role) */
PATCH_FUNC(0x80577b30, word(0xd503237f), body(0xc69d2d96f5b1a11a), aapcs, x0, pools_agl, orig) {
    ROLE("agl_memory_pool_create", NVN_POOL_ROLE_SHARED);
}

/* ---- render targets and texture storage: no GPU buffer ---- */
/* agl::utl::DynamicTextureAllocator: one physical pool (0x18c, 200 MB) and one virtual pool of its size (0x8073804c) */
PATCH_FUNC(0x80737cac, word(0xd503237f), body(0x5141fda80a86a2e4), aapcs, x0, pools_dta_init, orig) {
    ROLE("dta_init", NVN_POOL_ROLE_IMAGES);
}
/* in-place texture files and texture caches: layout_combined_bntx_load (ui2d, 0x21), vfx2_texture_init_a (Vfx2's, 0x24),
   font_texture_cache_update (the glyph cache, 0x22) */
PATCH_FUNC(0x8052f7b0, word(0xd503237f), body(0xf31b0e8c7b6eb98b), aapcs, x0, pools_layout_bntx, orig) {
    ROLE("layout_combined_bntx_load", NVN_POOL_ROLE_IMAGES);
}
PATCH_FUNC(0x808d1060, word(0xd503237f), body(0x5a8f011a3e89f772), aapcs, x0, pools_vfx2_textures, orig) {
    ROLE("vfx2_texture_init_a", NVN_POOL_ROLE_IMAGES);
}
PATCH_FUNC(0x805a1580, word(0xb9400048), body(0x6a630efbea9444ee), aapcs, x0, pools_glyph_cache, orig) {
    ROLE("font_texture_cache_update", NVN_POOL_ROLE_IMAGES);
}
/* boot_targets_create (f_805e6684): one pool (0xa1, 64 MB, 0x805e6884) holding two textures of the window's size */
PATCH_FUNC(0x805e6684, word(0xd503237f), body(0xbe62a6f8ce137b87), aapcs, x0, pools_boot_targets, orig) {
    ROLE("boot_targets_create", NVN_POOL_ROLE_IMAGES);
}
/* the display's buffers at boot (0x21, 95.6 MB, 0x80802fe4): window textures */
PATCH_FUNC(0x80802d48, word(0xd503237f), body(0xe94a043c888e1db2), aapcs, x0, pools_display, orig) {
    ROLE("display_buffers_pool_init", NVN_POOL_ROLE_IMAGES);
}

/* ---- read by the host only: shader code, command memory, descriptors ---- */
/* shader code (0x62, 0x64): the in-place shader binaries (gfx_shader_binary_pool_init) and the shader archives
   (shader_archive_pool_init, 0x805ba89c) */
PATCH_FUNC(0x8086a680, word(0xd503237f), body(0xcfdce879f9d4dded), aapcs, x0, pools_shader_binary, orig) {
    ROLE("gfx_shader_binary_pool_init", NVN_POOL_ROLE_HOST);
}
PATCH_FUNC(0x805ba7c0, word(0xd503237f), body(0x1b1a418c6f5f5c4a), aapcs, x0, pools_shader_archive, orig) {
    ROLE("shader_archive_pool_init", NVN_POOL_ROLE_HOST);
}
/* nn::gfx Shader::Initialize's own pool (f_80869060, 0x80869a48) */
PATCH_AT(0x80869a54, word(0xd63f0100), before, none, pools_gfx_shader) { nvn_pool_role_begin(NVN_POOL_ROLE_HOST, "f_80869060 shader"); }
PATCH_AT(0x80869a54, word(0xd63f0100), after, none, pools_gfx_shader_end) { nvn_pool_role_end(); }
/* gfx_system_init (sead's graphics system, 0x805e7cd0) makes the command memory (0x12, 16 MB; the host translates it, at
   0x805e7dbc) and the shader scratch memory (0x21, the GPU's: VRAM under any GPU role, at 0x805e7fac) */
PATCH_AT(0x805e7dbc, word(0xd63f0100), before, none, pools_sead_commands) { nvn_pool_role_begin(NVN_POOL_ROLE_HOST, "gfx_system_init commands"); }
PATCH_AT(0x805e7dbc, word(0xd63f0100), after, none, pools_sead_commands_end) { nvn_pool_role_end(); }
PATCH_AT(0x805e7fac, word(0xd63f0100), before, none, pools_sead_scratch) { nvn_pool_role_begin(NVN_POOL_ROLE_SHARED, "gfx_system_init scratch"); }
PATCH_AT(0x805e7fac, word(0xd63f0100), after, none, pools_sead_scratch_end) { nvn_pool_role_end(); }
/* desc_pools_create: the texture and sampler descriptor pools' memory (0x22, 0x807a639c) */
PATCH_FUNC(0x807a6234, word(0xd503237f), body(0x894b655fcae7f0aa), aapcs, x0, pools_desc, orig) {
    ROLE("desc_pools_create", NVN_POOL_ROLE_HOST);
}
/* f_807ac5e8 (a small drawer's set-up, through a vtable at 0x823dd138, 0x807ac6bc) makes a shader-code pool (0x62, its
   nvnMemoryPoolInitialize at 0x807ac6cc) and a data pool (0x22, at 0x807ac8b4) it carves into about twenty buffers, each
   mapped and filled by the CPU (nvnBufferMap, then f_807ad440 and its siblings), read as vertex and uniform data. Not
   reached by a title-menu run: from the code, unverified */
PATCH_AT(0x807ac6cc, word(0xd63f0100), before, none, pools_807ac5e8_code) { nvn_pool_role_begin(NVN_POOL_ROLE_HOST, "f_807ac5e8 code"); }
PATCH_AT(0x807ac6cc, word(0xd63f0100), after, none, pools_807ac5e8_code_end) { nvn_pool_role_end(); }
PATCH_AT(0x807ac8b4, word(0xd63f0100), before, none, pools_807ac5e8_data) { nvn_pool_role_begin(NVN_POOL_ROLE_GPU_INPUT, "f_807ac5e8 data"); }
PATCH_AT(0x807ac8b4, word(0xd63f0100), after, none, pools_807ac5e8_data_end) { nvn_pool_role_end(); }

/* ---- memory the CPU and the GPU both write or read ---- */
/* ndsr_network_setup (f_8055d4e0, "SMAA_For_NDSR"): the networks' pool (0x64), its programs and the weights, which the
   network program binds as a written storage buffer (as OoT's): shared, not watched */
PATCH_FUNC(0x8055d4e0, word(0xd503237f), body(0x8ab0de74b6d3e0da), aapcs, x0, pools_ndsr, orig) {
    ROLE("ndsr_network_setup", NVN_POOL_ROLE_SHARED);
}

/* ---- memory the CPU and the GPU both write or read (not reached by a title-menu run) ---- */
/* f_808ec234: Vfx2's "NnVfx2GfxMemoryPool" (gfx_memory_pool_init, 0x22: 24 MB and 13 MB) and its "NnVfx2GfxBuffer":
   particle data the CPU writes each frame and GPU work writes too, which the CPU reads back (as f_808da640's) */
PATCH_FUNC(0x808ec234, word(0xd503237f), body(0x8e2badedb7caacc8), aapcs, x0, pools_vfx2_pool, orig) {
    ROLE("f_808ec234 Vfx2 pool", NVN_POOL_ROLE_SHARED);
}
/* f_808da640: Vfx2's other "NnVfx2GfxMemoryPool" (0x12, 27.5 MB, through gfx_memory_pool_init), its particle buffers: the
   CPU writes them, GPU work writes them as storage, and the CPU reads those writes */
PATCH_FUNC(0x808da640, word(0xd503237f), body(0x7d376d12bfcde764), aapcs, x0, pools_vfx2_pool_b, orig) {
    ROLE("f_808da640 Vfx2 pool", NVN_POOL_ROLE_SHARED);
}
