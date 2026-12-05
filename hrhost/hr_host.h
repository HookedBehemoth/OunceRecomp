/* The module's interface in the game's process (docs/graphics/hr-in-process.md): what the game's executable
   (games/oot/patches/frame_spine*.c, hr_host.c) calls in hookshot_hrhost.so, the translated frame. Plain C with no
   runtime or renderer/ types: the module includes nothing of the game's process. The executable loads the module with
   os_lib_open; the module hands it its table (hr_host_register, at the end of this file). */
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
namespace nvn { struct Procs; }
namespace engine { struct Calls; struct Addresses; }
typedef nvn::Procs spine_nvn;
typedef engine::Calls spine_calls;
typedef engine::Addresses spine_addresses;
#else
typedef struct spine_nvn spine_nvn;               /* (libs/include/nvn/nvn_ProcList.h) */
typedef struct spine_calls spine_calls;           /* (libs/include/engine/engine_CallList.h) */
typedef struct spine_addresses spine_addresses;
#endif
void hr_host_spine_setup(const spine_nvn *procs, const spine_calls *calls, const spine_addresses *addresses);
void hr_host_spine_layer_lists_call(void *holder, const void *lists, int32_t count);
void hr_host_spine_layer_list_record_post(void *display, void *layer, int32_t sort_key);
void hr_host_spine_layer_item_step(void *layer, void *step);
void hr_host_spine_record_frame(uint32_t parts);
void hr_host_spine_layer_job_run(void *job);
void hr_host_spine_layer_lists_sort_and_call(void *display, void *holder, uint32_t sorts);
void hr_host_spine_layer_lists_caller(void *renderer, void *holder, uint32_t display);
void hr_host_spine_vfx_system_bind(const void *camera);
uint32_t hr_host_spine_vfx_particle_draw(void *renderer, void *command, void *info);
uint32_t hr_host_spine_vfx_renderer_setup(void *renderer, void *command, void *info);
void hr_host_spine_ui_constants_write(const void *block, void *ring, uint64_t alignment, void *out);
void hr_host_spine_ui_view_constants(void *view, void *ring);
void hr_host_spine_ui_picture_masks(void *picture, void *ring);
void hr_host_spine_ui_text_glyphs(void *glyphs, void *ring);
void hr_host_spine_ui_effect_constants(void *effects, void *ring, int32_t buffer);
const void *hr_host_spine_ui_ring_data(const void *ring, uint64_t address);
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
const void *hr_host_spine_ui_glyphs_texels(const void *texture);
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
void hr_host_spine_scene_source_draw(void *source, void *holder, uint32_t view_slot, void *view);
void hr_host_spine_fog_reduced(void *source, void *holder, uint32_t view_slot, void *view);
void hr_host_spine_cube_face(void *scene, const void *event);
void hr_host_spine_stars(void *stars, void *holder, void *view);
void hr_host_spine_scene_dispatch(void *pass, void *holder, void *config);
void hr_host_spine_copy_texture(void *from, void *holder, void *to);
void hr_host_spine_gfx_buffer_init(void *buffer, void *device, uint64_t size, void *pool, int64_t offset);
void hr_host_spine_gfx_buffer_finalize(void *buffer);
void hr_host_spine_gfx_pool_init(void *pool, void *device, const void *info);
void hr_host_spine_gfx_pool_finalize(void *pool);
void hr_host_spine_vfx_emitter_buffer_init(void *buffer, void *device, void *mapped, uint64_t address, uint64_t extra, int64_t size,
                                           int32_t copies, uint32_t usage);
void hr_host_spine_vfx_buffer_init(void *buffer, void *device, void *pool, uint32_t type, int64_t offset, uint64_t size, int32_t copies,
                                   uint32_t usage);
void hr_host_spine_vfx_buffer_finalize(void *buffer);
int32_t hr_host_spine_vfx_set_create(void *set, const void *owner, int32_t number, const void *info);
int32_t hr_host_spine_vfx_set_init(void *set, void *info);
void hr_host_spine_vfx_set_init_pending(void *set, void *info);
void hr_host_spine_vfx_set_write(void *set, int32_t copy, void *info);
void hr_host_spine_vfx_compute(void *emitter, void *command, void *info);
void hr_host_spine_vfx_scene_method(void *view, void *holder, void *views, uint32_t method, uint32_t variation, void *context, int32_t kind);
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
void hr_host_spine_texture_reregister(void *texture, const void *view, uint32_t forced);
int32_t hr_host_spine_texture_view_register(void *manager, const void *memory, const void *shape, const void *view, const char *name);
uint32_t hr_host_spine_image_bind(void *image, void *holder, uint32_t location, int32_t slot);
void hr_host_spine_system_textures_write(void *view, uint32_t table);
void hr_host_spine_texture_sampler_update(void *sampler, uint32_t dirty);
uint32_t hr_host_spine_texture_sampler_refresh(uint32_t *state, void *sampler);
int32_t hr_host_spine_sampler_register(void *manager, const void *desc, const char *name);
int32_t hr_host_spine_sampler_register_at(void *manager, uint32_t index, const void *desc, uint32_t hash, const char *name);
void hr_host_spine_sampler_release(int16_t *id);
void hr_host_spine_program_create(void *program);
void hr_host_spine_program_resolve(void *program, uint32_t dirty);
void *hr_host_spine_uniform_ring_allocate(const void *data, uint64_t size);
void hr_host_spine_sampler_show(void *sampler, const void *texture, uint32_t is_new);
void hr_host_spine_sampler_show_default(void *sampler);
void hr_host_spine_image_show(void *image, const void *texture, uint32_t level, uint32_t layer);
void hr_host_spine_target_show(void *target, const void *texture, uint32_t level, uint32_t layer);
void hr_host_spine_target_init(void *target, const void *texture, uint32_t level, uint32_t layer, uint32_t is_depth);
void hr_host_spine_compute_list_begin(void *holder, void *parent, uint32_t kind, uint32_t options, int32_t sort_key);
void hr_host_spine_depth_grid_end(void *buffer, void *holder, uint32_t has_xlu);
void hr_host_spine_depth_grid_bind(const void *grid, void *holder, const void *program, int32_t view);
void hr_host_spine_clear_target(const void *buffer, void *holder, int32_t index, uint32_t flags, const void *color, int32_t stencil, const void *viewport, float depth);
void hr_host_spine_set_up_targets(void *buffer, void *holder, const void *viewport, uint32_t flags, uint32_t clear_flags, const void *values);
void hr_host_spine_draw_texture(void *holder, const void *program, const void *draw);
void hr_host_spine_draw_reduced_texture(void *holder, const void *draw, uint32_t reduction, float value);
void hr_host_spine_wet_mask(void *pass, void *holder, uint32_t view_slot, const void *input);
void hr_host_spine_blit_copy(void *holder, const void *draw);
void hr_host_spine_reflection(void *reflection, void *holder, uint32_t view_slot, const void *buffer);
void hr_host_spine_reflection_channels(const void *reflection, void *channels);
void hr_host_spine_light_visibility(void *shadows, void *holder, const void *input);
void hr_host_spine_shadow_map(void *map, void *holder, uint32_t mode);
void hr_host_spine_shadow_bias(void *shadows, const void *draw);
void hr_host_spine_static_shadow_bias(void *shadows, const void *draw);
void *hr_host_spine_light_prepass_textures(void *receiver, void *holder, uint32_t viewSlot, uint32_t width, uint32_t height);
void hr_host_spine_skin_shading(void *pass, void *holder, void *view, void *config);
void hr_host_spine_bloom(void *bloom, void *holder, uint32_t view, const void *argument, uint32_t is_kept);
void hr_host_spine_dof(void *stage, void *holder, void *draw);
void hr_host_spine_deferred_lighting(const void *pass, void *holder, const void *input);
void *hr_host_spine_dta_alloc(void *dta, void *holder, const void *desc, uint32_t flags, uint64_t caller);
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
void *hr_host_spine_check_pool_make(const void *pool);   /* (a copy that a render job can be recorded from without effect) */
void hr_host_spine_check_pool_free(void *copy);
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
void hr_host_spine_sun_shadow_pass(void *shadow, void *holder, void *view);
void hr_host_spine_linear_depths(void *config, void *holder, uint32_t view_slot);
void hr_host_spine_reduced_depth(void *config, void *holder, uint32_t view_slot, uint32_t mask, uint32_t second, uint32_t quarter, uint32_t from_linear);
void hr_host_spine_depth_allocate_raw(void *buffer, void *holder, uint32_t level, uint32_t option);
void hr_host_spine_depth_allocate_linear(void *buffer, void *holder, uint32_t level);
void hr_host_spine_depth_draw(void *buffer, void *holder, uint32_t level, uint32_t flags);
void hr_host_spine_sun_occlusion_clear(void *occlusion, void *holder);
void hr_host_spine_xlu_zprepass(void *groups, void *holder, void *view, uint32_t item_mask, uint32_t quiet, void *arg, uint32_t camera);
void hr_host_spine_reprojection(void *views, void *holder, uint32_t view, void *depth);
void hr_host_spine_shading_rate_image(void *part, void *holder, void *view, const void *config, const void *texture_b, const void *texture_d, uint32_t has_surface);
void hr_host_spine_scene_depth_prepare(void *config, void *holder, uint32_t view, uint32_t options, const void *frustum);
void hr_host_spine_foliage_culling(void *context, void *holder, void *view);
void hr_host_spine_foliage_mesh_placement(void *system, void *holder, void *view);
void hr_host_spine_foliage_shadow_impostors(void *system, void *holder, void *view);
void hr_host_spine_occlusion_depth(void *buffer, void *holder, const void *callback, const void *view);
uint32_t hr_host_spine_occlusion_queries(void *set, void *holder, uint32_t view, uint32_t report);
void hr_host_spine_camera_alpha(void *renderer, void *holder, uint32_t view);
void hr_host_spine_sky_tables(void *sky, void *holder, uint32_t view);
void hr_host_spine_sampled_view(void *views, void *holder, uint32_t view, void *texture);
void hr_host_spine_decal_ao(void *decals, void *holder);
void hr_host_spine_scene_clear(void *config, void *holder, void *view, const void *debug);
void hr_host_spine_depth_write_constants(void *buffer);
void hr_host_spine_depth_read_grid(void *buffer);
void hr_host_spine_light_visibility_read(void *manager);
void hr_host_spine_exposure_read(void *analyzer, uint32_t flags, const void *player);
void hr_host_spine_visibility_read(void *query);
void hr_host_spine_depth_work_read(void *buffer, uint32_t view);
void hr_host_spine_foliage_frame_begin(void *context, const void *views, int32_t count);
void hr_host_spine_water_pushes(void *surface);
void hr_host_spine_fluid_pushes(float step, void *fluid);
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
uint64_t hr_host_spine_use_value(const void *target);
void hr_host_spine_render_job(void *queue, void *holder, void *pool, const void *key, void *pass, const void *range,
                              void *inline_arg, uint32_t dry);
uint32_t hr_host_spine_material_bind(void *context, const void *item);
void hr_host_spine_env_block_write(void *pass, int32_t index);
uint32_t hr_host_spine_pass_jobs(void *view, void *holder, uint32_t pass);
void hr_host_spine_pass_key(void *view, void *holder, const void *key);
void hr_host_spine_pass_inline(void *queue, void *holder, const void *key, void *pass, const void *range, uint32_t flags,
                               void *out, void *inline_arg);
void hr_host_player_wind(const float *words);
void hr_host_scene_clocks(const uint8_t *bytes);

/* ---- how the module and the executable find each other (docs/graphics/hr-in-process.md). The executable opens the
   module (os_lib_open) and looks nothing up by name: the module's constructor hands the executable its table, every
   function above, through hr_host_register. The module's calls into the executable (HR_HOST_EXE_IMPORTS, and the
   image's names, games/oot/patches/image_symbols.h, built with HOS_IMAGE_IMPORT) are weak references the dynamic
   linker binds when the module is opened, to the executable's exports of those names (ounce/builder link.rs); the
   module links with --no-undefined, so nothing else may be undefined */
#define HR_HOST_API(X) \
    X(spine_draw_texture) \
    X(spine_bloom) \
    X(spine_smaa_layer) \
    X(spine_layer_3d_draw) \
    X(spine_layer_item_invoke) \
    X(spine_dof) \
    X(spine_deferred_lighting) \
    X(spine_skin_shading) \
    X(spine_wet_mask) \
    X(spine_light_visibility) \
    X(spine_shadow_map) \
    X(spine_shadow_bias) \
    X(spine_static_shadow_bias) \
    X(spine_light_prepass_textures) \
    X(spine_blit_copy) \
    X(spine_reflection) \
    X(spine_reflection_channels) \
    X(spine_draw_reduced_texture) \
    X(spine_program_create) \
    X(spine_program_resolve) \
    X(spine_texture_reregister) \
    X(spine_texture_view_register) \
    X(spine_image_bind) \
    X(spine_system_textures_write) \
    X(spine_texture_sampler_update) \
    X(spine_texture_sampler_refresh) \
    X(spine_sampler_register) \
    X(spine_sampler_register_at) \
    X(spine_sampler_release) \
    X(spine_init_state) \
    X(spine_apply_state) \
    X(spine_bind_program) \
    X(spine_resolve_program) \
    X(spine_bind_texture) \
    X(spine_bind_block) \
    X(spine_set_viewport) \
    X(spine_push_target) \
    X(spine_pop_target) \
    X(spine_draw_indices) \
    X(spine_bind_vertex_buffers) \
    X(spine_bind_vertex_states) \
    X(spine_barrier) \
    X(spine_set_targets) \
    X(spine_begin_targets) \
    X(spine_begin_view) \
    X(spine_dta_alloc) \
    X(spine_dta_free) \
    X(spine_texture_places_present) \
    X(spine_texture_places) \
    X(spine_uniform_ring_allocate) \
    X(spine_sampler_show) \
    X(spine_sampler_show_default) \
    X(spine_image_show) \
    X(spine_target_show) \
    X(spine_target_init) \
    X(spine_clear_target) \
    X(spine_set_up_targets) \
    X(spine_compute_list_begin) \
    X(spine_depth_grid_bind) \
    X(spine_depth_grid_end) \
    X(spine_setup) \
    X(spine_scene_dispatch) \
    X(spine_cube_face) \
    X(spine_stars) \
    X(spine_scene_source_draw) \
    X(spine_fog_reduced) \
    X(spine_copy_texture) \
    X(spine_gfx_buffer_init) \
    X(spine_gfx_buffer_finalize) \
    X(spine_gfx_pool_init) \
    X(spine_gfx_pool_finalize) \
    X(spine_vfx_emitter_buffer_init) \
    X(spine_vfx_buffer_init) \
    X(spine_vfx_buffer_finalize) \
    X(spine_vfx_set_create) \
    X(spine_vfx_set_init) \
    X(spine_vfx_set_init_pending) \
    X(spine_vfx_set_write) \
    X(spine_vfx_compute) \
    X(spine_vfx_scene_method) \
    X(spine_tone_mapping) \
    X(spine_main_screen) \
    X(spine_window_blit) \
    X(spine_layer_lists_caller) \
    X(spine_ui_layout_draw) \
    X(spine_terrain_draw) \
    X(spine_terrain_select) \
    X(spine_terrain_view_block) \
    X(spine_terrain_view_frame) \
    X(spine_terrain_view_frame_lock) \
    X(spine_terrain_view_update) \
    X(spine_terrain_normal_map) \
    X(spine_ui_constants_write) \
    X(spine_ui_view_constants) \
    X(spine_ui_picture_masks) \
    X(spine_ui_text_glyphs) \
    X(spine_ui_effect_constants) \
    X(spine_shader_params) \
    X(spine_ui_constants_memory) \
    X(spine_ui_glyphs_make) \
    X(spine_ui_glyphs_end) \
    X(spine_ui_glyphs_begin_plots) \
    X(spine_ui_glyphs_plot) \
    X(spine_ui_glyphs_end_plots) \
    X(spine_ui_glyphs_texels) \
    X(spine_ui_constants_swap) \
    X(spine_ui_ring_empty) \
    X(spine_ui_scratch_empty) \
    X(spine_ui_ring_data) \
    X(spine_vfx_system_bind) \
    X(spine_vfx_particle_draw) \
    X(spine_vfx_renderer_setup) \
    X(spine_layer_target_begin) \
    X(spine_texture_handle_take) \
    X(spine_texture_builder_set) \
    X(spine_texture_register) \
    X(spine_textures_drain) \
    X(spine_texture_measure) \
    X(spine_texture_reset_swizzle) \
    X(spine_texture_set_memory) \
    X(spine_layer_lists_sort_and_call) \
    X(spine_material_bind) \
    X(spine_env_block_write) \
    X(spine_resolution_update) \
    X(spine_base_resolution) \
    X(spine_resolution_restart) \
    X(spine_scene_update) \
    X(spine_display_update) X(spine_submit_end_list) X(spine_submit_end_compute_list) X(spine_submit_holder) X(spine_submit_lists) X(spine_submit_waiting) X(spine_submit_counts) \
    X(spine_submit_list) X(spine_primary_gate) X(spine_primary_signal) X(spine_frame_present) X(spine_frame_timestamps) \
    X(spine_window_recreate) X(spine_window_interval) X(spine_window_active_textures) X(spine_event_signal) X(spine_event_wait) \
    X(spine_submit_waiting_and_handle) X(spine_conservative_raster) X(spine_set_recording_mode) X(spine_wait_view_depth) \
    X(spine_list_end_commands) X(spine_list_end) \
    X(spine_frame_submit_present) X(spine_frame_end_wait_gate) X(spine_frame_wait_acquire) X(spine_cmdbuf_begin) \
    X(spine_immediate_end) X(spine_frame_proc_draw) X(spine_window_init_buffers) X(spine_jobs_begin_list) X(spine_jobs_begin_head) \
    X(spine_sun_shadow_quality_init) \
    X(spine_sun_shadow_pass) \
    X(spine_use_value) \
    X(spine_linear_depths) \
    X(spine_reduced_depth) \
    X(spine_depth_allocate_raw) \
    X(spine_depth_allocate_linear) \
    X(spine_depth_draw) \
    X(spine_sun_occlusion_clear) \
    X(spine_xlu_zprepass) \
    X(spine_scene_clear) \
    X(spine_scene_depth_prepare) \
    X(spine_reprojection) \
    X(spine_sky_tables) \
    X(spine_sampled_view) \
    X(spine_decal_ao) \
    X(spine_foliage_culling) \
    X(spine_foliage_mesh_placement) \
    X(spine_foliage_shadow_impostors) \
    X(spine_occlusion_depth) \
    X(spine_occlusion_queries) \
    X(spine_camera_alpha) \
    X(spine_shading_rate_image) \
    X(spine_depth_write_constants) \
    X(spine_depth_read_grid) \
    X(spine_light_visibility_read) \
    X(spine_exposure_read) \
    X(spine_visibility_read) \
    X(spine_depth_work_read) \
    X(spine_foliage_frame_begin) \
    X(spine_water_pushes) \
    X(spine_fluid_pushes) \
    X(spine_fluid) \
    X(spine_water_surface) \
    X(spine_env_lights) \
    X(spine_env_light) \
    X(spine_volume_fog) \
    X(spine_scene_view) \
    X(spine_view_pool) \
    X(spine_projection_shadows) \
    X(spine_local_shadow_begin) \
    X(spine_local_shadow_lights) \
    X(spine_effects_view) \
    X(spine_shape_block) \
    X(spine_cluster_block) \
    X(spine_water_volumes) \
    X(spine_tone_curve) \
    X(spine_entry_block) \
    X(spine_sky_block) \
    X(spine_sky_sizes) \
    X(spine_sun_occlusion_view) \
    X(spine_item_camera) \
    X(spine_cull_camera) \
    X(spine_ssao_blur) \
    X(spine_grid_view) \
    X(spine_ssao_view) \
    X(spine_white_balance) \
    X(spine_screen_space_shadow_view) \
    X(spine_render_job) \
    X(spine_check_pool_make) \
    X(spine_check_pool_free) \
    X(spine_pass_inline) \
    X(spine_pass_jobs) \
    X(spine_pass_key) \
    X(spine_layer_lists_call) \
    X(spine_layer_list_record_post) \
    X(spine_layer_item_step) \
    X(spine_record_frame) \
    X(spine_frame) \
    X(spine_layer_job_run)
#define HR_HOST_API_FIELD_(n) __typeof__(hr_host_##n) *n;
typedef struct hr_host_api {
    uint32_t size;   /* sizeof(hr_host_api) */
    HR_HOST_API(HR_HOST_API_FIELD_)
} hr_host_api;
/* What the module calls in the executable: X(return type, name, (parameters), (arguments)) */
#define HR_HOST_EXE_IMPORTS(X)                                                                                        \
    X(void, hr_host_register, (const hr_host_api *api), (api))   /* the module's table, at its load */                \
    X(void, hr_host_log, (const char *line), (line))             /* one line to the run's log, from any thread */             \
    X(void, hos_guest_fn, (const char *who, int own_sp, uint64_t sp, uint64_t fn, const struct HosGuestArgs *a, struct HosGuestRet *r), (who, own_sp, sp, fn, a, r))   /* a call of a game function (game_call.h) */ \
    X(uint32_t, hr_host_is_bloom_wanted, (void), ())             /* the player's setting */                              \
    X(uint32_t, hr_host_is_depth_of_field_wanted, (void), ())    /* the same */                                          \
    X(void, hr_host_upscale, (void *network, void *commands, const void *arguments), (network, commands, arguments))   /* the host's upscaler, or the game's */ \
    X(float, hr_host_fixed_render_scale, (void), ()) \
    X(void, hr_host_dynamic_resolution_ran, (void), ()) \
    X(uint64_t, hr_host_picture_size, (void), ()) \
    X(uint32_t, hr_host_display_refresh_wanted, (void* pSettings), (pSettings)) \
    X(uint64_t, hr_host_window_frame_size, (void), ()) \
    X(float, hr_host_sun_shadow_scale, (void), ()) \
    X(uint32_t, hr_host_is_checking, (void), ()) \
    X(void, hr_host_lock_mutex, (void* pMutex), (pMutex)) \
    X(void, hr_host_unlock_mutex, (void* pMutex), (pMutex)) \
    X(uint32_t, hr_host_try_lock_mutex, (void* pMutex), (pMutex)) \
    X(void, hr_host_initialize_mutex, (void* pMutex, uint32_t recursive, int32_t lockLevel), (pMutex, recursive, lockLevel)) \
    X(void, hr_host_finalize_mutex, (void* pMutex), (pMutex)) \
    X(void, hr_host_wait_event, (void* pEvent), (pEvent)) \
    X(void, hr_host_signal_event, (void* pEvent), (pEvent)) \
    X(void, hr_host_wait_system_event, (void* pEvent), (pEvent)) \
    X(void, hr_host_yield_thread, (void), ()) \
    X(uint64_t, hr_host_atomic_monitor, (const void* pValue), (pValue)) \
    X(void, hr_host_atomic_wait, (const void* pValue, uint64_t monitor), (pValue, monitor)) \
    X(void, hr_host_atomic_notify_all, (const void* pValue), (pValue)) \
    X(uint32_t, hr_host_worker_index, (void), ()) \
    X(uint64_t, hr_host_system_tick, (void), ()) \
    X(void*, hr_host_thread_value, (uint32_t slot), (slot)) \
    X(uint32_t, hr_host_whole_frames, (const void* pCounter, float frames), (pCounter, frames)) \
    X(void, hr_host_name_layer_list, (void), ()) \
    X(void, hr_host_name_compute_list, (void), ()) \
    X(void, hr_host_name_gate_list, (void), ()) \
    X(void, hr_host_name_head_list, (void), ()) \
    X(void, hr_host_adjust_viewport, (int32_t* pX, int32_t* pY, uint32_t* pWidth, uint32_t* pHeight), (pX, pY, pWidth, pHeight)) \
    X(uint32_t, hr_host_is_mutex_held, (void* pMutex), (pMutex)) \
    X(uint32_t, hr_host_park_frames, (void), ()) \
    X(uint32_t, hr_host_park_fill, (void), ()) \
    X(uint64_t, hr_host_transient_range_size, (uint64_t poolSize), (poolSize)) \
    X(uint64_t, hr_host_virtual_pool_range, (const void* pNvnPool, uint64_t* pSize), (pNvnPool, pSize)) \
    X(uint32_t, hr_host_transient_pool, (uint64_t begin, uint64_t end), (begin, end)) \
    X(uint64_t, hr_host_transient_image_need, (uint32_t target, uint32_t format, uint32_t samples, uint32_t width, uint32_t height, uint32_t depth, uint32_t levels, uint64_t* pAlignment), (target, format, samples, width, height, depth, levels, pAlignment)) \
    X(void, hr_host_transient_slot, (uint64_t address, uint64_t size), (address, size)) \
    X(void, hr_host_transient_outside, (const char* pName, uint32_t width, uint32_t height, uint64_t size), (pName, width, height, size)) \
    X(void, hr_host_target_given, (const void* pNvnTexture, uint64_t address), (pNvnTexture, address)) \
    X(void*, hr_host_dta_alloc_at, (uint32_t place, void* pAllocator, void* pHolder, const void* pDesc, uint32_t flags), (place, pAllocator, pHolder, pDesc, flags)) \
    X(uint32_t, hr_host_local_shadow_rounding, (void), ()) \
    X(float, hr_host_local_shadow_scale, (void), ()) \
    X(void, hr_host_count_step, (int32_t step), (step)) \
    X(void, hr_host_check_shape, (const char* pName), (pName)) \
    X(void, hr_host_name_job_list, (const void* pKeyRecord), (pKeyRecord)) \
    X(void, hr_host_inline_pass_note, (const void* pKey, void* pHolder, uint32_t isViewPass), (pKey, pHolder, isViewPass)) \
    X(uint32_t, hr_host_is_check_repeat, (void), ()) \
    X(uint32_t, hr_host_take_kept_answer, (const void *code, const void *object, uint64_t *answer), (code, object, answer)) \
    X(void, hr_host_fatal, (const char* pMessage), (pMessage))

#ifdef __cplusplus
}
#endif
#endif
