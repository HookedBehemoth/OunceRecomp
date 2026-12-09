/* The translated frame's interface in the game's process (docs/graphics/hr-in-process.md): what the game's executable
   (games/oot/patches/frame_spine*.c, hr_host.c) calls in hrhost/ (statically linked). Plain C with no runtime or
   renderer/ types. */
#ifndef HR_HOST_H
#define HR_HOST_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* ---- hr.compare (renderer/vk_fence.h): at the chosen present the renderer reads back each selected target of the frame.
   Every pointer is valid during the call only. */
typedef struct {
    uint8_t stage;               /* the NVN stage: 0 VS, 1 FS (as the drawlog / blockdump number them), 5 compute */
    uint8_t kind;                /* 0 a uniform block (constant bank), 1 a storage buffer */
    uint16_t slot;               /* the bank (c0..c17) or the storage binding */
    uint32_t size;               /* bytes: with bytes, their count (the range the program reads, at most the bound
                                    size); without, the bound size */
    uint64_t address;            /* the guest GPU address (a key only) */
    const uint8_t *bytes;
} hr_cmp_binding;
typedef struct {
    uint32_t ls, dn;             /* the drawlog / blockdump key */
    uint64_t keys[2];            /* the VS (or mesh) and FS code keys, as the drawlog writes them (0: none) */
    uint32_t count, instances;   /* the index (or vertex) count and the instance count */
    uint32_t nbindings;
    const hr_cmp_binding *bindings;
} hr_cmp_draw;
typedef struct {
    uint32_t size;               /* sizeof(hr_cmp_target) */
    int64_t present;             /* the fence frame (the present the engine's frame is shown at, as debug.dump counts) */
    const char *name;            /* the target's name: "sky_lut", "nld", "fog_pre_before", "scene", ... */
    uint32_t step;               /* the pass's frame step (index.tsv step) */
    uint64_t program;            /* the pass's last program key (List::pass last_prog) */
    char att[4];                 /* "c0".."c7" or "d0" */
    uint32_t format;             /* the attachment's VkFormat */
    uint32_t width, height, level, layer;   /* the extent of that level */
    const void *texels;          /* the level / layer's texels in that format, rows tightly packed (depth: the depth aspect,
                                    D32 as float, D24 in the low 24 bits of a uint32, D16 as uint16) */
    uint64_t texel_bytes;
    uint64_t hash;               /* XXH64 (seed 0) over texels[0..texel_bytes) */
    uint32_t ndraws;
    const hr_cmp_draw *draws;    /* the draws that wrote the target in its pass, in draw order */
} hr_cmp_target;
/* ---- the translated frame (libs, docs/graphics/seam/frame-spine.md): called instead of the game's functions, on the
   game's threads and objects. The NVN functions are the renderer's, as the game calls them */
#ifdef __cplusplus
namespace engine { struct Addresses; }
typedef engine::Addresses spine_addresses;
#else
typedef struct spine_addresses spine_addresses;
#endif
void hr_host_spine_setup(const spine_addresses *addresses);
void hr_host_spine_layer_list_record_post(void *display, void *layer, int32_t sort_key);
void hr_host_spine_layer_item_step(void *layer, void *step);
void hr_host_spine_record_frame(uint32_t parts);
void hr_host_spine_layer_job_run(void *job);
void hr_host_spine_vfx_system_bind(const void *camera);
uint32_t hr_host_spine_vfx_particle_draw(void *renderer, void *command, void *info);
uint32_t hr_host_spine_vfx_renderer_setup(void *renderer, void *command, void *info);
void hr_host_spine_ui_constants_write(const void *block, void *ring, uint64_t alignment, void *out);
void hr_host_spine_ui_view_constants(void *view, void *ring);
void hr_host_spine_ui_picture_masks(void *picture, void *ring);
void hr_host_spine_ui_text_glyphs(void *glyphs, void *ring);
void hr_host_spine_ui_effect_constants(void *effects, void *ring, int32_t buffer);
void hr_host_spine_ui_constants_memory(void *memory, void *heap, const void *sizes);
void hr_host_spine_ui_constants_swap(void *memory);
void hr_host_spine_ui_ring_empty(void *memory);
void hr_host_spine_ui_scratch_empty(void *memory);
void hr_host_spine_ui_glyphs_make(void *texture, const void *info);
void hr_host_spine_ui_glyphs_end(void *texture, const void *info);
void hr_host_spine_ui_glyphs_begin_plots(void *texture);
void hr_host_spine_ui_glyphs_plot(void *texture, const void *picture, void *place, int missing, const void *style, const void *sizes, int character);
int hr_host_spine_ui_glyphs_end_plots(void *texture);
/* (the check) the texels that are plotted, at a row */
void hr_host_spine_shader_params(void *params, int32_t buffer);
uint32_t hr_host_spine_terrain_select(void *stage, void *scene, void *context, uint32_t stage_index, uint32_t frame_parity);
void *hr_host_spine_terrain_view_frame_lock(void *scene);   /* what to hold for the next; null: the game has to do it */
void hr_host_spine_terrain_view_frame(void *scene, uint32_t view);
int hr_host_spine_terrain_view_update(float range_scale, void *view, void *scene, const void *eye);   /* -1: the game has to do it */
int hr_host_spine_terrain_view_block(void *scene, uint32_t view, uint32_t all_copies);   /* 0: the game has to do it */
uint32_t hr_host_spine_terrain_normal_map(const void *maker, void *holder, const void *target, const void *resources);
void hr_host_spine_terrain_draw(void *drawable, uint32_t view, const void *args);
void hr_host_spine_ui_layout_draw(const void *drawer, const void *info, void *commands);
void hr_host_spine_smaa_layer(void *layer, void *holder, const void *target);
void hr_host_spine_layer_3d_draw(void *layer, void *step);
void hr_host_spine_layer_item_invoke(void *delegate, void *step);
void hr_host_spine_layer_target_begin(void *step);
void hr_host_spine_cube_face(void *scene, const void *event);
void hr_host_spine_copy_texture(void *from, void *holder, void *to);
void hr_host_spine_gfx_buffer_init(void *buffer, void *device, uint64_t size, void *pool, int64_t offset);
void hr_host_spine_gfx_buffer_finalize(void *buffer);
void hr_host_spine_gfx_pool_init(void *pool, void *device, const void *info);
void hr_host_spine_gfx_pool_finalize(void *pool);
void hr_host_spine_vfx_buffer_init(void *buffer, void *device, void *pool, uint32_t type, int64_t offset, uint64_t size, int32_t copies,
                                   uint32_t usage);
void hr_host_spine_vfx_buffer_finalize(void *buffer);
void hr_host_spine_vfx_scene_method(void *view, void *holder, void *views, uint32_t method, uint32_t variation, void *context, int32_t kind);
int32_t hr_host_spine_vfx_system_init(void *system, const void *device, void *heap, void *set_heap, const void *calc_resource, const void *info,
                                      const char *name, uint64_t name_len);
int32_t hr_host_spine_vfx_runtime_mgr_init(void *mgr, const void *info);
void hr_host_spine_vfx_runtime_mgr_set_factory(void *mgr, void *factory);
void hr_host_spine_vfx_system_register_callbacks(void *system, void *objects, uint64_t count);
void hr_host_spine_vfx_eset_destroy(void *set, const void *info);
void hr_host_spine_vfx_system_swap(void *system);
int32_t hr_host_spine_vfx_system_entry_resource(void *system, const void *data, int32_t id, const char *name, uint64_t name_len,
                                                  uint64_t user_data);
void hr_host_spine_vfx_system_clear_resource(void *system, int32_t id, uint64_t user_data);
void hr_host_spine_vfx_system_eset_create_id(void *system, int32_t res_id, int32_t set_id, int32_t group, uint64_t user_data, void *out);
void hr_host_spine_vfx_draw_method_dispatch(void *mgr, void *gfx, const int32_t *groups, int32_t group_count, uint32_t method_mask,
                                            void *cb, uint32_t include_last);
void hr_host_spine_vfx_calc_job(void *system, float step, void *eset, uint64_t group_mask, int32_t core);
void hr_host_spine_vfx_particle_renderer_draw(const void *resource, void *cmd, void *renderer, void *info);
uint32_t hr_host_spine_vfx_handle_is_alive(const void *handle);
void hr_host_spine_vfx_eset_set_matrix(void *eset, const void *matrix);
void hr_host_spine_vfx_eset_fade(void *eset, uint32_t immediate);
void hr_host_spine_vfx_draw_by_method(const void *fog, void *gfx, uint32_t index, uint32_t method, const void *view,
                                      const void *views, uint32_t width, uint32_t height);
void hr_host_spine_vfx_draw_view_kind_method(const void *view, void *gfx, uint32_t method, int32_t kind, const void *view_rows,
                                             const void *projection, const void *camera, int32_t cull_plane_set_index);
void hr_host_spine_vfx_write_group_gpu_data(void *system, int32_t group, int32_t copy);
void hr_host_spine_vfx_compute_pass(void *system, void *command, int32_t program, int32_t copy, uint64_t method_mask,
                                    const void *view, int32_t core);
void hr_host_spine_vfx_system_eset_recreate(void *system, void *set, int32_t res_id, int32_t set_id, void *out);
void hr_host_spine_tone_mapping(void *pass, void *holder, void *input);
uint64_t hr_host_spine_main_screen(void *screen, void *holder);
void hr_host_spine_window_blit(void *blit, void *holder, void *window);
void hr_host_spine_frame(int64_t present);   /* (each present: spine_calls.cpp) */
/* (the drawing helpers: spine_draw.cpp) */
void hr_host_spine_init_state(void *state);
void hr_host_spine_apply_state(const void *state, void *holder);
void hr_host_spine_bind_program(const void *program, void *holder);
uint32_t hr_host_spine_resolve_program(uint32_t *dirty, const void *program);
uint32_t hr_host_spine_bind_texture(const void *program, void *holder, uint32_t slot, void *sampler);
uint32_t hr_host_spine_bind_block(const void *block, void *holder, uint32_t location, int32_t element);
void hr_host_spine_set_viewport(const void *viewport, void *holder, const void *buffer);
void hr_host_spine_push_target(void *holder, void *target, const char *name);
void hr_host_spine_pop_target(void *target, void *holder);
void hr_host_spine_draw_indices(const void *indices, void *holder, uint32_t primitive, uint32_t instances);
void hr_host_spine_bind_vertex_buffers(const void *array, void *holder);
void hr_host_spine_bind_vertex_states(const void *array, void *holder);
void hr_host_spine_set_targets(const void *buffer, void *holder, uint32_t flags, uint32_t keep);
void hr_host_spine_begin_targets(void *buffer, void *holder, uint32_t flags);
void *hr_host_spine_texture_handle_take(void *manager, const int32_t *id);
void hr_host_spine_texture_builder_set(const void *shape, void *builder);
int32_t hr_host_spine_texture_register(void *manager, const void *texture, const void *view, const char *name);
void hr_host_spine_textures_drain(void *manager, uint32_t list);
void hr_host_spine_texture_measure(void *shape);
void hr_host_spine_texture_reset_swizzle(void *texture);
void hr_host_spine_texture_set_memory(void *texture, const void *memory, uint32_t flags);
/* (the resource system: game_resource.cpp) */
void *hr_host_res_texture_file_cast(void *file);
void hr_host_res_handle_finalize(void *handle);
void hr_host_res_handle_unload(void *handle);
void hr_host_res_mgr_release_unit(void *mgr, void *handle);
void *hr_host_res_handle_load(void *handle, void *path, void *arg, void *status);
uint32_t hr_host_res_handle_update(void *handle, void *heap);
uint32_t hr_host_res_handle_is_load_done(void *handle);
uint32_t hr_host_res_handle_is_failed(void *handle);
uint32_t hr_host_res_handle_is_ready(void *handle);
void hr_host_res_handle_report(void *handle);
void hr_host_res_handle_take_failure(void *handle);
uint32_t hr_host_res_mgr_request(void *mgr, void *handle, void *path, void *arg);
void hr_host_res_mgr_fill_request(void *mgr, void *request, void *packOwner, void *path, void *arg, uint32_t checksLoaderThread);
uint32_t hr_host_res_handle_wait_load(void *handle);
void hr_host_res_handle_finish(void *handle, void *heap);
void hr_host_res_mgr_queue_count(void *mgr, void *unit);
void hr_host_res_unit_count_memory(void *unit);
void hr_host_job_ticket_wait(void *ticket);
uint32_t hr_host_job_ticket_wait_done(void *ticket);
void hr_host_job_ticket_release(void *ticket);
void hr_host_job_release(void *job);
void hr_host_job_pool_return(void *pool, void *job);
void hr_host_job_wait(void *job);
void hr_host_job_submit(void *pool, void *submit);
uint32_t hr_host_job_queue_from_arg(void *job, void *arg);
uint32_t hr_host_job_is_running_here(void *job);
uint64_t hr_host_res_unit_ring_pop(void *ring, void *remaining, uint32_t stops);
void *hr_host_res_unit_pool_take(void *pool);
void hr_host_res_mgr_release_unit_of(void *mgr, void *unit);
void *hr_host_res_mgr_allocate_unit(void *mgr, void *arg);
uint32_t hr_host_res_unit_take_back(void *unit);
void hr_host_res_unit_release(void *unit);
void hr_host_res_unit_queue_release(void *unit, void *result, void *message);
void hr_host_res_unit_raise_priority(void *unit, void *load_queue, void *queue, uint32_t priority);
void hr_host_res_unit_take_heap(void *unit, uint32_t priority, void *heap, void *pack);
void hr_host_res_unit_submit_second(void *unit, uint32_t priority, uint32_t loaded, void *pack);
void *hr_host_res_pack_resource_load(void *handle, void *path, void *arg, void *status);
uint32_t hr_host_res_unit_table_find_or_allocate(void *table, void *request);
void hr_host_res_unit_tree_insert(void *root, void *node, void *tree);
void *hr_host_res_extension_find(void *table, void *pack_name, void *extension);
int32_t hr_host_sead_string_find_index(void *string, void *other);
void *hr_host_sead_file_device_try_open(void *device, void *handle, void *path, uint32_t flag, uint32_t div_size);
void *hr_host_sead_file_device_mgr_try_open(void *mgr, void *handle, void *path, uint32_t flag, uint32_t div_size);
void *hr_host_sead_file_device_mgr_find_device(void *mgr, void *path, void *no_drive_path);
uint32_t hr_host_sead_file_device_mgr_get_drive_name(void *drive_name, void *path);
void hr_host_sead_file_device_mgr_get_path_without_drive(void *no_drive_path, void *path);
void hr_host_res_factories_rebuild(void *table);
const void *hr_host_res_factory_find(void *table, void *path);
uint32_t hr_host_sead_file_handle_get_file_size(void *handle);
void *hr_host_sead_szs_decomp_from_device(void *decompressor, void *arg, void *resource, void *out_size, void *out_alloc_size,
                                          void *out_allocated);
void *hr_host_sead_zstd_decomp_from_device(void *decompressor, void *arg, void *resource, void *out_size, void *out_alloc_size,
                                           void *out_allocated);
uint32_t hr_host_job_queue_push(void *queue, void *push);
void hr_host_job_queue_move_level(void *queue, void *moved, uint32_t direction);
void hr_host_job_queue_wake_threads(void *queue, uint32_t level, void *thread);
void hr_host_job_queue_signal(void *queue);
uint32_t hr_host_job_thread_is_wakeable(void *thread);
uint32_t hr_host_job_event_timed_wait(void *event, int64_t ticks);
void hr_host_job_thread_calc(void *thread, uint64_t message);
void hr_host_resource_thread_calc(void *thread, uint64_t message);
void hr_host_job_queue_take(void *queue, void *job, void *thread);
void hr_host_job_queue_on_taken(void *queue, void *moved, void *partner, void *job, void *thread);
void hr_host_job_queue_on_ran(void *queue, void *moved, uint32_t priority, void *thread);
void hr_host_job_queue_wake_thread_at(void *queue, uint32_t index, void *thread);
void hr_host_job_queue_wake_thread(void *queue, void *thread, uint32_t index, void *except);
void hr_host_job_execute(void *job);
void hr_host_job_complete(void *job, void *result);
void hr_host_job_settle(void *job);
void hr_host_job_settle_ticket(void *job);
void hr_host_job_run_on_thread(void *job, void *thread);
void hr_host_job_queue_lock_own(void *queue);
void hr_host_job_queue_unlock_own(void *queue);
uint32_t hr_host_sead_thread_send_message(void *thread, uint64_t message, uint32_t block_type);
void hr_host_job_pool_run(void *job);
void hr_host_job_tell_group(void *job);
void hr_host_job_release_handle(void *job);
uint32_t hr_host_job_function_group_tell(void *group, void *info);
uint32_t hr_host_job_member_group_tell(void *group, void *info);
uint32_t hr_host_resource_count_ring_drain(void *info);
uint32_t hr_host_resource_unit_count_queued(void *unit);
uint32_t hr_host_resource_second_job_of_tag(void *info);
uint32_t hr_host_resource_unit_run_second_job(void *unit);
uint32_t hr_host_resource_unit_make(void *unit, void *heap);
void hr_host_thread_pack_scope_enter(void *scope, const void *pack);
void hr_host_thread_pack_scope_leave(void *scope);
void hr_host_thread_pack_release(void *packs);
uint32_t hr_host_res_mgr_run_load_job(void *mgr, void *info);
uint32_t hr_host_res_mgr_clear_caches(void *mgr, void *info);
uint32_t hr_host_res_mgr_count_queued(void *mgr);
void hr_host_res_mgr_drain_free_units(void *mgr);
void hr_host_res_mgr_submit_unloads(void *mgr);
int32_t hr_host_res_mgr_find_unit_table(void *mgr, void *path);
uint32_t hr_host_res_unit_ring_push(void *ring, uint64_t value, uint32_t fails_when_full);
void hr_host_unit_tree_erase(void *root, void *node, void *tree);
uint32_t hr_host_res_unit_change_holders(void *unit, int32_t count);
void hr_host_res_mgr_queue_unit_release(void *mgr, void *unit);
void *hr_host_thread_context_get(void *table);
int32_t hr_host_res_source_clear_cache(void *source, int32_t count);
void hr_host_res_mgr_discard_unit(void *mgr, void *unit_ref);
uint32_t hr_host_res_unit_leave_tree_if_unheld(void *unit);
uint32_t hr_host_res_unit_unload_resource(void *unit);
uint32_t hr_host_res_unit_teardown(void *unit);
void hr_host_res_mgr_cache_unit(void *mgr, void *unit);
void hr_host_res_source_release_allocator(void *source, void *allocator_ref, void *unit);
uint32_t hr_host_res_mgr_prepare_unit_load(void *info);
void hr_host_res_mgr_find_file_size(void *mgr, void *hit, void *query);
int32_t hr_host_res_file_size_table_find(void *table, void *path);
void *hr_host_res_mgr_allocate_unit_memory(void *mgr, void *desc);
void *hr_host_res_source_make_allocator(void *source, uint32_t heap_kind, uint64_t size, void *name, int32_t direction, void *unit);
uint32_t hr_host_res_source_reclaim(void *source, uint64_t size);
uint64_t hr_host_res_unit_read_file_size(void *unit);
uint32_t hr_host_res_unit_find_file(void *unit);
void hr_host_res_unit_try_paths(void *unit, void *path, uint32_t in_pack, void *call);
uint32_t hr_host_res_unit_load(void *unit, void *arg);
void *hr_host_res_listener_find_own_source(void *listener, void *query);
/* (the texture manager: game_texture.cpp) */
void *hr_host_spine_texres_request(void *mgr, const void *req, uint32_t flags, uint32_t *status);
void *hr_host_spine_texres_acquire(void *textures, const void *description, const void *key, void *listener, int32_t *result);
int32_t hr_host_spine_texres_release(void *textures, const void *key, void *listener);
void hr_host_spine_texres_init(void *mgr, const void *arg);
uint32_t hr_host_spine_texres_bind(void *mgr, const void *arg);
uint32_t hr_host_spine_texres_bind_anim(void *mgr, const void *anim, int32_t index, const void *file, void *listener, uint32_t second,
                                        uint64_t arg40, uint64_t dummy_owner);
void hr_host_spine_texres_unbind(void *mgr, const void *arg, uint32_t bound);
void hr_host_spine_texres_anim_release(void *mgr, const void *anim, int32_t index, const void *file, void *listener);
/* agl::TextureDataMgr (libs/src/agl/agl_TextureData.cpp, agl_TextureReplace.cpp, agl_TextureDataMgrInit.cpp) */
void *hr_host_spine_texdata_create_instance(void *heap);
void hr_host_spine_texdata_delete_instance(void);
void hr_host_spine_texdata_holder_destruct(void *holder);
void hr_host_spine_texdata_destruct(void *mgr);
void hr_host_spine_texdata_heap_create(void *mgr, const void *arg);
void hr_host_spine_texdata_shutdown(void *mgr);
uint32_t hr_host_spine_texdata_update(void *mgr);
void hr_host_spine_texdata_evict_all(void *mgr);
uint32_t hr_host_spine_texdata_pin(void *mgr, const void *key, uint32_t pin);
void *hr_host_spine_texdata_take(void *mgr, const void *key, void *listener);
void *hr_host_spine_texdata_from_info(void *mgr, const void *info, const void *key, void *listener, int32_t *result);
void hr_host_spine_texdata_replace_message(void *mgr, int64_t message);
void *hr_host_spine_texdata_make_alias(void *mgr, const void *alias, const void *target, void *listener, int32_t *result);
void hr_host_spine_texres_retry_message(void *mgr, int64_t message);
void hr_host_spine_texdata_compaction_message(void *mgr, int64_t message);
uint32_t hr_host_spine_texheap_compact(void* heap, uint32_t direction, uint32_t selection, uint32_t fromEnd, uint32_t wholeRange, uint32_t mode);
/* aglTextureDataMgr::CompactibleHeap (hrhost/game_texture.cpp) */
void* hr_host_spine_texheap_create(const char* const* name, void* place, uint64_t recordAreaSize, uint64_t start, uint64_t size, uint32_t mode, void* mover, uint32_t gpuOnly);
uint64_t hr_host_spine_texheap_calc_record_area_size(int32_t count, uint32_t mode, uint32_t hasMover);
void hr_host_spine_texheap_destroy(void* heap);
void* hr_host_spine_texheap_take_block(void* heap, void* block, uint64_t size, int64_t offset, uint32_t alignment, uint32_t headerSize, uint32_t locked);
void hr_host_spine_texheap_release_record(void* heap, void* block);
void hr_host_spine_texheap_finalize(void* heap);
void hr_host_spine_texheap_reset(void* heap);
void hr_host_spine_texheap_reset_history(void* heap);
uint64_t hr_host_spine_texheap_allocate(void* heap, uint64_t size, int32_t alignment, uint32_t headerSize, int32_t search, uint32_t locked);
void hr_host_spine_texheap_free(void* heap, uint64_t address);
void hr_host_spine_texheap_insert_in_table(void* heap, void* block);
void hr_host_spine_texheap_remove_from_table(void* heap, void* block);
void* hr_host_spine_texheap_free_block(void* heap, void* block);
void* hr_host_spine_texheap_find_below(void* heap, void* table, uint64_t address, uint32_t sorted, uint32_t ownSlot);
void* hr_host_spine_texheap_find_above(void* heap, void* table, uint64_t address, uint32_t sorted, uint32_t ownSlot);
void* hr_host_spine_texheap_find_block(void* heap, uint64_t address);
int32_t hr_host_spine_texheap_count_free_blocks(void* heap);
uint32_t hr_host_spine_texheap_block_lock(void* heap, uint64_t address);
void hr_host_spine_texheap_set_locked(void* heap, uint64_t address, uint32_t locked);
void hr_host_spine_texheap_owner_tag(void* heap, uint64_t address, uint32_t owner);
uint32_t hr_host_spine_texheap_describe(void* heap, void* memory, uint64_t address);
uint32_t hr_host_spine_texheap_lock_move(void* heap, uint64_t address);
void hr_host_spine_texheap_unlock_move(void* heap, uint64_t address);
void hr_host_spine_texmem_free(void* heap, void* memory);
void* hr_host_spine_texmem_take(void* to, void* from);
uint32_t hr_host_spine_texheap_alloc_slot(void* data, void* heap, uint64_t size, int32_t alignment);
void hr_host_spine_texdata_update_lock(void* data);
uint32_t hr_host_spine_texdata_frame_update(void* mgr);
void hr_host_spine_texdata_rebind_copy(void* data, void* pool);
void hr_host_spine_texture_reregister(void *texture, const void *view, uint32_t forced);
int32_t hr_host_spine_texture_view_register(void *manager, const void *memory, const void *shape, const void *view, const char *name);
uint32_t hr_host_spine_image_bind(void *image, void *holder, uint32_t location, int32_t slot);
void hr_host_spine_system_textures_write(void *view, uint32_t table);
void hr_host_spine_texture_sampler_update(void *sampler, uint32_t dirty);
uint32_t hr_host_spine_texture_sampler_refresh(uint32_t *state, void *sampler);
int32_t hr_host_spine_sampler_register(void *manager, const void *desc, const char *name);
void hr_host_spine_sampler_release(int16_t *id);
void hr_host_spine_program_create(void *program);
void hr_host_spine_program_resolve(void *program, uint32_t dirty);
void *hr_host_spine_uniform_ring_allocate(const void *data, uint64_t size);
void hr_host_spine_sampler_show(void *sampler, const void *texture, uint32_t is_new);
void hr_host_spine_sampler_show_default(void *sampler);
void hr_host_spine_image_show(void *image, const void *texture, uint32_t level, uint32_t layer);
void hr_host_spine_target_show(void *target, const void *texture, uint32_t level, uint32_t layer);
void hr_host_spine_target_init(void *target, const void *texture, uint32_t level, uint32_t layer, uint32_t is_depth);
void hr_host_spine_depth_grid_bind(const void *grid, void *holder, const void *program, int32_t view);
void hr_host_spine_clear_target(const void *buffer, void *holder, int32_t index, uint32_t flags, const void *color, int32_t stencil, const void *viewport, float depth);
void hr_host_spine_set_up_targets(void *buffer, void *holder, const void *viewport, uint32_t flags, uint32_t clear_flags, const void *values);
void hr_host_spine_draw_texture(void *holder, const void *program, const void *draw);
void hr_host_spine_blit_copy(void *holder, const void *draw);
void hr_host_spine_reflection_channels(const void *reflection, void *channels);
void hr_host_spine_shadow_map(void *map, void *holder, uint32_t mode);
void hr_host_spine_shadow_bias(void *shadows, const void *draw);
void hr_host_spine_static_shadow_bias(void *shadows, const void *draw);
void *hr_host_spine_light_prepass_textures(void *receiver, void *holder, uint32_t viewSlot, uint32_t width, uint32_t height);
typedef struct {   /* (agl::DynamicTexturePlaces::Counts) */
    uint64_t allocations, placed, slots_made, evicted, outside, parked, given_again, released, stolen;
    uint64_t slot_size, peak_slot_size, range_size, backed_size, peak_held_size;
    uint32_t slots, used_slots, parked_now;
} hr_texture_places;
void hr_host_spine_texture_places_present(void);   /* (at each present) */
void hr_host_spine_texture_places(hr_texture_places *out);
void hr_host_spine_dta_free(void *dta, void *texture);
void hr_host_spine_begin_view(const void *view, void *holder);
void hr_host_spine_barrier(const void *target, void *holder, const uint32_t *stages);
uint64_t hr_host_spine_resolution_update(void *resolution, const void *frame);
void hr_host_spine_base_resolution(void *scene, int32_t mode);
void hr_host_spine_resolution_restart(void *scene);
/* (the submits: spine_submit.cpp) */
void hr_host_spine_submit_end_list(void *jobs, void *holder, uint32_t kind, int32_t list, uint32_t now);
void hr_host_spine_submit_end_compute_list(void *holder);
void hr_host_spine_submit_holder(void *jobs, void *holder, uint32_t flushes, uint32_t finishes);
void hr_host_spine_submit_lists(uint32_t kind, void *lists, int32_t count, uint32_t flushes, uint32_t finishes);
void hr_host_spine_submit_waiting(void *jobs);
void hr_host_spine_submit_counts(uint32_t counts[12]);   /* (agl::SubmitCounts) */
void hr_host_spine_submit_list(uint32_t kind, void *list, uint32_t flushes, uint32_t finishes);
void hr_host_spine_primary_gate(void);
void hr_host_spine_primary_signal(void);
void hr_host_spine_frame_present(void *frame);
void hr_host_spine_frame_timestamps(void *frame);
void hr_host_spine_window_recreate(void *window);
void hr_host_spine_window_interval(void *window, uint32_t interval);
void hr_host_spine_window_active_textures(void *window, uint32_t count);
void hr_host_spine_event_signal(void *event, void *holder);
void hr_host_spine_event_wait(void *event, void *holder);
void hr_host_spine_submit_waiting_and_handle(void *queue, const uint64_t *handle);
void hr_host_spine_conservative_raster(const void *manager, void *holder, uint32_t mode, uint32_t bits);
void hr_host_spine_set_recording_mode(void *holder, uint32_t mode);
void hr_host_spine_wait_view_depth(const void *config, void *holder, uint32_t view_index);
uint32_t hr_host_spine_list_end_commands(void *list);
void *hr_host_spine_list_end(void *recorder, void *holder, int32_t index);
void hr_host_spine_frame_submit_present(void *frame);
void hr_host_spine_frame_end_wait_gate(void *frame);
void hr_host_spine_frame_wait_acquire(void *frame);
uint32_t hr_host_spine_cmdbuf_begin(void *list, const void *label);
void hr_host_spine_immediate_end(void *holder, uint64_t *command_used, uint64_t *control_used, uint32_t waits);
void hr_host_spine_frame_proc_draw(void *frame);
void hr_host_spine_window_init_buffers(void *window, void *heap);
int32_t hr_host_spine_jobs_begin_list(void *jobs, void *holder, uint32_t kind, int32_t sort_key);
void hr_host_spine_jobs_begin_head(void *jobs, void *holder);
void hr_host_spine_display_update(void *settings, void *target);
void hr_host_spine_scene_update(void *scene, uint32_t paused);
void hr_host_spine_sun_shadow_quality_init(void *quality, void *context, void *heap);
void hr_host_spine_linear_depths(void *config, void *holder, uint32_t view_slot);
void hr_host_spine_reduced_depth(void *config, void *holder, uint32_t view_slot, uint32_t mask, uint32_t second, uint32_t quarter, uint32_t from_linear);
void hr_host_spine_depth_allocate_linear(void *buffer, void *holder, uint32_t level);
void hr_host_spine_depth_draw(void *buffer, void *holder, uint32_t level, uint32_t flags);
void hr_host_spine_xlu_zprepass(void *groups, void *holder, void *view, uint32_t item_mask, uint32_t quiet, void *arg, uint32_t camera);
uint32_t hr_host_spine_occlusion_queries(void *set, void *holder, uint32_t view, uint32_t report);
void hr_host_spine_depth_read_grid(void *buffer);
void hr_host_spine_light_visibility_read(void *manager);
void hr_host_spine_exposure_read(void *analyzer, uint32_t flags, const void *player);
void hr_host_spine_visibility_read(void *query);
void hr_host_spine_depth_work_read(void *buffer, uint32_t view);
void hr_host_spine_foliage_frame_begin(void *context, const void *views, int32_t count);
void hr_host_spine_water_pushes(void *surface);
void hr_host_spine_water_push_weapon(void *surface, const void *start, const void *end, const void *velocity, float radius);
void hr_host_spine_water_push_splash(void *surface, const void *pos, const void *velocity, uint32_t is_line, float end_x, float strength, float end_z);
void hr_host_spine_fluid_pushes(float step, void *fluid);
void hr_host_spine_fluid_push_collider(void *fluid, const void *start, const void *end, const void *velocity, uint32_t is_line, float radius);
void hr_host_spine_atk_ripple_update(void *tracker);
void hr_host_spine_fluid(void *fluid, const void *scene, const void *view, void *random);
void hr_host_spine_water_surface(void *surface, const void *scene, const void *view);
void hr_host_spine_env_lights(void *scene, uint32_t view);
void hr_host_spine_env_light(void *scene, void *light);
void hr_host_spine_volume_fog(void *fog, const void *scene, const void *view);
void hr_host_spine_scene_view(void *view, int32_t copy);
void hr_host_spine_view_pool(void *view, uint32_t index, const void *world_to_view, const void *projection, const void *frustum, uint32_t always, uint32_t cut);
void hr_host_spine_projection_shadows(void *shadow);
void hr_host_spine_local_shadow_begin(void *manager, void *pipeline, const void *sun);
void hr_host_spine_local_shadow_lights(void *lights, uint32_t view, void *manager);
void hr_host_spine_effects_view(void *vfx, uint32_t view, const void *lights, const void *env_view);
void hr_host_spine_shape_block(void *shapes);
void hr_host_spine_cluster_block(void *cluster);
void hr_host_spine_water_volumes(void *volumes, uint32_t view, const void *frustum);
void hr_host_spine_tone_curve(void *exposure, uint32_t view);
void hr_host_spine_entry_block(void *object, uint32_t view);
void hr_host_spine_sky_block(float height, float near, float far, void *sky, uint32_t view);
void hr_host_spine_sky_sizes(void *sky);
void hr_host_spine_sun_occlusion_view(void *occlusion, uint32_t view, const void *frustum, const void *direction);
void hr_host_spine_item_camera(void *camera, uint32_t copy, const void *view, const void *projection);
void hr_host_spine_cull_camera(void *camera, const void *frustum);
void hr_host_spine_ssao_blur(void *ssao);
void hr_host_spine_grid_view(void *grid, uint32_t view, const void *frustum);
void hr_host_spine_ssao_view(void *ssao, const void *frustum, uint32_t view);
void hr_host_spine_white_balance(void *balance);
void hr_host_spine_screen_space_shadow_view(void *shadow, const void *direction, const void *frustum);
void hr_host_spine_render_job(void *queue, void *holder, void *pool, const void *key, void *pass, const void *range,
                              void *inline_arg);
uint32_t hr_host_spine_material_bind(void *context, const void *item);
void hr_host_spine_env_block_write(void *pass, int32_t index);
uint32_t hr_host_spine_pass_jobs(void *view, void *holder, uint32_t pass);
void hr_host_spine_pass_key(void *view, void *holder, const void *key);
void hr_host_spine_pass_inline(void *queue, void *holder, const void *key, void *pass, const void *range, uint32_t flags,
                               void *out, void *inline_arg);

/* What hrhost/ calls in the executable: X(return type, name, (parameters), (arguments)) */
#define HR_HOST_EXE_IMPORTS(X)                                                                                        \
    X(void, hr_host_log, (const char *line), (line))             /* one line to the run's log, from any thread */             \
    X(void, hos_guest_fn, (const char *who, int own_sp, uint64_t sp, uint64_t fn, const struct HosGuestArgs *a, struct HosGuestRet *r), (who, own_sp, sp, fn, a, r))   /* a call through a vtable or a code pointer (game_call.h, game_system.cpp) */ \
    X(void, hos_guest_call, (const char *who, uint64_t fn, const struct HosGuestArgs *a, const void *stack, uint32_t stack_size, struct HosGuestRet *r), (who, fn, a, stack, stack_size, r))   /* a GUEST_CALL's (guest_call.h) */ \
    X(uint32_t, hr_host_is_bloom_wanted, (void), ())             /* the player's setting */                              \
    X(uint32_t, hr_host_is_depth_of_field_wanted, (void), ())    /* the same */                                          \
    X(float, hr_host_fixed_render_scale, (void), ()) \
    X(void, hr_host_dynamic_resolution_ran, (void), ()) \
    X(uint64_t, hr_host_picture_size, (void), ()) \
    X(uint32_t, hr_host_display_refresh_wanted, (void* pSettings), (pSettings)) \
    X(uint64_t, hr_host_window_frame_size, (void), ()) \
    X(float, hr_host_sun_shadow_scale, (void), ()) \
    X(uint64_t, hr_host_atomic_monitor, (const void* pValue), (pValue)) \
    X(void, hr_host_atomic_wait, (const void* pValue, uint64_t monitor), (pValue, monitor)) \
    X(void, hr_host_atomic_notify_all, (const void* pValue), (pValue)) \
    X(uint32_t, hr_host_worker_index, (void), ()) \
    X(void, hr_host_adjust_viewport, (int32_t* pX, int32_t* pY, uint32_t* pWidth, uint32_t* pHeight), (pX, pY, pWidth, pHeight)) \
    X(uint32_t, hr_host_park_frames, (void), ()) \
    X(uint32_t, hr_host_park_fill, (void), ()) \
    X(uint32_t, hr_host_local_shadow_rounding, (void), ()) \
    X(float, hr_host_local_shadow_scale, (void), ()) \
    X(void, hr_host_fatal, (const char* pMessage), (pMessage)) \
    /* the texture manager's events for the back end (games/oot/patches/texdata.c; libs/include/agl/agl_TextureData.h) */ \
    X(uint32_t, hr_host_texture_load, (void* pData, const void* pTexels, uint32_t madeByGame), (pData, pTexels, madeByGame)) \
    X(void, hr_host_texture_initialized, (void* pData, const void* pTexels, uint32_t madeByGame), (pData, pTexels, madeByGame)) \
    X(void, hr_host_texture_rebind, (void* pData, const void* pDescription), (pData, pDescription)) \
    X(void, hr_host_texture_moving, (const void* pNvnTexture), (pNvnTexture)) \
    X(void, hr_host_texture_cached, (void* pData, uint32_t cached), (pData, cached)) \
    X(void, hr_host_texture_destroyed, (void* pData), (pData)) \
    X(uint64_t, hr_host_texture_eviction_threshold, (uint64_t heapFree, uint64_t threshold), (heapFree, threshold)) \
    X(void, hr_host_texture_pools_begin, (void), ()) \
    X(void, hr_host_texture_pools_end, (void), ()) \
    X(void, hr_host_texheap_copy, (uint64_t to, uint64_t from, uint64_t size), (to, from, size))   /* a compaction's copy */

#ifdef __cplusplus
}
#endif
#endif
