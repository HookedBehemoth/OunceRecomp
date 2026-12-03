// The translated frame's entry points (docs/graphics/seam/frame-spine.md)
#include "hr_host.h"
#include "hr/stand_in.h"
#include "spine_calls.h"

#include "agl/agl_Layer.h"
#include "agl/agl_LayerList.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_FrameRecording.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Layer3D.h"
#include "gsys/gsys_MaterialBind.h"
#include "gsys/gsys_RenderJob.h"
#include "nvn/nvn_Procs.h"

#include <memory>
#include <vector>

namespace gsys {
/// A copy of a pool that a job without effect (hr.spine_check) takes its list and memory from
class RenderJobCheck {
public:
    explicit RenderJobCheck(const RenderCommandPool& pool)
        : m_pPool(std::make_unique<RenderCommandPool>(pool)),
          m_pList(std::make_unique<RenderCommandList>()),
          m_Arenas(pool.pArenas, pool.pArenas + pool.arenaCount),
          m_Commands(pool.arenaCount),
          m_Controls(pool.arenaCount) {
        for (size_t i = 0; i < m_Arenas.size(); ++i) {
            RenderCommandArena& arena = m_Arenas[i];
            m_Commands[i].assign(arena.pCommands, arena.pCommands + arena.commandCount);
            m_Controls[i].assign(arena.pControls, arena.pControls + arena.controlCount);
            arena.pCommands = m_Commands[i].data();
            arena.pControls = m_Controls[i].data();
        }
        m_pPool->pArenas = m_Arenas.data();
        m_pPool->pLists = m_pList.get();
        m_pPool->listCount = 1;   // (an index past the count is list 0)
        if (pool.pReports != nullptr) {
            m_pReports = std::make_unique<RenderReports>(*pool.pReports);
            m_pPool->pReports = m_pReports.get();
        }
    }
    RenderCommandPool& GetPool() { return *m_pPool; }

private:
    std::unique_ptr<RenderCommandPool> m_pPool;
    std::unique_ptr<RenderCommandList> m_pList;
    std::unique_ptr<RenderReports> m_pReports;
    std::vector<RenderCommandArena> m_Arenas;
    std::vector<std::vector<RenderCommandMemory>> m_Commands;
    std::vector<std::vector<RenderControlMemory>> m_Controls;
};
}  // namespace gsys

extern "C" __attribute__((visibility("default"))) void hr_host_spine_setup(const spine_nvn* procs, const spine_calls* calls, const spine_addresses* addresses) {
    nvn::SetProcs(*procs);
    engine::SetUp(hrhost::counted_calls(*calls), *addresses);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_list_record_post(void* display, void* layer, int32_t sort_key) {
    const hr::TranslatedFrame frame;
    agl::lyr::Layer::Record(*static_cast<agl::lyr::LayerDisplay*>(display), *static_cast<agl::lyr::Layer*>(layer), sort_key);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_item_step(void* layer, void* step) {
    const hr::TranslatedFrame frame;
    static_cast<agl::lyr::Layer*>(layer)->DrawStep(*static_cast<agl::lyr::LayerStep*>(step));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_step_kind0(void* pipeline, void* step, int32_t view) {
    const hr::TranslatedFrame frame;
    gsys::DrawLayer3DSetup(*static_cast<gsys::RenderPipeline*>(pipeline), *static_cast<agl::lyr::LayerStep*>(step), view);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_step_kind1(void* pipeline, int32_t view) {
    const hr::TranslatedFrame frame;
    gsys::WriteLayer3DCamera(*static_cast<gsys::RenderPipeline*>(pipeline), view);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_lists_call(void* holder, const void* lists, int32_t count) {
    const hr::TranslatedFrame frame;
    agl::lyr::CallLayerLists(*static_cast<agl::JobHolder*>(holder), static_cast<const agl::lyr::LayerList* const*>(lists), count);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_decals_static_shadow(void* pipeline, void* step, int32_t view) {
    const hr::TranslatedFrame frame;
    gsys::DrawLayer3DDecalsStaticShadow(*static_cast<gsys::RenderPipeline*>(pipeline), *static_cast<agl::lyr::LayerStep*>(step), view);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_pass_opaque_xlu(void* pipeline, void* step, int32_t view) {
    const hr::TranslatedFrame frame;
    gsys::DrawLayer3DOpaqueXlu(*static_cast<gsys::RenderPipeline*>(pipeline), *static_cast<agl::lyr::LayerStep*>(step), view);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_record_frame(uint32_t parts) {
    const hr::TranslatedFrame frame;
    gsys::RecordFrame(parts);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_job_run(void* job) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::LayerJob*>(job)->Run();
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_render_job(void* queue, void* holder, void* pool, const void* key, void* pass,
                                                                               const void* range, void* inline_arg, uint32_t dry) {
    const hr::TranslatedFrame frame;
    if (dry != 0) {
        gsys::RenderJobCheck check(*static_cast<const gsys::RenderCommandPool*>(pool));
        gsys::RecordRenderJob(*static_cast<gsys::RenderQueue*>(queue), *static_cast<gsys::RecordingHolder*>(holder), check.GetPool(),
                              *static_cast<const gsys::RenderPassKey*>(key), *static_cast<gsys::JobPass*>(pass),
                              *static_cast<const gsys::RenderJobRange*>(range), static_cast<gsys::PassInlineArg*>(inline_arg));
        return;
    }
    gsys::RecordRenderJob(*static_cast<gsys::RenderQueue*>(queue), *static_cast<gsys::RecordingHolder*>(holder),
                          *static_cast<gsys::RenderCommandPool*>(pool), *static_cast<const gsys::RenderPassKey*>(key),
                          *static_cast<gsys::JobPass*>(pass), *static_cast<const gsys::RenderJobRange*>(range),
                          static_cast<gsys::PassInlineArg*>(inline_arg));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_pass_inline(void* queue, void* holder, const void* key, void* pass,
                                                                                const void* range, uint32_t flags, void* out, void* inline_arg) {
    const hr::TranslatedFrame frame;
    gsys::RecordPassInline(*static_cast<gsys::RenderQueue*>(queue), *static_cast<gsys::RecordingHolder*>(holder),
                           *static_cast<const gsys::RenderPassKey*>(key), *static_cast<gsys::JobPass*>(pass),
                           *static_cast<const gsys::RenderJobRange*>(range), flags, static_cast<u32*>(out),
                           static_cast<gsys::PassInlineArg*>(inline_arg));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_material_bind(void* context, const void* item) {
    const hr::TranslatedFrame frame;
    return gsys::BindMaterial(*static_cast<gsys::JobContext*>(context), *static_cast<const gsys::SetupShapeItem*>(item));
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_scene_layers(void* pipeline, void* step, int32_t view) {
    const hr::TranslatedFrame frame;
    gsys::DrawLayer3DSceneLayers(*static_cast<gsys::RenderPipeline*>(pipeline), *static_cast<agl::lyr::LayerStep*>(step), view);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_post_effects(void* pipeline, void* step, int32_t view) {
    const hr::TranslatedFrame frame;
    gsys::DrawLayer3DEffects(*static_cast<gsys::RenderPipeline*>(pipeline), *static_cast<agl::lyr::LayerStep*>(step), view);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_step_kind9(void* pipeline, void* step, int32_t view) {
    const hr::TranslatedFrame frame;
    gsys::DrawLayer3DLast(*static_cast<gsys::RenderPipeline*>(pipeline), *static_cast<agl::lyr::LayerStep*>(step), view);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_lists_sort_and_call(void* display, void* holder, uint32_t sorts) {
    const hr::TranslatedFrame frame;
    static_cast<agl::lyr::LayerDisplay*>(display)->CallLists(*static_cast<agl::DrawHolder*>(holder), (sorts & 1) != 0);
}
