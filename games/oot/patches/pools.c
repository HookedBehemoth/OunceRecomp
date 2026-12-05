/* Pool roles (renderer/api/nvn_pool_role.h, docs/graphics/memory.md): the role of the code that makes each memory pool,
   declared at OoT's nvnMemoryPoolInitialize sites (22 in the binary) or at the function around them. A pool's class, and
   with it what nvnMemoryPoolMap returns, is fixed when it is made, from its NVN flags and this role; a pool made outside
   every role is fatal. The outermost scope names the role, so a caller's role holds over a generic wrapper's default
   (nn::gfx's gfx_memory_pool_init, agl_memory_pool_create), except for the gsys GPU heap's pools, which take their class
   from their flags alone (NVN_POOL_ROLE_HEAP). The texture heap's and the in-place texture files' roles are assets.c's.

   The heap needs no isolation by class: gpu_pool_create sub-allocates only from a pool whose flags word equals the
   block's (0x809dea30: [pool + 0x148] against [x7], ubo_heap_block_alloc's flags), so a CPU-cached 0x24 block never shares
   a pool, nor a page, with a CPU-uncached 0x22 one. */
#include "hos.h"
#include "patches.h"
#include "nvn_pool_role.h"
#include "../../../hrhost/hr_host.h"

const hr_host_api *frame_spine(void);   /* frame_spine.c */

#define ROLE(fn, role)                        \
    nvn_pool_role_begin(role, fn);            \
    const uint64_t r = guest_orig(orig);      \
    nvn_pool_role_end();                      \
    return r

/* ---- the gsys GPU heap: gpu_pool_create's three nvnMemoryPoolInitialize sites (0x809deddc, 0x809df14c, 0x809df2a0), and
   ubo_heap_block_alloc's other path, a pool made over an allocator's block by f_834be840 (0x834be8e0): 0x12, 0x22, 0x24,
   0xa1, and the 0x18c physical pool agl's DynamicTextureAllocator grows ---- */
PATCH_FUNC(0x809de920, word(0xd503237f), body(0x02d1932cc850ce16), aapcs, x0, pools_gpu_heap, orig) {
    ROLE("gpu_pool_create", NVN_POOL_ROLE_HEAP);
}
PATCH_AT(0x8005e9a4, word(0x94d17fa7), before, none, pools_heap_block) { nvn_pool_role_begin(NVN_POOL_ROLE_HEAP, "ubo_heap_block_alloc block"); }
PATCH_AT(0x8005e9a4, word(0x94d17fa7), after, none, pools_heap_block_end) { nvn_pool_role_end(); }

/* ---- generic wrappers: their defaults, which their callers' roles override ---- */
/* gfx_memory_pool_init (0x80792e9c), nn::gfx's MemoryPool: in-place files' GPU sections (res_inplace_pool: BFRES vertex and
   index data, 0x24): data the CPU loads and then only reads, uploaded at the points the GPU's copy needs it */
PATCH_FUNC(0x80792e30, word(0xd503237f), body(0xba09850595f0fa65), aapcs, none, pools_gfx, orig, as(x0, pool), as(x1, device), as(x2, info)) {
    const hr_host_api *api = frame_spine();
    nvn_pool_role_begin(NVN_POOL_ROLE_GPU_INPUT, "gfx_memory_pool_init");
    if (!api) guest_orig(orig, pool, device, info);
    else api->spine_gfx_pool_init(GP(pool), GP(device), GP(info));
    nvn_pool_role_end();
}
/* agl's pool allocators, which f_80f6a510 makes at boot over gfx_memory_pool_init: memory_pool_allocator_heap_init's
   "MemoryPoolAllocatorMgrHeap" (0xa2, 8 MB, a NumberLineAllocator: FontWork and the like) and f_80f6a950's (0x22). The CPU
   fills them while the game runs (its first write came 1.5 s into the boot): mapped, as the heap's CPU-written pools */
PATCH_AT(0x80f6a894, word(0x97e0a167), before, none, pools_agl_alloc_heap) { nvn_pool_role_begin(NVN_POOL_ROLE_DYNAMIC, "memory_pool_allocator_heap_init"); }
PATCH_AT(0x80f6a894, word(0x97e0a167), after, none, pools_agl_alloc_heap_end) { nvn_pool_role_end(); }
PATCH_AT(0x80f6aa08, word(0x97e0a10a), before, none, pools_agl_alloc_b) { nvn_pool_role_begin(NVN_POOL_ROLE_DYNAMIC, "f_80f6a950 allocator pool"); }
PATCH_AT(0x80f6aa08, word(0x97e0a10a), after, none, pools_agl_alloc_b_end) { nvn_pool_role_end(); }
/* agl_memory_pool_create (0x80f6cb14), agl's pool wrapper: its callers but f_83bada70 declare their own */
PATCH_FUNC(0x80f6c9d0, word(0xd503237f), body(0x698a26829c189947), aapcs, x0, pools_agl, orig) {
    ROLE("agl_memory_pool_create", NVN_POOL_ROLE_SHARED);
}

/* ---- render targets and texture storage: no GPU buffer ---- */
/* agl::utl::DynamicTextureAllocator's pool record: one physical pool (0x18c, the heap's) and one virtual pool of its size */
PATCH_FUNC(0x80c49380, word(0xd503237f), body(0x3b0566baade1f62c), aapcs, x0, pools_dta_record, orig) {
    ROLE("dta_pool_record_create", NVN_POOL_ROLE_IMAGES);
}
/* dta_alloc's virtual pool (0x8005f71c, no storage) and dta_virtual_pool_create's (0x811c9d04) */
PATCH_AT(0x8005f724, word(0xd63f0100), before, none, pools_dta_alloc) { nvn_pool_role_begin(NVN_POOL_ROLE_IMAGES, "dta_alloc virtual pool"); }
PATCH_AT(0x8005f724, word(0xd63f0100), after, none, pools_dta_alloc_end) { nvn_pool_role_end(); }
PATCH_AT(0x811c9d0c, word(0xd63f0100), before, none, pools_dta_virtual) { nvn_pool_role_begin(NVN_POOL_ROLE_IMAGES, "dta_virtual_pool_create"); }
PATCH_AT(0x811c9d0c, word(0xd63f0100), after, none, pools_dta_virtual_end) { nvn_pool_role_end(); }
/* the display's buffers at boot (0x21, 95.6 MB): window textures (0x8114e7ac) */
PATCH_FUNC(0x8114e4f0, word(0xd503237f), body(0xb3560c600e03da68), aapcs, none, pools_display, orig, as(x0, window), as(x1, heap)) {
    nvn_pool_role_begin(NVN_POOL_ROLE_IMAGES, "display_buffers_pool_init");
    const hr_host_api *api = frame_spine();
    if (api) api->spine_window_init_buffers(GP(window), heap ? GP(heap) : NULL);
    else guest_orig(orig, window, heap);
    nvn_pool_role_end();
}
/* sead_framework_graphics_init's texture pool (f_8348fcc0, 0xa1, 0x8348fef0) */
PATCH_AT(0x8348fef8, word(0xd63f0100), before, none, pools_sead_textures) { nvn_pool_role_begin(NVN_POOL_ROLE_IMAGES, "f_8348fcc0 textures"); }
PATCH_AT(0x8348fef8, word(0xd63f0100), after, none, pools_sead_textures_end) { nvn_pool_role_end(); }
/* texture files through gfx_memory_pool_init (gfx_res_texture_file's): f_8156cfb0's and f_83ad8450's */
PATCH_AT(0x8156d060, word(0x97c89774), before, none, pools_texfile_a) { nvn_pool_role_begin(NVN_POOL_ROLE_IMAGES, "f_8156cfb0 texture file"); }
PATCH_AT(0x8156d060, word(0x97c89774), after, none, pools_texfile_a_end) { nvn_pool_role_end(); }
PATCH_AT(0x83ad8528, word(0x9732ea42), before, none, pools_texfile_b) { nvn_pool_role_begin(NVN_POOL_ROLE_IMAGES, "f_83ad8450 texture file"); }
PATCH_AT(0x83ad8528, word(0x9732ea42), after, none, pools_texfile_b_end) { nvn_pool_role_end(); }
/* TextureDataMgr's replace request's own pool (texdata_replace_request_pool, through agl_memory_pool_create) */
PATCH_AT(0x83537c1c, word(0x9768d36d), before, none, pools_replace) { nvn_pool_role_begin(NVN_POOL_ROLE_IMAGES, "texdata_replace_request_pool"); }
PATCH_AT(0x83537c1c, word(0x9768d36d), after, none, pools_replace_end) { nvn_pool_role_end(); }
/* NDVE (the movie upscaler): its network's textures (0x21, ndve_network_build 0x82105590) */
PATCH_AT(0x82105598, word(0xd63f0100), before, none, pools_ndve_textures) { nvn_pool_role_begin(NVN_POOL_ROLE_IMAGES, "ndve_network_build"); }
PATCH_AT(0x82105598, word(0xd63f0100), after, none, pools_ndve_textures_end) { nvn_pool_role_end(); }

/* ---- read by the host only: shader code, command memory, event words, descriptors, CPU tables ---- */
/* the shader archives' code (0x62, 0x80b65fe0) */
PATCH_FUNC(0x80b65f00, word(0xd503237f), body(0x1688e4429b5f5bb0), aapcs, x0, pools_sharcb, orig) {
    ROLE("shader_sharcb_load", NVN_POOL_ROLE_HOST);
}
/* the in-place shader binaries (nn::gfx pools of flags 0x64, through gfx_memory_pool_init) */
PATCH_FUNC(0x812c3d60, word(0xd503237f), body(0x29df94e62f1665a4), aapcs, x0, pools_shader_binary, orig) {
    ROLE("gfx_shader_binary_pool_init", NVN_POOL_ROLE_HOST);
}
/* nn::gfx Shader::Initialize's own pool (0x812c4c94) and NDVE's programs' (0x64, ndve_programs_init_b 0x82105ec8) */
PATCH_AT(0x812c4c9c, word(0xd63f0100), before, none, pools_gfx_shader) { nvn_pool_role_begin(NVN_POOL_ROLE_HOST, "gfx_shader_initialize"); }
PATCH_AT(0x812c4c9c, word(0xd63f0100), after, none, pools_gfx_shader_end) { nvn_pool_role_end(); }
PATCH_AT(0x82105ed4, word(0xd63f0100), before, none, pools_ndve_programs) { nvn_pool_role_begin(NVN_POOL_ROLE_HOST, "ndve_programs_init_b"); }
PATCH_AT(0x82105ed4, word(0xd63f0100), after, none, pools_ndve_programs_end) { nvn_pool_role_end(); }
/* sead_device_queue_pools: the events' words (0x12, 0x80f692d4; written by the host) and the command memory (0x12,
   0x80f6946c; the host translates it). Its shader scratch memory (0x21, 0x80f69714) is the GPU's: VRAM under any GPU role */
PATCH_AT(0x80f692dc, word(0xd63f0100), before, none, pools_sead_events) { nvn_pool_role_begin(NVN_POOL_ROLE_HOST, "sead_device_queue_pools events"); }
PATCH_AT(0x80f692dc, word(0xd63f0100), after, none, pools_sead_events_end) { nvn_pool_role_end(); }
PATCH_AT(0x80f69474, word(0xd63f0100), before, none, pools_sead_commands) { nvn_pool_role_begin(NVN_POOL_ROLE_HOST, "sead_device_queue_pools commands"); }
PATCH_AT(0x80f69474, word(0xd63f0100), after, none, pools_sead_commands_end) { nvn_pool_role_end(); }
PATCH_AT(0x80f6971c, word(0xd63f0100), before, none, pools_sead_scratch) { nvn_pool_role_begin(NVN_POOL_ROLE_SHARED, "sead_device_queue_pools scratch"); }
PATCH_AT(0x80f6971c, word(0xd63f0100), after, none, pools_sead_scratch_end) { nvn_pool_role_end(); }
/* the texture and sampler descriptor pools' memory (0x22, 0x809665b8): the host translates the descriptors */
PATCH_FUNC(0x80966440, word(0xd503237f), body(0x2abbf2d96dca7f84), aapcs, x0, pools_desc, orig) {
    ROLE("desc_pools_create", NVN_POOL_ROLE_HOST);
}
/* agl pools never bound: f_80f6dc20's (0x24, 202 MB) and the terrain tile cache's (agl_memory_pool_create_b in
   terrain_tera_mgr_init), which terrain_tile_load fills and reads */
PATCH_AT(0x80f6dc5c, word(0x97fffb5d), before, none, pools_80f6dc20) { nvn_pool_role_begin(NVN_POOL_ROLE_HOST, "f_80f6dc20 pool"); }
PATCH_AT(0x80f6dc5c, word(0x97fffb5d), after, none, pools_80f6dc20_end) { nvn_pool_role_end(); }
PATCH_AT(0x809e3684, word(0x94162633), before, none, pools_terrain_tiles) { nvn_pool_role_begin(NVN_POOL_ROLE_HOST, "terrain_tera_mgr_init tiles"); }
PATCH_AT(0x809e3684, word(0x94162633), after, none, pools_terrain_tiles_end) { nvn_pool_role_end(); }

/* ---- memory the CPU and the GPU both write or read ---- */
/* NDSR's networks' pool (0x64, 0.5 MB, 0x80f71c10): its programs, and the weights the CPU writes in the set-up; the network
   program binds the weights (+0x70a00) as a written storage buffer, so the pool is shared, not watched */
PATCH_FUNC(0x80f71a00, word(0xd503237f), body(0xe6b4bb892a0f8c6d), aapcs, x0, pools_ndsr, orig) {
    ROLE("ndsr_network_setup", NVN_POOL_ROLE_SHARED);
}
/* gsys_vfx_mgr_init: NintendoWare Vfx3's pools (through gfx_memory_pool_init): six dynamic buffers (0x24), the resource pool
   (0x22, 88 MB) whose GPU emitters' particle records the CPU's setters write and the compute programs update in place,
   0xa4 and 0x0a pools */
PATCH_FUNC(0x8087b9b0, word(0xd503237f), body(0xd9c91fdd5e60c7e2), aapcs, x0, pools_vfx, orig) {
    ROLE("gsys_vfx_mgr_init", NVN_POOL_ROLE_SHARED);
}
/* f_812bc750, Vfx3's pool helper over gfx_memory_pool_init (vfx3_pool_heap_init, vfx_curl_noise_staging, f_8087b8b0,
   f_81236160, and vfx_resource_load+0x1204's 0x24 pool, which f_812a9700 writes right after it is made): Vfx3's */
PATCH_AT(0x812bc7ac, word(0x97d359a1), before, none, pools_vfx_helper) { nvn_pool_role_begin(NVN_POOL_ROLE_SHARED, "f_812bc750 Vfx3 pool"); }
PATCH_AT(0x812bc7ac, word(0x97d359a1), after, none, pools_vfx_helper_end) { nvn_pool_role_end(); }
/* the terrain's texel staging (terrain_read_texels, terrain_write_texels through f_834c0030, 0x834c003c: a 0x24 pool a GPU
   copy fills or reads, the CPU the other side) */
PATCH_AT(0x83a6d778, word(0x97e94a2e), before, none, pools_terrain_read) { nvn_pool_role_begin(NVN_POOL_ROLE_SHARED, "terrain_read_texels"); }
PATCH_AT(0x83a6d778, word(0x97e94a2e), after, none, pools_terrain_read_end) { nvn_pool_role_end(); }
PATCH_AT(0x83a6dac0, word(0x97e9495c), before, none, pools_terrain_write) { nvn_pool_role_begin(NVN_POOL_ROLE_SHARED, "terrain_write_texels"); }
PATCH_AT(0x83a6dac0, word(0x97e9495c), after, none, pools_terrain_write_end) { nvn_pool_role_end(); }
/* NDVE's pool of the flags its caller gives (f_8210aae0, 0x8210aba4): the movie upscaler's buffers */
PATCH_AT(0x8210abac, word(0xd63f0100), before, none, pools_ndve) { nvn_pool_role_begin(NVN_POOL_ROLE_SHARED, "f_8210aae0 NDVE pool"); }
PATCH_AT(0x8210abac, word(0xd63f0100), after, none, pools_ndve_end) { nvn_pool_role_end(); }
